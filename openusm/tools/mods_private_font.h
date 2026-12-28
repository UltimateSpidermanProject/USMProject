// NATIVE: GDI+ private collection. Never register a font in Windows.
// The caller holds the source buffer for the lifetime of the collection.
#pragma once
#include <algorithm>
#include <windows.h>
#include <objidl.h>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>
#include "mods_runtime.h"
#include <sstream>
#include <stdexcept>

namespace openusm::mods {
struct PrivateFace {
    std::shared_ptr<const std::string> body;
    Gdiplus::PrivateFontCollection collection;
    Gdiplus::FontFamily family;
    explicit PrivateFace(std::shared_ptr<const std::string> source): body(std::move(source)) {
        if (!body || body->size()<12 || body->size()>16u*1024*1024 ||
            (body->compare(0,4,"OTTO")!=0 && body->compare(0,4,"\0\1\0\0",4)!=0))
            throw std::runtime_error("Archivo TTF/OTF inválido");
        const auto read=[&](std::size_t i,unsigned n) {
            std::uint32_t v=0;
            for (unsigned j=0;j<n;++j) v=v*256u+static_cast<unsigned char>(body->at(i+j));
            return v;
        };
        const auto n=read(4,2);
        if (!n || n>256 || 12+16*n>body->size()) throw std::runtime_error("Directorio SFNT inválido");
        for (unsigned i=0;i<n;++i) {
            const auto at=read(20+16*i,4), len=read(24+16*i,4);
            if (at>body->size() || len>body->size()-at) throw std::runtime_error("Tabla SFNT cortada");
        }
        INT actual=0;
        if (collection.AddMemoryFont(body->data(),static_cast<INT>(body->size()))!=Gdiplus::Ok ||
            collection.GetFamilies(1,&family,&actual)!=Gdiplus::Ok || actual!=1 ||
            !family.IsStyleAvailable(Gdiplus::FontStyleRegular))
            throw std::runtime_error("No se pudo abrir la fuente regular");
    }
};
inline void bake_font(std::shared_ptr<const std::string> body,Image& bitmap,std::string& table) {
    namespace gd=Gdiplus;
    struct Init {
        ULONG_PTR cookie{};
        Init() {
            Gdiplus::GdiplusStartupInput input;
            if (Gdiplus::GdiplusStartup(&cookie,&input,nullptr)!=Gdiplus::Ok)
                throw std::runtime_error("GDI+ no disponible");
        }
        ~Init() { Gdiplus::GdiplusShutdown(cookie); }
    };
    // MinGW caches GenericTypographic across calls. A shutdown between
    // two rasterizations can leave a stale GDI+ object in the UI module.
    static Init session;
    PrivateFace face(std::move(body));
    constexpr unsigned size=64,side=16*size;
    bitmap={side,side,side*4,std::vector<std::uint8_t>(side*side*4)};
    gd::Bitmap sheet(side,side,side*4,PixelFormat32bppARGB,bitmap.rgba.data());
    gd::Graphics graphics(&sheet);
    graphics.SetSmoothingMode(gd::SmoothingModeAntiAlias);
    gd::SolidBrush ink(gd::Color(255,255,255,255));
    gd::StringFormat layout(gd::StringFormatFlagsNoWrap | gd::StringFormatFlagsNoClip);
    std::ostringstream rows;
    for (unsigned i=33;i<256;++i) {
        const auto byte=static_cast<char>(i);
        wchar_t letter=0;
        if (MultiByteToWideChar(1252,0,&byte,1,&letter,1)!=1 || letter==0xfffd) continue;
        gd::GraphicsPath path;
        if (path.AddString(&letter,1,&face.family,gd::FontStyleRegular,48,gd::PointF(0,0),
                           &layout)!=gd::Ok) continue;
        gd::RectF bounds;
        if (!path.GetPointCount() || path.GetBounds(&bounds)!=gd::Ok || bounds.Width<=0 || bounds.Height<=0) continue;
        const unsigned x=i%16*size,y=i/16*size;
        const float sx=60.0f/bounds.Width,sy=60.0f/bounds.Height;
        gd::Matrix transform(sx,0,0,sy,static_cast<float>(x+2)-sx*bounds.X,static_cast<float>(y+2)-sy*bounds.Y);
        if (path.Transform(&transform)!=gd::Ok || graphics.FillPath(&ink,&path)!=gd::Ok) continue;
        rows<<i<<' '<<x<<' '<<y<<" 64 64\n";
    }
    graphics.Flush();
    table=rows.str();
    if (table.empty()) throw std::runtime_error("No se pudo crear el atlas");
}
} // namespace openusm::mods
