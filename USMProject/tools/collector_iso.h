// NATIVE: locate a program stream on the player's Limited Edition ISO.
// VERIFIED (ISO9660 + PACKS/MOVCOL.PAK + PACKS/MOVIES.PAK): type 0x21,
// 512 x 448 MPEG-2 at 30000/1001. No resource is extracted to disk.
#pragma once
#include "core/retail_string_hash.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string_view>
#include <vector>

namespace openusm::collector {
struct Movie {
    std::uint64_t offset=0, length=0;
    unsigned width=0, height=0, fps_num=0, fps_den=1;
};

namespace iso_detail {
using Byte=std::uint8_t;
inline std::uint32_t le32(const Byte* p) {
    return p[0] | (std::uint32_t(p[1])<<8) | (std::uint32_t(p[2])<<16) | (std::uint32_t(p[3])<<24);
}
struct Span {
    std::uint64_t pos=0, len=0;
    bool covers(std::uint64_t at,std::uint64_t n) const {
        return at<=len && n<=len-at;
    }
};
struct Disc {
    std::ifstream file;
    Span whole;
    explicit Disc(const std::filesystem::path& path):file(path,std::ios::binary|std::ios::ate) {
        const std::streamoff size=file.tellg();
        if (size>0) whole.len=static_cast<std::uint64_t>(size);
    }
    bool read(Span part,std::uint64_t at,Byte* dst,std::size_t n) {
        if (!whole.covers(part.pos,part.len) || !part.covers(at,n)) return false;
        return static_cast<bool>(file.seekg(static_cast<std::streamoff>(part.pos+at))
                                .read(reinterpret_cast<char*>(dst),static_cast<std::streamsize>(n)));
    }
    static constexpr unsigned block=2048;
    static Span extent(const Byte* record) {
        return {std::uint64_t(le32(record+2))*block,le32(record+10)};
    }
    Span child(Span dir,std::string_view name,bool folder) {
        if (!dir.len || dir.len>1024*1024 || !whole.covers(dir.pos,dir.len)) return {};
        std::vector<Byte> raw(static_cast<std::size_t>(dir.len));
        if (!read(dir,0,raw.data(),raw.size())) return {};
        for (std::size_t i=0;i<raw.size();) {
            const auto* p=raw.data()+i;
            const std::size_t n=p[0];
            if (!n) { i+=block-i%block; continue; }
            if (n<34 || n>raw.size()-i || p[32]>n-33) return {};
            std::string_view id(reinterpret_cast<const char*>(p+33),p[32]);
            if (id.substr(0,id.find(';'))==name && ((p[25]&2)!=0)==folder && !(p[25]&128))
                return extent(p);
            i+=n;
        }
        return {};
    }
};
} // namespace iso_detail

inline std::optional<Movie> lookup(const std::filesystem::path& iso,std::string_view tag) {
    using namespace iso_detail;
    const auto hash=openusm::retail_hash(tag);
    Disc d(iso);
    std::array<Byte,Disc::block> pvd{};
    if (!d.read(d.whole,16u*Disc::block,pvd.data(),pvd.size()) ||
        std::memcmp(pvd.data(),"\1CD001\1",7) || pvd[128]!=0 || pvd[129]!=8 ||
        pvd[156]<34 || !(pvd[181]&2)) return {};
    const auto packs=d.child(Disc::extent(pvd.data()+156),"PACKS",true);
    const bool trailer=hash==openusm::retail_hash("X_MEN_TRAILER");
    const auto pak=d.child(packs,trailer?"MOVIES.PAK":"MOVCOL.PAK",false);
    std::array<Byte,0x308> header{};
    if (!d.read(pak,0,header.data(),header.size()) || le32(header.data())!=14) return {};
    const auto data=le32(header.data()+0x1c);
    const auto count=le32(header.data()+0x4c)&0xffffffu;
    if (!count || count>4096 || data<header.size()+16u*count || data>pak.len) return {};
    for (unsigned i=0; i<count; ++i) {
        std::array<Byte,16> row{};
        if (!d.read(pak,header.size()+16u*i,row.data(),row.size())) return {};
        if (le32(row.data())!=hash || le32(row.data()+4)!=0x21) continue;
        const std::uint64_t rel=std::uint64_t(data)+le32(row.data()+8);
        const auto length=le32(row.data()+12);
        std::array<Byte,32768> prefix{};
        std::array<Byte,4> ending{};
        if (length<prefix.size() || !pak.covers(rel,length) || !d.read(pak,rel,prefix.data(),prefix.size()) ||
            !d.read(pak,rel+length-4,ending.data(),4) || le32(prefix.data())!=0xba010000u ||
            le32(ending.data())!=0xb9010000u) return {};
        for (std::size_t j=4;j+8<=prefix.size();++j) {
            const auto* p=prefix.data()+j;
            if (le32(p)!=0xb3010000u) continue;
            const auto w=(unsigned(p[4])<<4)|(unsigned(p[5])>>4);
            const auto h=((p[5]&15u)<<8)|p[6];
            if (w==512 && h==448 && (p[7]&15u)==4)
                return Movie{pak.pos+rel,length,w,h,30000,1001};
        }
        return {};
    }
    return {};
}
} // namespace openusm::collector
