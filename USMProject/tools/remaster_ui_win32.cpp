#include "remaster_ui_win32.h"
#include "cost_span.h"
#include <cstdio>
#include "ui_language.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <map>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>
#undef small  // Windows SDK rpcndr.h
#include "core/retail_string_hash.h" // MODS: font target names
#include "mods_private_font.h" // MODS: private system-independent font

namespace openusm::remaster {
namespace {

namespace G = Gdiplus;

constexpr float W = 1920, H = 1080;
constexpr float kTau = 6.2831853f;
constexpr float kUi = 0.84f, kPage = 0.9f;  // size of the HUD and lists, and of the full pages

// Text boxes, dialogs and options (orange, pale blue, yellow keywords).
constexpr std::uint32_t kOrange = 0xFF9A42, kYellow = 0xFFE04D, kPale = 0xBFDDF3, kIce = 0xEAF6FF, kDeep = 0x0B1330,
                        kBlue = 0x132A52, kStrip = 0x1F5080, kRose = 0xE2574C, kLine = 0x4F93C4, kEdge = 0x3C79A8,
                        kRowDark = 0x10224A, kRowLit = 0x2B6AA6;
// Menus.
constexpr std::uint32_t kCyan = 0x49E3F2, kPaper = 0xF4F6FB, kSoft = 0xB9C6DC, kMuted = 0x7F8CA6, kRed = 0xED202F,
                        kBarRed = 0xB9202C, kViolet = 0x7A45E6, kNight = 0x08131F, kPlate = 0x131E30, kNavy2 = 0x14264A,
                        kGold = 0xFFC52E, kGreen = 0x46C97B, kBlack = 0x070B16;

G::Color rgb(std::uint32_t c, float a = 1) {
    return G::Color(static_cast<BYTE>(std::lround(std::clamp(a,0.0f,1.0f)*255)),static_cast<BYTE>(c >> 16),
                    static_cast<BYTE>(c >> 8),static_cast<BYTE>(c));
}

struct Stop { float at; std::uint32_t color; float alpha; };

const wchar_t* sign_path(Sign sign) {
    switch (sign) {
    case Sign::Warning: return L"M0 -30L32 26H-32zM0 -11V6M0 17v2";
    case Sign::Info: return L"M0 -34L30 -17V17L0 34L-30 17V-17zM0 -15v2M0 -4V16";
    case Sign::Token: return L"M-20 -28h30l12 12v44h-42zM-10 -8h22M-10 4h22M-10 16h14";
    case Sign::Medal: return L"M-16 -30l9 22M16 -30l-9 22M-18 10a18 18 0 1 0 36 0a18 18 0 1 0 -36 0";
    case Sign::Save: return L"M-26 -26h40l12 12v40h-52zM-14 -26v16h24v-16M-14 26V6h28v20";
    case Sign::Goal: return L"M0 -32L32 0L0 32L-32 0zM0 -13L13 0L0 13L-13 0z";
    case Sign::Exit: return L"M4 -28h-26v56h26M-6 0h36M18 -12l12 12l-12 12";
    case Sign::Suit: return L"M-14 -28Q0 -18 14 -28L32 -14L22 2L16 -2V28H-16V-2L-22 2L-32 -14z";
    case Sign::Call: return L"M-22 -26l12 -4l8 18l-10 8q6 14 18 20l8 -10l18 8l-4 12q-6 6 -18 2q-30 -12 -38 -40z";
    case Sign::Sound: return L"M-28 -10h12l16 -14v48l-16 -14h-12zM10 -10q8 10 0 20M20 -20q16 20 0 40";
    case Sign::Pad: return L"M-22 -14h44q12 4 12 28q-2 12 -12 4l-8 -10h-28l-8 10q-10 8 -12 -4q0 -24 12 -28zM-16 -2h10M-11 -7v10M11 -4h2M17 2h2";
    case Sign::Keys: return L"M-32 -18h64v36h-64zM-23 -8h2M-11 -8h2M1 -8h2M13 -8h2M23 -8h2M-14 8h28";
    case Sign::Picture: return L"M-32 -24h64v48h-64zM-32 14l18 -18l14 14l10 -10l22 20M13 -12h2";
    case Sign::Display: return L"M-34 -26h68v42h-68zM-12 28h24M0 16v12";
    case Sign::Interface: return L"M-32 -26h28v22h-28zM8 -26h24v52h-24zM-32 8h28v18h-28z";
    case Sign::Credits: return L"M-22 -28h44v56h-44zM-12 -14h24M-12 0h24M-12 14h14";
    case Sign::None: break;
    }
    return L"";
}

// The small subset of SVG path data the signs above use.
void parse_path(G::GraphicsPath& path, const wchar_t* d) {
    float x = 0, y = 0, sx = 0, sy = 0;
    wchar_t op = 0;
    const auto number = [&] {
        wchar_t* end = nullptr;
        const auto v = std::wcstod(d,&end);
        d = end;
        while (*d == L' ' || *d == L',') ++d;
        return static_cast<float>(v);
    };
    const auto line = [&](float nx, float ny) { path.AddLine(x,y,nx,ny); x = nx; y = ny; };
    while (*d) {
        if (std::iswalpha(static_cast<wint_t>(*d))) op = *d++;
        while (*d == L' ') ++d;
        const bool rel = op >= L'a';
        const float ox = rel ? x : 0, oy = rel ? y : 0;
        switch (op) {
        case L'M': case L'm': {
            path.StartFigure();
            x = ox+number(); y = oy+number(); sx = x; sy = y;
            op = rel ? L'l' : L'L';
            break;
        }
        case L'L': case L'l': { const float nx = ox+number(), ny = oy+number(); line(nx,ny); break; }
        case L'H': case L'h': line(ox+number(),y); break;
        case L'V': case L'v': line(x,oy+number()); break;
        case L'Q': case L'q': {
            const float cx = ox+number(), cy = oy+number(), nx = ox+number(), ny = oy+number();
            path.AddBezier(x,y,x+(cx-x)*2/3,y+(cy-y)*2/3,nx+(cx-nx)*2/3,ny+(cy-ny)*2/3,nx,ny);
            x = nx; y = ny;
            break;
        }
        case L'a': {  // half circles only
            const float r = number(); number(); number(); number(); number();
            const float dx = number(); number();
            path.AddArc(std::min(x,x+dx),y-r,2*r,2*r,dx > 0 ? 180.0f : 0.0f,-180.0f);
            x += dx;
            break;
        }
        case L'z': path.CloseFigure(); x = sx; y = sy; op = 0; break;
        default: return;
        }
    }
}

using Points = std::vector<G::PointF>;

struct Word {
    std::wstring text;
    bool mark = false, key = false, space = false;  // space: one before it
};
using Line = std::vector<Word>;

enum class At { Left, Middle, Right };
struct Ink {
    std::uint32_t color = kPale;
    int weight = 500;
    At at = At::Left;
    bool glow = false;
    float alpha = 1;
    bool boxes = true;  // the family of the text boxes, else the menus'
    std::uint32_t outline = 0;
    float outline_width = 0;
};

}  // namespace

std::wstring latin(std::string_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (const char c : text) out += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return out;
}

std::wstring sentence(std::wstring text) {
    const bool upper = std::none_of(text.begin(),text.end(),[](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7); });
    if (!upper) return text;
    bool first = true;
    for (auto& c : text) {
        const bool letter = (c >= L'A' && c <= L'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7);
        if (letter && !first) c = static_cast<wchar_t>(c+0x20);
        if (letter) first = false;
        if (c == L'.' || c == L'!' || c == L'?' || c == 0xBF || c == 0xA1) first = true;
    }
    static constexpr std::pair<const wchar_t*,const wchar_t*> fixed[]{
        {L"msaa",L"MSAA"},{L"Msaa",L"MSAA"},{L"fps",L"FPS"},{L"Vsync",L"VSync"},{L"hd",L"HD"},{L"usmproject",L"USMProject"},{L"Usmproject",L"USMProject"},
        {L"spider-man",L"Spider-Man"},{L"Spider-man",L"Spider-Man"},{L"venom",L"Venom"},{L"veneno",L"Veneno"}};
    for (const auto& [from,to] : fixed) {
        const std::size_t n = std::wcslen(from);
        for (auto at = text.find(from); at != std::wstring::npos; at = text.find(from,at+n)) {
            const auto edge = [&](std::size_t i) { return i >= text.size() || !std::iswalpha(static_cast<wint_t>(text[i])); };
            if ((at == 0 || edge(at-1)) && edge(at+n)) text.replace(at,n,to);
        }
    }
    return text;
}

struct Painter::State {
    using Layout=pad::PromptLayout;
    Layout layout=Layout::Keyboard;
    ULONG_PTR token = 0;
    unsigned width = 0, height = 0;
    float scale = 1, left = 0, top = 0;
    std::vector<std::uint32_t> pixels;  // premultiplied ARGB
    std::unique_ptr<G::Bitmap> bitmap;
    std::unique_ptr<G::Graphics> g;
    Image out;
    std::vector<Zone> zones;
    std::wstring menu_family[2], box_family[2];  // regular, bold
    bool menu_bold = false, box_bold = false;    // bold through the style bit
    std::map<std::tuple<bool,int,int>,std::unique_ptr<G::Font>> fonts;
    std::map<std::tuple<bool,int,int,std::wstring>,float> widths;
    std::unique_ptr<G::StringFormat> format;
    std::unique_ptr<G::Bitmap> probe;
    std::unique_ptr<G::Graphics> measure;
    struct Portrait {
        Image pixels;
        std::unique_ptr<G::Bitmap> source;
        G::TextureBrush brush;
        explicit Portrait(const Image& picture)
            : pixels(picture), source(bitmap_of(picture)), brush(source.get(),G::WrapModeClamp) {}
    };
    std::optional<Portrait> chase_hero, chase_target;
    std::unique_ptr<G::Bitmap> terrain, compass;

    State() {
        G::GdiplusStartupInput input;
        if (G::GdiplusStartup(&token,&input,nullptr) != G::Ok) throw std::runtime_error("GDI+ did not start");
        format = std::make_unique<G::StringFormat>(G::StringFormat::GenericTypographic());
        format->SetFormatFlags(format->GetFormatFlags() | G::StringFormatFlagsMeasureTrailingSpaces |
                               G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
        probe = std::make_unique<G::Bitmap>(4,4,PixelFormat32bppPARGB);
        measure = std::make_unique<G::Graphics>(probe.get());
        measure->SetTextRenderingHint(G::TextRenderingHintAntiAlias);
        // The design's fonts when they are installed, else the closest one
        // Windows ships.
        const auto installed = [](const wchar_t* name) { return G::FontFamily(name).IsAvailable() != FALSE; };
        const auto pick = [&](std::initializer_list<const wchar_t*> names) -> std::wstring {
            for (const auto* name : names) if (installed(name)) return name;
            return L"Segoe UI";
        };
        menu_family[0] = pick({L"Barlow Semi Condensed Medium",L"Barlow Semi Condensed",L"Bahnschrift SemiCondensed",L"Bahnschrift"});
        menu_family[1] = pick({L"Barlow Semi Condensed",L"Bahnschrift SemiCondensed",L"Bahnschrift"});
        box_family[0] = pick({L"Saira Semi Condensed Medium",L"Saira Semi Condensed",L"Bahnschrift SemiCondensed",L"Bahnschrift"});
        box_family[1] = pick({L"Saira Semi Condensed SemiBold",L"Bahnschrift SemiBold SemiConden",L"Bahnschrift SemiBold",L"Segoe UI"});
        menu_bold = true;
        box_bold = false;
    }
    ~State() {
        terrain.reset();
        compass.reset();
        chase_hero.reset();
        chase_target.reset();
        fonts.clear();
        mods_glyphs.clear(); // MODS: atlas bitmaps must also die before GDI+
        mods_face.reset(); // MODS: release before GDI+
        measure.reset();
        probe.reset();
        g.reset();
        bitmap.reset();
        format.reset();
        G::GdiplusShutdown(token);
    }
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    // ----- text -----------------------------------------------------------
#include "mods_remaster_font.inl" // MODS: font cache
    G::Font& font(bool boxes, float size, int weight) {
        mods_sync_font(); // MODS: detect changes
        const bool bold = weight >= 600;
        auto& slot = fonts[{boxes,static_cast<int>(std::lround(size*4)),bold ? 1 : 0}];
        if (!slot) {
            const auto& name = (boxes ? box_family : menu_family)[bold];
            const bool style = bold && (boxes ? box_bold : menu_bold);
            const G::FontFamily family(name.c_str());
            slot = std::make_unique<G::Font>(&family,size,style && family.IsStyleAvailable(G::FontStyleBold) ?
                                             G::FontStyleBold : G::FontStyleRegular,G::UnitPixel);
        }
        return *slot;
    }
    float ascent(G::Font& f, float size) {
        G::FontFamily family;
        f.GetFamily(&family);
        const auto style = f.GetStyle();
        return size*static_cast<float>(family.GetCellAscent(style))/static_cast<float>(std::max<UINT16>(1,family.GetEmHeight(style)));
    }
    // Every sentence is written in Spanish by its page and changes language here.
    float text_width(const std::wstring& t, float size, int weight, bool boxes) { return word_width(ui::tr(t),size,weight,boxes); }
    void text(float x, float y, const std::wstring& t, float size, const Ink& ink) { word(x,y,ui::tr(t),size,ink); }
    float word_width(const std::wstring& t, float size, int weight, bool boxes) {
        mods_sync_font(); // MODS: invalidate widths before lookup
        if (t.empty()) return 0;
        const auto key = std::tuple{boxes,static_cast<int>(std::lround(size*4)),weight >= 600 ? 1 : 0,t};
        if (const auto found = widths.find(key); found != widths.end()) return found->second;
        if (widths.size() > 6000) widths.clear();
        G::RectF box;
        if (mods_has_glyph(t)) return widths[key]=mods_layout(t,size,weight,boxes); // MODS: atlas and native runs
        if (mods_face && mods_measure(t,size,box)) return widths[key]=box.Width; // MODS: use private outlines
        measure->MeasureString(t.c_str(),static_cast<INT>(t.size()),&font(boxes,size,weight),G::PointF(0,0),format.get(),&box);
        return widths[key] = box.Width;
    }
    void word(float x, float y, const std::wstring& t, float size, const Ink& ink) {
        if (t.empty()) return;
        if (mods_word(x,y,t,size,ink)) return; // MODS: private family remains owned
        auto& f = font(ink.boxes,size,ink.weight);
        if (ink.at != At::Left) x -= word_width(t,size,ink.weight,ink.boxes)*(ink.at == At::Middle ? 0.5f : 1.0f);
        const G::PointF origin(x,y-ascent(f,size));
        if (ink.glow || ink.outline_width > 0) {
            G::FontFamily family;
            f.GetFamily(&family);
            G::GraphicsPath path;
            path.AddString(t.c_str(),static_cast<INT>(t.size()),&family,f.GetStyle(),size,origin,format.get());
            if (ink.glow) stroke(path,ink.color,7,0.16f*ink.alpha);
            if (ink.outline_width > 0) stroke(path,ink.outline,ink.outline_width,0.85f*ink.alpha);
        }
        const G::SolidBrush brush(rgb(ink.color,ink.alpha));
        g->DrawString(t.c_str(),static_cast<INT>(t.size()),&f,origin,format.get(),&brush);
    }
    // Largest size up to `size` at which `t` fits `room`.
    float fit(const std::wstring& t, float size, float room, int weight, bool boxes, float least = 18) {
        while (size > least && text_width(t,size,weight,boxes) > room) size -= 1;
        return size;
    }

    // Splits marked text into wrapped lines. A new line breaks a line.
    std::vector<Line> wrap(const std::wstring& spanish, float size, float room, int weight = 500, bool boxes = true) {
        const auto t = ui::tr(spanish);
        std::vector<Line> lines(1);
        float used = 0;
        const float gap = size*0.26f;
        bool mark = false, space = false;
        Word word;
        const auto width_of = [&](const Word& w) {
            return w.key ? key_width(w.text,size*0.5f) : word_width(w.text,size,weight,boxes);
        };
        // Pieces without a space between them ("[A]," or "*Rino*.") stay together.
        std::vector<Word> glued;
        const auto flush = [&] {
            if (glued.empty()) return;
            float w = 0;
            for (const auto& piece : glued) w += width_of(piece);
            if (!lines.back().empty() && used+gap+w > room) {
                lines.emplace_back();
                used = 0;
            }
            glued.front().space = !lines.back().empty();
            used += w+(glued.front().space ? gap : 0);
            for (auto& piece : glued) lines.back().push_back(std::move(piece));
            glued.clear();
        };
        const auto push = [&] {
            if (word.text.empty()) return;
            word.mark = mark;
            glued.push_back(std::exchange(word,{}));
        };
        (void)space;
        for (std::size_t i = 0; i < t.size(); ++i) {
            const wchar_t c = t[i];
            if (c == L'*') { push(); mark = !mark; }
            else if (c == L'[' && t.find(L']',i) != std::wstring::npos) {
                push();
                const auto end = t.find(L']',i);
                Word key;
                key.text = t.substr(i+1,end-i-1);
                key.key = true;
                glued.push_back(std::move(key));
                i = end;
            }
            else if (c == L' ' || c == L'\t' || c == L'\r') { push(); flush(); }
            else if (c == L'\n') { push(); flush(); lines.emplace_back(); used = 0; }
            else word.text += c;
        }
        push();
        flush();
        while (lines.size() > 1 && lines.back().empty()) lines.pop_back();
        return lines;
    }
    float line_width(const Line& line, float size, int weight, bool boxes) {
        float w = 0;
        for (const auto& word : line)
            w += (word.space ? size*0.26f : 0)+(word.key ? key_width(word.text,size*0.5f) : word_width(word.text,size,weight,boxes));
        return w;
    }
    void draw_line(float x, float y, const Line& line, float size, Ink ink) {
        if (ink.at != At::Left) x -= line_width(line,size,ink.weight,ink.boxes)*(ink.at == At::Middle ? 0.5f : 1.0f);
        ink.at = At::Left;
        const auto base = ink.color;
        for (const auto& word : line) {
            if (word.space) x += size*0.26f;
            if (word.key) {
                const float w = key_width(word.text,size*0.5f);
                button(x+w/2,y-size*0.34f,word.text,size*0.5f);
                x += w;
                continue;
            }
            ink.color = word.mark ? kYellow : base;
            this->word(x,y,word.text,size,ink);
            x += word_width(word.text,size,ink.weight,ink.boxes);
        }
    }

    // ----- shapes ---------------------------------------------------------
    static std::unique_ptr<G::GraphicsPath> polygon(const Points& p) {
        auto path = std::make_unique<G::GraphicsPath>();
        path->AddPolygon(p.data(),static_cast<INT>(p.size()));
        return path;
    }
    void fill(const Points& p, std::uint32_t c, float a = 1) {
        const G::SolidBrush brush(rgb(c,a));
        g->FillPolygon(&brush,p.data(),static_cast<INT>(p.size()));
    }
    void stroke(const G::GraphicsPath& path, std::uint32_t c, float w, float a = 1) {
        G::Pen pen(rgb(c,a),w);
        pen.SetLineJoin(G::LineJoinRound);
        pen.SetLineCap(G::LineCapRound,G::LineCapRound,G::DashCapRound);
        g->DrawPath(&pen,&path);
    }
    void rect(float x, float y, float w, float h, std::uint32_t c, float a = 1) {
        if (w <= 0 || h <= 0) return;
        const G::SolidBrush brush(rgb(c,a));
        g->FillRectangle(&brush,x,y,w,h);
    }
    void frame(float x, float y, float w, float h, std::uint32_t c, float thick, float a = 1) {
        G::Pen pen(rgb(c,a),thick);
        g->DrawRectangle(&pen,x,y,w,h);
    }
    // Gradient over a rectangle, along (dx, dy).
    template<class Draw>
    void with_gradient(float x0, float y0, float x1, float y1, std::initializer_list<Stop> stops, const Draw& draw) {
        std::vector<G::Color> colors;
        std::vector<G::REAL> at;
        for (const auto& s : stops) { colors.push_back(rgb(s.color,s.alpha)); at.push_back(s.at); }
        // A hair longer than the shape: GDI+ wraps the ramp at its ends.
        const float dx = x1-x0, dy = y1-y0;
        G::LinearGradientBrush brush(G::PointF(x0-dx*0.004f,y0-dy*0.004f),G::PointF(x1+dx*0.004f,y1+dy*0.004f),
                                     colors.front(),colors.back());
        brush.SetInterpolationColors(colors.data(),at.data(),static_cast<INT>(at.size()));
        brush.SetWrapMode(G::WrapModeTileFlipXY);
        draw(brush);
    }
    void ramp_x(float x, float y, float w, float h, std::initializer_list<Stop> stops) {
        if (w <= 0 || h <= 0) return;
        with_gradient(x,0,x+w,0,stops,[&](const G::Brush& b) { g->FillRectangle(&b,x,y,w,h); });
    }
    void ramp_y(float x, float y, float w, float h, std::initializer_list<Stop> stops) {
        if (w <= 0 || h <= 0) return;
        with_gradient(0,y,0,y+h,stops,[&](const G::Brush& b) { g->FillRectangle(&b,x,y,w,h); });
    }
    void lines(std::initializer_list<std::initializer_list<G::PointF>> strokes, std::uint32_t c, float w, float a = 1) {
        G::GraphicsPath path;
        for (const auto& s : strokes) {
            path.StartFigure();
            path.AddLines(s.begin(),static_cast<INT>(s.size()));
        }
        stroke(path,c,w,a);
    }
    void svg(const wchar_t* d, std::uint32_t c, float w, float a = 1) {
        G::GraphicsPath path;
        parse_path(path,d);
        stroke(path,c,w,a);
    }
    void circle(float x, float y, float r, std::uint32_t c, float a = 1) {
        const G::SolidBrush brush(rgb(c,a));
        g->FillEllipse(&brush,x-r,y-r,2*r,2*r);
    }
    void ring(float x, float y, float r, std::uint32_t c, float w, float a = 1) {
        G::Pen pen(rgb(c,a),w);
        g->DrawEllipse(&pen,x-r,y-r,2*r,2*r);
    }
    // Halftone dots growing towards one side: 0 down, 1 up.
    void dots(float x, float y, float w, float h, float step, float most, std::uint32_t c, float a, int side = 0) {
        G::GraphicsPath path(G::FillModeWinding);
        for (int r = 0; static_cast<float>(r)*step <= h; ++r)
            for (int k = 0; static_cast<float>(k)*step <= w; ++k) {
                const float px = x+static_cast<float>(k)*step+(r % 2 ? step/2 : 0), py = y+static_cast<float>(r)*step;
                const float t = static_cast<float>(r)*step/h, radius = most*(side ? 1-t : t);
                if (radius >= 0.7f && px <= x+w) path.AddEllipse(px-radius,py-radius,2*radius,2*radius);
            }
        const G::SolidBrush brush(rgb(c,a));
        g->FillPath(&brush,&path);
    }

    // ----- pictures -------------------------------------------------------
    // A single bitmap per layer, owned by the map painter. Explicit writes
    // through LockBits invalidate the GDI+ source before any brush uses it.
    // If allocation or locking fails, let the original bitmap_of path retry.
    static G::Bitmap* map_source(std::unique_ptr<G::Bitmap>& cached, const Image& image, bool changed) {
        const CostSpan cost("hud_map_pixels");
        if (!image.width || !image.height || image.rgba.empty()) {
            cached.reset();
            return nullptr;
        }
        if (!cached || cached->GetWidth()!=image.width || cached->GetHeight()!=image.height) {
            cached = std::make_unique<G::Bitmap>(static_cast<INT>(image.width),static_cast<INT>(image.height),PixelFormat32bppPARGB);
            changed = true;
        }
        if (!changed) return cached.get();
        G::BitmapData data;
        const G::Rect all(0,0,static_cast<INT>(image.width),static_cast<INT>(image.height));
        if (cached->LockBits(&all,G::ImageLockModeWrite,PixelFormat32bppPARGB,&data) != G::Ok) {
            cached.reset();
            return nullptr;
        }
        for (unsigned y = 0; y < image.height; ++y) {
            const auto* from = image.rgba.data()+static_cast<std::size_t>(y)*image.row_stride;
            auto* to = static_cast<std::uint8_t*>(data.Scan0)+static_cast<std::ptrdiff_t>(y)*data.Stride;
            unsigned x = 0;
#if defined(_M_X64) || defined(__SSE2__)
            // The map is mostly opaque and the arrow canvas mostly transparent.
            // Use the scalar premultiply for edges and odd final pixels.
            for (; x+4 <= image.width; x += 4, from += 16, to += 16) {
                __m128i pixels;
                std::memcpy(&pixels,from,16);
                if ((_mm_movemask_epi8(_mm_cmpeq_epi8(pixels,_mm_set1_epi8(-1)))&0x8888) == 0x8888) {
                    const auto diff = _mm_and_si128(_mm_xor_si128(pixels,_mm_srli_epi32(pixels,16)),_mm_set1_epi32(255));
                    pixels = _mm_xor_si128(pixels,_mm_or_si128(diff,_mm_slli_epi32(diff,16)));
                } else if ((_mm_movemask_epi8(_mm_cmpeq_epi8(pixels,_mm_setzero_si128()))&0x8888) == 0x8888) {
                    pixels = _mm_setzero_si128();
                } else {
                    for (unsigned j=0; j<16; j+=4) premultiply_pixel(to+j,from+j);
                    continue;
                }
                std::memcpy(to,&pixels,16);
            }
#endif
            for (; x < image.width; ++x, from += 4, to += 4) premultiply_pixel(to,from);
        }
        if (cached->UnlockBits(&data) != G::Ok) cached.reset();
        return cached.get();
    }
    static void premultiply_pixel(std::uint8_t* to, const std::uint8_t* from) {
        const unsigned a = from[3];
        to[0] = static_cast<std::uint8_t>(from[2]*a/255u);
        to[1] = static_cast<std::uint8_t>(from[1]*a/255u);
        to[2] = static_cast<std::uint8_t>(from[0]*a/255u);
        to[3] = static_cast<std::uint8_t>(a);
    }
    static std::unique_ptr<G::Bitmap> bitmap_of(const Image& image) {
        auto out_bitmap = std::make_unique<G::Bitmap>(static_cast<INT>(image.width),static_cast<INT>(image.height),PixelFormat32bppPARGB);
        G::BitmapData data;
        const G::Rect all(0,0,static_cast<INT>(image.width),static_cast<INT>(image.height));
        if (out_bitmap->LockBits(&all,G::ImageLockModeWrite,PixelFormat32bppPARGB,&data) != G::Ok) return out_bitmap;
        for (unsigned y = 0; y < image.height; ++y) {
            const auto* from = image.rgba.data()+static_cast<std::size_t>(y)*image.row_stride;
            auto* to = static_cast<std::uint8_t*>(data.Scan0)+static_cast<std::ptrdiff_t>(y)*data.Stride;
            for (unsigned x = 0; x < image.width; ++x, from += 4, to += 4) {
                const unsigned a = from[3];
                to[0] = static_cast<std::uint8_t>(from[2]*a/255u);
                to[1] = static_cast<std::uint8_t>(from[1]*a/255u);
                to[2] = static_cast<std::uint8_t>(from[0]*a/255u);
                to[3] = static_cast<std::uint8_t>(a);
            }
        }
        out_bitmap->UnlockBits(&data);
        return out_bitmap;
    }
    void image(const Image& picture, G::RectF to, bool cover, float focus_y = 0.3f, float alpha = 1,
               G::Bitmap* cached_source = nullptr) {
        if (!picture.width || !picture.height || picture.rgba.empty()) return;
        const auto source = cached_source ? nullptr : bitmap_of(picture);
        const auto iw = static_cast<float>(picture.width), ih = static_cast<float>(picture.height);
        G::RectF from(0,0,iw,ih);
        const float k = cover ? std::max(to.Width/iw,to.Height/ih) : std::min(to.Width/iw,to.Height/ih);
        if (cover) {
            from.Width = to.Width/k;
            from.Height = to.Height/k;
            from.X = (iw-from.Width)/2;
            from.Y = (ih-from.Height)*focus_y;
        } else {
            const float w = iw*k, h = ih*k;
            to = G::RectF(to.X+(to.Width-w)/2,to.Y+(to.Height-h)/2,w,h);
        }
        G::ImageAttributes attributes;
        attributes.SetWrapMode(G::WrapModeTileFlipXY);
        if (alpha < 1) {
            G::ColorMatrix m = {{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,alpha,0},{0,0,0,0,1}}};
            attributes.SetColorMatrix(&m);
        }
        g->DrawImage(cached_source ? cached_source : source.get(),to,from.X,from.Y,from.Width,from.Height,G::UnitPixel,&attributes);
    }
    // A picture clipped to an antialiased outline.
    void image_in(const Image& picture, const G::GraphicsPath& outline, const G::RectF& to,
                  bool mirror = false, std::optional<Portrait>* portrait = nullptr, G::Bitmap* cached_source = nullptr) {
        if (!picture.width || !picture.height || picture.rgba.empty()) return;
        const float sx = to.Width/static_cast<float>(picture.width), sy = to.Height/static_cast<float>(picture.height);
        G::Matrix m(mirror ? -sx : sx,0,0,sy,mirror ? to.X+to.Width : to.X,to.Y);
        // In a chase only the position tends to change. Keep the converted
        // portraits, comparing pixels because a mod can reuse an image address.
        if (portrait && picture.rgba.size() <= 4*1024*1024) {
            auto& cached = *portrait;
            if (!cached || cached->pixels.width != picture.width || cached->pixels.height != picture.height ||
                cached->pixels.row_stride != picture.row_stride || cached->pixels.rgba != picture.rgba) {
                cached.emplace(picture);
            }
            if (cached->source->GetLastStatus() == G::Ok && cached->brush.GetLastStatus() == G::Ok &&
                cached->brush.SetTransform(&m) == G::Ok && g->FillPath(&cached->brush,&outline) == G::Ok) return;
            cached.reset();
        }
        const auto source = cached_source ? nullptr : bitmap_of(picture);
        G::TextureBrush brush(cached_source ? cached_source : source.get(),G::WrapModeClamp);
        brush.SetTransform(&m);
        g->FillPath(&brush,&outline);
    }

    // ----- shared pieces --------------------------------------------------
    float zone_scale = 1, zone_x = 0, zone_y = 0;  // what the Anchors in use do to the layout
    void zone(float x, float y, float w, float h, int id) {
        x = zone_x+x*zone_scale, y = zone_y+y*zone_scale, w *= zone_scale, h *= zone_scale;
        zones.push_back({left+x*scale,top+y*scale,left+(x+w)*scale,top+(y+h)*scale,id});
    }
    bool pad_icon(float x, float y, const std::wstring& t, float r) {
        if (layout==Layout::Keyboard || t.empty()) return false;
        const bool sony=layout==Layout::PlayStation, nintendo=layout==Layout::Nintendo;
        const auto face=std::wstring_view(L"ABXY").find(t);
        const float a=r*0.48f,b=r*0.60f;
        if (t.size()==1 && face!=std::wstring_view::npos) {
            constexpr unsigned xbox[]{0x82ED66,0xFF645B,0x5EB6FF,0xFFD442};
            constexpr unsigned ps[]{0x82C5FF,0xFF787C,0xF59CDB,0x70EDCD};
            const auto color=sony?ps[face]:nintendo?kPaper:xbox[face];
            circle(x,y+2,r+2,kBlack);
            circle(x,y,r,0x10182C);
            ring(x,y,r,color,2.5f);
            if (!sony) word(x,y+r*0.43f,nintendo?std::wstring(1,L"BAYX"[face]):t,r*1.2f,{color,700,At::Middle});
            else if (face==0) lines({{{x-a,y-a},{x+a,y+a}},{{x+a,y-a},{x-a,y+a}}},color,r*0.16f);
            else if (face==1) ring(x,y,b,color,r*0.15f);
            else if (face==2) frame(x-a,y-a,2*a,2*a,color,r*0.15f);
            else lines({{{x,y-b},{x+b,y+a},{x-b,y+a},{x,y-b}}},color,r*0.15f);
            return true;
        }
        if (t==L"LS" || t==L"RS" || t==L"L3" || t==L"R3") {
            circle(x,y,r,0x0A1024);
            ring(x,y,r,kIce,2);
            circle(x,y-0.12f*r,0.74f*r,0x334460);
            word(x,y+0.25f*r,t.substr(0,1),1.04f*r,{kPaper,700,At::Middle});
            if (t[1]==L'3') fill({{x-a,y+b},{x+a,y+b},{x,y+r}},kOrange);
            return true;
        }
        if (t==L"LB" || t==L"RB" || t==L"LT" || t==L"RT") {
            const bool trigger=t[1]==L'T';
            const auto w=key_width(t,r)*0.48f;
            const auto h=r*(trigger?1.0f:0.77f);
            const float d=trigger ? 0.40f*r : 0;
            const auto path=polygon({{x-w+a,y-h},{x+w-a,y-h},{x+w,y-h+a},{x+w-d,y+h},{x-w+d,y+h},{x-w,y-h+a}});
            G::SolidBrush dark(rgb(0x10182C));
            g->FillPath(&dark,path.get());
            stroke(*path,kIce,2);
            auto name=t;
            if (sony) name[1]=trigger?L'2':L'1';
            if (nintendo) name=trigger?L"Z"+t.substr(0,1):t.substr(0,1);
            word(x,y+0.36f*r,name,1.02f*r,{kIce,700,At::Middle});
            return true;
        }
        if (t==L"START" || t==L"BACK") {
            circle(x,y,r,0x10182C);
            ring(x,y,r,kIce,2);
            if (t==L"START") for (int i=-1;i<=1;i++) rect(x-a,y+static_cast<float>(i)*0.36f*r-1,2*a,2,kIce);
            else {frame(x-b,y-b,r*0.85f,r*0.85f,kIce,2);frame(x-0.25f*r,y-0.25f*r,r*0.85f,r*0.85f,kIce,2);}
            return true;
        }
        if (t==L"\u2191\u2193" || t==L"\u2190\u2192" || t==L"\u2193") {
            const float u=r*0.37f;
            rect(x-r,y-u,2*r,2*u,0x38486A);
            rect(x-u,y-r,2*u,2*r,0x38486A);
            if (t==L"\u2190\u2192") {rect(x-r,y-u,r-u,2*u,kIce);rect(x+u,y-u,r-u,2*u,kIce);}
            else {if (t.size()==2) rect(x-u,y-r,2*u,r-u,kIce);rect(x-u,y+u,2*u,r-u,kIce);}
            return true;
        }
        return false;
    }
    float key_width(const std::wstring& t, float r) {
        if (layout!=Layout::Keyboard && (t==L"START" || t==L"BACK")) return 2*r+6;
        return t.size() <= 1 ? 2*r+6 : text_width(t,r*1.05f,600,true)+r*1.2f;
    }
    void button(float x, float y, const std::wstring& t, float r = 21, bool binding=false) {
        if (!binding && pad_icon(x,y,t,r)) return;
        if (t.size() <= 1) {
            ring(x,y,r+4,kRose,4,0.28f);
            circle(x,y,r,0x0A1024);
            ring(x,y,r,kRose,2.5f);
            text(x,y+r*0.43f,t,r*1.2f,{kIce,600,At::Middle});
            return;
        }
        const float w = key_width(t,r);
        const float h = r*1.9f, q = 7;
        G::GraphicsPath path;
        path.AddArc(x-w/2,y-h/2,2*q,2*q,180,90);
        path.AddArc(x+w/2-2*q,y-h/2,2*q,2*q,270,90);
        path.AddArc(x+w/2-2*q,y+h/2-2*q,2*q,2*q,0,90);
        path.AddArc(x-w/2,y+h/2-2*q,2*q,2*q,90,90);
        path.CloseFigure();
        const G::SolidBrush dark(rgb(0x0A1024));
        g->FillPath(&dark,&path);
        stroke(path,kRose,2.5f);
        text(x,y+r*0.38f,t,r*1.05f,{kIce,600,At::Middle});
    }
    void sign(Sign which, float x, float y, float k, std::uint32_t c = kOrange, float w = 4.5f, bool glow = true) {
        if (which == Sign::None) return;
        const auto saved = g->Save();
        g->TranslateTransform(x,y);
        g->ScaleTransform(k,k);
        G::GraphicsPath path;
        parse_path(path,sign_path(which));
        if (glow) stroke(path,c,13,0.14f);
        stroke(path,c,k < 1 ? w/k : w);
        g->Restore(saved);
    }
    void heading(float x, float y, const std::wstring& spanish, float size, float w) {
        auto t = ui::tr(spanish);
        for (auto& c : t) c = static_cast<wchar_t>(c >= 0xE0 && c <= 0xFE && c != 0xF7 ? c-0x20 : std::towupper(static_cast<wint_t>(c)));
        size = fit(t,size,w-64,600,true);
        ramp_x(x-8,y-size-2,w+20,size+18,{{0,kDeep,0.88f},{0.55f,kDeep,0.74f},{1,kDeep,0.3f}});
        rect(x-2,y-8,8,8,kOrange);
        text(x+24,y,t,size,{kOrange,600,At::Left,true});
        rect(x+2,y+12,34,4,kOrange);
        lines({{{x+w-46,y-8},{x+w-34,y-18},{x+w,y-18},{x+w,y-10}}},kOrange,3,0.9f);
    }
    void panel(float x, float y, float w, float h, float a = 0.93f) {
        with_gradient(x,y,x+w,y+h,{{0,kDeep,a},{0.6f,0x101D43,a},{1,kBlue,a}},[&](const G::Brush& b) { g->FillRectangle(&b,x,y,w,h); });
        dots(x+w*0.45f,y,w*0.55f,h,14,2.6f,0x3D7FB5,0.28f);
        lines({{{x,y},{x+w,y}},{{x,y+h},{x+w,y+h}}},kLine,1.5f,0.5f);
        lines({{{x,y+26},{x,y},{x+26,y}},{{x+w-26,y+h},{x+w,y+h},{x+w,y+h-26}}},0x9CD3F5,2.5f,0.8f);
        rect(x+w-118,y+h-8,44,4,kOrange);
    }
    void edge(float x, float y, float h) {
        rect(x-3,y,12,h,kOrange,0.18f);
        rect(x,y,6,h,kOrange);
    }
    void block(float x, float y, float w, float h, Sign which) {
        ramp_y(x,y,w,h,{{0,0x17386A,0.95f},{1,0x0C1C40,0.95f}});
        const float cx = x+w/2, cy = y+h/2, r = std::min(w,h)*0.4f;
        const Points hexagon{{cx-r,cy},{cx-r*0.55f,cy-r*0.92f},{cx+r*0.55f,cy-r*0.92f},{cx+r,cy},{cx+r*0.55f,cy+r*0.92f},{cx-r*0.55f,cy+r*0.92f}};
        fill(hexagon,0x0B1838,0.9f);
        stroke(*polygon(hexagon),kEdge,2,0.9f);
        sign(which,cx,cy-(which == Sign::Warning ? 4.0f : 0.0f),r/52);
        edge(x+w+6,y-6,h+12);
    }
    // "Presiona [A] para seguir" as the orange strip.
    void action(float x, float y, float w, const std::wstring& t, float h = 62) {
        ramp_x(x,y,w,h,{{0,kStrip,0.95f},{0.7f,kStrip,0.7f},{1,kStrip,0.25f}});
        std::wstring upper = ui::tr(t);
        for (auto& c : upper) c = static_cast<wchar_t>(c >= 0xE0 && c <= 0xFE && c != 0xF7 ? c-0x20 : std::towupper(static_cast<wint_t>(c)));
        float size = 34;
        std::vector<Line> parts;
        for (;; size -= 1) {
            parts = wrap(upper,size,1e6f,600);
            if (size <= 20 || line_width(parts.front(),size,600,true) <= w-34) break;
        }
        Ink ink{kOrange,600,At::Left,true};
        // Keep the strip's own buttons at one size.
        float px = x+18;
        for (const auto& word : parts.front()) {
            if (word.space) px += size*0.3f;
            if (word.key) {
                const float bw = key_width(word.text,size*0.6f);
                button(px+bw/2,y+h/2,word.text,size*0.6f);
                px += bw;
            } else {
                this->word(px,y+h/2+size*0.36f,word.text,size,ink);
                px += word_width(word.text,size,600,true);
            }
        }
    }
    float action_width(const std::wstring& t, float size = 34) {
        std::wstring upper = ui::tr(t);
        for (auto& c : upper) c = static_cast<wchar_t>(std::towupper(static_cast<wint_t>(c)));
        const auto parts = wrap(upper,size,1e6f,600);
        return line_width(parts.front(),size,600,true)+60;
    }
    // Returns the box's bottom.
    float box(float x, float y, float w, const std::wstring& title, const std::wstring& body, const std::wstring& todo,
              Sign which, float size = 34, bool side = true, float least = 0) {
        const float bw = side ? 150.0f : 0.0f;
        auto rows = wrap(body,size,w-bw-56);
        while (rows.size() > 7 && size > 25) rows = wrap(body,size -= 1,w-bw-56);
        const float step = std::round(size*1.32f);
        const float h = std::max(least,30+step*static_cast<float>(rows.size())+(todo.empty() ? 0.0f : 82.0f)+14);
        const float ty = y+62;
        if (!title.empty()) heading(x+8,y+36,title,36,w-20);
        panel(x,ty,w-(side ? bw+8 : 18.0f),h);
        for (std::size_t i = 0; i < rows.size(); ++i)
            draw_line(x+24,ty+14+size+static_cast<float>(i)*step,rows[i],size,{});
        if (!todo.empty()) action(x+12,ty+h-82,w-bw-42,todo);
        if (side) block(x+w-bw,ty,bw-14,h,which);
        else edge(x+w-12,ty-6,h+12);
        return ty+h;
    }
    void answer(float x, float y, float w, const std::wstring& t, bool on, int id) {
        const float h = 68;
        if (on) ramp_x(x,y,w,h,{{0,kRowLit,0.95f},{1,kStrip,0.55f}});
        else ramp_x(x,y,w,h,{{0,kRowDark,0.9f},{1,kRowDark,0.55f}});
        lines({{{x,y+18},{x,y},{x+18,y}},{{x+w-18,y+h},{x+w,y+h},{x+w,y+h-18}}},on ? kOrange : kEdge,on ? 3.0f : 1.5f);
        if (on) rect(x+w-6,y,6,h,kOrange);
        const float size = fit(t,38,w-40,600,true);
        text(x+w/2,y+h/2+size*0.35f,t,size,{on ? kOrange : kPale,on ? 600 : 500,At::Middle,on});
        zone(x,y,w,h,id);
    }
    // Draws a part of the layout smaller, towards the point (x, y).
    class Anchor {
    public:
        Anchor(State& state, float x, float y, float k) : s_(state), saved_(state.g->Save()),
            scale_(state.zone_scale), x_(state.zone_x), y_(state.zone_y) {
            s_.g->TranslateTransform(x*(1-k),y*(1-k));
            s_.g->ScaleTransform(k,k);
            s_.zone_x += s_.zone_scale*x*(1-k);
            s_.zone_y += s_.zone_scale*y*(1-k);
            s_.zone_scale *= k;
        }
        ~Anchor() {
            s_.g->Restore(saved_);
            s_.zone_scale = scale_;
            s_.zone_x = x_;
            s_.zone_y = y_;
        }
        Anchor(const Anchor&) = delete;
        Anchor& operator=(const Anchor&) = delete;
    private:
        State& s_;
        G::GraphicsState saved_;
        float scale_, x_, y_;
    };
    // A question's text and place, before Anchor(W/2, H/2, kUi).
    struct Asked { std::vector<Line> rows; float size, step, x, y, w, h; };
    Asked ask_layout(const Dialog& v) {
        Asked a{{},38,0,0,0,940,0};
        a.rows = wrap(v.body,a.size,a.w-260);
        while (a.rows.size() > 7 && a.size > 26) a.rows = wrap(v.body,a.size -= 1,a.w-260);
        a.step = std::round(a.size*1.32f);
        a.h = 60+a.step*static_cast<float>(a.rows.size())+110;
        a.x = (W-a.w)/2;
        a.y = (H-a.h)/2-30;
        return a;
    }
    void dialog(const Dialog& v) {
        const Anchor small(*this,W/2,H/2,kUi);
        zones.clear();
        const auto a = ask_layout(v);
        const float x = a.x, y = a.y, w = a.w, h = a.h;
        heading(x+8,y-26,v.title,40,w-20);
        panel(x,y,w-170,h,0.96f);
        block(x+w-162,y,148,h,v.sign);
        for (std::size_t i = 0; i < a.rows.size(); ++i)
            draw_line(x+34,y+28+a.size+static_cast<float>(i)*a.step,a.rows[i],a.size,{kIce});
        const float bw = (w-170-68-16)/2;
        if (v.right.empty()) answer(x+34,y+h-94,w-170-68,v.left,true,0);
        else {
            answer(x+34,y+h-94,bw,v.left,v.left_selected,0);
            answer(x+50+bw,y+h-94,bw,v.right,!v.left_selected,1);
        }
    }
    // A tip: low in the middle, over the game, asking for nothing.
    struct Told { std::vector<Line> rows; float size, step, x, y, w, h; };
    static constexpr float kTipSide = 112, kTipFoot = 1010, kTipClose = 38;
    Told tip_layout(const Tip& v) {
        Told t{{},33,0,0,0,0,0};
        constexpr float most = 940;
        t.rows = wrap(v.body,t.size,most);
        while (t.rows.size() > 5 && t.size > 25) t.rows = wrap(v.body,t.size -= 1,most);
        float wide = v.title.empty() ? 0 : text_width(v.title,27,600,true)+60;
        for (const auto& row : t.rows) wide = std::max(wide,line_width(row,t.size,500,true));
        t.step = std::round(t.size*1.3f);
        t.w = std::max(420.0f,wide+kTipSide+46);
        t.h = std::max(104.0f,34+t.step*static_cast<float>(t.rows.size())+(v.title.empty() ? 0.0f : 36.0f)+(v.key.empty() ? 0.0f : kTipClose));
        t.x = (W-t.w)/2;
        t.y = kTipFoot-t.h;
        return t;
    }
    void tip(const Tip& v) {
        const Anchor small(*this,W/2,kTipFoot,kPage);
        const auto t = tip_layout(v);
        const float x = t.x, y = t.y, w = t.w, h = t.h;
        const Points plate{{x+16,y},{x+w,y},{x+w-16,y+h},{x,y+h}};
        const auto outline = polygon(plate);
        stroke(*outline,kBlack,12,0.55f);
        with_gradient(x,y,x+w,y+h,{{0,kDeep,0.95f},{0.6f,0x101D43,0.94f},{1,kBlue,0.92f}},[&](const G::Brush& b) { g->FillPath(&b,outline.get()); });
        const auto state = g->Save();
        g->SetClip(outline.get(),G::CombineModeIntersect);
        dots(x+w*0.55f,y,w*0.45f,h,14,2.6f,0x3D7FB5,0.26f);
        fill({{x+16,y},{x+kTipSide-8,y},{x+kTipSide-24,y+h},{x,y+h}},0x17386A,0.9f);
        g->Restore(state);
        fill({{x+16,y},{x+24,y},{x+8,y+h},{x,y+h}},kOrange);
        sign(v.sign,x+kTipSide/2+4,y+h/2,0.95f);
        float ty = y+17+t.size*0.92f+(h-34-(v.key.empty() ? 0.0f : kTipClose)-t.step*static_cast<float>(t.rows.size())-(v.title.empty() ? 0.0f : 36.0f))/2;
        if (!v.title.empty()) {
            text(x+kTipSide+8,y+36,fit_text(v.title),27,{kOrange,600,At::Left,true});
            ty += 36;
        }
        for (std::size_t i = 0; i < t.rows.size(); ++i)
            draw_line(x+kTipSide+8,ty+static_cast<float>(i)*t.step,t.rows[i],t.size,{kIce});
        if (!v.key.empty()) {
            const std::wstring label = L"Cerrar";
            const float bw = key_width(v.key,19), tw = text_width(label,24,500,true), right = x+w-34;
            text(right-tw,y+h-18,label,24,{kIce});
            button(right-tw-10-bw/2,y+h-26,v.key);
        }
    }
    static std::wstring fit_text(const std::wstring& spanish) {
        auto t = ui::tr(spanish);
        for (auto& c : t) c = static_cast<wchar_t>(c >= 0xE0 && c <= 0xFE && c != 0xF7 ? c-0x20 : std::towupper(static_cast<wint_t>(c)));
        return t;
    }
    // Button hints: from the left (over the picture) or from the right.
    void hints_left(const std::vector<Hint>& items, float y = 1016, float x = 96) {
        for (const auto& [key,label] : items) {
            const float bw = key_width(key,21), tw = text_width(label,32,500,true);
            ramp_x(x-14,y-30,bw+tw+54,60,{{0,kDeep,0.6f},{0.7f,kDeep,0.45f},{1,kDeep,0}});
            button(x+bw/2,y,key);
            text(x+bw+12,y+11,label,32,{kIce});
            x += bw+tw+62;
        }
    }
    void hints_right(const std::vector<Hint>& items, float y = 1040) {
        lines({{{60,y-46},{W-60,y-46}}},kLine,1.5f,0.5f);
        rect(60,y-48,60,4,kOrange);
        float x = W-60;
        for (auto it = items.rbegin(); it != items.rend(); ++it) {
            x -= text_width(it->label,32,500,true);
            text(x,y+11,it->label,32,{kIce});
            const float bw = key_width(it->key,21);
            button(x-bw/2-12,y,it->key);
            x -= bw+62;
        }
    }
    void threads(float a = 0.5f) {
        G::GraphicsPath thin, bright;
        parse_path(thin,L"M1330 -20Q1560 330 1990 420M1480 -20Q1610 210 1960 260M1330 -20Q1240 420 1420 1100M1700 1100Q1640 760 1960 640");
        parse_path(bright,L"M1420 -20Q1660 420 1960 500");
        stroke(thin,0x8FC8F0,3,a*0.4f);
        stroke(bright,0xFFFFFF,7,a*0.25f);
        stroke(bright,0xFFFFFF,2,a*0.8f);
    }
    void whole(std::uint32_t c, float a) {
        rect(-left/scale-1,-top/scale-1,static_cast<float>(width)/scale+2,static_cast<float>(height)/scale+2,c,a);
    }

    // ----- health bar -----------------------------------------------------
    // A tilted comic panel whose head breaks the frame, and a thin slanted bar
    // that leaves it: web lines for Spider-Man, dripping goo for the
    // symbiotes, steel shards for everybody else. No names.
    static constexpr float kBar0 = 158, kBar1 = 610, kBarTop = 74, kBarDeep = 24, kLean = 13;
    static Points strip(float a, float b, float top, float deep) {
        const float lean = kLean*deep/kBarDeep, shift = kLean*(top-kBarTop)/kBarDeep;
        return {{a-shift,top},{b-shift,top},{b-shift-lean,top+deep},{a-shift-lean,top+deep}};
    }
    // Goo hanging from y = `top` between a and b; `reach` is the longest drop.
    static std::unique_ptr<G::GraphicsPath> goo(float a, float b, float top, float reach, unsigned seed) {
        auto path = std::make_unique<G::GraphicsPath>(G::FillModeWinding);
        path->AddLine(a,top-3,b,top-3);
        const auto random = [&] { seed = seed*1103515245u+12345u; return static_cast<float>((seed>>16)&0x7fffu)/32767; };
        float x = b;
        while (x > a+4) {
            const float wide = std::min(x-a,20+random()*44), drop = 3+reach*std::pow(random(),1.7f), mid = x-wide*(0.35f+0.3f*random()), neck = 2.2f+wide*0.035f;
            path->AddBezier(x,top,x-(x-mid)*0.55f,top,mid+neck,top+drop*0.12f,mid+neck,top+drop);
            path->AddArc(mid-neck,top+drop-neck,2*neck,2*neck,0,180);
            path->AddBezier(mid-neck,top+drop,mid-neck,top+drop*0.12f,x-wide+(mid-x+wide)*0.55f,top,x-wide,top);
            x -= wide;
        }
        path->CloseFigure();
        return path;
    }
    // What the menu and its pages share: the dark side, the title and the chosen row.
    void page() {
        const float wx = -left/scale-1, ww = W+2*left/scale+2;
        ramp_x(wx,-top/scale-1,ww,H+2*top/scale+2,{{0,kDeep,0.92f},{0.7f,kDeep,0.86f},{1,kDeep,0.7f}});
    }
    void page_title(const std::wstring& t) {
        rect(94,76,5,54,kCyan);
        text(122,124,t,60,{kPaper,700,At::Left,false,1,false});
    }
    void chosen(float x, float y, float w, float h, std::uint32_t c) {
        with_gradient(x,0,x+w,0,{{0,c,1},{0.7f,c,0.94f},{1,c,0.7f}},[&](const G::Brush& b) {
            const Points p{{x,y},{x+w-20,y},{x+w,y+20},{x+w,y+h},{x,y+h}};
            g->FillPolygon(&b,p.data(),static_cast<INT>(p.size()));
        });
        rect(x,y,6,h,kCyan);
    }
    void health(const Health& v, bool mirror) {
        struct Look { std::uint32_t light, dark, fill, deep; };
        Look look{0xC3202F,0x3A0A18,0x7BE04A,0x2C8A2A};
        const bool symbiote = v.theme == Theme::Venom || v.theme == Theme::Carnage;
        if (v.theme == Theme::Venom) look = {0x5B3AA6,0x150A2E,0x9A6BFF,0x4B25A8};
        if (v.theme == Theme::Carnage) look = {0xC2301C,0x2A0708,0xFF5A2E,0xA01A10};
        if (v.theme == Theme::Rival) look = {0x8B96AB,0x1E2635,0xFF7A3A,0xB4300F};
        if (mirror && v.theme == Theme::Venom) look.fill = 0xC66BFF, look.deep = 0x6A1F9E;
        const float bar1 = kBar0+(kBar1-kBar0)*std::clamp(v.length,0.3f,1.0f);
        const float value = std::clamp(v.value,0.0f,1.0f), recent = std::clamp(v.recent,0.0f,1.0f), beat = std::clamp(v.pulse,0.0f,1.0f);
        if (!mirror && value <= 0.60f) look.fill = 0xFFC93A, look.deep = 0xB9720A;
        const bool danger = !mirror && value <= 0.30f;
        if (danger) look.fill = 0xFF3347, look.deep = 0x9A0C20;

        const auto saved = g->Save();
        g->TranslateTransform(mirror ? W-26 : 26.0f,20);
        g->ScaleTransform(kUi,kUi);
        if (mirror) g->ScaleTransform(-1,1);
        const Points plate{{20,36},{142,18},{152,132},{34,142}};
        const auto panel = polygon(plate);
        const G::SolidBrush black(rgb(kBlack));

        // What stands behind: threads, goo or shards.
        if (v.theme == Theme::Spider) {
            const float ends[]{std::min(300.0f,bar1-40),std::min(430.0f,bar1-20),std::min(560.0f,bar1-4)};
            for (const float x : ends) {
                G::GraphicsPath thread;
                thread.AddBezier(G::PointF(140,30),G::PointF(140+(x-140)*0.35f,56),G::PointF(140+(x-140)*0.7f,66),G::PointF(x,kBarTop));
                stroke(thread,kBlack,5,0.55f);
                stroke(thread,kPaper,2,0.85f);
            }
            for (const float t : {0.22f,0.42f,0.62f}) {
                const auto at = [&](float x) { const float u = 1-t, k = x-140;
                    return G::PointF(140*u*u*u+3*u*u*t*(140+k*0.35f)+3*u*t*t*(140+k*0.7f)+t*t*t*x,30*u*u*u+3*u*u*t*56+3*u*t*t*66+t*t*t*kBarTop); };
                const auto p = at(ends[0]), q = at(ends[1]), r = at(ends[2]);
                lines({{p,{(p.X+q.X)/2,(p.Y+q.Y)/2+3},q,{(q.X+r.X)/2,(q.Y+r.Y)/2+3},r}},kPaper,1.6f,0.7f);
            }
        } else if (!symbiote) {
            for (const auto& shard : {Points{{8,18},{58,40},{26,62}},Points{{4,150},{30,112},{60,146}},Points{{120,8},{166,-6},{150,50}},
                                      Points{{130,120},{186,150},{140,150}}}) {
                stroke(*polygon(shard),kBlack,9);
                with_gradient(0,0,0,150,{{0,look.light,1},{1,look.dark,1}},[&](const G::Brush& b) {
                    g->FillPolygon(&b,shard.data(),static_cast<INT>(shard.size())); });
            }
        }
        // The bar: ink, a dark bed, what was just lost, and the health.
        const auto rim = strip(kBar0-14,bar1+8,kBarTop-7,kBarDeep+14);
        if (danger) stroke(*polygon(rim),0xFF3347,8+10*beat,0.25f+0.5f*beat);
        fill(rim,kBlack);
        if (symbiote) {
            const auto drips = goo(kBar0-10,bar1-6,kBarTop+kBarDeep+5,mirror ? 34.0f : 26.0f,v.theme == Theme::Venom ? 11u : 29u);
            g->FillPath(&black,drips.get());
            const auto crown = goo(kBar0+40,bar1-60,0,9,5u);
            const auto state = g->Save();
            g->TranslateTransform(-4,kBarTop-5);
            g->ScaleTransform(1,-1);
            g->FillPath(&black,crown.get());
            g->Restore(state);
        }
        const auto end = [bar1](float t) { return kBar0+(bar1-kBar0)*t; };
        with_gradient(0,kBarTop,0,kBarTop+kBarDeep,{{0,0x05070F,1},{1,look.dark,1}},[&](const G::Brush& b) {
            const auto p = strip(kBar0,bar1,kBarTop,kBarDeep);
            g->FillPolygon(&b,p.data(),static_cast<INT>(p.size())); });
        if (recent > value+0.002f) fill(strip(end(value),end(recent),kBarTop,kBarDeep),mirror ? 0xFFE9C8 : 0xFFFFFF,0.92f);
        if (value > 0.004f) {
            const auto p = strip(kBar0,end(value),kBarTop,kBarDeep);
            with_gradient(0,kBarTop,0,kBarTop+kBarDeep,{{0,look.fill,1},{0.52f,look.fill,1},{0.54f,look.deep,1},{1,look.deep,1}},[&](const G::Brush& b) {
                g->FillPolygon(&b,p.data(),static_cast<INT>(p.size())); });
            // Printed dots fade the light half into the dark one.
            const auto state = g->Save();
            g->SetClip(polygon(p).get(),G::CombineModeIntersect);
            dots(kBar0-20,kBarTop+7,end(value)-kBar0+20,11,7,2.7f,look.deep,0.9f);
            g->Restore(state);
            fill(strip(kBar0,end(value),kBarTop+2,3.5f),0xFFFFFF,0.75f);
            if (danger) fill(p,0xFFFFFF,0.28f*beat);
            // The live end is a hot edge.
            fill(strip(end(value)-5,end(value),kBarTop,kBarDeep),0xFFFFFF,0.95f);
        }
        for (int i = 1; i < 4; ++i) fill(strip(end(static_cast<float>(i)/4)-1.6f,end(static_cast<float>(i)/4)+1.6f,kBarTop,kBarDeep),kBlack,0.85f);

        // The panel: ink, a white gutter, a printed backdrop.
        stroke(*panel,kBlack,20);
        stroke(*panel,danger ? 0xFF6070u : kPaper,9);
        stroke(*panel,kBlack,2.5f);
        with_gradient(20,20,150,140,{{0,look.light,1},{1,look.dark,1}},[&](const G::Brush& b) { g->FillPath(&b,panel.get()); });
        {
            const auto state = g->Save();
            g->SetClip(panel.get(),G::CombineModeIntersect);
            dots(14,14,144,134,12,5.0f,look.dark,0.75f,1);
            for (int i = 0; i < 9; ++i) {  // speed lines behind the head
                const float a = -2.7f+0.31f*static_cast<float>(i);
                fill({{86,96},{86+170*std::cos(a),96+170*std::sin(a)},{86+170*std::cos(a+0.07f),96+170*std::sin(a+0.07f)}},0xFFFFFF,0.10f);
            }
            g->Restore(state);
        }
        if (v.portrait) {
            // Free above the panel, cut by its sides and floor.
            // A picture that fills its top edge (Venom, the Goblin) stays inside.
            std::size_t filled = 0;
            for (std::size_t x = 0; x < v.portrait->width; ++x) filled += v.portrait->rgba[v.portrait->row_stride*2+x*4+3] > 128 ? 1u : 0u;
            const bool inside = filled*3 > v.portrait->width;
            const Points window = inside ? plate : Points{{-20,-30},{190,-30},{147,30},{152,132},{34,142},{23,46}};
            const float iw = static_cast<float>(v.portrait->width), ih = static_cast<float>(v.portrait->height);
            const float k = (inside ? 142.0f : 146.0f)/std::max(iw,ih*0.94f), w = iw*k, h = ih*k;
            image_in(*v.portrait,*polygon(window),{(inside ? 87.0f : 90.0f)-w/2,142-h,w,h},mirror);
            const float ink = 4;
            lines({{{152,132},{34,142}}},kBlack,ink);
        }
        if (symbiote) {
            // Goo climbs over the panel's foot.
            const auto state = g->Save();
            g->TranslateTransform(0,146);
            const auto foot = goo(26,160,0,18,v.theme == Theme::Venom ? 3u : 17u);
            g->RotateTransform(-4.8f);
            g->FillPath(&black,foot.get());
            g->Restore(state);
        }
        g->Restore(saved);
    }

    // ----- red tab screens -------------------------------------------------
    static constexpr float kTop = 96, kFoot = 1008, kCut = 1290;
    void grid(float x, float w) {
        G::GraphicsPath path;
        for (float px = x+48; px < x+w; px += 48) { path.StartFigure(); path.AddLine(px,kTop,px,kFoot); }
        for (float py = kTop+48; py < kFoot; py += 48) { path.StartFigure(); path.AddLine(x,py,x+w,py); }
        G::Pen pen(rgb(0x4FA8C8,0.13f),1);
        g->DrawPath(&pen,&path);
    }
    void rule(float x, float y, float w) {
        lines({{{x,y},{x+w*0.16f,y}},{{x+w*0.16f+8,y},{x+w*0.16f+16,y}},{{x+w*0.16f+24,y},{x+w,y}}},kCyan,2,0.85f);
    }
    void slab(float x, float y, const std::wstring& t, float& w) {
        w = 26+static_cast<float>(t.size())*15;
        if (pad_icon(x+w/2,y,t,19)) return;
        const Points p{{x+7,y-18},{x+w,y-18},{x+w-7,y+18},{x,y+18}};
        fill(p,0x0B0F1A);
        stroke(*polygon(p),0x5D6A84,1.5f);
        text(x+w/2,y+9,t,24,{kPaper,700,At::Middle,false,1,false});
    }
    void tabs(const std::vector<std::wstring>& names, std::size_t chosen, const std::vector<Hint>& hints, const std::wstring& counter,
              Theme theme, const std::wstring& previous = L"LB", const std::wstring& next = L"RB") {
        const std::uint32_t bar = theme == Theme::Venom ? 0x4B2A8F : kBarRed, lit = theme == Theme::Venom ? 0x6B3FC4 : 0xCF2B38,
                            shade = theme == Theme::Venom ? 0x2A1458 : 0x7E0F1A;
        ramp_y(-2,0,W+4,kTop,{{0,lit,1},{1,bar,1}});
        dots(0,0,W,kTop,12,3.2f,shade,0.55f);
        float w = 0, x = 26;
        slab(x,48,previous,w);
        zone(x,0,w,kTop,kPreviousTabZone);
        x += w+20;
        for (std::size_t i = 0; i < names.size(); ++i) {
            std::wstring t = ui::tr(names[i]);
            for (auto& c : t) c = static_cast<wchar_t>(c >= 0xE0 && c <= 0xFE && c != 0xF7 ? c-0x20 : std::towupper(static_cast<wint_t>(c)));
            const float tw = text_width(t,30,700,false)+64;
            const bool on = i == chosen;
            if (on) { rect(x,0,tw,kTop,kPlate); rect(x,0,tw,5,kCyan); }
            else lines({{{x+tw,14},{x+tw,32}},{{x+tw,64},{x+tw,82}}},shade,3);
            text(x+tw/2,59,t,30,{on ? kCyan : kPaper,700,At::Middle,false,1,false});
            zone(x,0,tw,kTop,1000+static_cast<int>(i));
            x += tw;
        }
        slab(x+18,48,next,w);
        zone(x+18,0,w,kTop,kNextTabZone);
        ramp_y(-2,kFoot,W+4,H-kFoot,{{0,bar,1},{1,bar,1}});
        dots(700,kFoot,W-700,H-kFoot,12,3,shade,0.5f,1);
        if (!counter.empty()) {
            const float cw = text_width(counter,30,700,false)+72;
            rect(-2,kFoot,cw,H-kFoot,kPlate);
            text(cw/2-1,kFoot+47,counter,30,{kCyan,700,At::Middle,false,1,false});
        }
        float hx = W-34;
        for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
            hx -= text_width(it->label,30,500,false);
            text(hx,kFoot+46,it->label,30,{kPaper,500,At::Left,false,1,false});
            const float kw = key_width(it->key,18);
            button(hx-kw/2-12,kFoot+36,it->key,18);
            hx -= kw+26;
            rect(hx,kFoot+14,2,H-kFoot-28,shade);
            hx -= 26;
        }
    }
    void plate(float y, const std::wstring& name, float h = 92) {
        rect(kCut+2,y,W-kCut-2,h,0x0E3038,0.9f);
        rule(kCut+2,y,W-kCut-2);
        rule(kCut+2,y+h,W-kCut-2);
        const float size = fit(name,44,W-kCut-60,700,false);
        text(kCut+(W-kCut)/2,y+h/2+size*0.33f,name,size,{kCyan,700,At::Middle,false,1,false});
    }
    // NATIVE: the cyan corners follow the cursor. The inked gold check
    // stays on the active suit even while a different tile has focus.
    void worn_mark(float right, float bottom) {
        const float x = right-24, y = bottom-23;
        circle(x+1,y+2,23,kBlack);
        circle(x,y,21,kGold);
        ring(x,y,21,kBlack,3);
        lines({{{x-11,y},{x-4,y+8},{x+12,y-10}}},kBlack,6);
    }
#include "remaster_wardrobe.inl"
    void tile(float x, float y, float w, float h, const Tile& item, bool on, int id) {
        if (item.locked || !item.image) {
            rect(x,y,w,h,0x0B1624);
            frame(x,y,w,h,0x3B5870,2);
            text(x+w/2,y+h/2+16,L"?",std::min(48.0f,h*0.5f),{0x4C6C86,700,At::Middle,false,1,false});
        } else {
            rect(x,y,w,h,0x10283C);
            image(*item.image,{x,y,w,h},true);
            frame(x,y,w,h,on ? kPaper : 0x3E93AE,on ? 3.0f : 2.0f);
        }
        if (on) {
            constexpr float m = 7, l = 20;
            const float a = x-m, b = y-m, e = x+w+m, d = y+h+m;
            lines({{{a,b+l},{a,b},{a+l,b}},{{e-l,b},{e,b},{e,b+l}},{{e,d-l},{e,d},{e-l,d}},{{a+l,d},{a,d},{a,d-l}}},kCyan,4);
        }
        zone(x-6,y-6,w+12,h+12,id);
    }
    void tile_grid(const Gallery& v, float x0, float y0, float w, float h, float gap) {
        const auto total = (v.tiles.size()+v.columns-1)/v.columns;
        const auto start = v.first_row();
        for (std::size_t i = start*v.columns; i < std::min(v.tiles.size(),(start+v.rows)*v.columns); ++i) {
            const auto cell = i-start*v.columns;
            if (i == v.selected) continue;
            tile(x0+static_cast<float>(cell%v.columns)*(w+gap),y0+static_cast<float>(cell/v.columns)*(h+gap),w,h,v.tiles[i],false,static_cast<int>(i));
        }
        if (v.selected < v.tiles.size()) {
            const auto cell = v.selected-start*v.columns;
            tile(x0+static_cast<float>(cell%v.columns)*(w+gap),y0+static_cast<float>(cell/v.columns)*(h+gap),w,h,v.tiles[v.selected],true,static_cast<int>(v.selected));
        }
        if (total > v.rows) {
            const float all = static_cast<float>(v.rows)*(h+gap)-gap, n = static_cast<float>(total);
            rect(x0-26,y0,8,all,kNight);
            rect(x0-26,y0+all*static_cast<float>(start)/n,8,all*static_cast<float>(v.rows)/n,kCyan);
        }
    }
    void column() {
        rect(kCut,kTop,W-kCut+2,kFoot-kTop,kPlate,0.97f);
        rect(kCut,kTop,2,kFoot-kTop,kCyan,0.5f);
    }
};

#include "remaster_map_ui.inl"

Painter::Painter() : s_(std::make_unique<State>()) {}
void Painter::set_prompt_layout(pad::PromptLayout layout) { s_->layout=layout; }
void Painter::mods_prompts(bool tools) {
    s_->hints_left({{tools?L"\u2190\u2192":L"\u2191\u2193",L"Elegir"},{L"A",L"Aceptar"},{L"B",L"Volver"}},1028,60);
}
Painter::~Painter() = default;

std::string Painter::font_report() const {
    std::string out;
    for (const auto* family : {&s_->menu_family[0],&s_->menu_family[1],&s_->box_family[0],&s_->box_family[1]}) {
        if (!out.empty()) out += " | ";
        for (const auto c : *family) out += static_cast<char>(c < 128 ? c : L'?');
    }
    return out;
}

std::array<int,2> Painter::begin_area(unsigned window_width, unsigned window_height, float x, float y, float w, float h) {
    auto& s = *s_;
    const float scale = std::min(static_cast<float>(window_width)/W,static_cast<float>(window_height)/H);
    const float left = (static_cast<float>(window_width)-W*scale)/2, top = (static_cast<float>(window_height)-H*scale)/2;
    const auto px = static_cast<int>(std::floor(left+x*scale)), py = static_cast<int>(std::floor(top+y*scale));
    begin(static_cast<unsigned>(std::ceil(w*scale))+1,static_cast<unsigned>(std::ceil(h*scale))+1);
    s.scale = scale;
    s.left = left-static_cast<float>(px);
    s.top = top-static_cast<float>(py);
    s.g->ResetTransform();
    s.g->TranslateTransform(s.left,s.top);
    s.g->ScaleTransform(scale,scale);
    return {px,py};
}

void Painter::begin(unsigned width, unsigned height) {
    auto& s = *s_;
    width = std::max(width,16u);
    height = std::max(height,16u);
    if (s.width != width || s.height != height || !s.bitmap) {
        s.g.reset();
        s.bitmap.reset();
        s.width = width;
        s.height = height;
        s.pixels.assign(static_cast<std::size_t>(width)*height,0);
        s.bitmap = std::make_unique<G::Bitmap>(static_cast<INT>(width),static_cast<INT>(height),static_cast<INT>(width*4),
                                               PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(s.pixels.data()));
        s.g = std::make_unique<G::Graphics>(s.bitmap.get());
        s.out = {width,height,static_cast<std::size_t>(width)*4,std::vector<std::uint8_t>(static_cast<std::size_t>(width)*height*4)};
    } else {
        std::fill(s.pixels.begin(),s.pixels.end(),0u);
    }
    s.scale = std::min(static_cast<float>(width)/W,static_cast<float>(height)/H);
    s.left = (static_cast<float>(width)-W*s.scale)/2;
    s.top = (static_cast<float>(height)-H*s.scale)/2;
    s.g->ResetTransform();
    s.g->TranslateTransform(s.left,s.top);
    s.g->ScaleTransform(s.scale,s.scale);
    s.g->SetSmoothingMode(G::SmoothingModeAntiAlias);
    s.g->SetPixelOffsetMode(G::PixelOffsetModeHalf);
    s.g->SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
    s.g->SetTextRenderingHint(G::TextRenderingHintAntiAlias);
    s.zones.clear();
    s.zone_scale = 1;
    s.zone_x = s.zone_y = 0;
}

const Image& Painter::finish() {
    auto& s = *s_;
    s.g->Flush(G::FlushIntentionSync);
    static const auto inverse = [] {
        std::array<std::uint32_t,256> t{};
        for (std::uint32_t a = 1; a < 256; ++a) t[a] = (255u*65536u+a/2)/a;
        return t;
    }();
    const auto straight_rgba = [](std::uint32_t p) {
        const auto a = p >> 24;
        std::uint32_t v = 0;
        if (a == 255) v = (p&0xff00ff00u) | ((p >> 16)&0xffu) | ((p&0xffu) << 16);
        else if (a) {
            const auto k = inverse[a];
            const auto un = [k](std::uint32_t c) { return std::min(255u,(c*k+32768u) >> 16); };
            v = un((p >> 16)&0xffu) | (un((p >> 8)&0xffu) << 8) | (un(p&0xffu) << 16) | (a << 24);
        }
        return v;
    };

    // Each output pixel is overwritten, including fully transparent ones.
    // Most menu and HUD quads are opaque art, flat tints or untouched pixels.
    // Keep GDI+ on its owning thread and avoid an extra full-frame clear.
    auto* out = s.out.rgba.data();
    const auto* src = s.pixels.data();
    const auto count = s.pixels.size();
    std::size_t i = 0;
#if defined(_M_X64) || defined(__SSE2__)
    for (; i+4 <= count; i += 4) {
        __m128i quad;
        std::memcpy(&quad,src+i,sizeof(quad));
        const auto opaque = _mm_cmpeq_epi8(quad,_mm_set1_epi8(-1));
        if ((_mm_movemask_epi8(opaque)&0x8888) == 0x8888) {
            // Swap B and R in all four BGRA pixels, preserving green and alpha.
            const auto diff = _mm_and_si128(_mm_xor_si128(quad,_mm_srli_epi32(quad,16)),_mm_set1_epi32(255));
            quad = _mm_xor_si128(quad,_mm_or_si128(diff,_mm_slli_epi32(diff,16)));
        } else if (_mm_movemask_epi8(_mm_cmpeq_epi32(quad,_mm_shuffle_epi32(quad,0))) == 0xffff) {
            quad = _mm_set1_epi32(static_cast<int>(straight_rgba(src[i])));
        } else {
            for (std::size_t j = i; j < i+4; ++j) {
                const auto v = straight_rgba(src[j]);
                std::memcpy(out+4*j,&v,4);
            }
            continue;
        }
        std::memcpy(out+4*i,&quad,sizeof(quad));
    }
#endif
    for (; i < count; ++i) {
        const auto v = straight_rgba(src[i]);
        std::memcpy(out+4*i,&v,4);
    }

    // Opt-in validation against the original scalar output, without a second image.
    static const bool verify = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"USMPROJECT_VERIFY_UI_PIXELS",value,2) == 1 && value[0] == L'1';
    }();
    if (verify) {
        for (std::size_t j = 0; j < count; ++j) {
            const auto expected = straight_rgba(src[j]);
            if (std::memcmp(out+4*j,&expected,4) != 0)
                throw std::runtime_error("Remaster pixel conversion mismatch at pixel "+std::to_string(j));
        }
    }
    return s.out;
}

const std::vector<Zone>& Painter::zones() const { return s_->zones; }

void Painter::backdrop(const Image& image, std::uint32_t tint, bool contain) {
    auto& s = *s_;
    const auto saved = s.g->Save();
    s.g->ResetTransform();
    const G::RectF all(0,0,static_cast<float>(s.width),static_cast<float>(s.height));
    s.image(image,all,!contain,0.5f);
    if (contain && image.width && image.height) {
        // The page's sides sink into the shade around it instead of ending in a line.
        const float page = all.Height*static_cast<float>(image.width)/static_cast<float>(image.height);
        const float left = (all.Width-page)/2, deep = page*0.14f;
        if (left > 1) {
            const G::Color shade(208,5,8,16), clear(0,5,8,16);
            const G::LinearGradientBrush first(G::PointF(left-1,0),G::PointF(left+deep,0),shade,clear);
            s.g->FillRectangle(&first,G::RectF(left,0,deep-1,all.Height));
            const G::LinearGradientBrush last(G::PointF(left+page-deep,0),G::PointF(left+page+1,0),clear,shade);
            s.g->FillRectangle(&last,G::RectF(left+page-deep+1,0,deep-1,all.Height));
        }
    }
    if (tint >> 24) {
        const G::SolidBrush brush(G::Color{static_cast<G::ARGB>(tint)});
        s.g->FillRectangle(&brush,all);
    }
    s.g->Restore(saved);
}

void Painter::tint(std::uint32_t argb) { s_->whole(argb&0xffffffu,static_cast<float>(argb >> 24)/255); }

// Keep the GDI+ premultiplied backing store intact. Never replace the
// vector behind s.bitmap, and never cache text, selection, or live city frames.
void Painter::menu_skyline(const Image& image, Skyline& background) {
    auto& s = *s_;
    if (background.width == s.width && background.height == s.height && background.pixels.size() == s.pixels.size()) {
        std::copy(background.pixels.begin(),background.pixels.end(),s.pixels.begin());
        return;
    }
    tint(0xff0b1330u);
    backdrop(image,0x900b1330u);
    s.g->Flush(G::FlushIntentionSync);
    background.pixels = s.pixels;
    background.width = s.width;
    background.height = s.height;
}

void Painter::picture(const Image& image, float left, float top, float width, float height) {
    auto& s = *s_;
    const auto saved = s.g->Save();
    s.g->ResetTransform();
    const auto source = State::bitmap_of(image);
    s.g->DrawImage(source.get(),G::RectF(left,top,width,height));
    s.g->Restore(saved);
}

void Painter::minimap(const Image& map, const Image& marks, std::array<float,2> spread, const std::vector<MiniPin>& pins,
                      bool map_changed, bool marks_changed, bool left) {
    auto& s = *s_;
    // Move the entire plate, keeping the compass and terrain facing the same way.
    const State::Anchor small(s,left ? 0.0f : W,H,kUi);
    constexpr float inset = kMapX+30, y = kMapY+32, w = 260, h = 186, k = 26;
    const float x = left ? inset : W-inset-w;
    const Points p{{x,y},{x+w-k,y+8},{x+w,y+h-14},{x+10,y+h}};
    const auto outline = State::polygon(p);
    const auto compose = [&](G::Bitmap* terrain, G::Bitmap* compass) {
        s.stroke(*outline,kBlack,14,0.9f);
        s.fill(p,0x10305E);
        {
            const CostSpan cost("hud_map_base");
            s.image_in(map,*outline,{x,y,w,h},false,nullptr,terrain);
        }
        s.stroke(*outline,kCyan,3.5f);
        s.lines({{{x+w-k-40,y-4},{x+w-k+6,y-2},{x+w-k+10,y+40}},{{x-4,y+h-34},{x,y+h+12},{x+48,y+h+10}}},kCyan,4,0.8f);
        const CostSpan cost("hud_compass");
        s.image(marks,{x-w*spread[0],y-h*spread[1],w*(1+2*spread[0]),h*(1+2*spread[1])},false,0.3f,1,compass);
    };
    // Pixels behind the markers are still drawn every time in exactly
    // the original order. Only the conversion of the input layers is cached.
    auto* terrain = State::map_source(s.terrain,map,map_changed);
    auto* compass = State::map_source(s.compass,marks,marks_changed);
    static const bool verify = [] {
        wchar_t v[2]{};
        return GetEnvironmentVariableW(L"USMPROJECT_VERIFY_MAP_CARD",v,2) == 1 && v[0] == L'1';
    }();
    if (verify) {
        s.g->Flush(G::FlushIntentionSync);
        auto start = s.pixels;
        compose(terrain,compass);
        s.g->Flush(G::FlushIntentionSync);
        // Keep the storage address backing the GDI+ target stable.
        std::swap_ranges(start.begin(),start.end(),s.pixels.begin());
        compose(nullptr,nullptr);
        s.g->Flush(G::FlushIntentionSync);
        if (s.pixels != start) throw std::runtime_error("Minimap card differs from uncached GDI+ output");
        static unsigned matched = 0;
        if (++matched == 1 || matched%100 == 0) std::printf("MINIMAP_CARD_MATCH pass=%u\n",matched);
    } else compose(terrain,compass);
    const CostSpan pins_cost("hud_pins");
    for (const auto& mark : pins) {  // the furthest first
        const float px = x+w*mark.x, py = y+h*mark.y, foot = y+h*mark.foot;
        const bool hero = mark.pin == Pin::Hero || mark.pin == Pin::Venom;
        if (foot > py+4) s.lines({{{px,py},{px,foot}}},kBlack,5,0.8f), s.lines({{{px,py},{px,foot}}},kPaper,2);
        if (mark.ring_alpha > 0) s.ring(px,py,22*mark.ring,mark.color,4,mark.ring_alpha);
        draw_pin(s,mark.pin,px,py,hero ? 40.0f : mark.pin == Pin::Dot ? 28.0f : 38.0f,mark.angle,mark.color);
    }
}

void Painter::health(const Health& v, bool boss) { s_->health(v,boss); }

void Painter::hud(const Hud& v, bool draw_chase) {
    auto& s = *s_;
    if (v.hero) s.health(*v.hero,false);
    if (v.boss) s.health(*v.boss,true);
    const float right_y = std::max(v.boss || v.room_for_boss ? 236.0f : 100.0f,v.retail_above);
    if (v.chase && draw_chase) {
        const State::Anchor layout(s,W/2,0,kUi);
        constexpr float start = W/2-268, finish = W/2+206;
        constexpr float target_x = finish+82, radius = 34;
        const float reveal = std::clamp(v.chase->reveal,0.0f,1.0f);
        const float y = 76.0f-(1.0f-reveal)*122.0f;
        const float progress = std::clamp(v.chase->progress,0.0f,1.0f);
        const float runner_x = start+(finish-start)*progress;
        const auto runner_color = v.chase->hero == Theme::Venom ? kViolet : kCyan;
        constexpr auto target_color = kOrange;

        s.ramp_x(start-62,y-44,target_x-start+124,88,
                 {{0,kDeep,0},{0.12f,kDeep,0.91f},{0.88f,kDeep,0.91f},{1,kDeep,0}});
        const float track_end = v.chase->unknown_quarry ? target_x-16 : target_x;
        s.rect(start,y-5,track_end-start,10,0x080E20);
        s.rect(start,y-5,track_end-start,2,0x3B536D);
        s.rect(start,y-3,runner_x-start,6,runner_color);
        for (int step=1; step<=7; ++step) {
            const float tick = start+(finish-start)*static_cast<float>(step)/8.0f;
            s.rect(tick,y+8,2,step == 4 ? 8.0f : 5.0f,kIce,0.42f);
        }

        const auto medallion = [&](float cx, const Image* portrait, std::uint32_t color, Sign fallback,
                                   std::optional<State::Portrait>& cached) {
            s.circle(cx,y+3,radius+6,kBlack,0.8f);
            s.circle(cx,y,radius+3,0x0B1527);
            s.circle(cx,y,radius-2,0x253A50);
            if (portrait && portrait->width && portrait->height && !portrait->rgba.empty()) {
                const float width = static_cast<float>(portrait->width);
                const float height = static_cast<float>(portrait->height);
                const float scale = (radius*2-4)/std::min(width,height);
                G::GraphicsPath aperture;
                aperture.AddEllipse(cx-radius+2,y-radius+2,2*radius-4,2*radius-4);
                s.image_in(*portrait,aperture,{cx-width*scale/2,y-height*scale/2,width*scale,height*scale},false,&cached);
            } else {
                s.sign(fallback,cx,y,0.64f);
            }
            s.ring(cx,y,radius,color,3.5f);
            s.ring(cx,y,radius-4,kIce,1.0f,0.35f);
        };
        if (v.chase->unknown_quarry) {
            // CHASE_METER_QUESTION has a free-standing comic mark. Draw it
            // at HUD resolution, independent of the portrait cache and font.
            const auto saved = s.g->Save();
            s.g->TranslateTransform(target_x,y);
            s.g->RotateTransform(10.0f);
            G::GraphicsPath mark;
            parse_path(mark,L"M-26 -24 Q-16 -36 1 -36 Q25 -36 25 -17 Q25 -7 12 1 "
                             L"8 4 Q5 6 5 12 L-10 12 Q-12 1 -3 -5 L4 -11 "
                             L"Q9 -15 6 -19 Q0 -25 -14 -13 z M-10 20 L5 20 5 35 -10 35 z");
            s.stroke(mark,kIce,12.0f);
            s.stroke(mark,kBlack,7.0f);
            const G::SolidBrush yellow(rgb(kYellow));
            s.g->FillPath(&yellow,&mark);
            s.g->Restore(saved);
        } else {
            medallion(target_x,v.chase->target_portrait,target_color,Sign::Goal,s.chase_target);
        }
        medallion(runner_x,v.chase->hero_portrait,runner_color,Sign::Info,s.chase_hero);
    } else if (!v.chase && v.track) {
        const State::Anchor small(s,W/2,0,kUi);
        constexpr float x = 690, w = 540, y = 74;
        s.ramp_x(x-40,y-44,w+80,92,{{0,kDeep,0},{0.1f,kDeep,0.82f},{0.9f,kDeep,0.82f},{1,kDeep,0}});
        s.rect(x,y-3,w,6,0x060B1E);
        const std::uint32_t mine = v.track->theme == Theme::Venom ? kViolet : kCyan;
        const float at = std::clamp(v.track->hero,0.0f,1.0f), other = std::clamp(v.track->rival,0.0f,1.0f);
        s.rect(x,y-3,w*at,6,mine);
        const float fx = x+w;
        s.stroke(*State::polygon({{fx,y-14},{fx+14,y},{fx,y+14},{fx-14,y}}),kOrange,4);
        const auto pin = [&](float t, std::uint32_t c, bool below, const Image* portrait,
                             std::optional<State::Portrait>& cache) {
            const float px = x+w*t;
            if (!portrait || !portrait->width || !portrait->height) {
                s.fill({{px,y+(below ? 4.f : -4.f)},{px+9,y+(below ? 18.f : -18.f)},{px-9,y+(below ? 18.f : -18.f)}},c);
                return;
            }
            constexpr float radius = 22;
            const float py = y+(below ? 23.f : -23.f);
            G::GraphicsPath aperture;
            aperture.AddEllipse(px-radius,py-radius,2*radius,2*radius);
            s.circle(px,py,radius+3,0x0B1527);
            s.image_in(*portrait,aperture,{px-radius,py-radius,2*radius,2*radius},false,&cache);
            s.ring(px,py,radius,c,3.f);
        };
        if (v.track->rival >= 0) pin(other,kOrange,true,v.track->rival_portrait,s.chase_target);
        pin(at,mine,false,v.track->hero_portrait,s.chase_hero);
    }
    if (!v.timer.empty()) {
        const State::Anchor small(s,W/2,0,kUi);
        const float w = s.text_width(v.timer,54,600,true)+90, y = v.track || v.chase ? 138.0f : 26.0f;
        s.ramp_x(W/2-w/2,y,w,78,{{0,kDeep,0.3f},{0.2f,kDeep,0.88f},{0.8f,kDeep,0.88f},{1,kDeep,0.3f}});
        s.rect(W/2-w/2+20,y+76,w-40,3,kOrange);
        s.text(W/2,y+57,v.timer,54,{kIce,600,At::Middle,true});
    }
    if (!v.score.empty() || v.alert >= 0) {
        const State::Anchor small(s,W/2,0,kUi);
        const float y = (v.track || v.chase ? 138.0f : 26.0f)+(v.timer.empty() ? 0.0f : 100.0f);
        const float w = std::max(v.score.empty() ? 0.0f : s.text_width(v.score,54,600,true)+90,v.alert >= 0 ? 340.0f : 0.0f);
        s.ramp_x(W/2-w/2,y,w,78,{{0,kDeep,0.3f},{0.2f,kDeep,0.88f},{0.8f,kDeep,0.88f},{1,kDeep,0.3f}});
        if (!v.score.empty()) s.text(W/2,y+57,v.score,54,{kIce,600,At::Middle,true});
        for (int i = 0; i < 5 && v.alert >= 0; ++i)
            s.rect(W/2-145+static_cast<float>(i)*60,y+82,50,8,i < v.alert ? kOrange : 0x060B1E);
    }
    if (v.objective) {
        const State::Anchor small(s,W,0,kUi);
        const auto& n = *v.objective;
        constexpr float w = 620;
        const float x = W-w-40-v.edge_inset/kUi;
        float size = 34;
        auto rows = s.wrap(n.body,size,w-170);
        while (rows.size() > (size > 28 ? 3u : 6u) && size > 25) rows = s.wrap(n.body,size -= 1,w-170);
        const float step = std::round(size*1.3f), y = right_y;
        const float h = 26+step*static_cast<float>(rows.size())+(n.extra.empty() ? 0.0f : 40.0f);
        s.heading(x+8,y,n.title,32,w-18);
        s.ramp_x(x,y+24,w-14,h,{{0,kDeep,0.82f},{0.3f,kDeep,0.92f},{1,kBlue,0.94f}});
        s.sign(n.sign,x+50,y+24+h/2,0.7f);
        for (std::size_t i = 0; i < rows.size(); ++i)
            s.draw_line(x+104,y+32+size+static_cast<float>(i)*step,rows[i],size,{kIce});
        if (!n.extra.empty()) s.text(x+104,y+62+step*static_cast<float>(rows.size()),n.extra,28,{kPale});
        s.edge(x+w-6,y+18,h+12);
    }
    if (!v.subtitle.empty()) {
        const State::Anchor small(s,W/2,H,kPage);
        const float space = v.map_space > 0 ? W/2+(v.map_space-W/2)/kPage-100 : W;
        auto rows = s.wrap(v.subtitle,36,std::min(1300.0f,space-130));
        const float h = 28+46*static_cast<float>(rows.size()), y = 1010-h;
        float w = 0;
        for (const auto& row : rows) w = std::max(w,s.line_width(row,36,500,true));
        const float shift = std::max(0.0f,W/2+w/2-space);
        const float middle = W/2+(v.map_left ? shift : -shift);
        s.ramp_x(middle-w/2-90,y,w+180,h,{{0,kDeep,0},{0.12f,kDeep,0.84f},{0.88f,kDeep,0.84f},{1,kDeep,0}});
        for (std::size_t i = 0; i < rows.size(); ++i)
            s.draw_line(middle,y+46+46*static_cast<float>(i),rows[i],36,{kIce,500,At::Middle});
    }
}

void Painter::fps(const std::vector<std::wstring>& lines) {
    float y=26;
    for (const auto& text : lines) {
        s_->text(W-24,y,text,20,{0x9CF0A0,600,At::Right,false,1,true,kBlack,5});
        y+=25;
    }
}

void Painter::photo_hud(const PhotoHud& v) {
    auto& s = *s_;
    const auto accent = v.theme == Theme::Venom ? kViolet : kCyan;
    const auto banner = v.theme == Theme::Venom ? 0x4B2A8Fu : kBarRed;
    {
        const State::Anchor layout(s,56,46,kUi);
        s.chosen(56,46,470,68,banner);
        s.dots(64,47,449,64,11,2.1f,kDeep,0.45f);
        s.rect(56,46,5,68,accent);
        s.sign(Sign::Picture,92,80,0.65f);
        s.text(130,96,v.title,s.fit(v.title,42,372,700,false),{kPaper,700,At::Left,false});
    }
    const State::Anchor layout(s,56,H-38,kUi);
    constexpr float x = 56, y = 802, w = 1200, h = 154;
    s.ramp_x(x,y,w,h,{{0,kDeep,0.94f},{0.64f,kBlue,0.88f},{1,kDeep,0.62f}});
    s.dots(x+10,y+70,w-20,h-72,12,1.8f,accent,0.18f);
    s.rect(x,y,w,2,accent,0.85f);
    s.rect(x,y,4,66,accent);
    s.text(x+26,y+50,v.pose,s.fit(v.pose,39,430,700,false),{kPaper,700,At::Left,false});
    if (v.position) {
        s.rect(x+480,y+34,180,6,kLine);
        s.rect(x+480,y+34,180 * *v.position,6,accent);
        const auto value = std::to_wstring(static_cast<int>(std::lround(*v.position*100)))+L"%";
        s.text(x+678,y+46,value,28,{kIce,600,At::Left,false});
    }
    s.text(x+w-25,y+48,v.status,s.fit(v.status,31,395,600,false),
           {v.failed ? kOrange : accent,600,At::Right,false});
    s.text(x+26,y+96,v.framing,s.fit(v.framing,30,w-52,500,false),{kIce,500,At::Left,false});
    s.text(x+26,y+133,v.pose_controls,s.fit(v.pose_controls,30,w-52,500,false),{kIce,500,At::Left,false});
    s.hints_left(v.actions,1002,x+14);
}

void Painter::title(const Menu& v) {
    auto& s = *s_;
    s.ramp_y(-s.left/s.scale,520,W+2*s.left/s.scale,H-520+s.top/s.scale+2,{{0,kDeep,0},{1,kDeep,0.72f}});
    const State::Anchor small(s,60,H/2,kPage);
    Ink ink{kPaper,700,At::Left,false,1,false,kBlack,8};
    s.text(114,216,v.small_title,54,{kPaper,500,At::Left,false,1,false,kBlack,6});
    s.text(108,338,v.title,132,ink);
    s.rect(112,890,5,62,kCyan);
    if (s.layout!=pad::PromptLayout::Keyboard) {
        s.button(163,919,L"START",23);
        s.text(208,936,v.prompt,46,{kPaper,700,At::Left,false,1,false,kBlack,5});
    } else s.text(140,936,v.prompt,46,{kPaper,700,At::Left,false,1,false,kBlack,5});
}

void Painter::menu(const Menu& v) {
    auto& s = *s_;
    s.ramp_x(-s.left/s.scale-1,-s.top/s.scale-1,1000+s.left/s.scale,H+2*s.top/s.scale+2,{{0,kDeep,0.86f},{0.55f,kDeep,0.5f},{1,kDeep,0}});
    std::optional<State::Anchor> part(std::in_place,s,60,40,kUi);
    float y = 330;
    if (v.wordmark) {
        s.text(98,140,v.small_title,34,{kPaper,500,At::Left,false,1,false});
        s.text(94,214,v.title,84,{kPaper,700,At::Left,false,1,false});
        y = 300;
    } else {
        s.rect(94,76,5,54,kCyan);
        s.text(122,124,v.title,60,{kPaper,700,At::Left,false,1,false});
        y = 236;
    }
    const std::uint32_t lit = v.theme == Theme::Venom ? kViolet : kRed;
    const float step = std::min(74.0f,640.0f/static_cast<float>(std::max<std::size_t>(1,v.rows.size())));
    s.rect(94,y-10,3,step*static_cast<float>(v.rows.size())+6,kCyan,0.5f);
    float wide = 0;
    for (const auto& row : v.rows) wide = std::max(wide,s.text_width(row.label,40,600,false));
    const float w = std::max(560.0f,wide+100);
    for (std::size_t i = 0; i < v.rows.size(); ++i) {
        const auto& row = v.rows[i];
        const float ry = y+static_cast<float>(i)*step;
        const bool on = i == v.selected;
        if (on) {
            s.with_gradient(94,0,94+w,0,{{0,lit,1},{0.7f,lit,0.94f},{1,lit,0.7f}},[&](const G::Brush& b) {
                const Points p{{94,ry-6},{94+w-20,ry-6},{94+w,ry+14},{94+w,ry+54},{94,ry+54}};
                s.g->FillPolygon(&b,p.data(),static_cast<INT>(p.size()));
            });
            s.rect(94,ry-6,6,60,kCyan);
        }
        s.text(128,ry+38,row.label,40,{!row.enabled ? kMuted : on ? 0xFFFFFFu : kPaper,on ? 700 : 500,At::Left,false,1,false});
        if (!row.value.empty()) s.text(94+w-30,ry+38,row.value,34,{kSoft,500,At::Right,false,1,false});
        if (row.enabled) s.zone(94,ry-6,w,60,row.id);
    }
    float below = y+step*static_cast<float>(v.rows.size())+(v.rows.size() > 7 ? 40.0f : 58.0f);
    if (!v.status.empty()) {
        s.text(128,below,v.status,30,{kCyan,700,At::Left,false,1,false});
        s.text(128,below+38,v.status_extra,28,{kSoft,500,At::Left,false,1,false});
    }
    part.reset();  // one at a time: each restores the painter it found
    part.emplace(s,W-20,H-60,kUi);
    if (v.card) s.box(1260,770,620,v.card->title,v.card->body,{},v.card->sign,32,false);
    part.reset();
    part.emplace(s,60,H-30,kUi);
    if (!v.notice.empty()) s.text(128,948,v.notice,30,{kGold,600,At::Left,false,1,false});
    s.hints_left(v.hints);
}

#include "mods_painter.inl" // MODS: shared drawing primitives
namespace {
template<class Surface>
void option_comparison(Surface& s,float x,float y,const OptionComparison& comparison) {
    const auto card = [&](std::size_t i,const wchar_t* label,const OptionSample& sample) {
        const float top = y+static_cast<float>(i)*212;
        s.rect(x,top,520,198,kDeep);
        s.text(x+14,top+30,ui::tr(label),22,{kSoft,600,At::Left,false,1,false});
        s.text(x+506,top+30,sample.value,23,{i ? kCyan : kPaper,700,At::Right,false,1,false});
        s.image(*comparison.captures[i],{x+10,top+42,500,144},!comparison.keep_edges,0.5f);
        s.frame(x+10,top+42,500,144,i ? kCyan : kLine,1.2f);
    };
    card(0,comparison.changed ? L"Antes" : L"Referencia",comparison.before);
    card(1,comparison.changed ? L"Después" : L"Actual",comparison.after);
}
} // namespace
void Painter::options(const Options& v) {
    // The same page as the menu it opens from: the dark side, the cyan rule and
    // the lit bar over the chosen row; only the columns are its own.
    auto& s = *s_;
    s.page();
    const State::Anchor small(s,W/2,H/2,kPage);
    s.page_title(v.title);
    const std::uint32_t lit = v.theme == Theme::Venom ? kViolet : kRed;
    constexpr float y0 = 294, X = 514, AN = 776, step = 72, bar = 58;
    constexpr float categories_y = 224;
    s.rect(94,categories_y-10,3,step*static_cast<float>(v.categories.size())+4,kCyan,0.5f);
    for (std::size_t i = 0; i < v.categories.size(); ++i) {
        const float y = categories_y+static_cast<float>(i)*step;
        const bool on = i == v.category;
        if (on) s.chosen(94,y-6,360,bar,v.choosing_category ? lit : kStrip);
        s.sign(v.categories[i].sign,124,y+22,0.42f,on ? kPaper : kCyan,3,false);
        s.text(157,y+36,v.categories[i].label,s.fit(ui::tr(v.categories[i].label),34,264,on ? 700 : 500,false,23),
               {on ? 0xFFFFFFu : kPaper,on ? 700 : 500,At::Left,false,1,false});
        s.zone(94,y-6,360,bar,2000+static_cast<int>(i));
    }
    s.text(X+4,178,v.heading,33,{kPaper,700,At::Left,false,1,false});
    if (v.sections.size() > 1) {
        const float width = AN/static_cast<float>(v.sections.size());
        for (std::size_t i=0;i<v.sections.size();++i) {
            const float left = X+static_cast<float>(i)*width;
            const bool active = i == v.section;
            const auto name = ui::tr(v.sections[i].name);
            s.rect(left,200,width-5,47,active ? kStrip : kDeep,active ? 1.0f : 0.72f);
            if (active) s.rect(left,244,width-5,3,kCyan);
            s.word(left+(width-5)/2,231,name,s.fit(name,25,width-17,600,false,17),
                   {active ? kCyan : kSoft,600,At::Middle,false,1,false});
            s.zone(left,200,width-5,47,kOptionSectionZone+static_cast<int>(i));
        }
    } else s.rule(X,243,AN);
    const auto end = std::min(v.rows.size(),v.first+v.visible);
    const bool keys = std::any_of(v.rows.begin()+v.first,v.rows.begin()+end,[](const Row& r) { return r.kind == Row::Kind::Keys; });
    constexpr std::array<float,3> key_x{X+400,X+550,X+700};
    if (keys)
        for (std::size_t c = 0; c < 3; ++c) s.text(key_x[c],274,v.column_titles[c],22,{kSoft,600,At::Middle,false,1,false});
    for (std::size_t i = v.first; i < end; ++i) {
        const auto& row = v.rows[i];
        const float y = y0-6+static_cast<float>(i-v.first)*step, cy = y+bar/2;
        const bool on = i == v.selected;
        if (on) s.chosen(X,y,AN,bar,v.choosing_category || !row.enabled ? kStrip : lit);
        else s.rect(X,y+bar+6,AN,1.2f,kLine,0.3f);
        const auto ink = [&](std::uint32_t c, At at) { return Ink{!row.enabled ? kMuted : c,on ? 700 : 500,at,false,1,false}; };
        const bool has_value = row.kind != Row::Kind::Command;
        const float room = row.kind == Row::Kind::Keys ? 290.0f : row.kind == Row::Kind::Slider ? 330.0f : has_value ? 400.0f : AN-110;
        const float size = s.fit(row.label,36,room,on ? 700 : 500,true,24);
        s.text(X+28,cy+size*0.36f,row.label,size,ink(on ? 0xFFFFFFu : kPaper,At::Left));
        const std::uint32_t value = on ? 0xFFFFFFu : kSoft;
        switch (row.kind) {
        case Row::Kind::Slider: {
            constexpr float sx = X+AN-400, sw = kTrack;
            s.rect(sx,cy-4,sw,8,kNight,on ? 0.55f : 0.9f);
            s.rect(sx,cy-4,sw*row.level,8,on ? 0xFFFFFFu : kCyan);
            s.rect(sx+sw*row.level-4,cy-14,8,28,kPaper);
            s.text(sx+sw+92,cy+12,row.value,34,ink(value,At::Right));
            break;
        }
        case Row::Kind::Value: {
            constexpr float cx = X+AN-190;
            const float vs = s.fit(row.value,34,240,on ? 700 : 500,true,22);
            s.text(cx,cy+vs*0.37f,row.value,vs,ink(value,At::Middle));
            if (on) s.lines({{{cx-134,cy-12},{cx-145,cy},{cx-134,cy+12}},{{cx+134,cy-12},{cx+145,cy},{cx+134,cy+12}}},kPaper,4);
            break;
        }
        case Row::Kind::Keys:
            for (std::size_t c = 0; c < 3; ++c) {
                const bool pick = on && static_cast<int>(c) == v.column;
                if (pick) s.rect(key_x[c]-72,y+5,144,bar-10,kNight,0.45f);
                if (pick) s.frame(key_x[c]-72,y+5,144,bar-10,kPaper,2.5f);
                if (row.keys[c].empty() || row.keys[c] == L"-") s.text(key_x[c],cy+11,L"\u2013",34,ink(kMuted,At::Middle));
                else {
                    float r = 18;
                    while (r > 11 && s.key_width(row.keys[c],r) > 134) r -= 1;
                    s.button(key_x[c],cy,row.keys[c],r,true);
                }
            }
            break;
        case Row::Kind::Command:
            s.lines({{{X+AN-44,cy-12},{X+AN-32,cy},{X+AN-44,cy+12}}},value,4);
            break;
        }
        s.zone(X,y,AN,bar,row.id);
        if (!v.choosing_category && row.enabled && row.kind == Row::Kind::Slider)
            s.zone(X+AN-400-kTrackPast,y,kTrack+2*kTrackPast,bar,kSliderZone+row.id);
    }
    constexpr float DX = 1330, DW = 520;
    s.rect(1309,152,1,784,kCyan,0.25f);
    if (!v.help_title.empty()) {
        const auto title = ui::tr(v.help_title);
        s.word(DX,178,title,s.fit(title,30,DW,700,false,20),{kPaper,700,At::Left,false,1,false});
        float bottom = 232;
        if (v.comparison && v.comparison->captures[0] && v.comparison->captures[1]) {
            option_comparison(s,DX,213,*v.comparison);
            s.rule(DX,638,DW);
            bottom = 674;
        }
        for (const auto& line : s.wrap(v.help,27,DW-12,500,false)) {
            s.draw_line(DX,bottom,line,27,{kPaper,500,At::Left,false,1,false});
            bottom += 35;
        }
        for (const auto& line : s.wrap(v.action,24,DW-12,600,false)) {
            s.draw_line(DX,bottom+13,line,24,{kCyan,600,At::Left,false,1,false});
            bottom += 31;
        }
    }
    if (!v.notice.empty()) s.text(X+8,956,v.notice,27,{kGold,600,At::Left,false,1,false});
    s.hints_left(v.hints);
}

void Painter::saves(const Saves& v) {
    auto& s = *s_;
    s.page();
    const State::Anchor small(s,W/2,H/2,kPage);
    s.page_title(v.title);
    s.text(98,190,v.heading,32,{kCyan,700,At::Left,false,1,false});
    s.rule(94,208,1010);
    for (std::size_t i = 0; i < v.slots.size(); ++i) {
        const auto& slot = v.slots[i];
        constexpr float x = 94, w = 1010, h = 164;
        const float y = 236+static_cast<float>(i)*186;
        const bool on = i == v.selected;
        if (on) s.chosen(x,y,w,h,kRed);
        else s.ramp_x(x,y,w,h,{{0,kDeep,0.8f},{1,kDeep,0.35f}});
        const std::uint32_t name = on ? 0xFFFFFFu : kPaper, more = on ? 0xFFD9D5u : kSoft;
        s.sign(Sign::Save,x+86,y+h/2,1.15f,on ? 0xFFFFFFu : kSoft,4,false);
        if (slot.used) {
            s.text(x+176,y+64,slot.name,42,{name,700,At::Left,false,1,false});
            s.text(x+176,y+108,slot.detail,31,{more,500,At::Left,false,1,false});
            s.text(x+w-34,y+64,slot.date,31,{more,500,At::Right,false,1,false});
            if (slot.progress >= 0) {
                s.rect(x+176,y+130,w-210,7,kNight);
                s.rect(x+176,y+130,(w-210)*std::min(1.0f,slot.progress),7,on ? 0xFFFFFFu : kCyan);
            }
        } else s.text(x+176,y+96,slot.name,36,{on ? 0xFFFFFFu : kMuted,500,At::Left,false,1,false});
        s.zone(x,y,w,h,static_cast<int>(i));
    }
    if (!v.help.empty()) s.box(1220,224,640,v.help_title,v.help,v.action,Sign::Save,32,false);
    s.hints_left(v.hints);
}

void Painter::letters(const Letters& v) {
    auto& s = *s_;
    s.ramp_x(-s.left/s.scale-1,-s.top/s.scale-1,1240+s.left/s.scale,H+2*s.top/s.scale+2,{{0,kDeep,0.9f},{0.6f,kDeep,0.6f},{1,kDeep,0}});
    const State::Anchor small(s,60,H/2,kPage);
    s.rect(94,76,5,54,kCyan);
    s.text(122,124,v.title,60,{kPaper,700,At::Left,false,1,false});
    for (std::size_t i = 0; i < 8; ++i) {
        const float x = 98+static_cast<float>(i)*112, y = 430;
        const bool on = i == v.cursor;
        if (on) s.rect(x,y,100,130,kRed), s.rect(x,y+124,100,6,kCyan);
        else s.rect(x,y,100,130,kDeep,0.8f);
        const std::wstring letter = i < v.name.size() && v.name[i] != L' ' ? std::wstring(1,v.name[i]) : L"_";
        s.text(x+50,y+94,letter,84,{on ? 0xFFFFFFu : kPaper,on ? 700 : 500,At::Middle,false,1,false});
        if (on) s.lines({{{x+36,y-18},{x+50,y-32},{x+64,y-18}},{{x+36,y+148},{x+50,y+162},{x+64,y+148}}},kPaper,5);
    }
    if (!v.notice.empty()) s.text(98,676,v.notice,32,{kGold,600,At::Left,false,1,false});
    s.hints_left(v.hints);
}

void Painter::gallery(const Gallery& v) {
    auto& s = *s_;
    if (v.form == Gallery::Form::Suits) {
        s.wardrobe(v);
        return;
    }
    const std::uint32_t glow = v.theme == Theme::Venom ? 0x33195C : 0x0F4254;
    s.whole(kNight,0.84f);
    if (!v.track_names.empty()) { // collector index, independent of progression
        s.grid(0,State::kCut);
        s.column();
        for (std::size_t i=0;i<v.track_names.size();++i) {
            const float y=132+static_cast<float>(i)*71;
            const bool selected=i==v.selected;
            s.rect(64,y,1156,63,selected?kBarRed:0x10283Cu);
            s.rect(64,y,6,63,selected?kPaper:0x306888u);
            const std::wstring number=(i<9?L"0":L"")+std::to_wstring(i+1);
            s.text(105,y+43,number,30,{selected?kPaper:kCyan,700,At::Left,false,1,false});
            s.text(215,y+44,v.track_names[i],34,{kPaper,600,At::Left,false,1,false});
            s.zone(64,y,1156,63,static_cast<int>(i));
        }
        if (v.big) s.image(*v.big,{State::kCut,State::kTop,W-State::kCut,184},true,0.5f); // MODS: poster
        s.plate(State::kTop+184,v.name);
        s.text(State::kCut+44,State::kTop+356,v.badge,30,{kCyan,700,At::Left,false,1,false});
        const auto lines=s.wrap(v.info,32,W-State::kCut-88,500,false);
        for (std::size_t i=0;i<lines.size();++i)
            s.draw_line(State::kCut+44,State::kTop+432+45*static_cast<float>(i),lines[i],32,{kSoft,500,At::Left,false,1,false});
        if (!v.notice.empty()) s.text(64,State::kFoot-28,v.notice,30,{kGold,600,At::Left,false,1,false});
        s.tabs(v.tabs,v.tab,v.hints,v.counter,v.theme,v.previous_key,v.next_key);
        return;
    }
    if (v.form == Gallery::Form::Portrait) {
        s.ramp_y(-2,State::kTop,State::kCut+2,State::kFoot-State::kTop,{{0,kNight,0.55f},{0.55f,glow,0.75f},{1,kNight,0.95f}});
        s.dots(0,560,State::kCut,452,20,6,kCyan,0.12f);
        s.grid(0,State::kCut);
        if (v.big && !v.big_locked) s.image(*v.big,{0,State::kTop,State::kCut,State::kFoot-State::kTop},true,0.5f);
        else if (v.big_locked) s.text(State::kCut/2,740,L"?",560,{0x1D4A5E,700,At::Middle,false,1,false});
    } else if (v.form == Gallery::Form::Wide) {
        s.grid(0,State::kCut);
        if (v.big && !v.big_locked) {
            const G::RectF at(66,164,1158,788);
            s.image(*v.big,at,false);
        } else s.text(State::kCut/2,740,L"?",560,{0x1D4A5E,700,At::Middle,false,1,false});
    } else {
        s.grid(0,State::kCut);
        s.tile_grid(v,66,State::kTop+26,96,134,14);
    }
    s.column();
    float info_y = State::kTop+600;
    if (v.form == Gallery::Form::Covers) {
        constexpr float cx = State::kCut+(W-State::kCut)/2;
        s.rect(cx-209,State::kTop+30,418,634,kPaper);
        if (v.big && !v.big_locked) s.image(*v.big,{cx-203,State::kTop+36,406,622},true,0.5f);
        else { s.rect(cx-203,State::kTop+36,406,622,0x0B1624); s.text(cx,State::kTop+410,L"?",200,{0x4C6C86,700,At::Middle,false,1,false}); }
        s.plate(State::kTop+696,v.name);
        info_y = State::kTop+840;
    } else if (v.rows * v.columns >= 20) {
        s.tile_grid(v,State::kCut+54,State::kTop+32,98,98,14);
        s.plate(State::kTop+492,v.name);
        info_y = State::kTop+640;
    } else {
        s.tile_grid(v,State::kCut+54,State::kTop+32,164,116,18);
        s.plate(State::kTop+60+static_cast<float>(v.rows)*134,v.name);
        info_y = State::kTop+208+static_cast<float>(v.rows)*134;
    }
    if (!v.badge.empty()) {
        const float bw = s.text_width(v.badge,28,700,false)+40;
        const bool worn = v.selected < v.tiles.size() && v.tiles[v.selected].equipped;
        s.rect(State::kCut+44,info_y-34,bw,46,worn ? kGold : kCyan);
        s.text(State::kCut+44+bw/2,info_y-1,v.badge,28,{kNight,700,At::Middle,false,1,false});
        info_y += 62;
    }
    for (const auto& fact : v.facts) {
        const auto label = openusm::ui::tr(fact.label);
        s.text(State::kCut+44,info_y,label+L":",30,{kSoft,500,At::Left,false,1,false});
        const float lw = s.text_width(label+L":  ",30,500,false);
        s.text(State::kCut+44+lw,info_y,fact.value,s.fit(fact.value,30,W-State::kCut-88-lw,700,false),{kPaper,700,At::Left,false,1,false});
        info_y += 44;
    }
    const auto rows = s.wrap(v.info,29,W-State::kCut-88,500,false);
    for (std::size_t i = 0; i < rows.size(); ++i)
        s.draw_line(State::kCut+44,info_y+8+38*static_cast<float>(i),rows[i],29,{kSoft,500,At::Left,false,1,false});
    if (!v.notice.empty()) s.text(48,State::kFoot-26,v.notice,30,{kGold,600,At::Left,false,1,false});
    s.tabs(v.tabs,v.tab,v.hints,v.counter,v.theme,v.previous_key,v.next_key);
}

void Painter::goals(const Goals& v) {
    auto& s = *s_;
    s.whole(kNight,0.86f);
    s.grid(0,W);
    const bool log = v.goals.empty();
    if (!v.current.empty() && !log) {
        s.rect(66,State::kTop+34,1158,150,kRed);
        s.rect(66,State::kTop+34,8,150,kCyan);
        s.text(104,State::kTop+82,v.current_title,28,{0xFFD9D5,700,At::Left,false,1,false});
        s.text(104,State::kTop+142,v.current,s.fit(v.current,50,1080,700,false,26),{kPaper,700,At::Left,false,1,false});
    }
    for (std::size_t i = 0; i < v.goals.size(); ++i) {
        const auto& goal = v.goals[i];
        const float y = State::kTop+(v.current.empty() ? 34.0f : 212.0f)+static_cast<float>(i)*156;
        s.rect(66,y,1158,138,0x0E1C2E,0.94f);
        s.frame(66,y,1158,138,0x24506A,1.5f);
        s.text(104,y+58,goal.label,s.fit(goal.label,38,780,700,false),{kPaper,700,At::Left,false,1,false});
        if (!goal.note.empty()) s.text(104,y+92,goal.note,28,{kSoft,500,At::Left,false,1,false});
        s.rect(104,y+110,820,10,kNight);
        s.rect(104,y+110,820*std::clamp(goal.progress,0.0f,1.0f),10,kGold);
        s.text(1186,y+88,goal.value,56,{kPaper,700,At::Right,false,1,false});
    }
    s.column();
    s.text(State::kCut+44,State::kTop+62,v.side_title,32,{kCyan,700,At::Left,false,1,false});
    float y = State::kTop+92;
    s.rule(State::kCut+44,y-10,W-State::kCut-88);
    const float left = log ? 66.0f : State::kCut+30, wide = log ? 1158.0f : W-State::kCut-60, size = log ? 36.0f : 31.0f;
    if (log) {
        const auto rows = s.wrap(v.current,31,W-State::kCut-100,500,false);
        for (std::size_t i = 0; i < rows.size(); ++i)
            s.draw_line(State::kCut+44,y+40+40*static_cast<float>(i),rows[i],31,{kPaper,500,At::Left,false,1,false});
        y = State::kTop+34;
    }
    for (const auto& message : v.messages) {
        const auto rows = s.wrap(message,size,wide-70,500,false);
        const float step = std::round(size*1.24f), h = 46+step*static_cast<float>(rows.size());
        if (y+h > H-110) break;
        s.rect(left,y,wide,h,0x0E1826);
        s.rect(left,y,6,h,0x3B568C);
        for (std::size_t i = 0; i < rows.size(); ++i)
            s.draw_line(left+30,y+19+size+step*static_cast<float>(i),rows[i],size,{kSoft,500,At::Left,false,1,false});
        y += h+16;
    }
    s.tabs(v.tabs,v.tab,v.hints,{},Theme::Spider,v.previous_key,v.next_key);
}

void Painter::credits(const std::vector<CreditLine>& all, const std::vector<Hint>& hints) {
    auto& s = *s_;
    s.whole(0x050912,0.82f);
    s.threads(0.35f);
    for (const auto& line : all) {
        if (line.y < -60 || line.y > H+60) continue;
        const float edge = std::min({1.0f,(line.y-20)/120,(H-90-line.y)/120});
        if (edge <= 0) continue;
        s.text(W/2,line.y,line.text,(line.heading ? 44.0f : 36.0f)*line.scale,
               {line.heading ? kOrange : kIce,line.heading ? 600 : 500,At::Middle,line.heading,edge});
    }
    s.hints_right(hints);
}

void Painter::legal(const std::wstring& t) {
    auto& s = *s_;
    s.whole(0x05080F,1);
    const auto rows = s.wrap(t,32,1300,500,false);
    const float y = H/2-24*static_cast<float>(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        s.draw_line(W/2,y+48*static_cast<float>(i)+30,rows[i],32,{kPaper,500,At::Middle,false,1,false});
}

void Painter::loading(const std::wstring& title, const std::wstring& name, float seconds) {
    auto& s = *s_;
    s.ramp_y(-s.left/s.scale-1,860,W+2*s.left/s.scale+2,H-860+s.top/s.scale+2,{{0,kDeep,0},{0.45f,kDeep,0.8f},{1,kDeep,0.94f}});
    if (!name.empty()) s.text(96,990,name,54,{kPaper,700,At::Left,false,1,false,kBlack,6});
    s.text(W-96,990,title,38,{kIce,600,At::Right});
    // Indeterminate: the game does not report its load progress.
    constexpr float x = 96, w = W-192;
    s.rect(x,1022,w,6,0x24406E);
    const float t = std::fmod(seconds*0.55f,1.3f)-0.3f, a = std::clamp(t,0.0f,1.0f), b = std::clamp(t+0.3f,0.0f,1.0f);
    s.rect(x+w*a,1022,w*(b-a),6,kOrange);
}

void Painter::dialog(const Dialog& v) { s_->dialog(v); }
void Painter::tip(const Tip& v) { s_->tip(v); }

std::array<float,4> Painter::area(const Dialog& v) {
    const auto a = s_->ask_layout(v);
    constexpr float past = 34;
    const auto at = [](float t, float middle) { return middle+(t-middle)*kUi; };
    return {at(a.x,W/2)-past,at(a.y-70,H/2)-past,a.w*kUi+2*past,(a.h+70)*kUi+2*past};
}
std::array<float,4> Painter::area(const Tip& v) {
    const auto t = s_->tip_layout(v);
    constexpr float past = 14, foot = State::kTipFoot;
    return {W/2-t.w*kPage/2-past,foot-t.h*kPage-past,t.w*kPage+2*past,t.h*kPage+2*past};
}

}  // namespace openusm::remaster
