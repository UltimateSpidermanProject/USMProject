// Tests for engine/format/entity_variant: the mashed variant_interface of a
// conglomerate entity and the retail variant selection.
//
// Synthetic cases build mash images byte by byte in the retail un_mash order
// (PC 0x4CF8B0 -> 0x4C8340 / 0x4C8560); they test the software, never the
// format. Corpus cases (OPENUSM_CORPUS) walk every ENTITY row of every pack.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/entity_variant.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

using namespace openusm::format;
using openusm::retail_hash;

namespace {

struct Image {
    std::vector<std::uint8_t> b;
    void u8(std::uint8_t v) { b.push_back(v); }
    void u16(std::uint16_t v) { u8(static_cast<std::uint8_t>(v & 0xFF)); u8(static_cast<std::uint8_t>(v >> 8)); }
    void u32(std::uint32_t v) { u16(static_cast<std::uint16_t>(v & 0xFFFF)); u16(static_cast<std::uint16_t>(v >> 16)); }
    void align() { while (b.size() % 4) u8(0xE3); }
    void bytes(std::initializer_list<std::uint8_t> v) { b.insert(b.end(), v.begin(), v.end()); }
};

// One object with two variants and one voice set, preceded by `lead` bytes.
Image fixture(std::size_t lead = 8) {
    Image m;
    for (std::size_t i = 0; i < lead; ++i) m.u8(0);
    m.u32(0x7ACE5BADu);  // vtable placeholder
    m.u32(0);            // +0x04 owner
    m.bytes({1, 0xCD, 0xCD, 0xCD});
    m.u32(0); m.u16(2); m.u8(0); m.u8(1);  // variants: 2, serialized
    m.u32(0); m.u16(1); m.u8(0); m.u8(1);  // voice sets: 1, serialized
    while (m.b.size() < lead + kVariantInterfaceSize) m.u8(0xCD);
    m.u32(0x11111111u); m.u16(3); m.u16(10); m.u32(0); m.u32(0);
    m.u32(0x22222222u); m.u16(2); m.u16(30); m.u32(0); m.u32(0);
    m.bytes({0x80, 0x82, 0x01}); m.align(); m.bytes({0xFF, 0x03, 0xFF}); m.align();
    m.bytes({0x84, 0x85}); m.align(); m.bytes({0x02, 0xFF}); m.align();
    m.u16(2); m.u16(2); m.u16(0); m.u16(4); m.u32(0);
    m.bytes({'M', 'W', '1', 0, 'M', 'B', '1', 0});
    return m;
}

}  // namespace

OPENUSM_TEST(EntityVariant, parses_the_unmash_cursor_layout) {
    const auto m = fixture();
    const auto t = parse_entity_variant_table(m.b.data(), m.b.size(), 8);
    CHECK_OK(t, "fixture");
    CHECK_EQ(t->variants.size(), 2u);
    CHECK_EQ(t->variants[0].name_hash, 0x11111111u);
    CHECK_EQ(t->variants[0].weight, 10u);
    CHECK_EQ(t->variants[0].parts.size(), 3u);
    CHECK_EQ(t->variants[0].parts[2], 0x01u);
    CHECK_EQ(t->variants[0].frames[1], 0x03u);
    CHECK_EQ(t->variants[1].parts[1], 0x85u);
    CHECK_EQ(t->voices.size(), 1u);
    CHECK_EQ(t->voices[0].part, 2u);
    CHECK_EQ(t->voices[0].frame_hi, 4);
    CHECK_EQ(t->voices[0].ids.size(), 2u);
    CHECK_TRUE(t->voices[0].ids[1] == "MB1");
    CHECK_EQ(t->end_offset, m.b.size());
}

OPENUSM_TEST(EntityVariant, rejects_a_wrong_shape_and_a_short_walk) {
    auto m = fixture();
    m.b[8 + 0x13] = 0;  // not from_mash: a different un_mash path
    CHECK_ERR(parse_entity_variant_table(m.b.data(), m.b.size(), 8), openusm::Error::ValidationFailed, "shape");
    const auto good = fixture();
    CHECK_ERR(parse_entity_variant_table(good.b.data(), good.b.size() - 3, 8), openusm::Error::TruncatedInput, "walk");
    auto first = fixture();
    first.b[8 + 0x58 + 32] = 0x00;  // parts[0] without bit 7 cannot open a slot
    CHECK_ERR(parse_entity_variant_table(first.b.data(), first.b.size(), 8), openusm::Error::ValidationFailed, "shape");
}

OPENUSM_TEST(EntityVariant, finds_one_table_and_refuses_two) {
    const auto m = fixture(12);
    const auto found = find_entity_variant_table(m.b.data(), m.b.size());
    CHECK_OK(found, "one table");
    CHECK_TRUE(found->has_value());
    CHECK_EQ((*found)->object_offset, 12u);
    std::vector<std::uint8_t> none(256, 0);  // positive control above, negative here
    const auto empty = find_entity_variant_table(none.data(), none.size());
    CHECK_OK(empty, "no table");
    CHECK_FALSE(empty->has_value());
    auto twice = fixture();
    const auto copy = fixture();
    twice.b.insert(twice.b.end(), copy.b.begin(), copy.b.end());
    CHECK_ERR(find_entity_variant_table(twice.b.data(), twice.b.size()), openusm::Error::ValidationFailed, "shape");
}

OPENUSM_TEST(EntityVariant, slots_start_at_bit_seven) {
    EntityVariant v;
    v.parts = {0x80, 0x01, 0x02, 0x83, 0x84, 0x05};
    const auto slots = entity_variant_slots(v);
    CHECK_EQ(slots.size(), 3u);
    CHECK_EQ(slots[0].count, 3u);
    CHECK_EQ(slots[1].first, 3u);
    CHECK_EQ(slots[1].count, 1u);
    CHECK_EQ(slots[2].count, 2u);
}

OPENUSM_TEST(EntityVariant, weighted_pick_follows_0x4cad00) {
    EntityVariantTable t;
    t.variants.resize(3);
    t.variants[0].weight = 1;
    t.variants[1].weight = 2;
    t.variants[2].weight = 4;
    // total-1 = 6: r = draw*6>>15. Bands: [0,1) [1,3) [3,7).
    const auto with = [&](std::uint32_t draw) { return pick_entity_variant(t, [=] { return draw; }); };
    CHECK_EQ(with(0), 0u);
    CHECK_EQ(with(5462), 1u);    // 5462*6>>15 = 1
    CHECK_EQ(with(16384), 2u);   // 3
    CHECK_EQ(with(32767), 2u);   // 5: total-1 never reaches the last unit
    EntityVariantTable single;
    single.variants.resize(1);
    single.variants[0].weight = 1;
    std::size_t draws = 0;
    CHECK_EQ(pick_entity_variant(single, [&] { ++draws; return 32767u; }), 0u);
    CHECK_EQ(draws, 0u);  // total-1 == 0: no draw (PC 0x4CAD3B)
}

OPENUSM_TEST(EntityVariant, apply_draws_per_slot_then_the_frame_byte) {
    EntityVariant v;
    v.parts = {0x80, 0x01, 0x02, 0x87};
    v.frames = {0xFF, 0x03};
    std::vector<std::uint32_t> draws{20000, 0, 32767};
    std::size_t at = 0;
    const auto applied = apply_entity_variant(v, [&] { return draws.at(at++); });
    CHECK_EQ(at, 3u);
    CHECK_EQ(applied.meshes.size(), 2u);
    CHECK_EQ(applied.meshes[0], 1u);       // 20000*3>>15 = 1 -> parts[1]
    CHECK_EQ(applied.meshes[1], 7u);       // 0x87 & 0x7F
    CHECK_EQ(applied.random_frame, 126u);  // 32767*127>>15
    CHECK_EQ(applied.section_frames[0], 126u);
    CHECK_EQ(applied.section_frames[1], 3u);
}

OPENUSM_TEST(EntityVariant, msvc_rand_sequence) {
    MsvcRand r;  // srand(1) default
    CHECK_EQ(r(), 41u);
    CHECK_EQ(r(), 18467u);
    CHECK_EQ(r(), 6334u);
}

OPENUSM_TEST(EntityVariantCorpus, every_entity_table_walks_and_names_real_meshes) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for entity variant evidence");
    const auto files = openusm::fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    std::size_t packs = 0, entities = 0, tables = 0, variants = 0, ambiguous = 0;
    std::size_t with_mesh = 0, indices = 0, out_of_range = 0, lod_picks = 0, alternatives = 0;
    std::set<std::uint32_t> distinct;
    bool ped_male_seen = false;
    for (const auto& f : *files) {
        if (f.is_directory || openusm::fs::extension_of(f.path) != ".PCPACK") continue;
        const auto bytes = openusm::fs::read_file(f.path);
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        ++packs;
        const bool arena = f.path.find("CITY_ARENA.PCPACK") != std::string::npos;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != kEntityKeyType || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            ++entities;
            const auto found = find_entity_variant_table(view->data, view->size);
            if (!found) {
                ++ambiguous;
                continue;
            }
            if (!found->has_value()) continue;
            ++tables;
            distinct.insert(row.name_hash);
            const auto& table = **found;
            variants += table.variants.size();
            // The entity's own mesh file: the TL2 row with the same name.
            std::optional<Pcmesh> mesh;
            for (const auto& tl : dir->tl_entries) {
                if (tl.tl_type != 2 || tl.name_hash != row.name_hash || !tl.payload_size) continue;
                const auto mv = pcpack_payload_view(bytes->data(), bytes->size(), tl);
                if (!mv) continue;
                auto parsed = parse_pcmesh(mv->data, mv->size);
                if (parsed) mesh = std::move(*parsed);
            }
            std::set<std::string> lod_names;
            if (mesh) {
                ++with_mesh;
                for (const auto& m : mesh->meshes)
                    for (const auto& lod : m.lods) lod_names.insert(std::string(lod.name.text()));
            }
            for (const auto& v : table.variants) {
                CHECK_EQ(v.parts.size(), v.frames.size());
                for (const auto part : v.parts) {
                    if (!(part & kVariantSlotStart)) ++alternatives;
                    if (!mesh) continue;
                    ++indices;
                    const auto index = static_cast<std::size_t>(part & kVariantMeshMask);
                    if (index >= mesh->meshes.size()) {
                        ++out_of_range;
                        continue;
                    }
                    if (lod_names.count(std::string(mesh->meshes[index].name.text()))) ++lod_picks;
                }
            }
            if (arena && row.name_hash == retail_hash("ped_male")) {
                ped_male_seen = true;
                CHECK_EQ(table.variants.size(), 3u);
                CHECK_EQ(table.variants[0].name_hash, retail_hash("__default"));
                CHECK_EQ(table.variants[1].name_hash, retail_hash("pedm_coat"));
                CHECK_EQ(table.variants[2].name_hash, retail_hash("pedm_jakt"));
                const std::vector<std::uint8_t> jakt{0x80, 0x84, 0x85, 0x81};
                CHECK_TRUE(table.variants[2].parts == jakt);
                CHECK_EQ(table.variants[0].weight, 0x7FFFu);
                CHECK_EQ(table.voices.size(), 4u);
                CHECK_EQ(table.voices[1].frame_lo, 1);
                CHECK_TRUE(table.voices[1].ids.front() == "MB1");
            }
        }
    }
    // Denominators first (reference 22/48): a zero below means nothing unless these are not.
    std::printf("ENTITY_VARIANT packs=%zu entities=%zu tables=%zu distinct=%zu variants=%zu ambiguous=%zu "
                "with_mesh=%zu indices=%zu out_of_range=%zu lod_picks=%zu alternatives=%zu\n",
                packs, entities, tables, distinct.size(), variants, ambiguous, with_mesh, indices,
                out_of_range, lod_picks, alternatives);
    CHECK_TRUE(ped_male_seen);
    CHECK_TRUE(tables > 0 && indices > 0);
    CHECK_EQ(ambiguous, 0u);
    CHECK_EQ(out_of_range, 0u);
}
