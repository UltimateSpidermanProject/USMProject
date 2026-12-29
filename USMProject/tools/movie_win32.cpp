#include "movie_win32.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <chrono>
#include <cstdio>
#include <deque>

namespace openusm {
namespace {
using Clock = std::chrono::steady_clock;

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

bool BinkMovie::open(const std::filesystem::path& install, const wchar_t* name) {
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
    frame.row_stride = frame.width * 4;
    frame.rgba.resize(frame.row_stride * frame.height);
    remaining = static_cast<unsigned>(stream->duration);
    state = std::move(s);
    return true;
}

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
        std::fprintf(stderr, "MOVIE failed to decode frame %u\n", decoded + 1);
        remaining = 0;
        return false;
    }
    ++decoded;
    --remaining;
    return true;
}

}  // namespace openusm
