// NATIVE: per-painter atlas. Keep the normal family for missing glyphs.
// Crop each glyph once, bounded to 128x128, even for an 8192px source.
    struct ModsGlyph {
        unsigned x=0,y=0,w=0,h=0;
        std::unique_ptr<G::Bitmap> bitmap;
    };
    std::weak_ptr<const openusm::mods::Bundle> mods_seen;
    std::shared_ptr<const Image> mods_sheet;
    std::map<wchar_t,ModsGlyph> mods_glyphs;
    void mods_choose_font(const std::shared_ptr<const openusm::mods::Bundle>& bundle) {
        mods_glyphs.clear();
        mods_sheet.reset();
        mods_face.reset();
        mods_bytes.reset();
        for (auto e=bundle->library.entries.rbegin();e!=bundle->library.entries.rend();++e) {
            if (!e->applied()) continue;
            for (auto c=e->mod.changes.rbegin();c!=e->mod.changes.rend();++c) {
                if (c->kind!="font" || (!c->pack.empty() && c->pack!="game") ||
                    (c->hash!=openusm::retail_hash("i_upupandaway") &&
                     c->hash!=openusm::retail_hash("remaster"))) continue;
                const auto id=e->mod.id+"/"+c->file;
                if (bundle->remaster_font && openusm::mods::lower(c->file.substr(c->file.size()-4))!=".png") {
                    mods_bytes=bundle->remaster_font;
                    try { mods_face=std::make_unique<openusm::mods::PrivateFace>(mods_bytes); }
                    catch (const std::exception&) { mods_face.reset(); }
                    if (mods_face) return;
                }
                const auto table=bundle->tables.find(id);
                const auto sheet=bundle->images.find(id);
                if (table==bundle->tables.end() || sheet==bundle->images.end()) return;
                mods_sheet=sheet->second;
                std::istringstream lines(table->second);
                std::string line;
                while (std::getline(lines,line)) {
                    std::istringstream row(line);
                    unsigned code=0;
                    ModsGlyph cell;
                    if (!(row>>code>>cell.x>>cell.y>>cell.w>>cell.h) || code<=32 || code>255 ||
                        !cell.w || !cell.h || cell.x>=mods_sheet->width || cell.y>=mods_sheet->height ||
                        cell.w>mods_sheet->width-cell.x || cell.h>mods_sheet->height-cell.y) continue;
                    const char byte=static_cast<char>(code);
                    wchar_t letter=0;
                    if (MultiByteToWideChar(1252,0,&byte,1,&letter,1)==1 && letter!=0xfffd)
                        mods_glyphs.insert_or_assign(letter,std::move(cell));
                }
                return;
            }
        }
    }
    void mods_draw_cell(ModsGlyph& cell,float x,float y,float advance,float size,const Ink& ink,bool small) {
        if (!cell.bitmap) {
            const auto w=std::min(128u,cell.w),h=std::min(128u,cell.h);
            Image crop{w,h,w*4,std::vector<std::uint8_t>(w*h*4)};
            for (unsigned j=0;j<h;++j) for (unsigned i=0;i<w;++i) {
                const auto at=(cell.y+j*cell.h/h)*mods_sheet->row_stride+(cell.x+i*cell.w/w)*4;
                std::memcpy(crop.rgba.data()+j*crop.row_stride+i*4,mods_sheet->rgba.data()+at,4);
            }
            cell.bitmap=bitmap_of(crop);
        }
        const float cap=size*(small?0.54f:0.71f);
        const float w=std::max(0.5f,advance-size*0.06f);
        const float r=static_cast<float>((ink.color>>16)&255u)/255;
        const float gr=static_cast<float>((ink.color>>8)&255u)/255;
        const float b=static_cast<float>(ink.color&255u)/255;
        G::ImageAttributes attr;
        G::ColorMatrix tint={{{r,0,0,0,0},{0,gr,0,0,0},{0,0,b,0,0},{0,0,0,ink.alpha,0},{0,0,0,0,1}}};
        attr.SetColorMatrix(&tint);
        attr.SetWrapMode(G::WrapModeTileFlipXY);
        g->DrawImage(cell.bitmap.get(),G::RectF(x+(advance-w)/2,y-cap,w,cap),0.0f,0.0f,
                     static_cast<float>(std::min(128u,cell.w)),static_cast<float>(std::min(128u,cell.h)),G::UnitPixel,&attr);
    }
    // Only split runs containing replacements. Both width and draw use the same advances.
    bool mods_has_glyph(const std::wstring& t) const {
        return !mods_glyphs.empty() && std::any_of(t.begin(),t.end(),[&](wchar_t c){return mods_glyphs.count(c)>0;});
    }
    float mods_layout(const std::wstring& t,float size,int weight,bool boxes,const Ink* ink=nullptr,float x=0,float y=0) {
        float advance=0;
        for (std::size_t i=0;i<t.size();) {
            const auto glyph=mods_glyphs.find(t[i]);
            std::size_t end=i+1;
            if (glyph==mods_glyphs.end()) {
                while (end<t.size() && !mods_glyphs.count(t[end])) ++end;
                const auto span=t.substr(i,end-i);
                if (ink) word(x+advance,y,span,size,*ink);
                advance+=word_width(span,size,weight,boxes);
            } else {
                G::RectF bounds;
                measure->MeasureString(t.data()+i,1,&font(boxes,size,weight),G::PointF(0,0),format.get(),&bounds);
                const float width_px=std::max(1.0f,bounds.Width);
                if (ink) mods_draw_cell(glyph->second,x+advance,y,width_px,size,*ink,t[i]>=L'a' && t[i]<=L'z');
                advance+=width_px;
            }
            i=end;
        }
        return advance;
    }
