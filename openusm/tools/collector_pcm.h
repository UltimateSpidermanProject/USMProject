// NATIVE: stream the PS2 movie's own stereo track into the mixer in memory.
// VERIFIED on the supplied disc: each 0xBD packet has FF A1 00 00 before
// its data, and the SSbd byte total exactly matches all 8 program streams.
// The PS2 G4 timeline differs from the four PC recordings, so do not splice.
#pragma once
#include "collector_iso.h"
#include "format/wave_bank.h"
#include <algorithm>
#include <memory>
#include <new>
#include <atomic>

namespace openusm::collector {
namespace iso_detail {
// MPEG-PS packet boundaries do not coincide with SPU block boundaries.
struct Stereo {
    std::array<Byte,64> block{};
    std::size_t used=0, frames=0;
    int prev[2]{}, older[2]{};
    bool decode(format::WavePcm& wave) {
        constexpr int a[5]={0,60,115,98,122}, b[5]={0,0,-52,-55,-60};
        if (frames+56>wire_frames(wave)) return false;
        for (unsigned c=0;c<2;++c) for (unsigned part=0;part<2;++part) {
            const auto* src=block.data()+32*c+16*part;
            const unsigned filter=src[0]>>4, shift=src[0]&15u;
            if (filter>4 || shift>12) return false;
            for (unsigned j=0;j<28;++j) {
                int nibble=(src[2+j/2]>>(4*(j%2)))&15;
                if (nibble>=8) nibble-=16;
                const int predicted=prev[c]*a[filter]+older[c]*b[filter]+32;
                const int rounded=predicted>=0 ? predicted/64 : -((-predicted+63)/64);
                const int value=src[1]==7 ? 0 : std::clamp(nibble*(4096>>shift)+rounded,-32768,32767);
                older[c]=prev[c];
                prev[c]=value;
                wave.samples[(frames+28*part+j)*2+c]=static_cast<std::int16_t>(value);
            }
        }
        frames+=56;
        return true;
    }
    static std::size_t wire_frames(const format::WavePcm& wave) { return wave.samples.size()/2; }
    bool consume(format::WavePcm& wave,const Byte* src,std::size_t n) {
        if (wave.samples.empty()) {
            if (n<40 || std::memcmp(src,"SShd",4) || le32(src+4)!=24 || le32(src+8)!=16 ||
                le32(src+12)!=48000 || le32(src+16)!=2 || le32(src+20)!=32 ||
                std::memcmp(src+32,"SSbd",4)) return false;
            const std::uint64_t bytes=le32(src+36);
            const auto samples=bytes/64*112;
            if (!bytes || bytes%64!=0 || samples*2>300u*1024u*1024u) return false;
            wave.rate=48000; wave.channels=2;
            wave.samples.resize(static_cast<std::size_t>(samples));
            n-=40; src+=40;
        }
        while (n) {
            const auto take=(std::min)(n,block.size()-used);
            std::memcpy(block.data()+used,src,take);
            src+=take; used+=take; n-=take;
            if (used==block.size()) {
                if (!decode(wave)) return false;
                used=0;
            }
        }
        return true;
    }
};
} // namespace iso_detail

inline std::shared_ptr<const format::WavePcm> iso_pcm(const std::filesystem::path& iso,std::string_view tag,const std::atomic_bool* cancelled=nullptr) {
    using namespace iso_detail;
    try {
        const auto movie=lookup(iso,tag);
        if (!movie) return {};
        Disc disc(iso);
        const Span ps{movie->offset,movie->length-4};
        auto wave=std::make_shared<format::WavePcm>();
        Stereo stereo;
        // Sequential slab reads, at most one extra 1 MiB buffer.
        std::vector<Byte> slab(1024u*1024u);
        std::size_t cursor=0,valid=0;
        std::uint64_t pos=0;
        while (pos<ps.len) {
            if (cancelled && cancelled->load(std::memory_order_relaxed)) return {};
            if (valid-cursor<65541 && valid-cursor<ps.len-pos) {
                valid=static_cast<std::size_t>((std::min)(std::uint64_t(slab.size()),ps.len-pos));
                cursor=0;
                if (!disc.read(ps,pos,slab.data(),valid)) return {};
            }
            const auto* p=slab.data()+cursor;
            if (valid-cursor<6 || p[0]!=0 || p[1]!=0 || p[2]!=1) return {};
            std::size_t step=6u+(unsigned(p[4])<<8)+p[5];
            if (p[3]==0xba) {
                if (valid-cursor<14) return {};
                step=14u+(p[13]&7u);
            }
            if (step>valid-cursor) return {};
            if (p[3]==0xbd) {
                if (step<13) return {};
                const auto head=9u+p[8];
                if (head+4>step || le32(p+head)!=0x0000a1ffu ||
                    !stereo.consume(*wave,p+head+4,step-head-4)) return {};
            }
            cursor+=step; pos+=step;
        }
        if (!stereo.frames || stereo.used || stereo.frames!=Stereo::wire_frames(*wave)) return {};
        return wave;
    } catch (const std::bad_alloc&) { return {}; }
}
} // namespace openusm::collector
