// The city map of the remastered interface (M): its icons and panels, drawn
// with the shared pieces of Painter::State. Included by remaster_ui_win32.cpp.
// NATIVE: the retail panel "zoom_map" is only the model for what it shows.

namespace {

// The five skies of the clock.
struct Sky { std::uint32_t top, low; };
Sky sky_of(float hour, bool rain) {
    if (rain) return {0x33425C,0x6F8096};
    if (hour < 5.0f || hour >= 21.3f) return {0x070B22,0x1B2C5E};
    if (hour < 7.0f) return {0x3A3F7A,0xF08A6A};
    if (hour >= 18.2f) return {0x3B2C6E,0xFF8A3C};
    return {0x1C6FC4,0x9ADCF5};
}

template<class S>
void fill_svg(S& s, const wchar_t* d, std::uint32_t c, float a = 1) {
    G::GraphicsPath path(G::FillModeWinding);
    parse_path(path,d);
    const G::SolidBrush brush(rgb(c,a));
    s.g->FillPath(&brush,&path);
}

// One icon in a box of 100 units around (0, 0): a printed badge whose shape
// and colour tell its kind. A goal of the same kind is hollow.
template<class S>
void draw_badge(S& s, Pin which, std::uint32_t dot = 0xC8C8C8) {
    struct Kind { int shape; std::uint32_t light, dark, ink; bool hollow; };
    // shape: 0 circle, 1 diamond, 2 hexagon, 3 cut square, 4 triangle
    const Kind kind = [&]() -> Kind {
        switch (which) {
        case Pin::Mission: return {1,0xFFD84A,0xF08A00,0x201400,false};
        case Pin::Goal: return {1,0xFFD84A,0xF08A00,0xFFD84A,true};
        case Pin::Race: return {0,0x4FE6F5,0x0B79A8,0x04202E,false};
        case Pin::RaceGoal: return {0,0x4FE6F5,0x0B79A8,0x7CF0FF,true};
        case Pin::Storm: return {0,0xFF9A42,0xD0320C,0xFFF1D6,false};
        case Pin::StormGoal: return {0,0xFF9A42,0xD0320C,0xFFA45A,true};
        case Pin::Combat: return {2,0xA77BFF,0x5220C2,0xFFFFFF,false};
        case Pin::CombatGoal: return {2,0xA77BFF,0x5220C2,0xC0A2FF,true};
        case Pin::Citizen: return {0,0x6BE79B,0x1A8A4C,0x04240F,false};
        case Pin::Enemy: return {2,0xFF5A64,0xA80F22,0xFFFFFF,false};
        case Pin::Boss: return {1,0xFF3347,0x5A0413,0xFFE04D,false};
        case Pin::Hospital: return {3,0xFFFFFF,0xC9D6E8,0xE0283A,false};
        case Pin::Event: return {4,0xFF6A74,0xB51526,0xFFFFFF,false};
        default: return {0,dot,dot,0xFFFFFF,false};
        }
    }();
    if (which == Pin::Hero || which == Pin::Venom) {  // an arrow that points up
        const bool venom = which == Pin::Venom;
        const Points arrow{{0,-42},{30,32},{0,17},{-30,32}};
        const auto outline = S::polygon(arrow);
        s.stroke(*outline,venom ? 0x9A6BFF : kCyan,24,0.22f);
        s.stroke(*outline,kBlack,17);
        s.stroke(*outline,kPaper,8);
        s.with_gradient(0,-42,0,32,{{0,venom ? 0x8A5BFFu : 0xFF4452u,1},{1,venom ? 0x2C1266u : 0xA30D20u,1}},
                        [&](const G::Brush& b) { s.g->FillPath(&b,outline.get()); });
        s.fill({{0,-42},{0,17},{-30,32}},0xFFFFFF,0.22f);
        return;
    }
    if (which == Pin::Dot) {
        s.circle(0,0,27,kBlack);
        s.circle(0,0,21,kPaper);
        s.circle(0,0,17,dot);
        return;
    }
    G::GraphicsPath outline;
    const auto points = [&](std::initializer_list<G::PointF> p) { outline.AddPolygon(p.begin(),static_cast<INT>(p.size())); };
    switch (kind.shape) {
    case 1: points({{0,-41},{41,0},{0,41},{-41,0}}); break;
    case 2: points({{0,-39},{34,-19},{34,19},{0,39},{-34,19},{-34,-19}}); break;
    case 3: points({{-22,-33},{22,-33},{33,-22},{33,22},{22,33},{-22,33},{-33,22},{-33,-22}}); break;
    case 4: points({{0,-38},{39,30},{-39,30}}); break;
    default: outline.AddEllipse(-34.0f,-34.0f,68.0f,68.0f); break;
    }
    s.stroke(outline,kBlack,17,0.92f);
    s.stroke(outline,kind.hollow ? kind.light : kPaper,7);
    s.with_gradient(0,-40,0,40,{{0,kind.hollow ? 0x142C5Cu : kind.light,1},{1,kind.hollow ? kDeep : kind.dark,1}},
                    [&](const G::Brush& b) { s.g->FillPath(&b,&outline); });
    if (!kind.hollow) {  // printed dots and a cut of light
        const auto state = s.g->Save();
        s.g->SetClip(&outline,G::CombineModeIntersect);
        s.dots(-42,0,84,42,8,3.2f,kind.dark,0.55f);
        s.fill({{-45,-45},{16,-45},{-24,45},{-45,45}},0xFFFFFF,0.13f);
        s.g->Restore(state);
    }
    const auto ink = kind.ink;
    switch (which) {
    case Pin::Mission: case Pin::Goal:  // a spider
        s.svg(L"M-5 -6L-17 -13L-19 -23M5 -6L17 -13L19 -23M-6 -1L-23 -4L-27 2M6 -1L23 -4L27 2M-6 5L-20 8L-22 18M6 5L20 8L22 18M-5 10L-11 19L-9 26M5 10L11 19L9 26",ink,3.6f);
        s.g->ScaleTransform(0.8f,1);
        s.circle(0,-10,6.5f,ink);
        s.circle(0,6,11,ink);
        s.g->ScaleTransform(1.25f,1);
        break;
    case Pin::Race: case Pin::RaceGoal:  // a chequered flag
        s.svg(L"M-17 -21V24",ink,4.5f);
        fill_svg(s,L"M-14 -21Q-4 -27 5 -21Q13 -16 22 -21V3Q13 8 5 3Q-4 -3 -14 3z",ink);
        for (const auto& [x,y] : {std::pair{-9.0f,-17.0f},std::pair{7.0f,-13.0f},std::pair{-1.0f,-10.0f},std::pair{15.0f,-9.0f},
                                  std::pair{-9.0f,-5.0f},std::pair{7.0f,-3.0f}})
            s.rect(x-3.5f,y-3.2f,7,6.4f,kind.hollow ? 0x142C5Cu : kind.light);
        break;
    case Pin::Storm: case Pin::StormGoal:  // a flame
        fill_svg(s,L"M2 -28Q20 -10 19 7Q18 25 0 26Q-18 25 -19 7Q-18 -4 -10 -13Q-9 -4 -3 -3Q6 -13 2 -28z",ink);
        fill_svg(s,L"M1 22Q-9 21 -9 12Q-8 6 0 -1Q9 6 9 13Q8 21 1 22z",kind.hollow ? kDeep : 0xE2481A);
        break;
    case Pin::Combat: case Pin::CombatGoal:  // a fist
        for (int i = 0; i < 4; ++i) s.rect(-20+static_cast<float>(i)*10,-18+static_cast<float>(i == 0 || i == 3 ? 3 : 0),8.4f,16,ink);
        fill_svg(s,L"M-20 1H-3Q2 1 2 6Q2 11 -3 11H-9V13H2Q6 11 6 5V1H18.4V10Q17 19 10 21V27H-13V21Q-20 17 -20 9z",ink);
        break;
    case Pin::Citizen:
        s.circle(0,-12,9.5f,ink);
        fill_svg(s,L"M-18 21Q-17 1 0 1Q17 1 18 21z",ink);
        break;
    case Pin::Enemy: {  // a skull
        fill_svg(s,L"M-20 -5Q-20 -25 0 -25Q20 -25 20 -5Q20 5 12 9V20H-12V9Q-20 5 -20 -5z",ink);
        s.circle(-8,-4,5.4f,kind.dark);
        s.circle(8,-4,5.4f,kind.dark);
        s.lines({{{-5,13},{-5,20}},{{0,13},{0,20}},{{5,13},{5,20}}},kind.dark,2.4f);
        break;
    }
    case Pin::Boss:  // a crown
        fill_svg(s,L"M-20 14L-25 -12L-10 1L0 -20L10 1L25 -12L20 14z",ink);
        s.rect(-19,17,38,5,ink);
        break;
    case Pin::Hospital: fill_svg(s,L"M-7 -23H7V-7H23V7H7V23H-7V7H-23V-7H-7z",ink); break;
    case Pin::Event:
        s.fill({{-5,-17},{5,-17},{3,9},{-3,9}},ink);
        s.circle(0,18,4.4f,ink);
        break;
    default: break;
    }
}
// The same, `size` units wide, around (x, y).
template<class S>
void draw_pin(S& s, Pin which, float x, float y, float size, float angle = 0, std::uint32_t dot = 0xC8C8C8) {
    const auto saved = s.g->Save();
    s.g->TranslateTransform(x,y);
    if (angle != 0) s.g->RotateTransform(angle*57.29578f);
    s.g->ScaleTransform(size/100,size/100);
    draw_badge(s,which,dot);
    s.g->Restore(saved);
}

template<class S>
void draw_sun(S& s, float x, float y, float r, std::uint32_t c = 0xFFD84A) {
    s.circle(x,y,r*1.9f,c,0.18f);
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i)*kTau/8, cs = std::cos(a), sn = std::sin(a);
        s.lines({{{x+cs*r*1.35f,y+sn*r*1.35f},{x+cs*r*1.75f,y+sn*r*1.75f}}},c,r*0.22f);
    }
    s.circle(x,y,r,c);
}
template<class S>
void draw_moon(S& s, float x, float y, float r, std::uint32_t c = 0xE8F2FF) {
    G::GraphicsPath disc, bite;
    disc.AddEllipse(x-r,y-r,2*r,2*r);
    bite.AddEllipse(x-r*0.28f,y-r*1.18f,1.85f*r,1.85f*r);
    G::Region lit(&disc);
    lit.Exclude(&bite);
    const auto state = s.g->Save();
    const G::SolidBrush brush(rgb(c));
    s.g->FillRegion(&brush,&lit);
    s.g->Restore(state);
}
// The icon of a mode: cycle, day, sunset, night, rain.
template<class S>
void draw_hour_sign(S& s, int mode, float x, float y, std::uint32_t c) {
    switch (mode) {
    case 1: {
        G::Pen pen(rgb(c),3.4f);
        s.g->DrawArc(&pen,x-13,y-13,26.0f,26.0f,-60.0f,150.0f);
        s.g->DrawArc(&pen,x-13,y-13,26.0f,26.0f,120.0f,150.0f);
        s.fill({{x-1,y+7},{x-1,y+19},{x-10,y+13}},c);
        s.fill({{x+1,y-7},{x+1,y-19},{x+10,y-13}},c);
        break;
    }
    case 2: draw_sun(s,x,y,8.5f,c); break;
    case 3: {
        const auto state = s.g->Save();
        s.g->SetClip(G::RectF(x-22,y-22,44,28),G::CombineModeIntersect);
        draw_sun(s,x,y+4,9,c);
        s.g->Restore(state);
        s.lines({{{x-18,y+9},{x+18,y+9}},{{x-10,y+15},{x+10,y+15}}},c,3);
        break;
    }
    case 4: draw_moon(s,x,y,12,c); break;
    default:
        s.circle(x-7,y-4,7,c);
        s.circle(x+4,y-7,9,c);
        s.circle(x+12,y-2,6,c);
        s.rect(x-8,y-4,21,7.4f,c);
        s.lines({{{x-7,y+8},{x-10,y+15}},{{x+2,y+8},{x-1,y+15}},{{x+11,y+8},{x+8,y+15}}},c,3);
    }
}

}  // namespace

// The page under everything: the veil that lets the icons read over the city,
// a surveyor's grid, the title and the height rail.
void Painter::map(const Map& v) {
    auto& s = *s_;
    s.whole(0x0A1638,0.20f);
    const float x0 = -s.left/s.scale-1, y0 = -s.top/s.scale-1, w = W-2*x0, h = H-2*y0;
    {
        G::GraphicsPath thin;
        for (float x = W/2; x < x0+w; x += 96) for (const float k : {x,W-x}) { thin.StartFigure(); thin.AddLine(k,y0,k,y0+h); }
        for (float y = H/2; y < y0+h; y += 96) for (const float k : {y,H-y}) { thin.StartFigure(); thin.AddLine(x0,k,x0+w,k); }
        G::Pen pen(rgb(0x8FE3FF,0.055f),1.4f);
        s.g->DrawPath(&pen,&thin);
        for (float x = std::fmod(W/2,192.0f); x < W; x += 192)
            for (float y = std::fmod(H/2,192.0f); y < H; y += 192)
                s.lines({{{x-5,y},{x+5,y}},{{x,y-5},{x,y+5}}},0x8FE3FF,1.6f,0.26f);
    }
    s.ramp_y(x0,y0,w,250,{{0,kDeep,0.80f},{0.45f,kDeep,0.42f},{1,kDeep,0}});
    s.ramp_y(x0,y0+h-230,w,230,{{0,kDeep,0},{0.55f,kDeep,0.55f},{1,kDeep,0.90f}});
    s.ramp_x(x0,y0,420,h,{{0,kDeep,0.55f},{1,kDeep,0}});
    s.ramp_x(x0+w-360,y0,360,h,{{0,kDeep,0},{1,kDeep,0.50f}});
    s.dots(x0,H-250,w,250,16,4.2f,0x2E78B8,0.20f);
    s.lines({{{x0+22,y0+80},{x0+22,y0+22},{x0+80,y0+22}},{{x0+w-80,y0+22},{x0+w-22,y0+22},{x0+w-22,y0+80}}},kCyan,3,0.55f);
    s.rect(60,44,10,44,kOrange);
    s.text(84,82,State::fit_text(v.title),46,{kIce,600,At::Left,true});
    // The rail: near at the top, far at the bottom, one mark for each level.
    s.rect(kMapRailX-34,kMapRailTop-74,68,kMapRailFoot-kMapRailTop+148,kDeep,0.62f);
    s.lines({{{kMapRailX-34,kMapRailTop-52},{kMapRailX-34,kMapRailTop-74},{kMapRailX-12,kMapRailTop-74}},
             {{kMapRailX+12,kMapRailFoot+74},{kMapRailX+34,kMapRailFoot+74},{kMapRailX+34,kMapRailFoot+52}}},0x9CD3F5,2.5f,0.8f);
    s.rect(kMapRailX-3,kMapRailTop,6,kMapRailFoot-kMapRailTop,0x2F5F96);
    for (int i = 0; i < 4; ++i) {
        const float y = kMapRailTop+(kMapRailFoot-kMapRailTop)*static_cast<float>(i)/3;
        s.rect(kMapRailX-14,y-2,28,4,kPale);
        s.zone(kMapRailX-34,y-28,68,56,kMapZoneLevel+i+1);
    }
    for (const bool near_ : {true,false}) {
        const float y = near_ ? kMapRailTop-46 : kMapRailFoot+46;
        s.circle(kMapRailX,y,19,0x0A1024);
        s.ring(kMapRailX,y,19,kOrange,2.5f);
        s.rect(kMapRailX-9,y-2,18,4,kIce);
        if (near_) s.rect(kMapRailX-2,y-9,4,18,kIce);
        s.zone(kMapRailX-28,y-26,56,50,near_ ? kMapZoneIn : kMapZoneOut);
    }
}
void Painter::map_hints(const Map& v) { s_->hints_right(v.hints); }

void Painter::map_filters(const Map& v) {
    auto& s = *s_;
    s.zones.clear();
    const auto& a = map_filters_area(v);
    const float x = a[0]+10, w = a[2]-20, y = a[1]+56;
    s.heading(x+8,a[1]+38,v.legend,30,w-20);
    s.panel(x,y,w,a[3]-66,0.88f);
    for (std::size_t i = 0; i < v.filters.size(); ++i) {
        const auto& row = v.filters[i];
        const float ry = y+12+static_cast<float>(i)*kMapRow, middle = ry+kMapRow/2;
        const bool chosen = v.focus && i == v.selected, over = static_cast<int>(i) == v.over;
        if (chosen) {
            s.ramp_x(x+6,ry+2,w-12,kMapRow-4,{{0,kRowLit,0.95f},{1,kStrip,0.45f}});
            s.rect(x+6,ry+2,5,kMapRow-4,kOrange);
        } else if (over) s.ramp_x(x+6,ry+2,w-12,kMapRow-4,{{0,kRowLit,0.55f},{1,kStrip,0.15f}});
        const float seen = row.on ? 1.0f : 0.38f;
        if (row.pin) {
            draw_pin(s,*row.pin,x+44,middle,47);
            if (!row.on) s.circle(x+44,middle,23,kDeep,0.62f);
        } else {  // all: a small stack
            for (int k = 2; k >= 0; --k) {
                const float d = static_cast<float>(k)*6;
                const Points sheet{{x+44,middle-14+d},{x+64,middle-4+d},{x+44,middle+6+d},{x+24,middle-4+d}};
                s.fill(sheet,k ? 0x2F6CA8 : kOrange,seen);
                s.stroke(*State::polygon(sheet),kBlack,2,seen);
            }
        }
        const auto count = row.count >= 0 ? std::to_wstring(row.count) : std::wstring{};
        const float room = w-84-84;
        s.text(x+80,middle+10,row.label,s.fit(row.label,30,room,500,true),{chosen ? kOrange : kIce,chosen ? 600 : 500,At::Left,false,row.on ? 1.0f : 0.5f});
        s.text(x+w-58,middle+9,count,25,{kPale,500,At::Right,false,0.8f*seen});
        if (row.locked) continue;
        // The tick at the end tells whether the kind shows.
        const float bx = x+w-34;
        s.frame(bx-11,middle-11,22,22,row.on ? kOrange : kEdge,2.4f);
        if (row.on) s.lines({{{bx-6,middle},{bx-1,middle+6},{bx+9,middle-9}}},kYellow,3.6f);
        s.zone(x,ry,w,kMapRow,kMapZoneFilter+static_cast<int>(i));
    }
}

void Painter::map_clock(const Map& v) {
    auto& s = *s_;
    s.zones.clear();
    const auto& c = v.clock;
    const float x = kMapClock[0]+10, y = kMapClock[1]+8, w = kMapClock[2]-20, h = kMapClock[3]-16;
    s.panel(x,y,w,h,0.90f);
    // The window: the sun or the moon over the skyline of the hour.
    const float bx = x+16, by = y+16, bw = 214, bh = 118;
    const Points glass{{bx+12,by},{bx+bw,by},{bx+bw-12,by+bh},{bx,by+bh}};
    const auto pane = State::polygon(glass);
    const bool rain = c.mode == 5;
    const auto sky = sky_of(c.hour,rain);
    s.stroke(*pane,kBlack,9);
    s.with_gradient(0,by,0,by+bh,{{0,sky.top,1},{1,sky.low,1}},[&](const G::Brush& b) { s.g->FillPath(&b,pane.get()); });
    const auto state = s.g->Save();
    s.g->SetClip(pane.get(),G::CombineModeIntersect);
    const bool day = c.hour >= 5.5f && c.hour < 20.4f;
    if (!day && !rain)
        for (const auto& [sx,sy] : {std::pair{28.f,24.f},std::pair{60.f,46.f},std::pair{92.f,16.f},std::pair{134.f,40.f},std::pair{170.f,22.f},std::pair{196.f,54.f}})
            s.circle(bx+sx,by+sy,2,0xFFFFFF,0.85f);
    s.dots(bx,by,bw,bh,10,2.6f,sky.top,0.35f);
    const float since = day ? (c.hour-5.5f)/14.9f : std::fmod(c.hour+3.6f,24.0f)/9.1f;
    const float turn = std::clamp(since,0.0f,1.0f), px = bx+22+(bw-44)*turn, py = by+bh-14-78*std::sin(turn*kTau/2);
    G::Pen way(rgb(0xFFFFFF,0.45f),2);
    way.SetDashStyle(G::DashStyleDash);
    s.g->DrawBezier(&way,bx+22,by+bh-14,bx+22+(bw-44)*0.3f,by-2,bx+22+(bw-44)*0.7f,by-2,bx+bw-22,by+bh-14);
    if (day) draw_sun(s,px,py,14);
    else {
        s.circle(px,py,26,0xBFD8FF,0.18f);
        draw_moon(s,px,py,17);
    }
    if (rain)
        for (int i = 0; i < 17; ++i) {
            const float rx = bx+14+static_cast<float>(i)*13, ry = by+20+static_cast<float>(i*37%70);
            s.lines({{{rx,ry},{rx-6,ry+17}}},0xCFE4FF,2.2f,0.75f);
        }
    static constexpr std::array<std::array<float,2>,11> roofs{{{0,22},{20,38},{42,26},{58,52},{76,30},{98,44},{118,62},{136,34},{158,48},{178,28},{198,40}}};
    for (std::size_t i = 0; i < roofs.size(); ++i) {
        const float from = roofs[i][0], to = i+1 < roofs.size() ? roofs[i+1][0] : bw, tall = roofs[i][1]*0.72f;
        s.rect(bx+from,by+bh-tall,to-from,tall+2,0x070C1E);
        if (!day || c.hour > 18.5f || c.hour < 6.8f || rain)
            for (int k = 0; k < 3; ++k)
                if ((i*5+static_cast<std::size_t>(k)*3)%4) s.rect(bx+from+5,by+bh-tall+6+static_cast<float>(k)*9,4,4,0xFFC52E,0.9f);
    }
    s.g->Restore(state);
    s.stroke(*pane,day ? kPaper : 0x9CC4FF,3);
    // The hour.
    const float tx = bx+bw+20;
    const int minutes = static_cast<int>(std::lround(c.hour*60))%1440;
    wchar_t digits[8];
    std::swprintf(digits,std::size(digits),L"%02d:%02d",minutes/60,minutes%60);
    s.text(tx,by+56,digits,62,{kIce,600,At::Left,true});
    s.text(tx+2,by+88,c.phase,s.fit(c.phase,26,w-bw-52,600,true),{kOrange,600});
    if (!c.locked) {
        const float kw = s.key_width(c.advance_key,15);
        if (c.over == kMapZoneAdvance) s.ramp_x(tx-4,by+97,w-bw-40,34,{{0,kRowLit,0.8f},{1,kRowLit,0.1f}});
        s.button(tx+kw/2+2,by+114,c.advance_key,15);
        s.text(tx+kw+14,by+122,L"+1 hora",24,{kPale});
        s.zone(tx-4,by+94,w-bw-40,40,kMapZoneAdvance);
    }
    // The modes.
    const float cy = by+bh+16;
    if (c.locked) {
        s.ramp_x(x+14,cy+10,w-28,54,{{0,kStrip,0.8f},{1,kStrip,0.15f}});
        s.text(x+30,cy+45,c.note,s.fit(c.note,27,w-60,500,true),{kPale});
        return;
    }
    static const std::wstring names[]{L"Ciclo",L"D\u00eda",L"Atardecer",L"Noche",L"Lluvia"};
    const float cw = (w-28)/5;
    for (int i = 0; i < 5; ++i) {
        const float cx = x+14+cw*static_cast<float>(i);
        const bool on = c.mode == i+1, over = c.over == kMapZoneMode+i+1;
        if (on) s.ramp_y(cx+2,cy,cw-4,78,{{0,kRowLit,0.95f},{1,kStrip,0.6f}});
        else s.rect(cx+2,cy,cw-4,78,kRowDark,over ? 1.0f : 0.6f);
        s.frame(cx+2,cy,cw-4,78,on ? kOrange : over ? kPale : kEdge,on ? 2.6f : 1.2f,on || over ? 1.0f : 0.6f);
        draw_hour_sign(s,i+1,cx+cw/2,cy+29,on ? kYellow : kPale);
        s.text(cx+cw/2,cy+68,names[i],s.fit(names[i],21,cw-12,500,true,14),{on ? kOrange : kPale,on ? 600 : 500,At::Middle});
        s.zone(cx,cy,cw,82,kMapZoneMode+i+1);
    }
}

void Painter::map_place(const Map& v) {
    auto& s = *s_;
    const float x = kMapPlace[0], y = kMapPlace[1];
    s.text(x+24,y+26,v.place_label,23,{kPale});
    s.text(x+24,y+76,State::fit_text(v.place),52,{kOrange,600,At::Left,true});
}

void Painter::map_height(const std::wstring& text) {
    auto& s = *s_;
    const float x = kMapHeightMark[2]-10, y = kMapHeightMark[3]/2;
    const Points plate{{8,y-21},{x-20,y-21},{x,y},{x-20,y+21},{8,y+21}};
    s.stroke(*State::polygon(plate),kBlack,8,0.7f);
    s.fill(plate,0x0B1838,0.96f);
    s.stroke(*State::polygon(plate),kOrange,2.6f);
    s.text((x-6)/2+2,y+10,text,28,{kIce,600,At::Middle});
}

std::array<float,2> Painter::map_tip_size(const Map& v) {
    auto& s = *s_;
    return {std::max(s.text_width(v.tip,30,600,true),s.text_width(v.tip_note,23,500,true))+58,v.tip_note.empty() ? 62.0f : 88.0f};
}
void Painter::map_tip(const Map& v) {
    auto& s = *s_;
    const auto size = map_tip_size(v);
    const float w = size[0]-8, h = size[1]-18;
    const Points plate{{14,4},{w+4,4},{w-4,h},{w/2+14,h},{w/2+4,h+12},{w/2-6,h},{6,h}};
    s.stroke(*State::polygon(plate),kBlack,8,0.6f);
    s.fill(plate,kDeep,0.95f);
    s.stroke(*State::polygon(plate),kCyan,2.4f);
    s.rect(18,14,5,h-22,kOrange);
    s.text(34,37,v.tip,30,{kIce,600});
    s.text(34,62,v.tip_note,23,{kPale});
}

void Painter::map_compass(float radius) {
    auto& s = *s_;
    const float r = radius, c = radius+6;
    s.circle(c,c,r,kDeep,0.72f);
    s.ring(c,c,r-2,0x9CD3F5,2.4f,0.85f);
    for (int i = 0; i < 16; ++i) {
        const float a = static_cast<float>(i)*kTau/16, from = r-(i%4 ? 8.0f : 12.0f);
        s.lines({{{c+std::cos(a)*from,c+std::sin(a)*from},{c+std::cos(a)*(r-4),c+std::sin(a)*(r-4)}}},kPale,1.6f,0.8f);
    }
    s.fill({{c,c-r*0.44f},{c+9,c+4},{c-9,c+4}},0xFF4452);
    s.fill({{c,c+r*0.52f},{c+9,c+4},{c-9,c+4}},kPale,0.85f);
    s.text(c,c-r*0.48f,L"N",23,{kIce,600,At::Middle});
}

const Image& Painter::pin(Pin which, unsigned pixels) {
    begin(pixels,pixels);
    auto& s = *s_;
    s.g->ResetTransform();
    const float size = static_cast<float>(s.width);
    s.g->TranslateTransform(size/2,size/2);
    s.g->ScaleTransform(size/112,size/112);  // a margin: the arrow turns and the GPU filters
    draw_badge(s,which);
    return finish();
}
const Image& Painter::pin_ring(unsigned pixels) {
    begin(pixels,pixels);
    auto& s = *s_;
    s.g->ResetTransform();
    const float size = static_cast<float>(s.width);
    s.g->TranslateTransform(size/2,size/2);
    s.g->ScaleTransform(size/112,size/112);
    s.ring(0,0,46,kPaper,9,0.35f);
    s.ring(0,0,46,kPaper,4);
    return finish();
}
