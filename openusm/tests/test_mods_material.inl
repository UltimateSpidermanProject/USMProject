// NATIVE: synthetic materials added in memory to the project's own triangle
// examples. No game data, file writes, or Windows codecs are needed.
#include "mods/mod_material.h"
#include <cstring>

namespace {
using namespace openusm::mods;
std::string material_fixture(bool skinned,const std::string& material) {
    const auto src=example_glb(skinned);
    std::uint32_t n=0;
    std::memcpy(&n,src.data()+12,4);
    auto body=src.substr(20,n);
    const auto first=body.find_first_not_of(" \n\t\r");
    body.insert(first+1,"\"materials\":["+material+"],");
    const auto attr=body.find("\"attributes\"");
    if (attr==std::string::npos) throw std::runtime_error("missing attributes in fixture");
    body.insert(attr,"\"material\":0,");
    while (body.size()%4) body+=' ';
    auto out=src.substr(0,20)+body+src.substr(20+n);
    const auto full=static_cast<std::uint32_t>(out.size());
    n=static_cast<std::uint32_t>(body.size());
    std::memcpy(out.data()+8,&full,4);
    std::memcpy(out.data()+12,&n,4);
    return out;
}
OPENUSM_TEST(ModsMaterial, rigid_and_skinned_linear_factors) {
    for (bool skin:{false,true}) {
        const auto model=parse_glb(material_fixture(skin,
            R"({"name":"cobre","pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0,0.25]},"doubleSided":true,"alphaMode":"BLEND"})"));
        const auto& part=model.pieces.front();
        CHECK_EQ(part.material,"cobre");
        CHECK(part.style.double_sided);
        CHECK(part.style.alpha==GlbAlpha::blend);
        const auto decode=[](const std::string&,std::size_t)->openusm::format::DdsImage {
            throw std::runtime_error("unexpected PNG");
        };
        const auto styled=glb_sections(model,4,decode);
        CHECK(styled && styled->bytes==4 && styled->parts.size()==1);
        const auto& rgba=styled->parts[0].pixels->rgba;
        CHECK(rgba==std::vector<std::uint8_t>({255,188,0,64}));
        CHECK(!glb_sections(parse_glb(example_glb(skin)),4,decode));
    }
}
OPENUSM_TEST(ModsMaterial, bad_materials_fail_before_binding) {
    for (const char* broken:{
        R"({"alphaMode":"INVALID"})",R"({"alphaCutoff":-1})",R"({"doubleSided":1})",
        R"({"pbrMetallicRoughness":{"baseColorFactor":[1,0,0]}})",
        R"({"pbrMetallicRoughness":{"baseColorFactor":[1,1,1,2]}})",
        R"({"pbrMetallicRoughness":{"baseColorTexture":{"texCoord":1,"index":0}}})",
        R"({"pbrMetallicRoughness":{"baseColorTexture":{"index":9}}})"}) {
        bool rejected=false;
        try { (void)parse_glb(material_fixture(false,broken)); }
        catch (const std::runtime_error&) { rejected=true; }
        CHECK(rejected);
    }
}
OPENUSM_TEST(ModsMaterial, shared_sections_separate_tints_masks_and_bounds) {
    Model m;
    m.png={"placeholder"};
    m.pieces.resize(4);
    for (auto& p:m.pieces) {
        p.material="same";
        p.image=0;
        p.style.index=0;
    }
    m.pieces[2].style.index=1;
    m.pieces[2].style.color[0]=0;
    m.pieces[2].style.alpha=GlbAlpha::mask;
    m.pieces[3].style.index.reset();
    unsigned calls=0;
    const auto decode=[&](const std::string& bytes,std::size_t available) {
        ++calls;
        CHECK_EQ(bytes,"placeholder");
        if (available<8) throw std::runtime_error("budget");
        return openusm::format::DdsImage{2,1,8,{255,20,30,127, 255,40,80,128}};
    };
    const auto set=glb_sections(m,16,decode);
    CHECK(set && set->parts.size()==4 && set->bytes==16);
    CHECK_EQ(calls,2u);
    const auto& parts=set->parts;
    CHECK(parts[0].pixels==parts[1].pixels && parts[0].pixels!=parts[2].pixels);
    CHECK(!parts[3].pixels);
    CHECK_EQ(parts[0].pixels->rgba[3],255u);
    CHECK_EQ(parts[0].pixels->rgba[0],255u);
    CHECK_EQ(parts[2].pixels->rgba[0],0u);
    CHECK_EQ(parts[2].pixels->rgba[3],0u);
    CHECK_EQ(parts[2].pixels->rgba[7],255u);
    bool rejected=false;
    try { (void)glb_sections(m,15,decode); }
    catch (const std::runtime_error&) { rejected=true; }
    CHECK(rejected);
}
OPENUSM_TEST(ModsMaterial, embedded_png_on_two_primitives) {
    // Self-contained triangle plus one RGBA pixel. The second primitive
    // uses the same texture but has an independent material of the same name.
    const char png[]=
        "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52"
        "\x00\x00\x00\x01\x00\x00\x00\x01\x08\x06\x00\x00\x00\x1f\x15\xc4"
        "\x89\x00\x00\x00\x0d\x49\x44\x41\x54\x78\x9c\x63\xf8\xb1\xc8\xe6"
        "\x3f\x00\x07\x42\x02\xd6\xd1\x37\xc8\xa7\x00\x00\x00\x00\x49\x45"
        "\x4e\x44\xae\x42\x60\x82";
    static_assert(sizeof(png)-1==70);
    std::string body=R"({
        "asset":{"version":"2.0"},"buffers":[{"byteLength":174}],
        "bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},
            {"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6},
            {"buffer":0,"byteOffset":104,"byteLength":70}],
        "accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":3,"min":[0,0,0],"max":[1,1,0]},
            {"bufferView":1,"componentType":5126,"type":"VEC3","count":3},
            {"bufferView":2,"componentType":5126,"type":"VEC2","count":3},
            {"bufferView":3,"componentType":5123,"type":"SCALAR","count":3}],
        "images":[{"bufferView":4,"mimeType":"image/png"}],
        "textures":[{"source":0,"sampler":0}],"samplers":[{"wrapS":33071,"wrapT":10497}],
        "materials":[{"name":"a","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}},
            {"name":"a","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"baseColorFactor":[0,1,1,1]}}],
        "meshes":[{"primitives":[
            {"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0},
            {"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":1}]}]
    })";
    while (body.size()%4) body+=' ';
    const auto n=static_cast<std::uint32_t>(body.size());
    const std::uint32_t header[]={0x46546c67,2,28+n+176,n,0x4e4f534a},bin[]={176,0x004e4942};
    const float attributes[]={0,0,0,1,0,0,0,1,0, 0,0,1,0,0,1,0,0,1, 0,0,1,0,0,1};
    const std::uint16_t indices[]={0,1,2,0};
    auto file=std::string(reinterpret_cast<const char*>(header),sizeof(header))+body;
    file.append(reinterpret_cast<const char*>(bin),sizeof(bin));
    file.append(reinterpret_cast<const char*>(attributes),sizeof(attributes));
    file.append(reinterpret_cast<const char*>(indices),sizeof(indices));
    file.append(png,70).append(2,'\0');
    const auto model=parse_glb(file);
    CHECK_EQ(model.pieces.size(),2u);
    const auto styled=glb_sections(model,8,[&](const std::string& bytes,std::size_t) {
        CHECK(bytes==std::string(png,70));
        return openusm::format::DdsImage{1,1,4,{248,162,60,255}};
    });
    CHECK(styled && styled->parts.size()==2 && styled->bytes==8);
    CHECK(styled->parts[0].style.clamp_u && !styled->parts[0].style.clamp_v);
    CHECK_EQ(styled->parts[0].pixels->rgba[0],248u);
    CHECK_EQ(styled->parts[1].pixels->rgba[0],0u);
}
} // namespace
