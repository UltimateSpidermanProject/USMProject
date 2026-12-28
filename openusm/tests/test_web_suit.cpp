// The web suit of tied characters (format/web_suit.h): the rule of its fade,
// the bones it borrows, and the shipped suit on a gang member's own clips.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/web_suit.h"
#include "test_harness.h"

namespace {
namespace fmt = openusm::format;
using openusm::retail_hash;

void put(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t v) { std::memcpy(out.data() + at, &v, 4); }
}  // namespace

OPENUSM_TEST(WebSuit, fades_in_while_the_reaction_lasts_and_keeps_its_clock) {
    const fmt::WebSuitEntry entry{8.0f, 0.0f};
    fmt::WebSuitState state;
    state.step(false, 1.0f);
    CHECK_EQ(state.alpha(entry), 0.0f);
    state.step(true, 2.0f);
    CHECK_EQ(state.alpha(entry), 0.25f);
    state.step(false, 1.0f);
    CHECK_EQ(state.alpha(entry), 0.0f);
    state.step(true, 2.0f);  // the second tie goes on from the first
    CHECK_EQ(state.alpha(entry), 0.5f);
    state.step(true, 60.0f);
    CHECK_EQ(state.alpha(entry), 1.0f);
}

OPENUSM_TEST(WebSuit, reads_bones_and_the_interface_entry) {
    std::vector<std::uint8_t> image(0x100);
    put(image, 0x20, 0x7ACE5BADu);
    put(image, 0x28, 0xD0000140u);
    put(image, 0x30, 0x1234u);
    put(image, 0x5C, 0xFFFFu);
    put(image, 0x60, 0x000A0007u);
    const auto bones = fmt::entity_bones(image.data(), image.size());
    CHECK_EQ(bones.size(), std::size_t{1});
    CHECK_EQ(bones[0].name, 0x1234u);
    CHECK_EQ(bones[0].slot, std::uint16_t{7});
    put(image, 0xA8, 0x41000000u);
    put(image, 0xB8, 0x9E128100u);
    const auto entry = fmt::find_web_suit_entry(image.data(), image.size(), 0x9E128100u);
    CHECK_TRUE(entry.has_value());
    CHECK_EQ(entry->fade, 8.0f);
    CHECK_FALSE(fmt::find_web_suit_entry(image.data(), image.size(), 0x9E128101u).has_value());
}

OPENUSM_TEST(WebSuitCorpus, the_shipped_suit_stays_on_the_body) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the web suit");
    const auto bytes = openusm::fs::read_file(std::string(root) + "/CITY_FTB_GANG.PCPACK");
    CHECK_OK(bytes, "gang pack");
    const auto directory = fmt::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_OK(directory, "gang directory");
    const auto tl = [&](std::uint32_t type, std::uint32_t name) -> fmt::PcmeshBytes {
        for (const auto& row : directory->tl_entries)
            if (row.tl_type == type && (!name || row.name_hash == name) && row.payload_size)
                if (const auto view = fmt::pcpack_payload_view(bytes->data(), bytes->size(), row)) return {view->data, view->size};
        return {};
    };
    const auto entity = [&](std::uint32_t name) -> fmt::PcmeshBytes {
        for (const auto& row : directory->generic_entries)
            if (row.key_type == 4 && row.name_hash == name && row.payload_size)
                if (const auto view = fmt::pcpack_payload_view(bytes->data(), bytes->size(), row)) return {view->data, view->size};
        return {};
    };
    const auto wearer = retail_hash("gang_ftb_base"), suit_name = retail_hash("fx_websuit");
    const auto own = entity(wearer), mesh_bytes = tl(2, wearer), skeleton = tl(11, wearer), bank = tl(8, 0);
    CHECK_TRUE(own.data && mesh_bytes.data && skeleton.data && bank.data);
    const auto entry = fmt::find_web_suit_entry(own.data, own.size, suit_name);
    CHECK_TRUE(entry.has_value());
    CHECK_EQ(entry->fade, 8.0f);
    CHECK_EQ(entry->delay, 0.0f);
    const auto suit = fmt::read_web_suit(tl(2, suit_name), entity(suit_name));
    CHECK_TRUE(suit.has_value());
    CHECK_EQ(suit->vertices.size(), std::size_t{233});
    CHECK_EQ(suit->bones.size(), std::size_t{12});
    const auto mesh = fmt::parse_pcmesh(mesh_bytes.data, mesh_bytes.size);
    CHECK_OK(mesh, "gang mesh");
    const auto parsed = fmt::parse_pcanim(bank.data, bank.size);
    CHECK_OK(parsed, "gang bank");
    std::vector<std::array<float, 16>> bind(mesh->meshes[0].bone_count());
    const auto binds = mesh->meshes[0].bones.slice(mesh_bytes.data, mesh_bytes.size);
    CHECK_OK(binds, "gang binds");
    std::memcpy(bind.data(), binds->data, binds->size);
    // The character is many pieces (heads, shirts, trousers): all of them
    // together are the body the suit has to lie on.
    std::vector<fmt::DecodedPcMesh> pieces;
    for (std::size_t i = 0; i < mesh->meshes.size(); ++i) {
        auto geometry = fmt::decode_pcmesh_mesh(mesh_bytes.data, mesh_bytes.size, *mesh, i);
        CHECK_OK(geometry, "gang piece");
        pieces.push_back(std::move(*geometry));
    }
    std::size_t clips = 0;
    float worst = 0;
    for (std::size_t c = 0; c < parsed->clips.size() && clips < 4; ++c) {
        if (parsed->clips[c].skeleton_index >= parsed->skeletons.size()) continue;
        const auto rig = parsed->skeletons[parsed->clips[c].skeleton_index].hash;
        std::vector<std::array<float, 3>> body, posed;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const auto clip = fmt::build_pcanim_preview(bank, c, skeleton, mesh_bytes, mesh->meshes[i], pieces[i],
                                                        rig == wearer ? fmt::PcmeshBytes{} : tl(11, rig), false, i == 0);
            if (!clip || clip->frames < 8) break;
            const auto frame = clip->frames / 2, n = pieces[i].vertices.size();
            body.insert(body.end(), clip->positions.begin() + static_cast<std::ptrdiff_t>(frame * n),
                        clip->positions.begin() + static_cast<std::ptrdiff_t>((frame + 1) * n));
            if (i) continue;
            const auto fit = fmt::fit_web_suit(*suit, bind, fmt::entity_bones(own.data, own.size), clip->skin_order);
            CHECK_TRUE(fit.complete());
            posed = fmt::pose_web_suit(*suit, fit, *clip, static_cast<float>(frame));
            CHECK_EQ(posed.size(), suit->vertices.size());
        }
        if (posed.empty()) continue;
        float total = 0;
        for (const auto& p : posed) {
            float best = 1e9f;
            for (const auto& q : body)
                best = std::min(best, (p[0]-q[0])*(p[0]-q[0]) + (p[1]-q[1])*(p[1]-q[1]) + (p[2]-q[2])*(p[2]-q[2]));
            total += std::sqrt(best);
        }
        const float mean = total / static_cast<float>(posed.size());
        std::printf("web suit: clip %s, mean distance to the body %.3f m\n", parsed->clips[c].name.text().data(),
                    static_cast<double>(mean));
        worst = std::max(worst, mean);
        ++clips;
    }
    CHECK_EQ(clips, std::size_t{4});
    CHECK_TRUE(worst < 0.13f);
}
