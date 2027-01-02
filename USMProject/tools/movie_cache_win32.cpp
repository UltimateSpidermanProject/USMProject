#include "movie_cache_win32.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

extern "C" {
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <vector>

namespace openusm::movie_cache {
namespace {
template<class T>
class ComPtr {
    T* pointer=nullptr;
public:
    ComPtr()=default;
    ComPtr(const ComPtr&)=delete;
    ComPtr& operator=(const ComPtr&)=delete;
    ~ComPtr() { if (pointer) pointer->Release(); }
    T* Get() const { return pointer; }
    T* operator->() const { return pointer; }
    explicit operator bool() const { return pointer!=nullptr; }
    T** put() {
        if (pointer) pointer->Release();
        pointer=nullptr;
        return &pointer;
    }
};
constexpr DWORD kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD kAllStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);

class MediaFoundation {
    HMODULE platform = LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE readwrite = LoadLibraryExW(L"mfreadwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    bool initialized = false;
    HRESULT apartment = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
public:
    #define MF_BIND(module, name) decltype(&::name) name = module ? reinterpret_cast<decltype(&::name)>(GetProcAddress(module,#name)) : nullptr
    MF_BIND(platform, MFStartup);
    MF_BIND(platform, MFShutdown);
    MF_BIND(platform, MFCreateMediaType);
    MF_BIND(platform, MFCreateAttributes);
    MF_BIND(platform, MFCreateSample);
    MF_BIND(platform, MFCreateMemoryBuffer);
    MF_BIND(readwrite, MFCreateSinkWriterFromURL);
    MF_BIND(readwrite, MFCreateSourceReaderFromURL);
    #undef MF_BIND

    ~MediaFoundation() {
        if (initialized) MFShutdown();
        if (readwrite) FreeLibrary(readwrite);
        if (platform) FreeLibrary(platform);
        if (SUCCEEDED(apartment)) CoUninitialize();
    }
    bool start() {
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return false;
        if (!MFStartup || !MFShutdown || !MFCreateMediaType || !MFCreateAttributes ||
            !MFCreateSample || !MFCreateMemoryBuffer || !MFCreateSourceReaderFromURL || !MFCreateSinkWriterFromURL) return false;
        initialized = SUCCEEDED(MFStartup(MF_VERSION,MFSTARTUP_LITE));
        return initialized;
    }
};

struct Scaler {
    SwsContext* ptr = nullptr;
    ~Scaler() { sws_freeContext(ptr); }
};

bool picture_type(IMFMediaType& type,const Clip& clip,const GUID& subtype) {
    return SUCCEEDED(type.SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) &&
        SUCCEEDED(type.SetGUID(MF_MT_SUBTYPE,subtype)) &&
        SUCCEEDED(MFSetAttributeSize(&type,MF_MT_FRAME_SIZE,clip.width,clip.height)) &&
        SUCCEEDED(MFSetAttributeRatio(&type,MF_MT_FRAME_RATE,clip.rate,clip.scale)) &&
        SUCCEEDED(MFSetAttributeRatio(&type,MF_MT_PIXEL_ASPECT_RATIO,1,1)) &&
        SUCCEEDED(type.SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive)) &&
        SUCCEEDED(type.SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT601)) &&
        SUCCEEDED(type.SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235));
}

unsigned nv12_pitch(const Clip& clip) { return (clip.width+3u) & ~3u; }
std::size_t luma_size(const Clip& clip) { return std::size_t{clip.width}*clip.height; }
LONGLONG frame_time(const Clip& clip,unsigned frame) {
    return 10000000LL * frame * clip.scale / clip.rate;
}
bool valid_clip(const Clip& clip) {
    return clip.width && !(clip.width%2) && clip.width<=3840 &&
           clip.height && !(clip.height%2) && clip.height<=2160 &&
           clip.frames && clip.frames<=18000 && clip.rate && clip.rate<=1000000 && clip.scale && clip.scale<=1000000 &&
           frame_time(clip,clip.frames)<=600LL*10000000LL;
}
}  // namespace

struct Reader::State {
    MediaFoundation api;
    ComPtr<IMFSourceReader> source;
    Scaler scaler;
    std::vector<BYTE> nv12;
    Clip clip;
    unsigned width = 0, height = 0, frames = 0;
};

Reader::Reader() = default;
Reader::~Reader() = default;

bool Reader::open(const Clip& clip, unsigned picture_width, unsigned picture_height) {
    if (!valid_clip(clip) || !picture_width || !picture_height ||
        picture_width > clip.width || picture_height > clip.height) return false;
    auto next=std::make_unique<State>();
    auto& api=next->api;
    if (!api.start() || FAILED(api.MFCreateSourceReaderFromURL(clip.file.c_str(),nullptr,next->source.put()))) return false;
    ComPtr<IMFMediaType> native, request, actual;
    GUID subtype{};
    UINT32 width=0,height=0;
    PROPVARIANT length{};
    if (FAILED(next->source->SetStreamSelection(kAllStreams,FALSE)) ||
        FAILED(next->source->SetStreamSelection(kVideo,TRUE)) ||
        FAILED(next->source->GetNativeMediaType(kVideo,0,native.put())) ||
        FAILED(native->GetGUID(MF_MT_SUBTYPE,&subtype)) || subtype!=MFVideoFormat_H264 ||
        FAILED(MFGetAttributeSize(native.Get(),MF_MT_FRAME_SIZE,&width,&height)) ||
        width!=clip.width || height!=clip.height ||
        FAILED(api.MFCreateMediaType(request.put())) ||
        FAILED(request->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) ||
        FAILED(request->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12)) ||
        FAILED(next->source->SetCurrentMediaType(kVideo,nullptr,request.Get())) ||
        FAILED(next->source->GetCurrentMediaType(kVideo,actual.put())) ||
        FAILED(actual->GetGUID(MF_MT_SUBTYPE,&subtype)) || subtype!=MFVideoFormat_NV12 ||
        FAILED(next->source->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,MF_PD_DURATION,&length))) return false;
    const bool correct_length = length.vt==VT_UI8 &&
        std::abs(static_cast<LONGLONG>(length.uhVal.QuadPart)-frame_time(clip,clip.frames)) <= frame_time(clip,1);
    PropVariantClear(&length);
    if (!correct_length) return false;
    next->width = picture_width;
    next->height = picture_height;
    const auto filter = picture_height < clip.height ? SWS_AREA : SWS_BILINEAR;
    next->scaler.ptr=sws_getContext(clip.width,clip.height,AV_PIX_FMT_NV12,picture_width,picture_height,AV_PIX_FMT_RGBA,
                                    filter,nullptr,nullptr,nullptr);
    if (!next->scaler.ptr) return false;
    next->nv12.reserve(std::size_t(clip.width+256)*clip.height*3/2);
    next->clip=clip;
    state=std::move(next);
    return true;
}

bool Reader::read(format::DdsImage& out) {
    if (!state) return false;
    auto& s=*state;
    const auto& clip=s.clip;
    ComPtr<IMFSample> sample;
    DWORD flags=0;
    LONGLONG timestamp=0;
    for (int attempt=0; !sample && attempt<4; ++attempt) {
        const auto status=s.source->ReadSample(kVideo,0,nullptr,&flags,&timestamp,sample.put());
        if (FAILED(status) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) {
            std::printf("MOVIE_CACHE read_failed frame=%u result=%08lx flags=%lu\n",s.frames,status,flags);
            return false;
        }
    }
    if (!sample || s.frames>=clip.frames ||
        std::abs(timestamp-frame_time(clip,s.frames)) > frame_time(clip,1)/2) {
        std::printf("MOVIE_CACHE sample_missing frame=%u present=%d time=%lld expected=%lld\n",
                    s.frames,static_cast<bool>(sample),timestamp,frame_time(clip,s.frames));
        return false;
    }

    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMF2DBuffer> planar;
    if (FAILED(sample->ConvertToContiguousBuffer(buffer.put()))) return false;
    const auto rows=clip.height*3/2;
    const auto stride_for_size=[&](DWORD bytes) {
        const auto pitch=bytes/rows;
        return bytes%rows==0 && pitch>=clip.width && pitch<=clip.width+256 && !(pitch%2) ?
            static_cast<int>(pitch) : 0;
    };
    int pitch=0;
    if (SUCCEEDED(buffer->QueryInterface(IID_IMF2DBuffer,reinterpret_cast<void**>(planar.put())))) {
        DWORD contiguous=0;
        if (FAILED(planar->GetContiguousLength(&contiguous)) || !(pitch=stride_for_size(contiguous))) return false;
        s.nv12.resize(contiguous);
        if (FAILED(planar->ContiguousCopyTo(s.nv12.data(),contiguous))) return false;
    } else {
        BYTE* bytes=nullptr;
        DWORD count=0;
        if (FAILED(buffer->Lock(&bytes,nullptr,&count))) return false;
        pitch=stride_for_size(count);
        if (pitch) {
            s.nv12.resize(count);
            std::copy_n(bytes,count,s.nv12.data());
        }
        buffer->Unlock();
        if (!pitch) return false;
    }
    out.width=s.width; out.height=s.height; out.row_stride=s.width*4;
    out.rgba.resize(out.row_stride*out.height);
    const std::uint8_t* source[4]{s.nv12.data(),s.nv12.data()+std::size_t(pitch)*clip.height};
    const int pitches[4]{pitch,pitch};
    std::uint8_t* target[4]{out.rgba.data()};
    const int stride[4]{static_cast<int>(out.row_stride)};
    if (sws_scale(s.scaler.ptr,source,pitches,0,clip.height,target,stride)!=static_cast<int>(s.height)) return false;
    ++s.frames;
    return true;
}

struct Writer::State {
    MediaFoundation api;
    ComPtr<IMFSinkWriter> sink;
    Scaler scaler;
    DWORD stream=0;
    Clip clip;
    unsigned written=0;
};

Writer::Writer() = default;
Writer::~Writer() = default;

bool Writer::open(const Clip& clip) {
    if (!valid_clip(clip)) return false;
    auto next=std::make_unique<State>();
    auto& api=next->api;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFMediaType> input, output;
    const auto succeeds=[](HRESULT result,const char* step) {
        if (FAILED(result)) std::printf("MOVIE_CACHE encoder=%s result=%08lx\n",step,result);
        return SUCCEEDED(result);
    };
    if (!api.start() || FAILED(api.MFCreateAttributes(attributes.put(),1)) ||
        FAILED(attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING,TRUE)) ||
        !succeeds(api.MFCreateSinkWriterFromURL(clip.file.c_str(),nullptr,attributes.Get(),next->sink.put()),"open") ||
        FAILED(api.MFCreateMediaType(output.put())) || !picture_type(*output.Get(),clip,MFVideoFormat_H264) ||
        FAILED(output->SetUINT32(MF_MT_AVG_BITRATE,16000000)) ||
        !succeeds(next->sink->AddStream(output.Get(),&next->stream),"H264") ||
        FAILED(api.MFCreateMediaType(input.put())) || !picture_type(*input.Get(),clip,MFVideoFormat_NV12) ||
        FAILED(input->SetUINT32(MF_MT_DEFAULT_STRIDE,nv12_pitch(clip))) ||
        !succeeds(next->sink->SetInputMediaType(next->stream,input.Get(),nullptr),"NV12") ||
        !succeeds(next->sink->BeginWriting(),"begin")) return false;
    next->clip=clip;
    state=std::move(next);
    return true;
}

bool Writer::write(const format::DdsImage& image) {
    if (!state) return false;
    auto& s=*state;
    const auto& clip=s.clip;
    if (s.written>=clip.frames) return false;
    if (!s.scaler.ptr)
        s.scaler.ptr=sws_getContext(image.width,image.height,AV_PIX_FMT_RGBA,clip.width,clip.height,AV_PIX_FMT_NV12,
                                   SWS_LANCZOS | SWS_ACCURATE_RND,nullptr,nullptr,nullptr);
    if (!s.scaler.ptr) return false;
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    const int pitch=static_cast<int>(nv12_pitch(clip));
    const DWORD luma=static_cast<DWORD>(pitch)*clip.height;
    const DWORD size=luma*3/2;
    BYTE* bytes=nullptr;
    if (FAILED(s.api.MFCreateMemoryBuffer(size,buffer.put())) ||
        FAILED(buffer->Lock(&bytes,nullptr,nullptr))) return false;
    const std::uint8_t* source[4]{image.rgba.data()};
    const int stride[4]{static_cast<int>(image.row_stride)};
    std::uint8_t* target[4]{bytes,bytes+luma};
    const int pitches[4]{pitch,pitch};
    const auto rows=sws_scale(s.scaler.ptr,source,stride,0,image.height,target,pitches);
    buffer->Unlock();
    const auto start=frame_time(clip,s.written);
    if (rows!=static_cast<int>(clip.height) || FAILED(buffer->SetCurrentLength(size)) ||
        FAILED(s.api.MFCreateSample(sample.put())) || FAILED(sample->AddBuffer(buffer.Get())) ||
        FAILED(sample->SetSampleTime(start)) ||
        FAILED(sample->SetSampleDuration(frame_time(clip,s.written+1)-start))) return false;
    const auto result=s.sink->WriteSample(s.stream,sample.Get());
    if (FAILED(result)) {
        std::printf("MOVIE_CACHE encoder=sample frame=%u result=%08lx\n",s.written,result);
        return false;
    }
    ++s.written;
    return true;
}

bool Writer::finish() {
    auto finished=std::move(state);
    return finished && finished->written==finished->clip.frames && SUCCEEDED(finished->sink->Finalize());
}

}  // namespace openusm::movie_cache
