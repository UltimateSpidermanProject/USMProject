// NATIVE: repaint only supplied glyphs. Preserve all metrics and all fallback cells.
HudFont mods_font(HudFont font,const std::string& name) {
    const auto data=openusm::mods::snapshot();
    if (!font.atlas || data->tables.empty()) return font;
    const openusm::mods::Entry* owner=nullptr;
    const auto* change=data->library.lookup("font",openusm::retail_hash(name),"game",&owner);
    if (!change) return font;
    const auto key=owner->mod.id+"/"+change->file;
    auto table=data->tables.find(key);
    auto image=data->images.find(key);
    if (table==data->tables.end() || image==data->images.end()) return font;
    const auto& src=*image->second;
    auto dst=std::make_shared<HudImage>(*font.atlas);
    const auto factor=static_cast<unsigned>(font.atlas_scale);
    std::istringstream lines(table->second);
    std::string line;
    while (std::getline(lines,line)) {
        std::istringstream in(line);
        int code=0;
        unsigned x=0,y=0,w=0,h=0;
        if (!(in>>code>>x>>y>>w>>h) || code<0 || code>255 || !w || !h ||
            x>=src.width || y>=src.height || w>src.width-x || h>src.height-y) continue;
        const auto glyph=font.glyphs.find(static_cast<unsigned char>(code));
        if (glyph==font.glyphs.end()) continue;
        const auto& g=glyph->second;
        const auto dx=static_cast<unsigned>(g.x)*factor, dy=static_cast<unsigned>(g.y)*factor;
        const auto dw=static_cast<unsigned>(g.width)*factor, dh=static_cast<unsigned>(g.height)*factor;
        if (dx>=dst->width || dy>=dst->height || dw>dst->width-dx || dh>dst->height-dy) continue;
        for (unsigned j=0; j<dh; ++j) for (unsigned i=0; i<dw; ++i) {
            const auto from=(y+j*h/dh)*src.row_stride+4*(x+i*w/dw);
            const auto to=(dy+j)*dst->row_stride+4*(dx+i);
            std::memcpy(dst->rgba.data()+to,src.rgba.data()+from,4);
        }
    }
    font.atlas=std::move(dst);
    return font;
}
