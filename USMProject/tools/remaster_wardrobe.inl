// Inside Painter::State. The suit page is a two-panel comic spread. The
// turntable worker composites the moving hero over the left panel only.
    struct SuitInk { std::uint32_t light, mid, dark; };
    static SuitInk suit_ink(const Tile& item) {
        using Style = Tile::Style;
        if (item.locked) return {0x436281,0x203752,0x0D182A};
        switch (item.style) {
        case Style::Arachnoman: return {0xFFF59E,0xF5AA22,0xB94612};
        case Style::Peter:      return {0xFFE9AA,0xFF8646,0x913449};
        case Style::Hood:       return {0xDDF5FF,0x5CB7EA,0x264290};
        case Style::Classic:    return {0xFFB279,0xF23542,0x891434};
        case Style::Black:      return {0xE6D2FF,0x9663DE,0x3C227C};
        case Style::Wrestling:  return {0xC7FEFF,0x19ACC1,0x16487A};
        case Style::Venom:      return {0xE3BBFF,0x8942CD,0x41186C};
        case Style::Emblem:     return {0xE5F7FF,0x7387E7,0x332680};
        default:                return {0xA0F8F4,0x288F98,0x114358};
        }
    }

    // Keep mod-supplied names on one line, even at the minimum type size.
    void suit_text(float x, float y, std::wstring t, float size, float min_size,
                   float room, std::uint32_t color, bool slant = false) {
        const float measured = word_width(t,size,700,false);
        if (measured > room) size = std::max(min_size,size*room/measured);
        if (word_width(t,size,700,false) > room) {
            t.resize(std::min<std::size_t>(t.size(),96));
            while (!t.empty() && word_width(t+L"\u2026",size,700,false) > room) t.pop_back();
            t += L"\u2026";
        }
        const auto save = g->Save();
        g->TranslateTransform(x,y);
        if (slant) {
            G::Matrix shear;
            shear.Shear(-0.115f,0);
            g->MultiplyTransform(&shear);
            word(3,5,t,size,{kBlack,700,At::Left,false,1,false});
        }
        word(0,0,t,size,{color,700,At::Left,false,1,false});
        g->Restore(save);
    }

    void suit_backdrop(SuitInk ink, bool venom) {
        // The city stays out of the model silhouette. Dots and converging
        // strokes stop at the gutter rather than running across the menu.
        const auto save = g->Save();
        const Points cover{{-1,kTop},{782,kTop},{698,kFoot},{-1,kFoot}};
        g->SetClip(polygon(cover).get(),G::CombineModeIntersect);
        ramp_y(-1,kTop,965,kFoot-kTop,{{0,ink.dark,1},{0.42f,ink.mid,1},{1,ink.dark,1}});
        dots(0,kTop,962,412,15,5.3f,kBlack,0.22f,1);
        dots(0,629,962,384,14,5.6f,kBlack,0.32f);
        constexpr float cx=380, cy=508;
        circle(cx,cy,333,ink.light,0.24f);
        ring(cx,cy,345,ink.light,3,0.58f);
        // A hand-inked web in the Spider-Man panels. The Venom panels
        // replace the web with curling, tapered symbiote strokes.
        if (!venom) {
            G::GraphicsPath web;
            constexpr int spokes = 15;
            for (int i=0;i<spokes;++i) {
                const float a = kTau*static_cast<float>(i)/spokes-0.54f, b = a+kTau/spokes;
                const auto pt = [&](float t,float r) { return G::PointF(cx+r*std::cos(t),cy+r*std::sin(t)); };
                web.StartFigure();
                web.AddLine(pt(a,65),pt(a,830));
                for (float r : {87.f,141.f,213.f,303.f,417.f,553.f,712.f}) {
                    web.StartFigure();
                    web.AddBezier(pt(a,r),pt(a+0.12f,r*0.89f),pt(b-0.12f,r*0.89f),pt(b,r));
                }
            }
            stroke(web,ink.dark,3,0.56f);
        } else {
            for (int i=0;i<7;++i) {
                const auto step=g->Save();
                g->TranslateTransform(cx,cy);
                g->RotateTransform(static_cast<float>(i)*360/7);
                G::GraphicsPath curl;
                curl.AddBezier(-245,-690,-386,-385,15,-470,49,-318);
                curl.AddBezier(49,-318,78,-199,-128,-214,-42,-293);
                curl.AddBezier(-42,-293,-86,-205,78,-228,16,-319);
                curl.AddBezier(16,-319,-59,-431,-451,-289,-364,-684);
                curl.CloseFigure();
                G::SolidBrush brush(rgb(ink.dark,0.62f));
                g->FillPath(&brush,&curl);
                g->Restore(step);
            }
        }
        for (unsigned i=0;i<92;++i) {
            const float a = kTau*static_cast<float>(i)/92;
            const auto point=[&](float angle,float r){ return G::PointF(cx+std::cos(angle)*r,cy+std::sin(angle)*r); };
            const float end = 241.0f+static_cast<float>((i*73)%211), spread = i%5 == 0 ? 0.036f : 0.012f;
            fill({point(a-spread,800),point(a,end),point(a+spread,800)},i%3 ? ink.light : kBlack,i%3 ? 0.36f : 0.24f);
        }
        // Three offset swipes ground the feet without pinning them to the
        // floor while a costume's preview animation plays.
        if (venom) g->TranslateTransform(0,-95);
        fill({{-22,974},{276,888},{774,883},{952,854},{720,931},{174,948}},kBlack,0.64f);
        fill({{77,989},{427,923},{747,921},{630,955}},kBlack,0.77f);
        fill({{126,921},{315,881},{647,886},{396,897}},kBlack,0.9f);
        g->Restore(save);
        fill({{782,kTop},{799,kTop},{715,kFoot},{698,kFoot}},kBlack);
        fill({{783,kTop},{792,kTop},{708,kFoot},{699,kFoot}},kPaper);
    }

    void suit_lock(float x,float y,float k,std::uint32_t color) {
        const auto saved=g->Save();
        g->TranslateTransform(x,y);
        g->ScaleTransform(k,k);
        svg(L"M-15 -6V-17Q-15 -32 0 -32Q15 -32 15 -17V-6",color,7);
        rect(-24,-7,48,36,color);
        circle(0,6,5,kNight);
        rect(-2.4f,6,4.8f,13,kNight);
        g->Restore(saved);
    }

    void suit_requirements(const Gallery& v) {
        const float x=60, w=613, row=78;
        const float h=110+row*static_cast<float>(v.requirements.size());
        const float panel_top=535-h/2;
        fill({{x-8,panel_top+8},{x+w+14,panel_top+8},{x+w+5,panel_top+h+14},{x-18,panel_top+h+14}},kBlack);
        rect(x,panel_top,w,h,kPlate);
        frame(x,panel_top,w,h,kPaper,4);
        fill({{x-16,panel_top-5},{x+w+18,panel_top-18},{x+w-2,panel_top+73},{x-30,panel_top+84}},kBlack);
        suit_lock(x+36,panel_top+34,0.77f,kGold);
        suit_text(x+86,panel_top+53,ui::tr(L"REQUISITOS"),44,30,w-110,kPaper,true);
        float y=panel_top+109;
        for (const auto& goal : v.requirements) {
            const bool done=goal.value>=goal.target;
            const auto color=done ? kGold : kCyan;
            const auto count=std::to_wstring(goal.value)+L" / "+std::to_wstring(goal.target);
            if (done) lines({{{x+26,y+17},{x+37,y+27},{x+55,y+6}}},kGold,5);
            else ring(x+39,y+17,10,kMuted,3);
            suit_text(x+78,y+27,ui::tr(goal.label),33,22,w-274,kPaper);
            text(x+w-32,y+27,count,31,{color,700,At::Right,false,1,false});
            rect(x+78,y+46,w-110,6,0x34465D);
            rect(x+78,y+46,(w-110)*static_cast<float>(goal.value)/static_cast<float>(goal.target),6,color);
            y+=row;
        }
    }

    static constexpr std::uint32_t kModInk = 0xB8F65B;
    void suit_tile(const Gallery& v,std::size_t i,float x,float y,float w,float h) {
        const auto& tile = v.tiles[i];
        const auto ink=suit_ink(tile);
        const bool selected = i==v.selected;
        const auto cut=[&](float pad) {
            return Points{{x+12-pad,y-pad},{x+w+pad,y-pad},{x+w-12+pad,y+h+pad},{x-pad,y+h+pad}};
        };
        if (selected) fill(cut(8),kCyan);
        fill(cut(3),selected ? kBlack : tile.equipped ? kGold : 0x45536D);
        const auto saved=g->Save();
        g->SetClip(polygon(cut(0)).get(),G::CombineModeIntersect);
        const float strip=h<150 ? 34.f : 40.f;
        const float art=h-strip;
        ramp_x(x,y,w,art,{{0,ink.dark,1},{0.68f,ink.mid,1},{1,ink.light,tile.locked?0.55f:1.f}});
        dots(x,y,w,art,12,4,kBlack,0.28f);
        if (tile.locked) {
            suit_lock(x+w/2,y+art/2,1,selected ? kCyan : 0x91A6BD);
        } else if (tile.image) {
            image(*tile.image,{x,y,w,art},true,0.18f);
        } else sign(Sign::Suit,x+w/2,y+art/2,1,kPaper,3,false);
        if (tile.mod) {
            fill({{x,y},{x+81,y},{x+72,y+35},{x,y+35}},kModInk);
            word(x+43,y+26,L"MOD",24,{kBlack,700,At::Middle,false,1,false});
        }
        if (tile.equipped) worn_mark(x+w-16,y+art-4);
        rect(x,y+art,w,strip+1,selected ? kCyan : kBlack);
        const auto tint=selected ? kBlack : tile.equipped ? kGold : tile.locked ? kMuted : kPaper;
        const auto label=tile.style==Tile::Style::Hood ? ui::tr(L"Con capucha") : tile.label;
        suit_text(x+12,y+h-strip*0.27f,label,strip*0.65f,18,w-33,tint);
        g->Restore(saved);
        zone(x+2,y-4,w-4,h+8,static_cast<int>(i));
    }

    // Only enabled additions have selectable tiles. Replacements apply
    // automatically and never get counted as extra slots.
    void suit_mod_summary(const Gallery& v,float x,float summary_width) {
        const auto& m=v.suit_mods;
        if (m.safe_mode) {
            text(x,854,L"Mods desactivados",27,{kSoft,600,At::Left,false,1,false});
            return;
        }
        const auto installed=m.enabled+m.disabled+m.errors+m.replacements;
        if (!installed) return;
        const auto field=[](const wchar_t* label,std::size_t value) {
            return ui::tr(label)+L"  "+std::to_wstring(value);
        };
        std::wstring stats=field(L"Trajes añadidos",m.enabled);
        if (m.replacements) stats+=L"     /     "+field(L"Reemplazos activos",m.replacements);
        if (m.disabled) stats+=L"     /     "+field(L"Desactivados",m.disabled);
        if (m.errors) stats+=L"     /     "+field(L"Con errores",m.errors);
        const auto title=ui::tr(L"Mods de trajes")+L"  "+std::to_wstring(installed);
        const float lw=word_width(title,28,700,false);
        suit_text(x,854,title,28,23,lw+3,kModInk);
        rect(x+lw+21,832,2,26,0x54657A);
        suit_text(x+lw+44,854,stats,26,20,summary_width-lw-44,m.errors ? kGold : kSoft);
    }

    void wardrobe(const Gallery& v) {
        if (v.selected>=v.tiles.size()) return;
        const auto& tile=v.tiles[v.selected];
        const bool venom=v.theme==Theme::Venom;
        const auto ink=suit_ink(tile);
        whole(kBlack,1);
        ramp_y(0,kTop,W,kFoot-kTop,{{0,venom ? 0x211A37u : 0x16263Bu,1},{1,kNight,1}});
        dots(1000,kTop,920,220,14,4,0x01050F,0.46f,1);
        suit_backdrop(ink,venom);
        if (tile.locked) suit_requirements(v);
        else if (v.big) image(*v.big,{28,160,678,770},false);

        // One line for the selection. Everything between it and the action
        // strip belongs to the grid, including when only two rows are needed.
        constexpr float x=832, grid_width=1028, gap=22, y=221;
        const auto hero=venom ? L"VENOM" : L"SPIDER-MAN";
        const float tag=text_width(hero,28,700,false)+44;
        fill({{x+10,139},{x+tag+10,139},{x+tag,184},{x,184}},venom ? 0xC0A2FF : kCyan);
        text(x+tag/2+5,171,hero,28,{kBlack,700,At::Middle,false,1,false});
        auto title=v.name;
        for (auto& c : title) c=static_cast<wchar_t>(c>=0xE0 && c<=0xFE && c!=0xF7 ? c-0x20 : std::towupper(static_cast<wint_t>(c)));
        const float title_x=x+tag+34;
        const auto badge=(tile.mod ? std::wstring(L"MOD  /  ") : std::wstring{})+ui::tr(v.badge);
        const auto bw=word_width(badge,26,700,false);
        suit_text(title_x,180,title,52,28,x+grid_width-title_x-bw-32,kPaper,true);
        word(x+grid_width,171,badge,26,{tile.equipped ? kGold : tile.mod ? kModInk : kSoft,700,At::Right,false,1,false});

        const auto first=v.first_row()*v.columns;
        const auto total=(v.tiles.size()+v.columns-1)/v.columns;
        const auto& mods=v.suit_mods;
        const bool summary=mods.safe_mode || mods.enabled || mods.replacements || mods.disabled || mods.errors;
        const float track=(summary ? 800.f : 843.f)-y;
        const float tile_height=(track+gap)/static_cast<float>(std::min(total,v.rows))-gap;
        const float w=(grid_width+gap)/static_cast<float>(v.columns)-gap;
        for (auto i=first;i<std::min(v.tiles.size(),first+v.rows*v.columns);++i) {
            const auto row=(i-first)/v.columns, col=(i-first)%v.columns;
            suit_tile(v,i,x+static_cast<float>(col)*(w+gap),y+static_cast<float>(row)*(tile_height+gap),w,tile_height);
        }
        if (total>v.rows) {
            const float step=track/static_cast<float>(total);
            rect(x+grid_width+25,y,6,track,0x364258);
            rect(x+grid_width+25,y+step*static_cast<float>(v.first_row()),6,step*static_cast<float>(v.rows),kCyan);
        }
        if (summary) suit_mod_summary(v,x,grid_width);
        rect(x,875,grid_width,2,0x364258);
        if (!v.notice.empty() && !tile.equipped) {
            suit_text(x,946,v.notice,31,23,grid_width-310,kGold);
        } else if (!v.worn_name.empty() && !tile.equipped) {
            const auto& worn=v.tiles[v.worn_index];
            rect(x,901,125,72,suit_ink(worn).mid);
            if (worn.image) image(*worn.image,{x,901,125,72},true);
            frame(x,901,125,72,kGold,2);
            const auto caption=ui::tr(L"EQUIPADO")+(worn.mod ? L"  /  MOD" : L"");
            suit_text(x+147,924,caption,23,19,grid_width-455,kGold);
            suit_text(x+147,965,v.worn_name,33,22,grid_width-455,kPaper);
            zone(x,894,grid_width-310,86,kWornSuitZone);
        } else if (tile.equipped) {
            const auto available=std::count_if(v.tiles.begin(),v.tiles.end(),[](const auto& t){ return !t.locked; });
            text(x,941,L"Trajes disponibles",30,{kSoft,600,At::Left,false,1,false});
            text(x+grid_width,941,std::to_wstring(available)+L" / "+std::to_wstring(v.tiles.size()),30,{kPaper,700,At::Right,false,1,false});
            rect(x,962,grid_width,6,0x364258);
            rect(x,962,grid_width*static_cast<float>(available)/static_cast<float>(v.tiles.size()),6,kCyan);
        }
        if (!v.wear.key.empty()) {
            const float wear_left=x+grid_width-277;
            fill({{wear_left+15,901},{x+grid_width,901},{x+grid_width-15,973},{wear_left,973}},kCyan);
            const auto& key=v.wear.key;
            const float kw=key_width(key,19), size=fit(v.wear.label,32,233-kw,700,false);
            const float start=wear_left+(277-kw-text_width(v.wear.label,size,700,false)-14)/2;
            button(start+kw/2,937,key,19);
            text(start+kw+14,937+size*0.35f,v.wear.label,size,{kBlack,700,At::Left,false,1,false});
            zone(wear_left,901,277,72,kWearSuitZone);
        }
        tabs(v.tabs,v.tab,v.hints,v.counter,v.theme,v.previous_key,v.next_key);
        if (!v.turn.key.empty()) {
            const float turn_left=text_width(v.counter,30,700,false)+108;
            button(turn_left+18,kFoot+36,v.turn.key,18);
            text(turn_left+56,kFoot+46,v.turn.label,30,{kPaper,500,At::Left,false,1,false});
            zone(turn_left-10,kFoot,86+text_width(v.turn.label,30,500,false),H-kFoot,kTurnSuitZone);
        }
    }
