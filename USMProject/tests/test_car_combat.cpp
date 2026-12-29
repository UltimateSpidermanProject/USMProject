// The fight on top of a car: the gunmen, the attach and the car's nodes.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_interaction.h"
#include "format/conglomerate_nodes.h"
#include "format/entity_geometry.h"
#include "format/entity_sounds.h"
#include "format/entity_variant.h"
#include "format/gab_database.h"
#include "format/generic_rig.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/car_combat.h"
#include "world/gab_manager.h"

using namespace openusm;
using namespace openusm::world::car_combat;

namespace {

std::optional<std::vector<std::uint8_t>> payload(const char* pack, const char* name, std::uint32_t type, bool texture_list) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) return std::nullopt;
    const auto bytes = fs::read_file(std::string(root) + "/" + pack + ".PCPACK");
    if (!bytes) return std::nullopt;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return std::nullopt;
    const auto take = [&](const auto& row) -> std::optional<std::vector<std::uint8_t>> {
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    };
    const auto hash = retail_hash(name);
    if (texture_list) {
        for (const auto& row : directory->tl_entries)
            if (row.name_hash == hash && row.tl_type == type && row.payload_size) return take(row);
    } else {
        for (const auto& row : directory->generic_entries)
            if (row.name_hash == hash && row.key_type == type && row.payload_size) return take(row);
    }
    return std::nullopt;
}

}  // namespace

OPENUSM_TEST(CarCombat, chase_dialogue_is_scoped_to_its_script) {
    CHECK_TRUE(chase("sh07_road_rage"));
    CHECK_TRUE(dialogue("pn06_cop_chase", "PN06_COPRADIO"));
    CHECK_FALSE(dialogue("pn11_car_chase", "PN06_COPRADIO"));
    CHECK_FALSE(dialogue("pn06_cop_chase", "CAR_COMBAT_SHOOT"));
    CHECK_FALSE(chase("pn05_robbery_av"));
}

OPENUSM_TEST(CarCombat, chase_lines_resolve_through_the_speakers_of_the_game_pack) {
    const auto image = payload("GAME", "GAB_DATABASE", format::kGabDatabaseKeyType, false);
    if (!image) SKIP_AT("set OPENUSM_CORPUS for the city dialogue");
    const auto db = format::GabDatabase::parse(image->data(), image->size());
    CHECK_TRUE(static_cast<bool>(db));
    world::GabManager gabs;
    gabs.set_database(&*db);
    struct Line { const char* script; const char* who; const char* expression; };
    const Line lines[]{
        {"pn11_car_chase", "SPI", "PN11_SPIDEYENT"}, {"pn11_car_chase", "SPI", "PN11_DODGE"},
        {"pn11_car_chase", "FT1", "PN11_THUGSEES"}, {"pn11_car_chase", "FT1", "PN11_THUGMISS"},
        {"pn06_cop_chase", "SPI", "PN06_SPIDEYENT"}, {"pn06_cop_chase", "SPI", "PN06_DODGE"},
        {"pn06_cop_chase", "ST1", "PN06_THUGSEES"}, {"pn06_cop_chase", "ST1", "PN06_THUGMISS"},
        {"pn06_cop_chase", "PM1", "PN06_COPRADIO"}, {"sh07_road_rage", "SPI", "SH07_SPIDEYENT"},
        {"sh07_road_rage", "MW1", "SH07_CIVREACT"}};
    for (const auto& line : lines) {
        CHECK_TRUE(chase(line.script) && dialogue(line.script, line.expression));
        const auto cue = gabs.pick(line.who, retail_hash(line.expression), [] { return 0; });
        CHECK_MSG(cue && cue->sound, line.expression);
    }
}

OPENUSM_TEST(CarCombat, the_guns_and_the_attack_have_different_sound_owners) {
    struct Owner { const char* pack; const char* entity; };
    const Owner owners[]{{"CITY_ARENA", "vcl_modcar"}, {"CITY_MERC_CAR_PACK", "vcl_hummer"},
                         {"CITY_FTB_CAR_PACK", "vcl_blingsuv"}, {"ULTIMATE_SPIDERMAN", "ultimate_spiderman"}};
    for (const auto& owner : owners) {
        const auto image = payload(owner.pack, owner.entity, format::kEntityKeyType, false);
        if (!image) SKIP_AT("set OPENUSM_CORPUS for the car sound groups");
        const bool hero = std::string(owner.entity) == "ultimate_spiderman";
        const auto shot = retail_hash("CAR_COMBAT_SHOOT");
        const auto groups = format::find_entity_sounds(image->data(), image->size(), hero ? retail_hash("whoosh") : shot);
        CHECK_MSG(groups.has_value(), owner.entity);
        CHECK_EQ(groups->groups.count(shot), hero ? std::size_t{0} : std::size_t{1});
        const auto present = [&](const char* group) {
            const auto found = groups->groups.find(retail_hash(group));
            return found != groups->groups.end() && !found->second.waves.empty();
        };
        CHECK_MSG(hero ? present("pound") && present("whoosh") && present("hit_car") :
                         present("CAR_COMBAT_SHOOT") && present("CAR_COMBAT_SHOOT_MISS"), owner.entity);
    }
}

OPENUSM_TEST(CarCombat, the_seated_and_exit_clips_live_in_the_event_packs) {
    struct Pair { const char* pack; const char* idle; const char* exit; };
    const Pair sources[]{
        {"CITY_CARA_ANIM_PACK", "GSS_CarA_Idl_DF", "GSS_CarA_GetOut_DF"},
        {"CITY_CARB_ANIM_PACK", "GBS_CarB_Idl_DR", "GBS_CarB_GetOut_DR"},
        {"CITY_CARA_GMUM_ANIM_PACK", "GMU_MNS_CarA_Idl_DF", "GMU_MNS_CarA_GetOut_DF"},
        {"CITY_CARA_GMUW_ANIM_PACK", "GMU_WCarA_Idl_DF", "GMU_WCarA_GetOut_DF"}};
    for (const auto& source : sources) {
        const auto image = payload(source.pack, source.pack, 8, true);
        if (!image) SKIP_AT("set OPENUSM_CORPUS for the car clips");
        const auto bank = format::parse_pcanim(image->data(), image->size());
        CHECK_MSG(static_cast<bool>(bank), source.pack);
        float idle = 0, exit = 0;
        for (const auto& clip : bank->clips) {
            if (clip.name.hash == retail_hash(source.idle)) idle = clip.duration;
            if (clip.name.hash == retail_hash(source.exit)) exit = clip.duration;
        }
        CHECK_MSG(idle > 0 && exit > 0, source.pack);
        std::printf("    [car] %s idle=%.3f exit=%.3f\n", source.pack, static_cast<double>(idle), static_cast<double>(exit));
    }
}

// The numbers pn11 gives its gunmen on the hardest setting.
OPENUSM_TEST(CarCombat, gunman_warns_then_shoots_unless_dodged) {
    const auto half = [] { return 0.5f; };  // from the right (0.5 >= 0.45)
    Gun gun;
    gun.set(0, {200, 3, 1, 2, 5, 0.5f, 0.5f}, half);
    CHECK_TRUE(std::fabs(gun.next - 2.5f) < 1e-4f);
    CHECK_FALSE(gun.from_left);
    constexpr float dt = 0.05f;
    float time = 0, warned = 0, sensed = 0, hit = 0;
    for (int i = 0; i < 200 && hit == 0; ++i) {
        time += dt;
        const auto r = gun.step(dt, 0, half);
        if (r.warned) warned = time;
        if (r.sensing && sensed == 0) sensed = time;
        if (r.hit) hit = time;
        CHECK_FALSE(r.missed);
    }
    CHECK_TRUE(std::fabs(warned - 0.5f) < 0.06f);  // 2 s before
    CHECK_TRUE(std::fabs(sensed - 2.0f) < 0.06f);  // the window
    CHECK_TRUE(std::fabs(hit - 2.5f) < 0.06f);
    CHECK_TRUE(gun.next > 2.0f);  // one shot a magazine: it starts over

    // Away from it: left for a shot from the right. The wrong side does not help.
    for (const float stick : {-1.0f, 1.0f}) {
        gun.reset(half);
        int hits = 0, misses = 0;
        for (int i = 0; i < 51; ++i) {
            const auto r = gun.step(dt, stick, half);
            hits += r.hit;
            misses += r.missed;
        }
        CHECK_EQ(hits, stick > 0 ? 1 : 0);
        CHECK_EQ(misses, stick > 0 ? 0 : 1);
    }
    Gun none;
    CHECK_FALSE(none.step(10, 0, half).warned);
}

OPENUSM_TEST(CarCombat, attach_lands_hits_moves_and_leaves) {
    const auto bytes = payload("CITY_CAR_COMBAT_PACK", "carcombat", format::kAiInteractionResourceType, false);
    if (!bytes) SKIP_AT("set OPENUSM_CORPUS for CITY_CAR_COMBAT_PACK");
    const auto data = format::parse_ai_interaction(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(data));
    CHECK_TRUE(data->has_attach);
    CHECK_EQ(data->attach_nodes.size(), std::size_t{2});
    CHECK_TRUE(data->attach_nodes[0].bone == "HOOD" && data->attach_nodes[1].bone == "ROOF");

    Attach fight(*data, 0);
    const Input idle;
    Input over;
    over.clip_over = true;
    auto out = fight.step(idle);
    CHECK_EQ(out.clip, retail_hash("UsmJmp2CarCombat"));
    CHECK_TRUE(out.signal && std::string(out.signal) == "entity::ATTACH_PRE_INTERACT_PHASE");
    Input punch;
    punch.attack = true;
    CHECK_EQ(fight.step(punch).clip, 0u);  // not while he lands
    fight.step(over);
    out = fight.step(idle);
    CHECK_EQ(out.clip, retail_hash("UsmCarCombatIdl"));
    CHECK_TRUE(out.loop);

    fight.step(punch);
    out = fight.step(idle);
    CHECK_EQ(out.clip, retail_hash("UsmCarCombatAttack"));
    Input strike;
    strike.attack_signal = true;
    CHECK_EQ(fight.step(strike).car_damage, 20.0f);  // the hood; the roof takes 10
    CHECK_EQ(fight.step(punch).clip, 0u);            // no chain before CMBT_CHAIN
    Input chained = punch;
    chained.chain_signal = true;
    fight.step(chained);
    CHECK_EQ(fight.step(idle).clip, retail_hash("UsmCarCombatAttack"));
    fight.step(over);
    fight.step(idle);

    Input forward;
    forward.stick_y = 1;
    fight.step(forward);
    CHECK_EQ(fight.step(idle).clip, retail_hash("UsmCarA_CombatHood2Top"));
    fight.step(over);
    CHECK_EQ(int(fight.node()), 1);
    fight.step(idle);
    fight.step(punch);
    fight.step(idle);
    CHECK_EQ(fight.step(strike).car_damage, 10.0f);
    fight.step(over);
    fight.step(idle);
    Input right;
    right.stick_x = 1;
    fight.step(right);
    CHECK_EQ(fight.step(idle).clip, retail_hash("UsmCarCombatDodgeR"));  // DodgeL on the hood, where he faces back
    fight.step(over);
    fight.step(idle);

    fight.car_destroyed();
    fight.step(idle);
    out = fight.step(idle);
    CHECK_EQ(out.clip, retail_hash("UsmCarCombatJmp"));
    CHECK_TRUE(out.jumped_off && !fight.attached());
    out = fight.step(over);
    CHECK_TRUE(fight.done() && out.signal && std::string(out.signal) == "entity::ATTACH_POST_INTERACT_PHASE");

    Attach thrown(*data, 1);
    thrown.step(idle);
    thrown.step(over);
    thrown.step(idle);
    thrown.hero_damaged();
    thrown.step(idle);
    out = thrown.step(idle);
    CHECK_TRUE(out.physical_hit && !thrown.attached());
}

// The fence of S03 stands on its legs and the crane of S04 on its truck.
OPENUSM_TEST(ConglomerateNodes, the_pieces_of_a_prop_have_their_place) {
    const auto fence = payload("S03_COPS_PACK", "barrier_lg", format::kEntityKeyType, false);
    const auto crane = payload("S04_RHINO_PHASE1", "gn_wreckingball", format::kEntityKeyType, false);
    const auto bones = payload("S04_RHINO_PHASE1", "gn_wreckingball", 11, true);
    if (!fence || !crane || !bones) SKIP_AT("set OPENUSM_CORPUS for the props");
    const auto nodes = format::parse_conglomerate_nodes(fence->data(), fence->size());
    const auto rest = format::conglomerate_rest(fence->data(), fence->size(), nodes);
    CHECK_TRUE(rest && !rest->jointed && rest->places.size() == 8);
    if (rest && rest->places.size() == 8) {
        CHECK_TRUE(std::fabs(rest->places[7][13] - 0.92f) < 0.01f);                                              // the board
        CHECK_TRUE(std::fabs(rest->places[1][12] + 1.47f) < 0.01f && std::fabs(rest->places[1][13] - 0.45f) < 0.01f);  // a leg
    }
    CHECK_FALSE(static_cast<bool>(format::conglomerate_rest(fence->data(), fence->size() / 2, {})));
    const auto parts = format::parse_conglomerate_nodes(crane->data(), crane->size());
    const auto hung = format::conglomerate_rest(crane->data(), crane->size(), parts);
    CHECK_TRUE(hung && hung->jointed);
    const auto rig = format::parse_generic_rig(bones->data(), bones->size());
    CHECK_TRUE(static_cast<bool>(rig));
    if (rig)
        for (const auto& part : parts) CHECK_TRUE(format::find_rig_node(*rig, part.name_hash) != nullptr);
    const auto solid = format::parse_entity_geometry(crane->data(), crane->size());
    CHECK_TRUE(solid && solid->mesh_keys == 2 && solid->own_mesh_hash == 0xD7A1F779u);
    const auto arms = format::conglomerate_solids(crane->data(), crane->size(), parts);
    CHECK_TRUE(arms.size() == 1 && arms[0].name_hash == retail_hash("ARM") && arms[0].mesh_hash == 0xD7A1F77Au);
    CHECK_EQ(format::conglomerate_solids(fence->data(), fence->size(), nodes).size(), std::size_t{7});
}

OPENUSM_TEST(GenericRig, car_nodes_have_their_place) {
    struct Case { const char *pack, *car; std::size_t nodes; std::array<float, 3> roof, hood; bool hood_looks_back; };
    const Case cases[] = {
        {"CITY_ARENA", "vcl_modcar", 43, {0.026f, 0.895f, -0.514f}, {0.026f, 0.198f, 2.103f}, true},
        {"CITY_ARENA", "vcl_checkercab", 19, {0.10f, 0.81f, -0.10f}, {0.10f, 0.23f, 2.54f}, false},
        {"CITY_BLINGSUV_PACK", "vcl_hummer", 33, {-0.02f, 1.22f, -0.40f}, {-0.02f, 0.56f, 2.24f}, true},
        {"CITY_BLINGSUV_PACK", "vcl_blingsuv", 30, {0.0f, 1.117f, -0.614f}, {0.0f, 0.556f, 1.875f}, true}};
    for (const auto& c : cases) {
        const auto bytes = payload(c.pack, c.car, 11, true);
        if (!bytes) SKIP_AT("set OPENUSM_CORPUS for the vehicles");
        const auto rig = format::parse_generic_rig(bytes->data(), bytes->size());
        CHECK_MSG(static_cast<bool>(rig), c.car);
        if (!rig) continue;
        const auto* roof = format::find_rig_node(*rig, retail_hash("ROOF"));
        const auto* hood = format::find_rig_node(*rig, retail_hash("HOOD"));
        CHECK_MSG(roof && hood, c.car);
        if (!roof || !hood) continue;
        std::printf("    [rig] %s nodes=%zu roof=%.4f,%.4f,%.4f hood=%.4f,%.4f,%.4f\n", c.car, rig->size(), double(roof->position[0]),
                    double(roof->position[1]), double(roof->position[2]), double(hood->position[0]), double(hood->position[1]),
                    double(hood->position[2]));
        CHECK_MSG((hood->rotate({0, 0, 1})[2] < -0.9f) == c.hood_looks_back, c.car);
        CHECK_MSG(roof->rotate({0, 0, 1})[2] > 0.9f, c.car);
        CHECK_MSG(!c.hood_looks_back || hood->rotate({0, 1, 0})[2] > 0.05f, c.car);  // it slopes down to the front
        CHECK_EQ(rig->size(), c.nodes);
        for (std::size_t i = 0; i < 3; ++i)
            CHECK_MSG(std::fabs(roof->position[i] - c.roof[i]) < 0.01f && std::fabs(hood->position[i] - c.hood[i]) < 0.01f, c.car);
    }
    const std::uint8_t junk[64] = {};
    CHECK_FALSE(static_cast<bool>(format::parse_generic_rig(junk, sizeof junk)));
}

// The van of S10 stores its doors and wheels only in the default pose.
OPENUSM_TEST(GenericRig, animated_pieces_stand_in_the_default_pose) {
    const auto bytes = payload("S10_P7", "vcl_tam_suv", 11, true);
    if (!bytes) SKIP_AT("set OPENUSM_CORPUS for S10_P7");
    const auto rig = format::parse_generic_rig(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(rig));
    if (!rig) return;
    struct Place { const char* name; std::array<float, 3> at; };
    const Place places[] = {{"df_door", {-0.955f, -0.122f, 1.305f}}, {"pf_door", {0.959f, -0.122f, 1.305f}}, {"dr_door", {-0.914f, -0.110f, 0.040f}},
                            {"df", {-0.789f, -0.616f, 1.833f}},      {"pf", {0.806f, -0.616f, 1.833f}},      {"dr", {-0.845f, -0.616f, -1.267f}},
                            {"pr", {0.862f, -0.616f, -1.267f}},      {"n3_df_window_notint", {-0.737f, 0.493f, 0.718f}}};
    for (const auto& place : places) {
        const auto* node = format::find_rig_node(*rig, retail_hash(place.name));
        CHECK_MSG(node != nullptr, place.name);
        if (!node) continue;
        for (std::size_t i = 0; i < 3; ++i) CHECK_MSG(std::fabs(node->position[i] - place.at[i]) < 0.002f, place.name);
    }
}

// N11: 0x6CB3D0.
OPENUSM_TEST(CarCombat, a_scripts_car_only_hurts_who_is_right_in_front) {
    using world::car_combat::strike;
    const std::array<float, 3> ahead{0, 0, 1};
    const auto hit = strike({0, 0, 4}, ahead, 13.0f, 2);
    CHECK_TRUE(hit && std::fabs(hit->damage - 10.14f) < 0.01f && hit->thrown);
    CHECK_TRUE(strike({0, 0, 4}, ahead, 30.0f, 2)->damage == 25.0f);
    const auto slow = strike({0, 0, 4}, ahead, 5.0f, 2);
    CHECK_TRUE(slow && !slow->thrown);
    CHECK_FALSE(strike({0, 0, 4}, ahead, 4.0f, 2).has_value());   // under 1 point
    CHECK_FALSE(strike({0, 0, 1.9f}, ahead, 13.0f, 2).has_value());  // beside the bonnet
    CHECK_FALSE(strike({0, 0, -4}, ahead, 13.0f, 2).has_value());
    CHECK_TRUE(strike({0, 0, 6.5f}, ahead, 13.0f, 2).has_value());
    CHECK_FALSE(strike({0, 0, 5.7f}, ahead, 13.0f, 1).has_value());  // 3.5 m for type 1
}
