#include "world/mission_hints.h"

namespace openusm::world::hints {

std::string_view mission_text_gradient(int flavor) noexcept {
    switch (flavor) {
    case 1: return "tb_small_gradient_hints";   // +0xA0
    case 2: return "tb_small_gradient_reward";  // +0xA4
    default: return "tb_small_gradient_text";   // +0x9C
    }
}

std::string_view dialog_gradient(int flavor) noexcept {
    switch (flavor) {
    case 1: return "tb_big_gradient_hints";        // +0x48
    case 2: return "tb_big_gradient_m_completed";  // +0x3C
    case 3: return "tb_big_gradient_m_failed";     // +0x40
    case 4: return "tb_big_gradient_reward";       // +0x44
    default: return "tb_big_gradient_generic_text";  // +0x4C
    }
}

namespace {
using B = Box;
// Script word addresses are those of the set_mission_text /
// bring_up_dialog_box_title call. Flavor 1 where the bytecode pushes "0 1"
// before set_mission_text_box_flavor is the last pushed value (INFERENCE: the
// 0 belongs to the preceding test).
const std::array<Hint, 16> kCatalog{{
    // city_goals_hint(): in every mission script (PK_* and the open city
    // CHUCK, s10 @1808..@184d). Loop while the game globals
    // gv_obj_list_needed / gv_master_prog (IndexedStaticLoad + LNT @180e)
    // say goals remain: delay(180), wait while the shared g_mission_status
    // (+132) is non-zero (a mission is running), then the text for 5 s.
    {"s10_spidey_vs_sable", "city_goals_hint()", B::MissionText, 1, 275, 0, 0, 5.0f, 180.0f},       // @1841
    {"s10_spidey_vs_sable", "turn_on_hint_message(num)", B::MissionText, 1, 32, 0, 0, -1.0f, 0},    // @4bcb
    // hint_spidey_death(): increments the static counter +116; once it
    // passes 8 and the hint is not up (+120) it shows text 118 (@279e).
    {"v08_electro_finale", "hint_spidey_death()", B::MissionText, 1, 118, 0, 0, 5.0f, 0},           // @27bf
    {"v08_electro_finale", "hint_break_signs()", B::MissionText, 1, 116, 0, 0, 8.0f, 0},            // @27e8
    {"v08_electro_finale", "targeting_hint_dialog()", B::Dialog, 1, 260, 259, 3, -1.0f, 0},         // @305d
    {"venom", "venom_feed_hint()", B::MissionText, 1, 37, 0, 0, 5.0f, 0},                           // @07ba
    {"pn12_med_amb_emergency", "show_mission_hint()", B::MissionText, 1, 319, 0, 0, 2.5f, 0},       // @3d29
    // show_help_hint(): only while is_picked_up() (static +152) is true (@3fe2).
    {"pn12_med_amb_emergency", "show_help_hint()", B::MissionText, 1, 141, 0, 0, -1.0f, 0},         // @3ff3
    {"pn12_med_amb_emergency", "show_pickup_hint()", B::MissionText, 1, 92, 0, 0, -1.0f, 0},        // @426b
    {"pn12_med_emergency", "show_mission_hint()", B::MissionText, 1, 319, 0, 0, 2.5f, 0},
    {"s05_sky_chase", "hints_people()", B::MissionText, 1, 34, 0, 0, 5.0f, 0},                      // @817c
    {"s05_sky_chase", "hints_drop_people()", B::MissionText, 1, 35, 0, 0, 5.0f, 0},                 // @81bb
    {"s05_sky_chase", "hints_cars()", B::MissionText, 1, 33, 0, 0, 5.0f, 0},                        // @81fa
    {"s05_sky_chase", "hints_to_medic()", B::MissionText, 1, 99, 0, 0, -1.0f, 0.1f},                // @8229
    // run_hint_reminder(): no flavor call of its own; S01 set 1 at @1317.
    {"s01_fathers_pride", "run_hint_reminder()", B::MissionText, 1, 269, 0, 0, 5.0f, 0},            // @4072
    {"s01_fathers_pride", "city_goals_hint()", B::MissionText, 1, 275, 0, 0, 5.0f, 180.0f},         // @1723
}};
}  // namespace

const std::array<Hint, 16>& catalog() noexcept { return kCatalog; }

std::optional<Hint> find(std::string_view script, std::string_view function) noexcept {
    for (const auto& hint : kCatalog)
        if (hint.script == script && hint.function == function) return hint;
    return std::nullopt;
}

std::optional<std::uint32_t> s10_hint_message_text(int number) noexcept {
    // @4b97..@4bba: 1 -> @4bf8, 2 -> @4be4, 3 -> @4bd0, 4 -> @4bbc; each block
    // shows its text only while its script global (444 / 500 / 496 / 464) is 0.
    switch (number) {
    case 1: return 32u;
    case 2: return 34u;
    case 3: return 32u;
    case 4: return 32u;
    default: return std::nullopt;
    }
}

}  // namespace openusm::world::hints
