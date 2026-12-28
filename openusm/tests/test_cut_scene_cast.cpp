// world/cut_scene_cast: the cut_scene_player's segment effects (N05), its
// actor release (N05) and the drawable objects of a cut (U21). Synthetic
// cases test the software; the corpus case (OPENUSM_CORPUS) measures the
// population the rules are applied to, with positive controls printed first.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/conglomerate_nodes.h"
#include "format/cut_scene.h"
#include "format/entity_variant.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/entity_mesh.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "world/mission_natives.h"
#include "format/scene_stream.h"
#include "test_harness.h"
#include "world/cut_scene_cast.h"

using namespace openusm::format;
using namespace openusm::world::cut_cast;
using openusm::retail_hash;

OPENUSM_TEST(CutSceneCast, segment_effects_follow_the_segment_bytes) {
    CutSegment s;
    s.keep_list_8 = true;
    s.keep_pedestrians = true;
    s.keep_traffic = true;
    s.lighting_preset = -1;
    auto e = segment_effects(s);
    CHECK_FALSE(e.time_of_day.has_value());
    CHECK_FALSE(e.civilians_off || e.traffic_off || e.clear_player_list || e.hero_suspended || e.flag_5104e0_off);
    // 0x408790 only writes g_TOD for 0..3.
    for (int preset : {0, 1, 2, 3}) {
        s.lighting_preset = preset;
        e = segment_effects(s);
        CHECK_TRUE(e.time_of_day.has_value());
        CHECK_EQ(*e.time_of_day, static_cast<std::size_t>(preset));
    }
    s.lighting_preset = 4;
    CHECK_FALSE(segment_effects(s).time_of_day.has_value());
    s.lighting_preset = -2;
    CHECK_FALSE(segment_effects(s).time_of_day.has_value());
    // The corpus' most common flags: f=0000110 keeps peds and traffic.
    s = {};
    s.keep_pedestrians = true;
    s.keep_traffic = true;
    s.hero_suspended = false;
    e = segment_effects(s);
    CHECK_TRUE(e.clear_player_list);  // +2 clear
    CHECK_FALSE(e.civilians_off);
    // S01_Fapr_IGC3: f=1000000 -> 0x5104E0 off, civilians and traffic off.
    s = {};
    s.flag_0 = true;
    s.sound_hash = retail_hash("S01_Fapr_IGC3");
    e = segment_effects(s);
    CHECK_TRUE(e.flag_5104e0_off && e.civilians_off && e.traffic_off);
    CHECK_EQ(e.sound_hash, retail_hash("S01_Fapr_IGC3"));
    // +6 alone also turns 0x5104E0 off and suspends the hero.
    s = {};
    s.hero_suspended = true;
    e = segment_effects(s);
    CHECK_TRUE(e.flag_5104e0_off && e.hero_suspended);
}

OPENUSM_TEST(CutSceneCast, world_toggles_only_turn_off) {
    SegmentEffects off;
    off.civilians_off = true;
    off.traffic_off = true;
    const auto a = apply_segment({}, off);
    CHECK_FALSE(a.civilians);
    CHECK_FALSE(a.traffic);
    // A segment that keeps them does not turn them back on.
    const auto b = apply_segment(a, SegmentEffects{});
    CHECK_FALSE(b.civilians);
    CHECK_FALSE(b.traffic);
    const auto c = apply_segment({true, true}, SegmentEffects{});
    CHECK_TRUE(c.civilians && c.traffic);
}

OPENUSM_TEST(CutSceneCast, clip_roles) {
    CHECK_TRUE(classify_clip(kSceneClipCamera, retail_hash("camera"), 0) == ClipRole::Camera);
    CHECK_TRUE(classify_clip(kSceneClipPanel, retail_hash("panel"), 0) == ClipRole::Panel);
    CHECK_TRUE(classify_clip(kSceneClipCharacter, retail_hash("mary_jane"), 0) == ClipRole::Character);
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("page_camera"), 0) == ClipRole::PageCamera);
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("morph"), 0) == ClipRole::MorphSlider);
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("ENTITY_EVENT"), 0) == ClipRole::EventMarker);
    // A class ENTITY_EVENT on another rig is still a marker.
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("ENTITY"), retail_hash("ENTITY_EVENT")) ==
               ClipRole::EventMarker);
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("ENTITY"), retail_hash("BACKPACK")) == ClipRole::Object);
    CHECK_TRUE(classify_clip(kSceneClipRigid, retail_hash("VCL_MODCAR"), 0) == ClipRole::Object);
    CHECK_TRUE(classify_clip(0x1234u, 0, 0) == ClipRole::Other);
}

OPENUSM_TEST(CutSceneCast, model_candidates_most_specific_first) {
    CutEntityEntry mj;
    mj.name = "MARY_JANE";
    mj.name_hash = retail_hash("MARY_JANE");
    mj.class_hash = retail_hash("MARY_JANE_LITE");
    mj.model_path = "characters\\mary_jane\\mary_jane";
    CutActorBinding b;
    b.entry = &mj;
    b.resolved_name = "MARY_JANE";
    b.source = CutActorSource::WorldOrSpawn;
    auto c = model_candidates(b, retail_hash("MARY_JANE"), retail_hash("MARY_JANE"));
    CHECK_EQ(c.size(), 2u);  // model path basename "mary_jane" == instance == rig (dedup by hash)
    CHECK_TRUE(c[0].source == ModelCandidate::Source::SpawnClass && c[0].hash == retail_hash("MARY_JANE_LITE"));
    CHECK_TRUE(c[1].source == ModelCandidate::Source::EntryModelPath && c[1].hash == retail_hash("mary_jane"));
    // A prop instance numbered after its class: MP5SA01 -> MP5_IGC.
    CutEntityEntry gun;
    gun.name = "MP5SA01";
    gun.class_hash = retail_hash("MP5_IGC");
    b.entry = &gun;
    b.resolved_name = "MP5SA01";
    c = model_candidates(b, retail_hash("MP5SA01"), retail_hash("ENTITY"));
    CHECK_EQ(c.size(), 3u);
    CHECK_EQ(c[0].hash, retail_hash("MP5_IGC"));
    CHECK_TRUE(c[1].source == ModelCandidate::Source::InstanceName);
    CHECK_TRUE(c[2].source == ModelCandidate::Source::Rig && c[2].hash == retail_hash("ENTITY"));
    // A script-list actor has no name of its own to look up.
    CutActorBinding list;
    list.resolved_name = "LIST_1";
    list.list_index = 1;
    list.source = CutActorSource::ScriptList;
    c = model_candidates(list, retail_hash("NURSE"), retail_hash("GMU_WMS"));
    CHECK_EQ(c.size(), 1u);
    CHECK_TRUE(c[0].source == ModelCandidate::Source::Rig);
    CHECK_TRUE(std::string(model_source_name(ModelCandidate::Source::EntryModelPath)) == "model_path");
}

OPENUSM_TEST(CutSceneCast, child_bone_is_one_based) {
    CHECK_FALSE(child_track_matrix(0, 20).has_value());   // the entity itself
    CHECK_EQ(*child_track_matrix(1, 20), 0u);
    CHECK_EQ(*child_track_matrix(20, 20), 19u);
    CHECK_FALSE(child_track_matrix(21, 20).has_value());
    // VCL_MODCAR in the S01 cut: BODY bone 2 -> matrix 1, POLICE_GEAR 32 -> 31.
    CHECK_EQ(*child_track_matrix(2, 49), 1u);
    CHECK_EQ(*child_track_matrix(32, 49), 31u);
}

OPENUSM_TEST(CutSceneCast, spawn_setup_and_police_children) {
    CHECK_TRUE(spawn_setup(0) == SpawnSetup::None);
    CHECK_TRUE(spawn_setup(2) == SpawnSetup::None);  // bit1 without bit0 is ignored (0x73E535)
    CHECK_TRUE(spawn_setup(1) == SpawnSetup::RandomVehicle);
    CHECK_TRUE(spawn_setup(3) == SpawnSetup::PoliceVehicle);
    const auto children = police_vehicle_children();
    CHECK_EQ(children.size(), 25u);
    std::size_t shown = 0;
    for (const auto& c : children) shown += c.visible;
    CHECK_EQ(shown, 9u);  // POLICE_GEAR + six N1 + two T2
    CHECK_TRUE(children.front().name == "POLICE_GEAR" && children.front().visible);
    const auto find = [&](const char* name) {
        return std::find_if(children.begin(), children.end(), [&](const auto& c) { return c.name == name; });
    };
    CHECK_TRUE(find("N2") != children.end() && !find("N2")->visible);
    CHECK_TRUE(find("T2_XTRAS_NOTINT") != children.end() && find("T2_XTRAS_NOTINT")->visible);
    CHECK_TRUE(find("BODY") == children.end());  // untouched: keeps its default
}

OPENUSM_TEST(CutSceneCast, object_parts_bind_children_and_hide_police_groups) {
    Pcmesh mesh;
    mesh.meshes.resize(3);
    std::vector<ConglomerateNode> nodes;
    const auto node = [&](std::uint16_t bone, const char* name, std::uint32_t flags) {
        ConglomerateNode n;
        n.bone = bone;
        n.flags = flags;
        n.name_hash = retail_hash(name);
        nodes.push_back(n);
    };
    node(4, "T2", kConglomNodeMesh);
    node(2, "BODY", kConglomNodeMesh);
    node(3, "N2", kConglomNodeMesh);
    node(5, "driver_node", 0x8000);  // not drawn
    auto parts = object_parts(nodes, mesh, SpawnSetup::None);
    CHECK_TRUE(parts.has_value());
    CHECK_EQ(parts->size(), 3u);
    // Children in bone order bind to meshes 0..2 and ride matrix bone-1.
    CHECK_EQ((*parts)[0].mesh, 0u);
    CHECK_EQ((*parts)[0].matrix, 1u);
    CHECK_EQ((*parts)[0].child_name, retail_hash("BODY"));
    CHECK_EQ((*parts)[2].matrix, 3u);
    parts = object_parts(nodes, mesh, SpawnSetup::PoliceVehicle);
    CHECK_TRUE(parts.has_value());
    CHECK_EQ(parts->size(), 2u);  // N2 hidden, BODY and T2 shown
    CHECK_EQ((*parts)[1].child_name, retail_hash("T2"));
    // A child count that does not match the meshes is refused.
    mesh.meshes.resize(2);
    CHECK_FALSE(object_parts(nodes, mesh, SpawnSetup::None).has_value());
    // No drawn children: every mesh rides matrix 0.
    mesh.meshes.resize(2);
    parts = object_parts({}, mesh, SpawnSetup::PoliceVehicle);
    CHECK_TRUE(parts.has_value());
    CHECK_EQ(parts->size(), 2u);
    CHECK_EQ((*parts)[1].mesh, 1u);
    CHECK_EQ((*parts)[1].matrix, 0u);
    // With a bone for each piece after the root, each rides its own.
    parts = object_parts({}, mesh, SpawnSetup::None, nullptr, 3);
    CHECK_TRUE(parts.has_value());
    CHECK_EQ((*parts)[0].matrix, 1u);
    CHECK_EQ((*parts)[1].matrix, 2u);
    parts = object_parts({}, mesh, SpawnSetup::None, nullptr, 6);
    CHECK_EQ((*parts)[1].matrix, 0u);
}

OPENUSM_TEST(CutSceneCast, police_livery_frames) {
    CHECK_EQ(police_ifl_frame(retail_hash("BODY")), 1u);
    CHECK_EQ(police_ifl_frame(retail_hash("POLICE_GEAR")), 1u);
    CHECK_EQ(police_ifl_frame(0), 1u);  // the entity itself
    CHECK_EQ(police_ifl_frame(retail_hash("N1_XTRAS_NOTINT")), 0u);
    CHECK_EQ(police_ifl_frame(retail_hash("T2_XTRAS_NOTINT")), 0u);
    CHECK_EQ(police_ifl_frame(retail_hash("N2_XTRAS_NOTINT")), 1u);  // hidden anyway, still locked by the entity call
}

OPENUSM_TEST(CutSceneCast, random_vehicle_setup_draws) {
    // rand values: colour (32767*13)>>15 = 12, front 0 -> N1, rear (0x5555*3)>>15 = 1 -> T2.
    const std::vector<std::uint32_t> values{0x7FFF, 0, 0x5555};
    std::size_t at = 0;
    const auto look = cut_random_vehicle_appearance([&] { return values[at++]; });
    CHECK_EQ(at, 3u);
    CHECK_EQ(look.color_index, 12u);
    CHECK_EQ(look.front, 0);
    CHECK_EQ(look.rear, 1);
    const auto color = openusm::world::kCarColors[12], white = openusm::world::kCarColors[0];
    const auto state = [&](const char* name) { return openusm::world::vehicle_node_state(look, name); };
    CHECK_TRUE(state("N1").visible && state("N1").color == color);
    CHECK_TRUE(state("N1_D").visible && state("N1_D").color == color);
    CHECK_TRUE(state("N1_D_WINDOW_NOTINT").visible && state("N1_D_WINDOW_NOTINT").color == white);
    CHECK_TRUE(state("N1_XTRAS_NOTINT").color == white);
    CHECK_TRUE(!state("N2").visible && !state("N5_P").visible);
    CHECK_TRUE(state("T2").visible && state("T2").color == color && state("T2_XTRAS_NOTINT").color == white);
    CHECK_TRUE(!state("T1").visible && !state("T3_XTRAS_NOTINT").visible);
    CHECK_TRUE(state("BODY").visible && state("BODY").color == color);
    CHECK_TRUE(!state("POLICE_GEAR").visible);
    // 6 + 6 + 6 front calls, 2 + 2 + 2 rear calls, BODY, POLICE_GEAR.
    CHECK_EQ(look.calls.size(), 26u);
    // Front draw 2 shows N5; rear draw 2 shows T3.
    const std::vector<std::uint32_t> high{0, 0x7FFF, 0x7FFF};
    at = 0;
    const auto other = cut_random_vehicle_appearance([&] { return high[at++]; });
    CHECK_TRUE(openusm::world::vehicle_node_state(other, "N5").visible);
    CHECK_TRUE(!openusm::world::vehicle_node_state(other, "N1").visible);
    CHECK_TRUE(openusm::world::vehicle_node_state(other, "T3").visible);
    CHECK_EQ(other.color_index, 0u);
}

OPENUSM_TEST(CutSceneCast, anchor_frame_moves_clips_with_the_anchor) {
    const AnchorFrame identity{};
    const std::array<float, 3> p{1, 2, 3};
    CHECK_TRUE(anchor_point(identity, p) == p);
    const AnchorFrame quarter{{10, 0, -5}, 1.5707964f};  // +Z -> +X
    const auto moved = anchor_point(quarter, {0, 1, 2});
    CHECK_TRUE(std::abs(moved[0] - 12) < 1e-5f && std::abs(moved[1] - 1) < 1e-5f && std::abs(moved[2] + 5) < 1e-5f);
    // The viewer's camera axes (rows of the quaternion matrix) turn the same way.
    const auto axes = [](const std::array<float, 4>& q) {
        const auto [x, y, z, w] = q;
        return std::array<float, 6>{2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y),
                                    2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)};
    };
    const auto turned = axes(anchor_camera_rotation(quarter, {0, 0, 0, 1}));
    CHECK_TRUE(std::abs(turned[0] - 1) < 1e-5f && std::abs(turned[2]) < 1e-5f && std::abs(turned[4] - 1) < 1e-5f);
    // Any camera: its forward turns like a vector of the frame.
    const float h = 0.70710678f;
    const auto before = axes({0, h, 0, h});
    const auto back = axes(anchor_camera_rotation(quarter, {0, h, 0, h}));
    const auto expect = anchor_vector(quarter, {before[0], before[1], before[2]});
    CHECK_TRUE(std::abs(back[0] - expect[0]) < 1e-5f && std::abs(back[2] - expect[2]) < 1e-5f);
    // Region names match districts without case.
    openusm::format::CutSegment segment;
    segment.regions = {"fm_int_c", "FM", "ZZ"};
    const auto found = segment_region_indices(segment, {"FL", "FM", "FM_INT_C"});
    CHECK_TRUE((found == std::vector<std::size_t>{2, 1}));
}

OPENUSM_TEST(CutSceneCast, game_view_camera_round_trips) {
    const auto axes = [](const std::array<float, 4>& q) {
        const auto [x, y, z, w] = q;
        return std::array<float, 6>{2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y),
                                    2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)};
    };
    // Several directions, including straight down the axes (each branch of the conversion).
    const std::array<std::array<float, 3>, 5> forwards{{{0, 0, 1}, {1, 0, 0}, {0, 0, -1}, {0.6f, -0.3f, 0.74f},
                                                        {-0.7f, 0.1f, -0.7f}}};
    for (const auto& f : forwards) {
        const float l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        const std::array<float, 3> forward{f[0] / l, f[1] / l, f[2] / l};
        const auto got = axes(camera_rotation_from_axes(forward, {0, 1, 0}));
        CHECK_TRUE(std::abs(got[0] - forward[0]) < 1e-4f && std::abs(got[1] - forward[1]) < 1e-4f &&
                   std::abs(got[2] - forward[2]) < 1e-4f);
        CHECK_TRUE(got[4] > 0.5f);  // up stays up
    }
    const AnchorFrame frame{{5, 1, -3}, 0.8f};
    const std::array<float, 3> p{2, 3, 4};
    const auto back = anchor_point(frame, unanchor_point(frame, p));
    CHECK_TRUE(std::abs(back[0] - 2) < 1e-4f && std::abs(back[1] - 3) < 1e-4f && std::abs(back[2] - 4) < 1e-4f);
    const auto q = camera_rotation_from_axes({0.6f, 0, 0.8f}, {0, 1, 0});
    const auto again = axes(anchor_camera_rotation(frame, unanchor_camera_rotation(frame, q)));
    const auto want = axes(q);
    CHECK_TRUE(std::abs(again[0] - want[0]) < 1e-4f && std::abs(again[2] - want[2]) < 1e-4f);
}

OPENUSM_TEST(CutSceneCast, lens_angle_is_horizontal_over_the_view) {
    // CAMERA_FOV 90 degrees at 4:3 is 73.74 degrees vertically (spider_camera).
    const float v = lens_vertical_fov(1.5707964f, kRetailViewHeightOverWidth);
    CHECK_TRUE(std::abs(v - 1.2870022f) < 1e-5f);
    // A square panel keeps the angle; a tall panel opens it vertically.
    CHECK_TRUE(std::abs(lens_vertical_fov(0.7f, 1.0f) - 0.7f) < 1e-6f);
    CHECK_TRUE(lens_vertical_fov(0.7f, 2.0f) > 0.7f);
    // 0x73A2A1: a panel taller than 4:3 keeps the 4:3 vertical angle.
    CHECK_TRUE(panel_horizontal_fov(0.7f, 0.5f) == 0.7f);
    CHECK_TRUE(std::abs(lens_vertical_fov(panel_horizontal_fov(0.7f, 2.0f), 2.0f) -
                        lens_vertical_fov(0.7f, kRetailViewHeightOverWidth)) < 1e-6f);
    // Round trip: tan(v/2) = tan(h/2) * h/w.
    const float h = 0.9f, aspect = 0.5625f;
    CHECK_TRUE(std::abs(std::tan(lens_vertical_fov(h, aspect) * 0.5f) - std::tan(h * 0.5f) * aspect) < 1e-6f);
}

OPENUSM_TEST(CutSceneCast, parked_actor_is_frozen_with_his_arms_out) {
    using Track = std::vector<std::array<float, 3>>;
    // Venom in the tree of V01_IGC1_2_PACK, every packet.
    const Track chest(60, {127.24f, 2.27f, -705.92f});
    Track left(60, {127.02f, 2.45f, -707.54f});
    const Track right(60, {127.75f, 2.44f, -704.36f});
    CHECK_TRUE(parked_in_rest_pose(left, right, chest));
    left[40][1] += 0.2f;  // he moves
    CHECK_TRUE(!parked_in_rest_pose(left, right, chest));
    const Track down(60, {127.0f, 1.2f, -706.5f});  // frozen, an arm down
    CHECK_TRUE(!parked_in_rest_pose(down, right, chest));
    CHECK_TRUE(!parked_in_rest_pose({}, {}, {}));
}

OPENUSM_TEST(CutSceneCast, actor_release_rules) {
    CutEntityEntry kept;
    kept.keep_after_cut = true;
    kept.end_anim_hash = retail_hash("Idle_No_Blend");
    kept.end_anim_set_hash = retail_hash("usmIdl");
    CutEntityEntry dropped;
    auto r = actor_release(&dropped, true);
    CHECK_TRUE(r.destroy && !r.detach && !r.end_anim);
    r = actor_release(nullptr, true);
    CHECK_TRUE(r.destroy);
    r = actor_release(&kept, true);
    CHECK_TRUE(!r.destroy && r.detach);
    CHECK_EQ(r.end_anim, retail_hash("Idle_No_Blend"));
    CHECK_EQ(r.end_anim_set, retail_hash("usmIdl"));
    // A pre-existing actor is detached whether or not its entry says keep.
    r = actor_release(&dropped, false);
    CHECK_TRUE(!r.destroy && r.detach && !r.end_anim);
    r = actor_release(nullptr, false);
    CHECK_TRUE(r.detach && !r.end_anim && !r.end_placement);
    kept.has_end_placement = true;
    CHECK_TRUE(actor_release(&kept, false).end_placement);
}

namespace {

std::map<std::uint32_t, std::string> dictionary(const std::filesystem::path& path) {
    std::map<std::uint32_t, std::string> out;
    const auto bytes = openusm::fs::read_file(path.string());
    if (!bytes) return out;
    std::string text(bytes->begin(), bytes->end());
    std::size_t at = 0;
    while (at < text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        auto line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto tab = line.find('\t');
        if (tab == std::string::npos || line.rfind("0x", 0) != 0) continue;
        out[static_cast<std::uint32_t>(std::stoul(line.substr(0, tab), nullptr, 16))] = line.substr(tab + 1);
    }
    return out;
}

}  // namespace

// Corpus: every rigid (0x10200) clip of every CUT-played stream is classified
// and every Object resolves to a mesh through model_candidates; the drawn
// conglomerate child bones fit their skeleton; the lighting presets stay in
// -1..3.
OPENUSM_TEST(CutSceneCastCorpus, every_object_clip_has_a_model) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to measure the CUT cast");
    const std::filesystem::path root = root_env;
    const auto names = dictionary(root / "string_hash_dictionary.txt");
    const auto name = [&](std::uint32_t h) {
        const auto it = names.find(h);
        if (it != names.end()) return it->second;
        char buf[16];
        std::snprintf(buf, sizeof buf, "%08X", h);
        return std::string(buf);
    };
    std::set<std::uint32_t> meshes, skeleton_names, entities;
    std::map<std::uint32_t, std::vector<std::uint8_t>> scn;   // SCNANIMS streams
    std::map<std::uint32_t, std::size_t> skeleton_matrices;  // generic rig +0x60 (pcanim_preview generic_rig)
    struct Conglom { std::uint32_t hash; std::vector<ConglomerateNode> nodes; };
    std::vector<Conglom> congloms;
    struct CutRow { std::string pack; std::uint32_t hash; std::vector<std::uint8_t> bytes;
                    std::map<std::uint32_t, std::vector<std::uint8_t>> local; };
    std::vector<CutRow> cuts;
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(root))
        if (e.path().extension() == ".PCPACK") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    files.push_back(root.parent_path() / "SCNANIMS_PC.PAK");
    for (const auto& path : files) {
        const auto bytes = openusm::fs::read_file(path.string());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        const bool scnanims = path.extension() == ".PAK";
        std::map<std::uint32_t, std::vector<std::uint8_t>> local;
        for (const auto& row : dir->tl_entries) {
            if (!row.payload_size) continue;
            if (row.tl_type == 2) meshes.insert(row.name_hash);
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            if (row.tl_type == 11) {
                skeleton_names.insert(row.name_hash);
                std::uint32_t version = 0, count = 0;
                if (view->size >= 0x64) {
                    std::memcpy(&version, view->data + 4, 4);
                    std::memcpy(&count, view->data + 0x60, 4);
                }
                if (version == kSceneClipRigid) skeleton_matrices.try_emplace(row.name_hash, count);
            }
            if (row.tl_type == kSceneAnimTlType) {
                auto& slot = scnanims ? scn[row.name_hash] : local[row.name_hash];
                if (slot.empty()) slot.assign(view->data, view->data + view->size);
            }
        }
        for (const auto& row : dir->generic_entries) {
            if (!row.payload_size) continue;
            if (row.key_type == 21) meshes.insert(row.name_hash);
            if (row.key_type == kEntityKeyType) {
                entities.insert(row.name_hash);
                if (const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row)) {
                    auto nodes = parse_conglomerate_nodes(view->data, view->size);
                    if (std::any_of(nodes.begin(),nodes.end(),[](const auto& node) { return node.has_mesh(); }))
                        congloms.push_back({row.name_hash, std::move(nodes)});
                }
            }
        }
        if (scnanims) continue;
        for (const auto& row : dir->generic_entries)
            if (row.key_type == kCutSceneKeyType && row.payload_size)
                if (const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row))
                    cuts.push_back({path.stem().string(), row.name_hash,
                                    std::vector<std::uint8_t>(view->data, view->data + view->size), local});
    }
    // Positive controls first: the index found meshes, a known prop mesh and
    // the marker skeleton; ENTITY_EVENT has no mesh of its own.
    std::printf("    [cast] meshes=%zu skeletons=%zu entities=%zu cuts=%zu scn_streams=%zu congloms=%zu\n",
                meshes.size(), skeleton_names.size(), entities.size(), cuts.size(), scn.size(), congloms.size());
    CHECK_TRUE(meshes.count(retail_hash("ROOKIE_COPGUN")) != 0);
    CHECK_TRUE(skeleton_names.count(retail_hash("entity_event")) != 0);
    CHECK_TRUE(entities.count(retail_hash("entity_event")) != 0);
    CHECK_FALSE(meshes.count(retail_hash("entity_event")) != 0);

    std::map<ClipRole, std::size_t> roles;
    std::map<ModelCandidate::Source, std::size_t> sources;
    std::size_t objects = 0, resolved = 0, presets_in_range = 0, segments = 0;
    std::map<int, std::size_t> presets;
    for (const auto& c : cuts) {
        const auto cut = parse_cut_scene(c.bytes.data(), c.bytes.size());
        if (!cut) continue;
        for (std::size_t s = 0; s < cut->segments.size(); ++s) {
            ++segments;
            const auto preset = cut->segments[s].lighting_preset;
            ++presets[preset];
            presets_in_range += preset >= -1 && preset <= 3;
            for (const auto hash : segment_scene_anim_hashes(*cut, cut->segments[s])) {
                const auto& pool = cut->streamed ? scn : c.local;
                const auto it = pool.find(hash);
                if (it == pool.end()) continue;
                const auto stream = parse_scene_stream(it->second.data(), it->second.size());
                if (!stream) continue;
                std::set<std::uint32_t> seen;
                for (const auto& packet : stream->packets)
                    for (const auto& clip : packet.clips) {
                        if (!seen.insert(clip.instance ^ (clip.rig * 31u)).second) continue;
                        const auto binding = bind_cut_actor(*cut, s, clip.instance, name(clip.instance));
                        const auto role = classify_clip(clip.kind, clip.rig, binding.spawn_class);
                        ++roles[role];
                        if (role != ClipRole::Object) continue;
                        ++objects;
                        bool found = false;
                        for (const auto& candidate : model_candidates(binding, clip.instance, clip.rig))
                            if (meshes.count(candidate.hash)) {
                                ++sources[candidate.source];
                                found = true;
                                break;
                            }
                        resolved += found;
                        if (!found)
                            std::printf("    [cast] UNRESOLVED %s %s inst=%s rig=%s\n", c.pack.c_str(),
                                        name(c.hash).c_str(), name(clip.instance).c_str(), name(clip.rig).c_str());
                    }
            }
        }
    }
    std::printf("    [cast] roles camera=%zu panel=%zu character=%zu page=%zu morph=%zu marker=%zu object=%zu other=%zu\n",
                roles[ClipRole::Camera], roles[ClipRole::Panel], roles[ClipRole::Character], roles[ClipRole::PageCamera],
                roles[ClipRole::MorphSlider], roles[ClipRole::EventMarker], roles[ClipRole::Object], roles[ClipRole::Other]);
    std::printf("    [cast] objects=%zu resolved=%zu by class=%zu model_path=%zu instance=%zu rig=%zu\n", objects, resolved,
                sources[ModelCandidate::Source::SpawnClass], sources[ModelCandidate::Source::EntryModelPath],
                sources[ModelCandidate::Source::InstanceName], sources[ModelCandidate::Source::Rig]);
    for (const auto& [p, n] : presets) std::printf("    [cast] lighting_preset %d: %zu segments\n", p, n);
    CHECK_TRUE(objects > 0);
    CHECK_EQ(resolved, objects);
    CHECK_TRUE(roles[ClipRole::EventMarker] > 0);
    CHECK_EQ(presets_in_range, segments);

    // Conglomerate child bones against their own skeleton's matrix count.
    std::size_t with_skeleton = 0, fits = 0, equal = 0;
    bool debris_seen = false;
    for (const auto& c : congloms) {
        const auto it = skeleton_matrices.find(c.hash);
        if (it == skeleton_matrices.end()) continue;
        ++with_skeleton;
        const auto drawn_nodes = conglomerate_mesh_nodes(c.nodes);
        CHECK_TRUE(drawn_nodes.has_value() && !drawn_nodes->empty());
        const auto max_bone = drawn_nodes->back().bone;
        fits += child_track_matrix(max_bone, it->second).has_value();
        equal += max_bone == it->second;
        if (!child_track_matrix(max_bone, it->second))
            std::printf("    [cast] child bone outside %s: max=%u matrices=%zu\n", name(c.hash).c_str(), max_bone,
                        it->second);
        if (c.hash == retail_hash("FX_HJDEBRIS")) {
            CHECK_EQ(c.nodes.size(), std::size_t{6});
            CHECK_EQ(drawn_nodes->size(), std::size_t{5});
            CHECK_EQ(max_bone, 6u);
            debris_seen = true;
        }
    }
    std::printf("    [cast] conglomerates with a skeleton=%zu fit=%zu max_bone==matrices=%zu\n", with_skeleton, fits, equal);
    CHECK_TRUE(with_skeleton > 0);
    CHECK_TRUE(debris_seen);
    CHECK_EQ(fits, with_skeleton);
}

// VCL_MODCAR as the S01 cut spawns it (COP_CAR, spawn flags 3): the generic
// binding gives the same 14 pieces the hand-fitted S01 table drew, except
// that retail 0x73E440 shows the T2 rear group where that table drew T1.
OPENUSM_TEST(CutSceneCastCorpus, fail_panels_are_city_arena_cuts) {
    // N05: mission_fail_spidey / venom create these through create_cut_scene
    // (filespec name, string_hash). Positive control: the hash resolves to a
    // CUT row of CITY_ARENA with one segment and one scene anim.
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read CITY_ARENA");
    const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / "CITY_ARENA.PCPACK").string());
    CHECK_TRUE(bytes.has_value());
    const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(dir.has_value());
    for (const char* script_name : {"cutscenes\\in_game\\spidey_failpanel", "cutscenes\\in_game\\venom_failpanel"}) {
        namespace mn = openusm::world;
        const auto hash = mn::script_string_hash(mn::cut_scene_resource_name(script_name));
        std::size_t found = 0;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != kCutSceneKeyType || row.name_hash != hash || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            CHECK_TRUE(view.has_value());
            const auto cut = parse_cut_scene(view->data, view->size);
            CHECK_TRUE(cut.has_value());
            CHECK_EQ(cut->segments.size(), 1u);
            CHECK_EQ(segment_scene_anim_hashes(*cut, cut->segments[0]).size(), 1u);
            CHECK_TRUE(cut->disable_physics && !cut->skippable);
            ++found;
        }
        std::printf("    [cast] %s -> %08X rows=%zu\n", script_name, hash, found);
        CHECK_EQ(found, 1u);
    }
}

OPENUSM_TEST(CutSceneCastCorpus, police_modcar_parts) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read VCL_MODCAR");
    const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / "CITY_ARENA.PCPACK").string());
    CHECK_TRUE(bytes.has_value());
    const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(dir.has_value());
    const auto hash = retail_hash("VCL_MODCAR");
    std::optional<PcPackPayloadView> entity, mesh;
    for (const auto& row : dir->generic_entries)
        if (row.key_type == kEntityKeyType && row.name_hash == hash && row.payload_size)
            if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) entity = *v;
    for (const auto& row : dir->tl_entries)
        if (row.tl_type == 2 && row.name_hash == hash && row.payload_size)
            if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) mesh = *v;
    CHECK_TRUE(entity.has_value() && mesh.has_value());
    const auto parsed = parse_pcmesh(mesh->data, mesh->size);
    CHECK_TRUE(parsed.has_value());
    const auto nodes = parse_conglomerate_nodes(entity->data, entity->size);
    const auto all = object_parts(nodes, *parsed, SpawnSetup::None);
    const auto police = object_parts(nodes, *parsed, SpawnSetup::PoliceVehicle);
    CHECK_TRUE(all.has_value() && police.has_value());
    std::printf("    [cast] VCL_MODCAR drawn=%zu police=%zu\n", all->size(), police->size());
    CHECK_EQ(all->size(), 30u);
    std::vector<std::size_t> matrices;
    for (const auto& part : *police) matrices.push_back(part.matrix);
    const std::vector<std::size_t> expected{1, 2, 3, 4, 5, 6, 7, 22, 23, 31, 35, 37, 39, 41};
    CHECK_TRUE(matrices == expected);
    // The former S01 hand table (mesh suffix -> matrix): equal but for T1/T2.
    const std::vector<std::pair<std::size_t, std::size_t>> hand{{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {6, 7},
        {19, 20}, {20, 21}, {25, 31}, {26, 35}, {27, 37}, {28, 39}, {29, 41}};
    std::size_t same = 0;
    for (const auto& [m, matrix] : hand)
        for (const auto& part : *police) same += part.mesh == m && part.matrix == matrix;
    CHECK_EQ(same, 12u);
    for (const auto& [m, matrix] : hand)
        for (const auto& part : *all)
            if (part.mesh == m) CHECK_EQ(part.matrix, matrix);  // the binding itself agrees everywhere
    // 0x6C25D0 on the same entity: every front / rear draw leaves one N row
    // (6 children), one T row (2), BODY and the 4 unnamed children: 13 of 30.
    for (std::uint32_t front = 0; front < 3; ++front)
        for (std::uint32_t rear = 0; rear < 3; ++rear) {
            const std::vector<std::uint32_t> values{0x4000, front * 0x2AAB, rear * 0x2AAB};
            std::size_t at = 0;
            const auto look = cut_random_vehicle_appearance([&] { return values[at++]; });
            CHECK_EQ(look.front, static_cast<int>(front));
            CHECK_EQ(look.rear, static_cast<int>(rear));
            const auto random = object_parts(nodes, *parsed, SpawnSetup::RandomVehicle, &look);
            CHECK_TRUE(random.has_value());
            std::size_t tinted = 0;
            for (const auto& part : *random) tinted += part.color == openusm::world::kCarColors[look.color_index];
            std::printf("    [cast] VCL_MODCAR random front=%u rear=%u shown=%zu tinted=%zu\n", front, rear,
                        random->size(), tinted);
            CHECK_EQ(random->size(), 13u);
            CHECK_EQ(tinted, 5u);  // N, N_D, N_P, T, BODY
        }
}

// Actors on a generic skeleton (Eddie Brock, Rhino): the joint of each mesh
// bone, compared with the entity's own table in every pack that has the three.
OPENUSM_TEST(CutSceneCastCorpus, moved_mesh_bones) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the character files");
    struct Case { const char* pack; const char* name; std::size_t moved; };
    for (const Case& c : {Case{"CH_VWR_CARNAGE", "CARNAGE", 33}, Case{"CH_VWR_SABLE", "SABLE", 60},
                          Case{"CH_VWR_NICK_FURY", "NICK_FURY", 33}, Case{"CH_VWR_GANG_SKIN_BASE", "GANG_SKIN_BASE", 41},
                          Case{"CH_VWR_SHARON_CARTER", "SHARON_CARTER", 63}, Case{"CH_VWR_GREEN_GOBLIN", "GREEN_GOBLIN", 49},
                          Case{"CITY_GMU_BUSINESSMAN", "GMU_BUSINESSMAN", 7}, Case{"CH_VWR_GMU_COP_FAT", "GMU_COP_FAT", 7},
                          Case{"CITY_FTB_GANG_COP", "GMU_COP_THIN", 7}, Case{"CITY_GMU_CHILD_MALE", "GMU_CHILD_MALE", 7},
                          Case{"S03_TAM4_PACK", "GMU_MAN", 0}}) {
        const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / (std::string(c.pack) + ".PCPACK")).string());
        CHECK_TRUE(bytes.has_value());
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(dir.has_value());
        const auto hash = retail_hash(c.name);
        std::optional<PcPackPayloadView> entity;
        std::size_t bones = 0;
        for (const auto& row : dir->generic_entries)
            if (row.key_type == kEntityKeyType && row.name_hash == hash && row.payload_size)
                if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) entity = *v;
        for (const auto& row : dir->tl_entries)
            if (row.tl_type == 2 && row.name_hash == hash && row.payload_size)
                if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row))
                    if (auto parsed = parse_pcmesh(v->data, v->size)) bones = parsed->meshes.front().bone_count();
        CHECK_TRUE(entity.has_value() && bones > 0);
        const auto outputs = pcanim_moved_mesh_bones(hash, bones);
        std::size_t compared = 0, matched = 0, moved = 0;
        for (const auto& node : parse_conglomerate_nodes(entity->data, entity->size)) {
            const std::size_t bone = static_cast<std::size_t>(entity->data[node.offset + 0x40] | entity->data[node.offset + 0x41] << 8);
            if (bone >= bones || node.bone == 0) continue;
            const std::size_t output = node.bone - 1u;
            ++compared;
            moved += output != bone;
            const auto ours = outputs.empty() ? bone : outputs[bone];
            // The gang's extra head joint is 49 in the entity; ours stands past the rig's 48 outputs.
            matched += ours == output || (c.name == std::string("GANG_SKIN_BASE") && bone == 8 && output == 49);
        }
        std::printf("    [cast] %s bones=%zu compared=%zu matched=%zu moved=%zu\n", c.name, bones, compared, matched, moved);
        CHECK_EQ(compared, bones);
        CHECK_EQ(matched, compared);
        CHECK_EQ(moved, c.moved);
    }
}

// The Beetle's mesh binds its bones with other rotations than his skeleton's
// pose. His clips must still move the whole body (he was left standing at the
// origin of the map in every cut).
OPENUSM_TEST(CutSceneCastCorpus, the_beetle_moves_his_whole_body) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the Beetle");
    const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / "S06_BEETLE.PCPACK").string());
    CHECK_TRUE(bytes.has_value());
    const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(dir.has_value());
    std::vector<PcPackPayloadView> banks;
    std::optional<PcPackPayloadView> mesh, skeleton;
    for (const auto& row : dir->tl_entries) {
        const bool his = row.name_hash == retail_hash("beetle");
        if (!row.payload_size || (row.tl_type != 8 && !(his && (row.tl_type == 2 || row.tl_type == 11)))) continue;
        const auto v = pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        if (row.tl_type == 8) banks.push_back(*v);
        else (row.tl_type == 2 ? mesh : skeleton) = *v;
    }
    CHECK_TRUE(mesh.has_value() && skeleton.has_value());
    const auto parsed = parse_pcmesh(mesh->data, mesh->size);
    CHECK_TRUE(parsed.has_value());
    const auto geometry = decode_pcmesh_mesh(mesh->data, mesh->size, *parsed, 0);
    CHECK_TRUE(geometry.has_value());
    std::size_t clips = 0, whole = 0, partial = 0, failed = 0;
    for (const auto& bank : banks) {
        const auto parsed_bank = parse_pcanim(bank.data, bank.size);
        if (!parsed_bank) continue;
        for (std::size_t i = 0; i < parsed_bank->clips.size() && clips < 40; ++i) {
            const auto& clip = parsed_bank->clips[i];
            if (clip.form != PcanimClipForm::kCharacter ||
                parsed_bank->skeletons[clip.skeleton_index].hash != retail_hash("beetle")) continue;
            ++clips;
            const auto pose = build_pcanim_preview({bank.data, bank.size}, i, {skeleton->data, skeleton->size},
                                                   {mesh->data, mesh->size}, parsed->meshes.front(), *geometry);
            if (!pose) ++failed;
            else if (pose->torso_head && pose->influenced_vertices == geometry->vertices.size()) ++whole;
            else if (pose->partial_pose) ++partial;
            else CHECK_TRUE(pose->torso_head);
        }
    }
    std::printf("    [cast] beetle clips=%zu whole=%zu partial=%zu failed=%zu\n", clips, whole, partial, failed);
    CHECK_TRUE(whole > 0 && failed == 0);
}

OPENUSM_TEST(CutSceneCastCorpus, generic_actor_mesh_bones) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the generic actors");
    struct Case { const char* pack; const char* name; bool same_order; };
    for (const Case& c : {Case{"PK_V03_OPENING_IGC", "EDDIE_BROCK", false}, Case{"S03_RHINO_PACK", "RHINO", true},
                          Case{"S04_RHINO_IGC3", "RHINO_IGC", true}}) {
        const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / (std::string(c.pack) + ".PCPACK")).string());
        CHECK_TRUE(bytes.has_value());
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(dir.has_value());
        const auto hash = retail_hash(c.name);
        std::optional<PcPackPayloadView> entity, mesh, skeleton;
        for (const auto& row : dir->generic_entries)
            if (row.key_type == kEntityKeyType && row.name_hash == hash && row.payload_size)
                if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) entity = *v;
        for (const auto& row : dir->tl_entries)
            if ((row.tl_type == 2 || row.tl_type == 11) && row.name_hash == hash && row.payload_size)
                if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) (row.tl_type == 2 ? mesh : skeleton) = *v;
        CHECK_TRUE(entity.has_value() && mesh.has_value() && skeleton.has_value());
        const auto parsed = parse_pcmesh(mesh->data, mesh->size);
        CHECK_TRUE(parsed.has_value());
        const auto joints = decode_pcanim_mesh_bones({skeleton->data, skeleton->size}, {mesh->data, mesh->size},
                                                     parsed->meshes.front());
        CHECK_TRUE(joints.has_value());
        std::size_t matched = 0, compared = 0, moved = 0;
        for (const auto& node : parse_conglomerate_nodes(entity->data, entity->size)) {
            const std::size_t bone = static_cast<std::size_t>(entity->data[node.offset + 0x40] | entity->data[node.offset + 0x41] << 8);
            if (bone >= joints->size() || node.bone == 0) continue;
            ++compared;
            matched += (*joints)[bone] + 1 == node.bone;
        }
        for (std::size_t i = 0; i < joints->size(); ++i) moved += (*joints)[i] != i;
        std::printf("    [cast] %s bones=%zu compared=%zu matched=%zu moved=%zu\n", c.name, joints->size(), compared,
                    matched, moved);
        CHECK_TRUE(compared + 1 >= joints->size());
        CHECK_EQ(matched, compared);
        CHECK_EQ(moved == 0, c.same_order);
    }
}

// The mesh file each class names, not the first name in its resource.
OPENUSM_TEST(CutSceneCastCorpus, entity_names_its_mesh) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to read the character files");
    struct Case { const char* pack; const char* name; const char* mesh; };
    for (const Case& c : {Case{"PK_S13_FINAL_BATTLE", "VENOM_S13", "VENOM_SPIDER"}, Case{"PK_S11_DEFEND_SABLE", "VENOM_S11", "VENOM"},
                          Case{"S01_GAMEPLAY_PACK", "VENOM_S01", "VENOM"}, Case{"CITY_GMU_BUSINESSMAN", "GMU_BUSINESSMAN", "GMU_BUSINESSMAN"},
                          Case{"V01_IGC1_1_PACK", "PETER_HOODED_LITE", "PETER_HOODED"}, Case{"CH_VWR_RHINO", "RHINO", "RHINO"},
                          Case{"PK_V03_OPENING_IGC", "GMU_SABLE_MERC_LITE", "GMU_SABLE_MERC"}, Case{"PETER_HOODED", "PETER_HOODED", "PETER_HOODED"},
                          Case{"S02_IGC5_PACK", "GANG_SKIN_BASE_IGC_LITE", "GANG_SKIN_BASE_IGC"}}) {
        const auto bytes = openusm::fs::read_file((std::filesystem::path(root_env) / (std::string(c.pack) + ".PCPACK")).string());
        CHECK_TRUE(bytes.has_value());
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(dir.has_value());
        std::uint32_t mesh = 0;
        for (const auto& row : dir->generic_entries)
            if (row.key_type == kEntityKeyType && row.name_hash == retail_hash(c.name) && row.payload_size)
                if (auto v = pcpack_payload_view(bytes->data(), bytes->size(), row)) mesh = entity_mesh_name(v->data, v->size);
        CHECK_EQ(mesh, retail_hash(c.mesh));
    }
}
