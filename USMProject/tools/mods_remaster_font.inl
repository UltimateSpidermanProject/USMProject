// NATIVE: included in Painter::State. Drop all cached measurements together.
    std::shared_ptr<const std::string> mods_bytes;
    std::unique_ptr<openusm::mods::PrivateFace> mods_face;
#include "mods_remaster_atlas.inl"
    void mods_sync_font() {
        const auto bundle=openusm::mods::snapshot();
        if (mods_seen.lock()==bundle) return;
        mods_seen=bundle;
        fonts.clear();
        widths.clear();
        mods_choose_font(bundle);
    }

    // Avoid GetFamily on a cached private GDI+ Font. Draw from the owned
    // family and measure the very same path. Empty paths use retail fallback.
    bool mods_path(G::GraphicsPath& path,const std::wstring& t,float size,G::RectF& bounds) {
        if (!mods_face || t.empty() || t.size()>32768 || !(size>0)) return false;
        G::StringFormat path_format(G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
        return path.AddString(t.c_str(),static_cast<INT>(t.size()),&mods_face->family,
                              G::FontStyleRegular,size,G::PointF(0,0),&path_format)==G::Ok &&
               path.GetPointCount()>0 && path.GetBounds(&bounds)==G::Ok && bounds.Width>0;
    }
    bool mods_measure(const std::wstring& t,float size,G::RectF& bounds) {
        G::GraphicsPath path;
        return mods_path(path,t,size,bounds);
    }
    bool mods_word(float x,float y,const std::wstring& t,float size,const Ink& ink) {
        mods_sync_font();
        if (mods_has_glyph(t)) {
            if (ink.at!=At::Left) x-=word_width(t,size,ink.weight,ink.boxes)*(ink.at==At::Middle?0.5f:1.0f);
            auto align=ink;
            align.at=At::Left;
            mods_layout(t,size,ink.weight,ink.boxes,&align,x,y);
            return true;
        }
        if (!mods_face) return false;
        G::GraphicsPath path;
        G::RectF bounds;
        if (!mods_path(path,t,size,bounds)) return false;
        if (ink.at!=At::Left) x-=bounds.Width*(ink.at==At::Middle?0.5f:1.0f);
        G::Matrix offset;
        offset.Translate(x-bounds.X,y-bounds.Y-bounds.Height);
        if (path.Transform(&offset)!=G::Ok) return false;
        if (ink.glow) stroke(path,ink.color,7,0.16f*ink.alpha);
        if (ink.outline_width>0) stroke(path,ink.outline,ink.outline_width,0.85f*ink.alpha);
        const G::SolidBrush brush(rgb(ink.color,ink.alpha));
        return g->FillPath(&brush,&path)==G::Ok;
    }
