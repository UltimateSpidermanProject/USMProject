// NATIVE: publish the replacement's colours in the very same immutable
// bundle as its patched TL2 data. Replacing a full pack drops these maps.
void install_glb_materials(Bundle& to,const std::string& pack,std::uint32_t hash,const Model& model) {
    auto sections=glb_sections(model,capacity-to.bytes,[](const std::string& png,std::size_t limit){
        return decode_image(png,false,limit);
    });
    if (sections) {
        to.bytes+=sections->bytes;
        to.glb[pack][hash]=std::move(sections);
    } else if (const auto i=to.glb.find(pack);i!=to.glb.end()) {
        i->second.erase(hash);
        if (i->second.empty()) to.glb.erase(i);
    }
}
void keep_glb_pack(Bundle& to,const Bundle& from,const std::string& pack,std::size_t pack_bytes_count) {
    const auto charge=[&](std::size_t bytes) {
        if (bytes>capacity-to.bytes) throw std::runtime_error("GLB: límite al conservar el modelo");
        to.bytes+=bytes;
    };
    charge(pack_bytes_count);
    to.glb.erase(pack);
    const auto i=from.glb.find(pack);
    if (i==from.glb.end()) return;
    for (const auto& mesh:i->second) charge(mesh.second->bytes);
    to.glb.emplace(pack,i->second);
}
