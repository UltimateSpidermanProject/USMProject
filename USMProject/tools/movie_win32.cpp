#include "movie_win32.h"
#include "movie_cache_win32.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <cstdio>
#include <deque>

namespace openusm {
namespace {
using Clock = std::chrono::steady_clock;

namespace fs = std::filesystem;

struct CacheJob {
    fs::path install;
    std::wstring name;
    movie_cache::Clip clip;
};

std::optional<CacheJob> cache_job(const fs::path& source, const fs::path& folder,
                                 const fs::path& install, const wchar_t* name,
                                 unsigned width, unsigned height, unsigned count, AVRational time_base) {
    if (folder.empty() || !width || !height || count < 2 || count > 18000 ||
        time_base.num <= 0 || time_base.den <= 0 || count*av_q2d(time_base)>600) return std::nullopt;
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(source.c_str(),GetFileExInfoStandard,&attributes)) return std::nullopt;
    std::error_code error;
    fs::create_directories(folder,error);
    if (error) return std::nullopt;
    const auto canonical = fs::weakly_canonical(source,error);
    if (error) return std::nullopt;
    std::uint64_t id=14695981039346656037ull;
    for (const auto ch : canonical.native()) id=(id ^ ch)*1099511628211ull;
    for (const auto n : {attributes.nFileSizeHigh,attributes.nFileSizeLow,
                        attributes.ftLastWriteTime.dwHighDateTime,attributes.ftLastWriteTime.dwLowDateTime,
                        attributes.ftCreationTime.dwHighDateTime,attributes.ftCreationTime.dwLowDateTime})
        id=(id ^ n)*1099511628211ull;
    const double ratio=std::min(3840.0/width,2160.0/height);
    // Some DATs express 30 fps as 10000000 / 333333. Normalize the
    // encoder rate while the native time base still drives playback.
    const auto rate=av_d2q(1.0/av_q2d(time_base),10000);
    return CacheJob{install,name,{folder/(std::to_wstring(id)+L".mp4"),
        (static_cast<unsigned>(width*ratio+1) & ~1u),(static_cast<unsigned>(height*ratio+1) & ~1u),
        count,static_cast<unsigned>(rate.num),static_cast<unsigned>(rate.den)}};
}

constexpr std::uintmax_t kCacheBudget=2ull*1024*1024*1024;

void trim_movie_cache(const fs::path& current) {
    std::error_code error;
    struct Entry { fs::path path; fs::file_time_type time; std::uintmax_t size; };
    std::vector<Entry> old;
    auto total=fs::file_size(current,error);
    if (error) return;
    for (fs::directory_iterator it(current.parent_path(),error), end; !error && it!=end; it.increment(error)) {
        const auto& path=it->path();
        if (path==current || path.extension()!=L".mp4" || !it->is_regular_file(error)) continue;
        const auto stem=path.stem().native();
        if (stem.empty() || stem.find_first_not_of(L"0123456789")!=std::wstring::npos) continue;
        const auto size=it->file_size(error);
        if (error) break;
        const auto time=it->last_write_time(error);
        if (error) break;
        total+=size;
        old.push_back({path,time,size});
    }
    std::sort(old.begin(),old.end(),[](const auto& a,const auto& b) { return a.time<b.time; });
    for (const auto& entry : old) {
        if (total<=kCacheBudget) break;
        if (fs::remove(entry.path,error)) total-=entry.size;
    }
}

void prepare_movie(const CacheJob& job,const std::atomic<bool>& stop) {
    const auto& file=job.clip.file;
    std::error_code ignored;
    if (fs::is_regular_file(file,ignored)) return;
    // Failures and interruptions never publish a partially written video.
    auto lock_path=file;
    lock_path+=L".lock";
    const auto lock=CreateFileW(lock_path.c_str(),GENERIC_WRITE | DELETE,0,nullptr,OPEN_ALWAYS,
                                FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if (lock==INVALID_HANDLE_VALUE) return;
    struct CloseLock { HANDLE handle; ~CloseLock() { CloseHandle(handle); } } close{lock};
    if (fs::is_regular_file(file,ignored)) return;
    auto pending=job.clip;
    pending.file=file.parent_path()/(file.stem().native()+L".tmp.mp4");
    fs::remove(pending.file,ignored);
    BinkMovie movie;
    movie.set_audio_output(false);
    bool complete=false;
    {
        movie_cache::Writer writer;
        if (movie.open(job.install,job.name.c_str()) && movie.remaining==job.clip.frames) {
            movie.mute();
            const bool started=writer.open(pending);
            if (started) {
                while (!stop && movie.remaining && movie.advance(false) && writer.write(movie.frame)) {
                    if (movie.decoded==job.clip.frames) complete=writer.finish();
                }
            }
            if (!complete && !stop)
                std::printf("MOVIE_CACHE encode_started=%d decoded=%u requested=%u size=%ux%u rate=%u/%u\n",
                            started,movie.decoded,pending.frames,pending.width,pending.height,pending.rate,pending.scale);
        }
    }
    if (complete && !stop && MoveFileExW(pending.file.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH)) {
        trim_movie_cache(file);
        std::printf("MOVIE_CACHE generated=%ls size=%ux%u frames=%u\n",job.name.c_str(),job.clip.width,job.clip.height,job.clip.frames);
    } else {
        fs::remove(pending.file,ignored);
        if (!stop && !fs::is_regular_file(file,ignored))
            std::printf("MOVIE_CACHE unavailable=%ls using=DAT\n",job.name.c_str());
    }
}

class MovieCacheWorker {
    std::mutex guard;
    std::condition_variable wake;
    std::deque<CacheJob> queue;
    fs::path building;
    std::atomic<bool> stop{false};
    std::thread thread;
public:
    ~MovieCacheWorker() {
        {
            std::lock_guard<std::mutex> lock(guard);
            stop=true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void enqueue(CacheJob job) {
        std::lock_guard<std::mutex> lock(guard);
        if (building==job.clip.file ||
            std::any_of(queue.begin(),queue.end(),[&](const auto& entry) { return entry.clip.file==job.clip.file; })) return;
        if (!thread.joinable()) thread=std::thread([this] { run(); });
        queue.push_back(std::move(job));
        wake.notify_all();
    }
    void wait_idle() {
        std::unique_lock<std::mutex> lock(guard);
        wake.wait(lock,[&] { return queue.empty() && building.empty(); });
    }
private:
    void run() {
        if (!SetThreadPriority(GetCurrentThread(),THREAD_MODE_BACKGROUND_BEGIN))
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        for (;;) {
            std::unique_lock<std::mutex> lock(guard);
            wake.wait(lock,[&] { return stop || !queue.empty(); });
            if (stop) return;
            auto job=std::move(queue.front());
            queue.pop_front();
            building=job.clip.file;
            lock.unlock();
            try { prepare_movie(job,stop); }
            catch (const std::exception&) { std::printf("MOVIE_CACHE unavailable=%ls using=DAT\n",job.name.c_str()); }
            lock.lock();
            building.clear();
            wake.notify_all();
        }
    }
};

MovieCacheWorker& movie_worker() {
    static MovieCacheWorker worker;
    return worker;
}

AVCodecContext* decoder(const AVCodecParameters* params) {
    const auto* codec = avcodec_find_decoder(params->codec_id);
    if (!codec) return nullptr;
    auto* context = avcodec_alloc_context3(codec);
    if (context && (avcodec_parameters_to_context(context, params) < 0 ||
                    avcodec_open2(context, codec, nullptr) < 0))
        avcodec_free_context(&context);
    return context;
}

// waveOut owns each submitted buffer until WHDR_DONE or waveOutReset. Keep
// header and PCM addresses stable even when a Bink packet contains many blocks.
struct AudioQueue {
    struct Block {
        WAVEHDR header{};
        std::vector<std::int16_t> samples;
    };
    std::deque<Block> blocks;
    HWAVEOUT device = nullptr;

    ~AudioQueue() { stop(); }
    void stop() {
        if (!device) return;
        waveOutReset(device);
        for (auto& block : blocks)
            waveOutUnprepareHeader(device, &block.header, sizeof(WAVEHDR));
        waveOutClose(device);
        device = nullptr;
        blocks.clear();
    }

    bool submit(std::vector<std::int16_t>&& samples, DWORD rate, WORD channels) {
        if (!device) {
            WAVEFORMATEX fmt{};
            fmt.wFormatTag = WAVE_FORMAT_PCM;
            fmt.nChannels = channels;
            fmt.nSamplesPerSec = rate;
            fmt.wBitsPerSample = 16;
            fmt.nBlockAlign = static_cast<WORD>(channels * 2);
            fmt.nAvgBytesPerSec = rate * fmt.nBlockAlign;
            if (waveOutOpen(&device, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
                return false;
        }
        while (!blocks.empty() && (blocks.front().header.dwFlags & WHDR_DONE)) {
            if (waveOutUnprepareHeader(device, &blocks.front().header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
                return false;
            blocks.pop_front();
        }
        if (blocks.size() >= 128) return false; // stalled audio driver
        auto& block = blocks.emplace_back();
        block.samples = std::move(samples);
        auto& header = block.header;
        header.lpData = reinterpret_cast<char*>(block.samples.data());
        header.dwBufferLength = static_cast<DWORD>(block.samples.size() * sizeof(std::int16_t));
        return waveOutPrepareHeader(device, &header, sizeof(header)) == MMSYSERR_NOERROR &&
               waveOutWrite(device, &header, sizeof(header)) == MMSYSERR_NOERROR;
    }
};
}  // namespace

struct BinkMovie::State {
    AVFormatContext* input = nullptr;
    AVCodecContext* video = nullptr;
    std::unique_ptr<movie_cache::Reader> cached;
    fs::path cache_file, install;
    std::wstring name;
    AVCodecContext* audio = nullptr;
    AVPacket* packet = av_packet_alloc();
    AVFrame* buffer = av_frame_alloc();
    SwsContext* pixels = nullptr;
    SwrContext* pcm = nullptr;
    AudioQueue output;
    std::uint64_t samples = 0;
    Clock::time_point start{};
    double seconds_per_frame = 0;
    bool play_sound = true;

    ~State() {
        sws_freeContext(pixels);
        swr_free(&pcm);
        av_frame_free(&buffer);
        av_packet_free(&packet);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        avformat_close_input(&input);
    }
    void mute() {
        output.stop();
        avcodec_free_context(&audio);
    }

    bool read_audio() {
        if (avcodec_send_packet(audio, packet) < 0) return false;
        for (;;) {
            const auto result = avcodec_receive_frame(audio, buffer);
            if (result == AVERROR(EAGAIN)) return true;
            if (result < 0) return false;
            const auto channels = buffer->ch_layout.nb_channels;
            const auto rate = buffer->sample_rate;
            if (channels < 1 || channels > 2 || rate < 8000 || rate > 96000 ||
                buffer->nb_samples <= 0 || buffer->nb_samples > rate) return false;
            // Bink outputs planar floats. Preserve the original rate and channel count.
            if (!pcm && (swr_alloc_set_opts2(&pcm, &buffer->ch_layout, AV_SAMPLE_FMT_S16, rate,
                           &buffer->ch_layout, static_cast<AVSampleFormat>(buffer->format), rate,
                           0, nullptr) < 0 || swr_init(pcm) < 0)) return false;
            std::vector<std::int16_t> data(static_cast<std::size_t>(buffer->nb_samples * channels));
            auto* bytes = reinterpret_cast<std::uint8_t*>(data.data());
            const int count = swr_convert(pcm, &bytes, buffer->nb_samples, buffer->extended_data, buffer->nb_samples);
            if (count != buffer->nb_samples) return false;
            samples += static_cast<unsigned>(count);
            if (play_sound && !output.submit(std::move(data), static_cast<DWORD>(rate), static_cast<WORD>(channels)))
                return false;
        }
    }

    bool read_frame(format::DdsImage& image) {
        // The Bink demuxer returns each frame's audio packets before its
        // single video packet. The video decoder has no delayed frames.
        for (;;) {
            av_packet_unref(packet);
            if (av_read_frame(input, packet) < 0) return false;
            if (packet->stream_index == 0) break;
            if (packet->stream_index == 1 && audio && !read_audio()) {
                std::fprintf(stderr, "MOVIE embedded audio unavailable, continuing video\n");
                mute();
            }
        }
        if (cached) return cached->read(image);
        if (avcodec_send_packet(video, packet) < 0 || avcodec_receive_frame(video, buffer) < 0 ||
            buffer->width != static_cast<int>(image.width) || buffer->height != static_cast<int>(image.height))
            return false;
        if (!pixels)
            pixels = sws_getContext(buffer->width, buffer->height, static_cast<AVPixelFormat>(buffer->format),
                                    buffer->width, buffer->height, AV_PIX_FMT_RGBA, SWS_BILINEAR,
                                    nullptr, nullptr, nullptr);
        std::uint8_t* dest[4]{image.rgba.data()};
        const int strides[4]{static_cast<int>(image.row_stride)};
        return pixels && sws_scale(pixels, buffer->data, buffer->linesize, 0, buffer->height, dest, strides)
                         == buffer->height;
    }
};

BinkMovie::BinkMovie() = default;
BinkMovie::~BinkMovie() = default;

void BinkMovie::release() {
    state.reset();
    frame = {};
    remaining = decoded = 0;
}

bool BinkMovie::open(const std::filesystem::path& install, const wchar_t* name,
                     const std::filesystem::path& cache, unsigned view_width, unsigned view_height) {
    release();
    if (!name || !*name || std::filesystem::path(name).has_parent_path()) return false;
    const auto path = install / L"Data/movies/pc" / name;
    auto s = std::make_unique<State>();
    const auto* bink = av_find_input_format("bink");
    if (!bink || !s->packet || !s->buffer) return false;
    // Use only the local file protocol and Bink demuxer, even with a full SDK.
    AVDictionary* options = nullptr;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    const int result = avformat_open_input(&s->input, path.u8string().c_str(), bink, &options);
    av_dict_free(&options);
    if (result < 0 || !s->input->nb_streams) return false;
    const auto* stream = s->input->streams[0];
    const auto* params = stream->codecpar;
    s->seconds_per_frame = av_q2d(stream->time_base);
    if (params->codec_id != AV_CODEC_ID_BINKVIDEO || params->width <= 0 || params->width > 1920 ||
        params->height <= 0 || params->height > 1080 || stream->duration <= 0 || stream->duration > 1000000 ||
        !(s->seconds_per_frame >= 1.0 / 240 && s->seconds_per_frame <= 1.0)) return false;
    s->video = decoder(params);
    if (!s->video) return false;
    if (s->input->nb_streams > 1) {
        const auto* sound = s->input->streams[1]->codecpar;
        if (sound->codec_id == AV_CODEC_ID_BINKAUDIO_RDFT || sound->codec_id == AV_CODEC_ID_BINKAUDIO_DCT)
            s->audio = decoder(sound);
    }
    s->play_sound = audio_output;
    frame.width = static_cast<unsigned>(params->width);
    frame.height = static_cast<unsigned>(params->height);
    if (auto job=cache_job(path,cache,install,name,frame.width,frame.height,static_cast<unsigned>(stream->duration),stream->time_base)) {
        try {
            std::error_code error;
            const bool exists=fs::is_regular_file(job->clip.file,error);
            auto reader=std::make_unique<movie_cache::Reader>();
            // Keep the full 4K-class disk copy. Convert and upload only the
            // portion of its resolution the display can actually resolve.
            const auto& clip = job->clip;
            const double scale = view_width && view_height ?
                std::min({1.0,double(view_width)/clip.width,double(view_height)/clip.height}) : 1.0;
            const auto upload_width = std::clamp(static_cast<unsigned>(clip.width*scale+0.5),frame.width,clip.width);
            const auto upload_height = std::clamp(static_cast<unsigned>(clip.height*scale+0.5),frame.height,clip.height);
            if (exists && reader->open(clip,upload_width,upload_height)) {
                s->cached=std::move(reader);
                s->install=install;
                s->name=name;
                s->cache_file=job->clip.file;
                frame.width=upload_width;
                frame.height=upload_height;
                fs::last_write_time(s->cache_file,fs::file_time_type::clock::now(),error);
                std::printf("MOVIE_CACHE hit=%ls size=%ux%u upload=%ux%u\n",name,clip.width,clip.height,frame.width,frame.height);
            } else {
                if (exists) fs::remove(job->clip.file,error);
                movie_worker().enqueue(std::move(*job));
                std::printf("MOVIE_CACHE miss=%ls using=DAT\n",name);
            }
        } catch (const std::exception&) {
            std::printf("MOVIE_CACHE unavailable=%ls using=DAT\n",name);
        }
    }
    frame.row_stride = frame.width * 4;
    frame.rgba.resize(frame.row_stride * frame.height);
    remaining = static_cast<unsigned>(stream->duration);
    state = std::move(s);
    return true;
}

bool BinkMovie::using_cached_picture() const noexcept { return state && state->cached; }

void BinkMovie::wait_for_movie_cache() { movie_worker().wait_idle(); }

void BinkMovie::mute() { if (state) state->mute(); }
std::uint64_t BinkMovie::audio_samples() const { return state ? state->samples : 0; }

double BinkMovie::caption_seconds() const noexcept {
    return state && decoded ? (decoded-1)*state->seconds_per_frame : 0;
}

bool BinkMovie::wait() const {
    // Absolute deadlines avoid accumulating render latency. Hold the last
    // picture for one full frame before allowing the caller to close it.
    return state && decoded && Clock::now() - state->start <
        std::chrono::duration<double>(decoded * state->seconds_per_frame);
}

bool BinkMovie::advance(bool realtime) {
    if (!state || !remaining || (realtime && wait())) return false;
    if (!decoded) state->start = Clock::now();
    if (!state->read_frame(frame)) {
        bool recovered=false;
        if (state->cached) {
            state->cached.reset();
            std::error_code ignored;
            fs::remove(state->cache_file,ignored);
            // Rebuild the Bink interframe history on exceptional fallback.
            // The live demuxer and audio queue already reached this frame.
            BinkMovie original;
            original.set_audio_output(false);
            if (original.open(state->install,state->name.c_str())) {
                original.mute();
                while (original.decoded<=decoded && original.advance(false)) {}
                if (original.decoded==decoded+1) {
                    std::swap(state->video,original.state->video);
                    std::swap(state->pixels,original.state->pixels);
                    frame=std::move(original.frame);
                    recovered=true;
                }
            }
        }
        if (!recovered) {
            std::fprintf(stderr, "MOVIE failed to decode frame %u\n", decoded + 1);
            remaining = 0;
            return false;
        }
    }
    ++decoded;
    --remaining;
    return true;
}

}  // namespace openusm
