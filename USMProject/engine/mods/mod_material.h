// NATIVE: bounded glTF base colour, alpha and sampler metadata. Nothing in
// this file is a reconstruction of the retail material binary format.
#pragma once
#include "format/dds_image.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace openusm::mods {
enum class GlbAlpha { opaque, mask, blend };
struct GlbStyle {
    // A split primitive retains its source material id even if names coincide.
    std::optional<unsigned> index;
    std::array<float,4> color{1,1,1,1};
    GlbAlpha alpha=GlbAlpha::opaque;
    float cutoff=0.5f;
    bool double_sided=false, clamp_u=false, clamp_v=false;
};

struct GlbSurface {
    GlbStyle style;
    std::shared_ptr<const format::DdsImage> pixels;
};
struct GlbSections {
    std::vector<GlbSurface> parts;
    std::size_t bytes=0;
};
using GlbMeshes=std::map<std::uint32_t,std::shared_ptr<const GlbSections>>;
using GlbPacks=std::map<std::string,GlbMeshes>;

// glTF stores baseColorFactor in linear RGB, baseColorTexture as sRGB, and
// alpha as a linear channel. OPAQUE ignores both texture and factor alpha.
inline void bake_glb_color(format::DdsImage& pixels,const GlbStyle& style) {
    if (pixels.rgba.empty() || pixels.rgba.size()%4!=0)
        throw std::runtime_error("GLB: píxeles RGBA incompletos");
    std::array<std::array<std::uint8_t,256>,4> table{};
    for (unsigned i=0;i<256;++i) {
        const double x=static_cast<double>(i)/255.0;
        const double linear=x<=0.04045 ? x/12.92 : std::pow((x+0.055)/1.055,2.4);
        for (unsigned c=0;c<3;++c) {
            const auto y=linear*static_cast<double>(style.color[c]);
            const auto rgb=y<=0.0031308 ? 12.92*y : 1.055*std::pow(y,1.0/2.4)-0.055;
            table[c][i]=static_cast<std::uint8_t>(std::lround(255.0*std::clamp(rgb,0.0,1.0)));
        }
        const auto alpha=x*static_cast<double>(style.color[3]);
        const auto encoded=style.alpha==GlbAlpha::mask ? (alpha>=static_cast<double>(style.cutoff) ? 255L : 0L) :
            style.alpha==GlbAlpha::blend ? std::lround(255.0*alpha) : 255L;
        table[3][i]=static_cast<std::uint8_t>(encoded);
    }
    for (std::size_t i=0;i<pixels.rgba.size();++i) pixels.rgba[i]=table[i%4][pixels.rgba[i]];
}

// Decode directly into the final allocation, once per material id. One image
// referenced with two different factors needs two independently baked maps.
template<class Geometry,class Decode>
std::shared_ptr<const GlbSections> glb_sections(const Geometry& geometry,std::size_t budget,Decode decode) {
    auto out=std::make_shared<GlbSections>();
    out->parts.reserve(geometry.pieces.size());
    std::map<unsigned,std::shared_ptr<const format::DdsImage>> loaded;
    std::vector<bool> checked(geometry.png.size());
    for (const auto& piece:geometry.pieces) {
        const auto& style=piece.style;
        if (!style.index) { out->parts.emplace_back(); continue; }
        auto& slot=loaded[*style.index];
        if (!slot) {
            const auto available=budget-out->bytes;
            if (available<4) throw std::runtime_error("GLB: memoria insuficiente para el material");
            format::DdsImage image;
            if (piece.image>=0) {
                const auto i=static_cast<std::size_t>(piece.image);
                image=decode(geometry.png.at(i),available);
                checked.at(i)=true;
            } else {
                image.width=1;
                image.height=1;
                image.row_stride=4;
                image.rgba={255,255,255,255};
            }
            if (image.rgba.size()>available) throw std::runtime_error("GLB: límite de materiales");
            bake_glb_color(image,style);
            out->bytes+=image.rgba.size();
            slot=std::make_shared<const format::DdsImage>(std::move(image));
        }
        out->parts.push_back({style,slot});
    }
    // Keep validating unused images. Do not retain any of them.
    for (std::size_t i=0;i<checked.size();++i) if (!checked[i])
        (void)decode(geometry.png[i],budget-out->bytes);
    if (loaded.empty()) return {};
    return out;
}
} // namespace openusm::mods
