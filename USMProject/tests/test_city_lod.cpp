// Tests for format/city_lod (the type-40 far-city image consumed by city_lod,
// PC 0x550420 / 0x540380) and world/district_streaming (PC 0x54EC50 and
// 0x53A7A0). Synthetic images pin the layout; the corpus tests read the real
// CITY_ARENA row and district graph when OPENUSM_CORPUS is set.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/city_lod.h"
#include "format/generic_mash_header.h"
#include "format/pc_scene.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/district_streaming.h"

namespace {

using namespace openusm;
using namespace openusm::format;

void put32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t value) {
    if (out.size() < at + 4) out.resize(at + 4);
    std::memcpy(out.data() + at, &value, 4);
}
void putf(std::vector<std::uint8_t>& out, std::size_t at, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    put32(out, at, bits);
}

std::uint32_t safety_key(const std::vector<std::uint8_t>& image) {
    mash::GenericMashHeader header{};
    std::memcpy(&header, image.data(), sizeof(header));
    return header.generate_safety_key();
}

// One strip with two boxes, one mesh key. Layout as 0x5274E0 un-mashes it.
std::vector<std::uint8_t> synthetic_image() {
    std::vector<std::uint8_t> out;
    put32(out, 0x10, 7);             // data +0
    put32(out, 0x14, 0x6e4d4);       // data +4
    put32(out, 0x18, 0);             // strip vector pointer
    put32(out, 0x1c, 0x01000001);    // one strip
    put32(out, 0x20, 0);             // mesh vector pointer
    put32(out, 0x24, 0x01000001);    // one mesh
    const std::size_t strip = 0x28;
    put32(out, strip + 8, 0x01000002);  // two boxes
    const float corners[4][3]{{0, 0, 0}, {0, 0, 10}, {20, 0, 10}, {20, 0, 0}};
    for (std::size_t c = 0; c < 4; ++c)
        for (std::size_t a = 0; a < 3; ++a) putf(out, strip + 0x0c + (c*3 + a)*4, corners[c][a]);
    putf(out, strip + 0x3c, 190.0f);
    put32(out, strip + 0x44, 0x118b1fc8);
    const std::size_t boxes = strip + 0x48;
    putf(out, boxes + 0, -217.5f);
    putf(out, boxes + 4, 7.2f);
    putf(out, boxes + 8, -622.5f);
    put32(out, boxes + 0x0c, (10u << 16) | 0x5e2bu);
    put32(out, boxes + 0x10, 0x5a102320u);  // width 0x20 depth 0x23 flags 0x10 yaw 0x5a
    put32(out, boxes + 0x14, 0xffff0000u);
    putf(out, boxes + 0x18 + 0, 1);
    putf(out, boxes + 0x18 + 4, 2);
    putf(out, boxes + 0x18 + 8, 3);
    put32(out, boxes + 0x18 + 0x0c, 0x8000u | (65u << 16));
    const std::size_t pointers = boxes + 0x30;
    put32(out, pointers, 0x16037400u);
    const std::size_t mash_end = pointers + 4 + 4;  // pad to 8
    put32(out, mash_end - 4, 0xe3e3e3e3u);
    put32(out, mash_end, 0xbc741879u);  // "SF_LODLOD03"
    put32(out, mash_end + 4, 21);
    put32(out, 0x8, static_cast<std::uint32_t>(mash_end));
    put32(out, 0xc, 0xffff);
    put32(out, 0, safety_key(out));
    return out;
}

}  // namespace

OPENUSM_TEST(CityLod, synthetic_image_layout) {
    const auto image = synthetic_image();
    const auto lod = parse_pc_city_lod(image.data(), image.size());
    CHECK_OK(lod, "synthetic city_lod");
    CHECK_EQ(lod->field_0, 7u);
    CHECK_EQ(lod->strips.size(), std::size_t{1});
    const auto& strip = lod->strips.front();
    CHECK_EQ(strip.boxes.size(), std::size_t{2});
    CHECK(strip.top == 190.0f);
    const auto c = strip.centroid();
    CHECK(c[0] == 10.0f && c[2] == 5.0f);
    const auto& box = strip.boxes.front();
    CHECK(box.position[0] == -217.5f);
    CHECK_EQ(box.colour, 0x5e2bu);
    CHECK_EQ(box.height, 10u);
    CHECK_EQ(box.width, 0x20u);
    CHECK_EQ(box.depth, 0x23u);
    CHECK_EQ(box.flags, 0x10u);
    CHECK_EQ(box.yaw_degrees(), 0x5au + 0x100u);
    CHECK_EQ(strip.boxes[1].yaw_degrees(), 0u);
    CHECK_EQ(lod->meshes.size(), std::size_t{1});
    CHECK_EQ(lod->meshes.front().name_hash, 0xbc741879u);
    CHECK_EQ(lod->meshes.front().key_type, 21u);
    // Truncating the key tail or corrupting a vector descriptor is rejected.
    CHECK_FALSE(parse_pc_city_lod(image.data(), image.size() - 8).has_value());
    auto bad = image;
    put32(bad, 0x1c, 0x02000001);
    put32(bad, 0, safety_key(bad));
    CHECK_FALSE(parse_pc_city_lod(bad.data(), bad.size()).has_value());
}

OPENUSM_TEST(CityLod, box_colour_decode_0x5629B0) {
    // 0x5E2B: bits 0-4 = 11, 5-9 = 17, 10-14 = 23, bit 15 clear.
    const auto c = city_lod_box_colour(0x5e2b);
    CHECK(std::fabs(c[0] - 88.0f/255.0f) < 1e-6f);
    CHECK(std::fabs(c[1] - 136.0f/255.0f) < 1e-6f);
    CHECK(std::fabs(c[2] - 184.0f/255.0f) < 1e-6f);
    CHECK(c[3] == 0.0f);
    CHECK(std::fabs(city_lod_box_colour(0x8000)[3] - 128.0f/255.0f) < 1e-6f);
}

OPENUSM_TEST(DistrictStreaming, distance_and_priority_order) {
    // A 3x3 grid of 200 m districts; only orthogonal links, like KG's graph
    // (its diagonals JH/LH are not neighbours).
    std::vector<PcDistrict> grid(9);
    for (std::size_t i = 0; i < 9; ++i) {
        const float x = static_cast<float>(i % 3) * 200.0f, z = static_cast<float>(i / 3) * 200.0f;
        grid[i].name = std::to_string(i);
        grid[i].center = {x, 735.0f, z};
        grid[i].half_axes = {{{100, 0, 0}, {0, 735, 0}, {0, 0, 100}}};
    }
    const auto link = [&](std::size_t a, std::size_t b) {
        grid[a].neighbors.push_back(static_cast<std::uint32_t>(b));
        grid[b].neighbors.push_back(static_cast<std::uint32_t>(a));
    };
    link(4, 1); link(4, 3); link(4, 5); link(4, 7);
    link(0, 1); link(2, 1); link(6, 7); link(8, 7);
    // Inside -> 0; 50 m outside along x, level with the centre -> 50. The
    // distance is measured along the segment to the OBB centre (0x53A7A0).
    CHECK(world::district_streaming_distance(grid[4], {200, 10, 200}) == 0.0f);
    CHECK(std::fabs(world::district_streaming_distance(grid[5], {550, 735, 200}) - 50.0f) < 1e-3f);
    const std::vector<bool> all(9, true);
    // Standing near the corner shared with district 8: 8 is a diagonal and is
    // reached through 7, so it is ranked by distance, not dropped.
    const auto ideal = world::ideal_districts(grid, all, 4, {290, 10, 290});
    CHECK_EQ(ideal.size(), std::size_t{9});
    CHECK_EQ(ideal.front().district, std::size_t{4});
    CHECK(ideal.front().priority == 0.0f);
    std::size_t rank8 = 0;
    for (std::size_t i = 0; i < ideal.size(); ++i) if (ideal[i].district == 8) rank8 = i;
    CHECK(rank8 > 0 && rank8 < 4);  // after 4 and nearer than every far district
    const auto resident = world::resident_districts(grid, all, 4, {290, 10, 290}, 4);
    CHECK_EQ(resident.size(), std::size_t{4});
    CHECK(std::set<std::size_t>(resident.begin(), resident.end()).count(8) == 1);
    // A district beyond MAX_STREAMING_DISTANCE is dropped unless it is a
    // direct neighbour (0x54EF90 tests only the breadth-first additions).
    const auto near_only = world::ideal_districts(grid, all, 4, {290, 10, 290}, 1.0f);
    CHECK_EQ(near_only.size(), std::size_t{5});
    // A non-eligible region is neither listed nor walked through.
    auto blocked = all;
    blocked[7] = false;
    const auto walked = world::ideal_districts(grid, blocked, 4, {290, 10, 290});
    for (const auto& item : walked) CHECK(item.district != 7 && item.district != 6 && item.district != 8);
}

OPENUSM_TEST(CityLodCorpus, city_arena_type40_image) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_OK(pack, "CITY_ARENA");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "CITY_ARENA directory");
    const auto hash = retail_hash("CITY_ARENA");
    std::size_t rows = 0;
    const GenericDirectoryEntry* row = nullptr;
    for (const auto& entry : directory->generic_entries)
        if (entry.key_type == kCityLodKeyType) {
            ++rows;
            if (entry.name_hash == hash) row = &entry;
        }
    CHECK_EQ(rows, std::size_t{1});
    CHECK(row != nullptr);
    CHECK_EQ(row->payload_size, 135464u);
    const auto view = pcpack_payload_view(pack->data(), pack->size(), *row);
    CHECK_OK(view, "type-40 payload");
    const auto lod = parse_pc_city_lod(view->data, view->size);
    CHECK_OK(lod, "CITY_ARENA city_lod");
    std::size_t boxes = 0, extended = 0, outside = 0, alpha_bit = 0;
    for (const auto& strip : lod->strips) {
        boxes += strip.boxes.size();
        for (const auto& box : strip.boxes) {
            extended += (box.flags & 0x10u) != 0;
            alpha_bit += (box.colour & 0x8000u) != 0;
            outside += box.yaw_degrees() >= 360 || box.tail != 0xffff0000u;
        }
    }
    std::printf("CITY_LOD strips=%zu boxes=%zu yaw_ge_256=%zu colour_bit15=%zu meshes=%zu\n", lod->strips.size(),
                boxes, extended, alpha_bit, lod->meshes.size());
    CHECK_EQ(lod->strips.size(), std::size_t{79});
    CHECK_EQ(boxes, std::size_t{5253});
    CHECK_EQ(extended, std::size_t{420});
    CHECK_EQ(outside, std::size_t{0});
    CHECK_EQ(lod->meshes.size(), std::size_t{305});
    // Every key names a PCMESH submesh ("sf_lodlod01" in the SF_LOD file) of
    // this pack; the control counts how many TL meshes were examined.
    std::set<std::uint32_t> names;
    std::size_t files = 0;
    for (const auto& entry : directory->tl_entries) {
        if (entry.tl_type != 2 || !entry.payload_size) continue;
        const auto bytes = pcpack_payload_view(pack->data(), pack->size(), entry);
        if (!bytes) continue;
        const auto mesh = parse_pcmesh(bytes->data, bytes->size);
        if (!mesh) continue;
        ++files;
        for (const auto& part : mesh->meshes) names.insert(part.name.hash);
    }
    std::size_t resolved = 0;
    for (const auto& key : lod->meshes) resolved += key.key_type == 21 && names.count(key.name_hash);
    std::printf("CITY_LOD mesh files=%zu names=%zu resolved=%zu\n", files, names.size(), resolved);
    CHECK_EQ(files, std::size_t{267});  // measured: 267 decodable TL meshes, 591 submesh names
    CHECK_EQ(resolved, std::size_t{305});
    CHECK(names.count(retail_hash("SF_LODLOD03")) == 1);
}

namespace {

// The district graph of CITY_ARENA and which of its districts are exterior.
struct CityGraph {
    std::vector<PcDistrict> districts;
    std::vector<bool> exterior;

    std::size_t named(const char* name) const {
        for (std::size_t i = 0; i < districts.size(); ++i)
            if (districts[i].name == name) return i;
        return districts.size();
    }
};

CityGraph read_city_graph(const char* root) {
    CityGraph city;
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    if (!pack) return city;
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    if (!directory) return city;
    const auto hash = retail_hash("CITY_ARENA");
    std::vector<PcSinDistrict> sin_districts;
    for (const auto& entry : directory->generic_entries) {
        if (entry.name_hash != hash || (entry.key_type != 45 && entry.key_type != 41)) continue;
        const auto view = pcpack_payload_view(pack->data(), pack->size(), entry);
        if (!view) return {};
        if (entry.key_type == 45) {
            auto graph = parse_pc_district_graph(view->data, view->size);
            if (!graph) return {};
            city.districts = std::move(*graph);
        } else {
            const auto sin = parse_pc_sin(view->data, view->size);
            if (!sin) return {};
            for (const auto& strip : sin->strips)
                sin_districts.insert(sin_districts.end(), strip.districts.begin(), strip.districts.end());
        }
    }
    city.exterior.assign(city.districts.size(), false);
    for (std::size_t i = 0; i < city.districts.size(); ++i)
        for (const auto& d : sin_districts)
            if (d.name == city.districts[i].name) city.exterior[i] = (d.flags & 0x22u) == 0;
    return city;
}

}  // namespace

OPENUSM_TEST(DistrictStreamingCorpus, kg_spawn_fills_eight_slots) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto city = read_city_graph(root);
    const auto& districts = city.districts;
    const auto& eligible = city.exterior;
    CHECK_EQ(districts.size(), std::size_t{229});
    const auto kg = city.named("KG");
    CHECK(kg < districts.size());
    // KG's graph links six exterior districts and no diagonal: a seventh slot
    // goes to the nearest district reached through them.
    const auto& center = districts[kg].center;
    const auto resident = world::resident_districts(districts, eligible, kg, {center[0], 10, center[2]});
    std::string names;
    for (auto i : resident) names += districts[i].name + " ";
    std::printf("KG resident: %s\n", names.c_str());
    CHECK_EQ(resident.size(), world::kCityDistrictSlots);
    CHECK_EQ(resident.front(), kg);
}

// The floor under the hero must be resident wherever he is: packs overlap, so
// a neighbour can own the ground inside the current footprint (FM/FN, PG/OH).
// Every exterior footprint within 8 m of a point is among the eight best of the
// retail ranking, whichever of the footprints under him is his region.
OPENUSM_TEST(DistrictStreamingCorpus, footprints_near_the_hero_are_ideal) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto city = read_city_graph(root);
    const auto& districts = city.districts;
    CHECK_EQ(districts.size(), std::size_t{229});
    float low[2]{1e9f, 1e9f}, high[2]{-1e9f, -1e9f};
    for (std::size_t i = 0; i < districts.size(); ++i) {
        if (!city.exterior[i]) continue;
        for (int axis = 0; axis < 2; ++axis) {
            low[axis] = std::min(low[axis], districts[i].center[static_cast<std::size_t>(axis * 2)] - 200);
            high[axis] = std::max(high[axis], districts[i].center[static_cast<std::size_t>(axis * 2)] + 200);
        }
    }
    const std::array<std::array<float, 2>, 5> margins{{{0, 0}, {8, 0}, {-8, 0}, {0, 8}, {0, -8}}};
    std::size_t points = 0, near = 0, absent = 0, worst = 0;
    for (float x = low[0]; x < high[0]; x += 12)
        for (float z = low[1]; z < high[1]; z += 12)
            for (const float y : {2.0f, 60.0f}) {
                std::vector<std::size_t> under, around;
                for (std::size_t i = 0; i < districts.size(); ++i) {
                    if (!city.exterior[i]) continue;
                    if (districts[i].contains({x, districts[i].center[1], z})) under.push_back(i);
                    for (const auto& [dx, dz] : margins)
                        if (districts[i].contains({x + dx, districts[i].center[1], z + dz})) {
                            around.push_back(i);
                            break;
                        }
                }
                for (const auto center : under) {
                    ++points;
                    const auto resident = world::resident_districts(districts, city.exterior, center, {x, y, z});
                    for (const auto district : around) {
                        ++near;
                        const auto at = std::find(resident.begin(), resident.end(), district);
                        if (at == resident.end()) {
                            if (!absent++) std::printf("absent %s at %.0f,%.0f,%.0f in %s\n", districts[district].name.c_str(),
                                                       static_cast<double>(x), static_cast<double>(y),
                                                       static_cast<double>(z), districts[center].name.c_str());
                        } else worst = std::max(worst, static_cast<std::size_t>(at - resident.begin()));
                    }
                }
            }
    std::printf("points=%zu near=%zu absent=%zu worst_rank=%zu\n", points, near, absent, worst);
    CHECK(points > 10000);
    CHECK_EQ(absent, std::size_t{0});
}

OPENUSM_TEST(DistrictStreamer, one_load_at_a_time_in_priority_order) {
    using Kind = world::DistrictStreamer::Action::Kind;
    using State = world::DistrictStreamer::State;
    world::DistrictStreamer streamer(3);
    CHECK(streamer.ranking_due({0, 0, 0}));
    streamer.prioritize({0, 0, 0}, {{5, 0}, {6, 10}, {7, 20}, {8, 30}});
    CHECK_EQ(streamer.ideal().size(), std::size_t{3});  // 0x543190 stops at the slot count
    CHECK(!streamer.is_ideal(8));
    CHECK(!streamer.ranking_due({4, 0, 0}));  // exactly 4 m: not greater than 16
    CHECK(streamer.ranking_due({0, 4.1f, 0}));  // height counts
    auto action = streamer.advance(true);
    CHECK(action.kind == Kind::Load && action.district == 5);
    CHECK(streamer.advance(false).kind == Kind::None);  // the disk is busy
    streamer.finish(5);
    action = streamer.advance(true);
    CHECK(action.kind == Kind::Load && action.district == 6);
    streamer.finish(6);
    CHECK(!streamer.settled());
    CHECK(streamer.advance(true).district == 7);
    CHECK(streamer.state(7) == State::Loading);
    streamer.finish(7);
    CHECK(streamer.settled());
    CHECK(streamer.advance(true).kind == Kind::None);
}

OPENUSM_TEST(DistrictStreamer, a_district_stays_until_its_slot_is_needed) {
    using Kind = world::DistrictStreamer::Action::Kind;
    world::DistrictStreamer streamer(3);
    for (const std::size_t district : {1u, 2u}) CHECK(streamer.adopt(district));
    // A free slot: the old districts stay while the new one loads.
    streamer.prioritize({0, 0, 0}, {{3, 0}});
    CHECK(streamer.advance(true).kind == Kind::Load);
    streamer.finish(3);
    // Full: one slot is emptied per frame, the lowest first, needed or not.
    auto action = streamer.advance(true);
    CHECK(action.kind == Kind::Evict && action.district == 1);
    CHECK(streamer.advance(true).kind == Kind::None);  // 2 stays: a slot is free
    CHECK(streamer.adopt(4));
    CHECK(!streamer.adopt(9));  // no slot
    // A load that stopped being ideal is cancelled once nothing can be evicted.
    streamer.prioritize({9, 0, 0}, {{3, 0}, {6, 1}, {4, 2}});
    CHECK(streamer.advance(true).kind == Kind::Evict);
    CHECK(streamer.advance(true).kind == Kind::Load);
    streamer.prioritize({18, 0, 0}, {{3, 0}, {4, 1}, {7, 2}});
    action = streamer.advance(false);
    CHECK(action.kind == Kind::Cancel && action.district == 6);
    CHECK(streamer.advance(true).district == 7);
    streamer.drop(7);
    CHECK(streamer.advance(true).district == 7);
    streamer.invalidate();
    CHECK(streamer.ranking_due({18, 0, 0}));
}

OPENUSM_TEST(DistrictStreamer, crossing_a_border_back_and_forth_loads_nothing) {
    // Nine districts in a row, eight slots, the hero crossing one border: the
    // ranking follows the distance, not the region he is in.
    std::vector<PcDistrict> row(9);
    for (std::size_t i = 0; i < row.size(); ++i) {
        row[i].center = {static_cast<float>(i) * 200, 735, 0};
        row[i].half_axes = {{{100, 0, 0}, {0, 735, 0}, {0, 0, 100}}};
        if (i) row[i].neighbors.push_back(static_cast<std::uint32_t>(i - 1));
        if (i + 1 < row.size()) row[i].neighbors.push_back(static_cast<std::uint32_t>(i + 1));
    }
    const std::vector<bool> all(row.size(), true);
    world::DistrictStreamer streamer;
    std::size_t loads = 0;
    for (int step = 0; step < 400; ++step) {
        const float x = 500 + (step % 40 < 20 ? -10.0f : 10.0f) * static_cast<float>(step % 20) / 10;
        const std::size_t region = x < 500 ? 2 : 3;
        const PcWorldPoint hero{x, 735, 0};  // level with the centres: distances along x only
        if (streamer.ranking_due(hero))
            streamer.prioritize(hero, world::ideal_districts(row, all, region, hero));
        const auto action = streamer.advance(true);
        loads += action.kind == world::DistrictStreamer::Action::Kind::Load;
        streamer.finish(action.district);
    }
    CHECK_EQ(loads, world::kCityDistrictSlots - 1);  // the seven within 600 m, once each
}

OPENUSM_TEST(DistrictStreaming, forced_regions_get_priority_zero) {
    std::vector<PcDistrict> row(6);
    for (std::size_t i = 0; i < row.size(); ++i) {
        row[i].center = {static_cast<float>(i) * 200, 0, 0};
        row[i].half_axes = {{{100, 0, 0}, {0, 10, 0}, {0, 0, 100}}};
        if (i) row[i].neighbors.push_back(static_cast<std::uint32_t>(i - 1));
        if (i + 1 < row.size()) row[i].neighbors.push_back(static_cast<std::uint32_t>(i + 1));
    }
    auto open = std::vector<bool>(row.size(), true);
    const auto ideal = world::ideal_districts(row, open, 0, {0, 0, 0}, 600, {3, 5});
    CHECK(ideal[1].district == 3 && ideal[1].priority == 0.0f);
    CHECK(ideal[2].district == 5);  // beyond MAX_STREAMING_DISTANCE, still listed
    open[5] = false;
    CHECK_EQ(world::ideal_districts(row, open, 0, {0, 0, 0}, 600, {5}).back().district, std::size_t{3});  // 500 m; 4 is at 700
}

// The same coverage while the hero travels, with the viewer's margin for the
// districts that already have a slot: at every ranking the footprints within
// 8 m of him are ideal, and a walk back and forth over any border settles.
OPENUSM_TEST(DistrictStreamingCorpus, the_resident_margin_never_hides_the_ground) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    using Kind = world::DistrictStreamer::Action::Kind;
    const auto city = read_city_graph(root);
    const auto& districts = city.districts;
    CHECK_EQ(districts.size(), std::size_t{229});
    const auto region = [&](const PcWorldPoint& at, std::size_t current) {
        if (districts[current].contains({at[0], districts[current].center[1], at[2]})) return current;
        for (std::size_t i = 0; i < districts.size(); ++i)
            if (city.exterior[i] && districts[i].contains({at[0], districts[i].center[1], at[2]})) return i;
        return districts.size();
    };
    const std::array<std::array<float, 2>, 5> margins{{{0, 0}, {8, 0}, {-8, 0}, {0, 8}, {0, -8}}};
    std::size_t rankings = 0, absent = 0, border_loads = 0, borders = 0;
    std::uint32_t seed = 1;
    const auto random = [&seed] { return (seed = seed * 1664525u + 1013904223u) >> 16; };
    for (std::size_t start = 0; start < districts.size(); ++start) {
        if (!city.exterior[start]) continue;
        world::DistrictStreamer streamer;
        std::size_t current = start;
        PcWorldPoint at = districts[start].center;
        at[1] = 10;
        const auto rank = [&](float margin) {
            std::size_t loads = 0;
            if (!streamer.ranking_due(at)) return loads;
            streamer.prioritize(at, streamer.prefer_resident(
                world::ideal_districts(districts, city.exterior, current, at), districts, city.exterior, at, margin));
            for (;;) {
                const auto action = streamer.advance(true);
                if (action.kind == Kind::None) break;
                loads += action.kind == Kind::Load;
                streamer.finish(action.district);
            }
            return loads;
        };
        float angle = 0;
        for (int step = 0; step < 1500; ++step) {
            if (step % 60 == 0) angle = static_cast<float>(random() % 628) * 0.01f;
            const PcWorldPoint next{at[0] + 5 * std::cos(angle), 10, at[2] + 5 * std::sin(angle)};
            const auto entered = region(next, current);
            if (entered == districts.size()) { angle += 2.0f; continue; }
            at = next;
            current = entered;
            static_cast<void>(rank(world::kResidentMargin));
            ++rankings;
            for (std::size_t i = 0; i < districts.size(); ++i) {
                if (!city.exterior[i]) continue;
                const bool near = std::any_of(margins.begin(), margins.end(), [&](const auto& m) {
                    return districts[i].contains({at[0] + m[0], districts[i].center[1], at[2] + m[1]});
                });
                absent += near && streamer.state(i) != world::DistrictStreamer::State::Ready;
            }
        }
        // 12 m to each side of the last point, twenty times.
        const auto middle = at;
        std::size_t late = 0;
        for (int pass = 0; pass < 40; ++pass) {
            const float side = pass % 2 ? 12.0f : -12.0f;
            const PcWorldPoint to{middle[0] + side * std::cos(angle), 10, middle[2] + side * std::sin(angle)};
            const auto entered = region(to, current);
            if (entered == districts.size()) break;
            at = to;
            current = entered;
            const auto loads = rank(world::kResidentMargin);
            if (pass >= 2) late += loads;
        }
        border_loads += late;
        ++borders;
    }
    std::printf("rankings=%zu absent=%zu borders=%zu late_loads=%zu\n", rankings, absent, borders, border_loads);
    CHECK(rankings > 10000);
    CHECK_EQ(absent, std::size_t{0});
    CHECK_EQ(border_loads, std::size_t{0});
}
