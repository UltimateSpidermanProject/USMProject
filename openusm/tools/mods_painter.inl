// NATIVE: mods page in the same coordinate system as options.
void Painter::mods_rect(float x,float y,float w,float h,std::uint32_t color,bool active) {
    auto& s=*s_;
    if (x==0 && y==0) { s.page(); return; }
    if (active) s.chosen(3*x,2.25f*y,3*w,2.25f*h,kRed);
    else s.rect(3*x,2.25f*y,3*w,2.25f*h,color&0xffffffu,static_cast<float>(color>>24)/255.0f);
}
void Painter::mods_label(const std::wstring& value,float x,float y,float limit,float scale,std::uint32_t color) {
    auto& s=*s_;
    if (scale>1.1f) { s.page_title(value); return; }
    const int weight=scale>=0.65f?700:500;
    const auto room=3*limit-5;
    auto text=value.substr(0,128);
    const auto size=s.fit(text,scale*47,room,weight,false,20);
    if (s.word_width(text,size,weight,false)>room) {
        while (text.size()>1 && s.word_width(text+L"…",size,weight,false)>room) text.pop_back();
        text+=L"…";
    }
    s.word(3*x,2.25f*y+size*0.9f,text,size,{color&0xffffffu,weight,At::Left,false,1,false});
}
