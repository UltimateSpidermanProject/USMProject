#include "render/material_surface.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

using namespace openusm;
using render::material_surface;

namespace {
void put(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) { std::memcpy(bytes.data()+at,&value,4); }
void put(std::vector<std::uint8_t>& bytes, std::size_t at, float value) { std::memcpy(bytes.data()+at,&value,4); }
}  // namespace

OPENUSM_TEST(MaterialSurface, fields_by_family) {
    std::vector<std::uint8_t> bytes(0x88);
    put(bytes,0x68,1u); put(bytes,0x70,1u); put(bytes,0x74,0.25f); put(bytes,0x78,-0.5f); put(bytes,0x7c,2u);
    const auto simple = material_surface("smsimple",bytes.data(),0x84);
    CHECK_TRUE(simple.clamp_u && !simple.clamp_v && simple.cutout() && simple.two_sided);
    CHECK_EQ(simple.scroll[0],0.25f);
    CHECK_EQ(simple.scroll[1],-0.5f);
    put(bytes,0x7c,1u);
    CHECK_TRUE(!material_surface("smsimple",bytes.data(),0x84).two_sided);
    // The street's +0x74 is its face flag, not a speed.
    put(bytes,0x74,0u);
    const auto street = material_surface("usstreet",bytes.data(),0x80);
    CHECK_TRUE(street.clamp_u && street.cutout() && !street.two_sided && !street.scrolls());
    std::vector<std::uint8_t> room(0x40);
    put(room,0x28,1u); put(room,0x2c,2u); put(room,0x34,1.0f);
    const auto inside = material_surface("ussimpleinterior",room.data(),room.size());
    CHECK_TRUE(!inside.clamp_u && inside.clamp_v && !inside.cutout() && inside.scroll[1] == 1.0f && !inside.two_sided);
    // Too short, or a shader without these fields.
    CHECK_TRUE(material_surface("smsimple",bytes.data(),0x7c).two_sided);
    CHECK_EQ(material_surface("usperson",bytes.data(),bytes.size()).blend,0u);
}

OPENUSM_TEST(MaterialSurface, ground_overlays_lead_the_translucent_list) {
    std::vector<std::uint8_t> bytes(0x88);
    put(bytes,0x84,10000.0f);
    const auto skid = material_surface("smtranslucent",bytes.data(),bytes.size());
    CHECK_EQ(skid.sort_offset,10000.0f);
    CHECK_EQ(material_surface("smsimple",bytes.data(),bytes.size()).sort_offset,0.0f);
    std::vector<std::uint8_t> room(0x44);
    put(room,0x40,300.0f);
    CHECK_EQ(material_surface("ustranslucentinterior",room.data(),room.size()).sort_offset,300.0f);
    // A mark under the camera is drawn before the glass 90 m away.
    CHECK_TRUE(render::translucent_key(2,1,skid.sort_offset) > render::translucent_key(90,8,0));
    CHECK_EQ(render::translucent_key(5,2,0),7.0f);
}

OPENUSM_TEST(MaterialSurface, scroll_is_the_fraction) {
    const auto at = render::scroll_offset({0.25f,-0.5f},3.0);
    CHECK_TRUE(std::abs(at[0]-0.75f) < 1e-6f);
    CHECK_TRUE(std::abs(at[1]-0.5f) < 1e-6f);
    const auto late = render::scroll_offset({-1.0f,3.0f},100000.25);
    CHECK_TRUE(std::abs(late[0]-0.75f) < 1e-4f && std::abs(late[1]-0.75f) < 1e-4f);
}

OPENUSM_TEST(MaterialSurfaceCorpus, census) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the material census");
    const auto files = fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    struct Count { std::size_t total = 0, cutout = 0, clamped = 0, scrolls = 0, two_sided = 0, odd = 0; };
    std::map<std::string,Count> shaders;
    std::size_t materials = 0, odd = 0;
    for (const auto& f : *files) {
        if (f.is_directory || fs::extension_of(f.path) != ".PCPACK") continue;
        const auto bytes = fs::read_file(f.path);
        if (!bytes) continue;
        const auto dir = format::parse_pcpack_directory(bytes->data(),bytes->size());
        if (!dir) continue;
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != 2 || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(),bytes->size(),row);
            if (!view) continue;
            const auto parsed = format::parse_pcmesh(view->data,view->size);
            if (!parsed) continue;
            for (const auto& m : parsed->materials) {
                if (m.directory_index >= parsed->directory.size()) continue;
                const auto span = parsed->directory[m.directory_index].object_span();
                if (span.offset > view->size || span.size > view->size-span.offset) continue;
                const std::string shader(m.shader.text());
                const auto s = material_surface(shader,view->data+span.offset,span.size);
                auto& n = shaders[shader];
                ++materials; ++n.total;
                n.cutout += s.cutout(); n.clamped += s.clamp_u || s.clamp_v;
                n.scrolls += s.scrolls(); n.two_sided += s.two_sided;
                // A misread field would not look like a small mode or speed.
                if (s.blend > 8 || std::abs(s.scroll[0]) > 10 || std::abs(s.scroll[1]) > 10) { ++n.odd; ++odd; }
            }
        }
    }
    for (const auto& [name,n] : shaders)
        std::printf("MATERIAL_SURFACE shader=%s total=%zu cutout=%zu clamped=%zu scrolls=%zu two_sided=%zu odd=%zu\n",
                    name.c_str(),n.total,n.cutout,n.clamped,n.scrolls,n.two_sided,n.odd);
    CHECK_TRUE(materials > 1000);
    CHECK_EQ(odd,std::size_t{0});
    CHECK_TRUE(shaders["smsimple"].cutout > 100 && shaders["smsimple"].scrolls > 20);
    CHECK_TRUE(shaders["smtranslucent"].scrolls > 50);
}
