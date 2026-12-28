// NATIVE: glTF material subset consumed by the existing comic renderer.
// A classic locale keeps JSON decimal points independent of the user's locale.
float glb_unit(const Json& j) {
    need(j.type==Json::number && j.value.size()<=96,"se esperaba un factor numérico");
    std::istringstream input(j.value);
    input.imbue(std::locale::classic());
    float v=0;
    input>>v;
    need(!input.fail() && input.eof() && std::isfinite(v) && v>=0 && v<=1,
         "factor de material fuera de 0 a 1");
    return v;
}
bool glb_clamp(const Json& sampler,const char* axis) {
    const auto mode=field(sampler,axis,10497);
    need(mode==10497 || mode==33071,"solo se admiten REPEAT y CLAMP_TO_EDGE");
    return mode==33071;
}
void read_glb_style(Piece& piece,const Json& doc,const Json& value,std::size_t images) {
    const auto index=integer(value);
    const auto& m=element(doc,"materials",index);
    need(m.type==Json::object,"material inválido");
    auto& style=piece.style;
    style.index=index;
    if (const auto* name=m.find("name")) {
        need(name->type==Json::string && name->value.size()<=128,"nombre de material inválido");
        piece.material=name->value;
    }
    if (const auto* mode=m.find("alphaMode")) {
        need(mode->type==Json::string,"alphaMode inválido");
        if (mode->value=="MASK") style.alpha=GlbAlpha::mask;
        else if (mode->value=="BLEND") style.alpha=GlbAlpha::blend;
        else need(mode->value=="OPAQUE","alphaMode desconocido");
    }
    if (const auto* cutoff=m.find("alphaCutoff")) style.cutoff=glb_unit(*cutoff);
    if (const auto* both=m.find("doubleSided")) {
        need(both->type==Json::boolean,"doubleSided debe ser booleano");
        style.double_sided=both->value=="true";
    }
    const auto* pbr=m.find("pbrMetallicRoughness");
    if (!pbr) return;
    need(pbr->type==Json::object,"pbrMetallicRoughness inválido");
    if (const auto* factor=pbr->find("baseColorFactor")) {
        need(factor->type==Json::array && factor->items.size()==4,"baseColorFactor requiere RGBA");
        for (unsigned i=0;i<4;++i) style.color[i]=glb_unit(factor->items[i]);
    }
    if (const auto* info=pbr->find("baseColorTexture")) {
        need(info->type==Json::object && field(*info,"texCoord")==0,"solo se admite TEXCOORD_0");
        if (const auto* ext=info->find("extensions"))
            need(!ext->find("KHR_texture_transform"),"aplicá la transformación de UV antes de exportar");
        const auto& tex=element(doc,"textures",integer(info->at("index")));
        const auto pic=integer(tex.at("source"));
        need(pic<images,"imagen ausente");
        piece.image=static_cast<int>(pic);
        if (const auto* sampler=tex.find("sampler")) {
            const auto& settings=element(doc,"samplers",integer(*sampler));
            need(settings.type==Json::object,"sampler inválido");
            style.clamp_u=glb_clamp(settings,"wrapS");
            style.clamp_v=glb_clamp(settings,"wrapT");
        }
    }
}
