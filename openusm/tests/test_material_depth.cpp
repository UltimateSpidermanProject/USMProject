// U10: per-material depth bias of the retail mesh shaders. Synthetic tests
// pin each rule; the corpus test counts, over every PCPACK, which materials
// carry a bias (OPENUSM_CORPUS).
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
#include "render/material_depth.h"
#include "test_harness.h"

using namespace openusm::render;

namespace {
std::vector<std::uint8_t> object_with(std::size_t size, std::size_t field, std::uint32_t value) {
    std::vector<std::uint8_t> bytes(size, 0);
    if (field + 4 <= size) std::memcpy(bytes.data() + field, &value, 4);
    return bytes;
}
}  // namespace

OPENUSM_TEST(MaterialDepth, scale_and_offset_match_0x76dba0) {
    CHECK_EQ(kDepthBiasScale, -1e-5f);  // 0x93AF20 = 0xB727C5AC
    CHECK_EQ(depth_bias_offset(0.0f), 0.0f);
    CHECK_EQ(depth_bias_offset(2.0f), -2e-5f);
    CHECK_EQ(depth_bias_offset(4.0f), 4.0f * -1e-5f);
}

OPENUSM_TEST(MaterialDepth, field_plus_one_shaders) {
    for (const char* shader : {"smsimple", "ussimpletrilinear", "ussimpleprop", "usmsimplemorphable"}) {
        CHECK_EQ(material_depth_bias(shader, object_with(0x84, 0x80, 0).data(), 0x84), 0.0f);
        CHECK_EQ(material_depth_bias(shader, object_with(0x84, 0x80, 1).data(), 0x84), 2.0f);
        CHECK_EQ(material_depth_bias(shader, object_with(0x84, 0x80, 2).data(), 0x84), 3.0f);
        // The field must be inside the object.
        CHECK_EQ(material_depth_bias(shader, object_with(0x83, 0x80, 1).data(), 0x83), 0.0f);
    }
    for (const char* shader : {"ussimpleinterior", "usmsimplemorphableinterior"})
        CHECK_EQ(material_depth_bias(shader, object_with(0x40, 0x3c, 1).data(), 0x40), 2.0f);
    CHECK_EQ(material_depth_bias("usbuildingsimple", object_with(0x78, 0x74, 1).data(), 0x78), 2.0f);
    CHECK_EQ(material_depth_bias("usbuildingsimple", object_with(0x78, 0x74, 2).data(), 0x78), 3.0f);
    // A different field does not count.
    CHECK_EQ(material_depth_bias("usbuildingsimple", object_with(0x84, 0x80, 1).data(), 0x84), 0.0f);
}

OPENUSM_TEST(MaterialDepth, constant_shaders) {
    for (const char* shader : {"smtranslucent", "ustranslucenttrilinear"})
        CHECK_EQ(material_depth_bias(shader, object_with(0x84, 0x80, 7).data(), 0x84), 4.0f);
    CHECK_EQ(material_depth_bias("ustranslucentinterior", object_with(0x40, 0x3c, 1).data(), 0x40), 4.0f);
    CHECK_EQ(material_depth_bias("usstreet", object_with(0x80, 0x7c, 5).data(), 0x80), 1.0f);
    CHECK_EQ(material_depth_bias("usfloor", object_with(0x3c, 0x38, 1).data(), 0x3c), 1.0f);
    CHECK_EQ(material_depth_bias("usfloor", object_with(0x3c, 0x38, 0).data(), 0x3c), 0.0f);
}

OPENUSM_TEST(MaterialDepth, shaders_without_a_bias) {
    const auto bytes = object_with(0x100, 0x80, 1);
    for (const char* shader : {"us_decal3d", "us_grunge", "us_grunge_morphable", "smshiny", "usbuildingglass",
                               "usm_building", "us_outline", "usocean2", "usperson", ""}) {
        CHECK_EQ(depth_bias_rule(shader).kind, DepthBiasRule::kNone);
        CHECK_EQ(material_depth_bias(shader, bytes.data(), bytes.size()), 0.0f);
    }
}

OPENUSM_TEST(MaterialDepthCorpus, census) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the material census");
    using namespace openusm;
    const auto files = fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    std::size_t packs = 0, meshes = 0, materials = 0, biased = 0, zbias_unbiased = 0, decal_biased = 0;
    std::map<std::string, std::pair<std::size_t, std::size_t>> by_shader;  // total, biased
    std::map<std::string, std::size_t> by_value;
    std::map<std::string, std::string> named;  // heuristic names -> shader:b
    for (const auto& f : *files) {
        if (f.is_directory || fs::extension_of(f.path) != ".PCPACK") continue;
        const auto bytes = fs::read_file(f.path);
        if (!bytes) continue;
        const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        ++packs;
        for (const auto& row : dir->tl_entries) {
            if (row.tl_type != 2 || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            const auto parsed = format::parse_pcmesh(view->data, view->size);
            if (!parsed) continue;
            ++meshes;
            for (const auto& m : parsed->materials) {
                if (m.directory_index >= parsed->directory.size()) continue;
                const auto span = parsed->directory[m.directory_index].object_span();
                if (span.offset > view->size || span.size > view->size - span.offset) continue;
                ++materials;
                const std::string shader(m.shader.text());
                const float b = material_depth_bias(shader, view->data + span.offset, span.size);
                auto& slot = by_shader[shader];
                ++slot.first;
                if (b != 0) {
                    ++biased;
                    ++slot.second;
                    ++by_value[shader + " b=" + std::to_string(static_cast<int>(b))];
                }
                const std::string name(m.name.text());
                if (name.find("_zbias") != std::string::npos && b == 0) ++zbias_unbiased;
                if (shader == "us_decal3d" && b != 0) ++decal_biased;
                if (name.find("_zbias") != std::string::npos || name == "str_skidmark" || name == "take out" ||
                    name == "vcl_mission_car_ifl" || name == "modcar_vcl_mission_car_2" ||
                    name.rfind("fl_field", 0) == 0 || name.rfind("fake_shadow", 0) == 0 || name == "lightsplash" ||
                    shader == "us_decal3d" || name == "str_manholecover" || name == "1sgn_tal_surfk" ||
                    name.find("obj_awning") != std::string::npos)
                    named[name + " (" + shader + ")"] += std::to_string(static_cast<int>(b)) + " ";
            }
        }
    }
    std::printf("MATERIAL_DEPTH packs=%zu meshes=%zu materials=%zu biased=%zu\n", packs, meshes, materials, biased);
    for (const auto& [shader, n] : by_shader)
        if (n.second || depth_bias_rule(shader).kind != DepthBiasRule::kNone)
            std::printf("MATERIAL_DEPTH shader=%s materials=%zu biased=%zu\n", shader.c_str(), n.first, n.second);
    for (const auto& [key, n] : by_value) std::printf("MATERIAL_DEPTH %s count=%zu\n", key.c_str(), n);
    for (const auto& [key, values] : named) {
        // One line per distinct name; values lists b per occurrence (capped).
        std::printf("MATERIAL_DEPTH_NAMED %s b=%s\n", key.c_str(), values.substr(0, 60).c_str());
    }
    // Positive control (reference 22): the walk must see the corpus.
    CHECK_TRUE(packs > 100);
    CHECK_TRUE(materials > 1000);
    CHECK_TRUE(biased > 0);
    // Every "_zbias" material the artists named carries the retail flag, and
    // US_Decal3D never biases (0x407260).
    CHECK_EQ(zbias_unbiased, std::size_t{0});
    CHECK_EQ(decal_biased, std::size_t{0});
}
