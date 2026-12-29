// N21/N22 frontend content: the retail PC key bindings (world/input_bindings),
// the end credits (world/frontend_credits) and the mission text / dialog box
// flavors the hint scripts use (world/mission_hints). Synthetic cases test the
// ported rules (reference 13); the corpus cases (OPENUSM_CORPUS) read the retail
// files the tables are written against and print their denominators first
// (reference 48).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>

#include "core/file_system.h"
#include "test_harness.h"
#include "world/frontend_credits.h"
#include "world/input_bindings.h"
#include "world/mission_hints.h"

namespace in = openusm::world::input;
namespace cr = openusm::world::credits;
namespace hn = openusm::world::hints;

namespace {
#define CHECK_NEAR(a, b, eps) CHECK_TRUE(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= static_cast<double>(eps))

char no_char(std::uint16_t) { return 0; }
char us_char(std::uint16_t dik) {
    switch (dik) {
    case 0x10: return 'Q';
    case 0x11: return 'W';
    case 0x1A: return '[';
    default: return 0;
    }
}

std::optional<std::string> data_file(const char* relative) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) return std::nullopt;
    const auto path = std::filesystem::path(root) / relative;
    auto bytes = openusm::fs::read_file(path.string());
    if (!bytes) return std::string();
    return std::string((*bytes).begin(), (*bytes).end());
}
}  // namespace

OPENUSM_TEST(InputBindings, default_table_is_the_retail_0x88d648_records) {
    const auto& table = in::actions();
    CHECK_EQ(table.size(), std::size_t{18});
    CHECK_EQ(std::string(table[0].name), std::string("Forward"));
    CHECK_EQ(table[0].id, 1u);
    CHECK_EQ(table[0].opposite, 2u);
    CHECK_EQ(table[0].defaults[0].code, 0x11);  // W
    CHECK_EQ(table[0].defaults[1].code, 0xC8);  // UP
    CHECK_EQ(table[0].defaults[2].device, 3);   // GAMEPAD0
    CHECK_EQ(table[0].defaults[2].code, 4);     // AXIS LY-
    const auto& web = in::info(in::Action::ThrowWeb);
    CHECK_EQ(web.defaults[0].device, 2);  // MOUSE
    CHECK_EQ(web.defaults[0].code, 10);   // right click
    CHECK_EQ(std::string(web.venom_name), std::string("ThrowWebVenom"));
    const auto& pause = in::info(in::Action::Pause);
    CHECK_TRUE(pause.defaults[0].reserved);
    CHECK_EQ(pause.defaults[0].code, 0x01);
    // Only Pause/ESC carries the reserved flag.
    std::size_t reserved = 0;
    for (const auto& action : table)
        for (const auto& slot : action.defaults) reserved += slot.reserved;
    CHECK_EQ(reserved, std::size_t{1});
    // Every id 1..18 once.
    std::set<std::uint32_t> ids;
    for (const auto& action : table) ids.insert(action.id);
    CHECK_EQ(ids.size(), std::size_t{18});
    CHECK_EQ(*ids.begin(), 1u);
    CHECK_EQ(*ids.rbegin(), 18u);
}

OPENUSM_TEST(InputBindings, viewer_keys_are_a_named_preset) {
    using A = in::Action;
    in::Bindings b;
    b.apply(in::Preset::USMProject);
    for (const auto& [action, dik] : {std::pair{A::Punch, 0x21}, {A::Kick, 0x22}, {A::StickToWalls, 0x2E},
                                      {A::ThrowWeb, 0x12}, {A::BlackButton, 0x10}})
        CHECK_TRUE(b.bound(action, 1, static_cast<std::uint16_t>(dik)));
    CHECK_FALSE(b.bound(A::Punch, 1, 0x10));
    CHECK_FALSE(b == in::Bindings{});
    b.apply(in::Preset::Retail);
    CHECK_TRUE(b == in::Bindings{});
    CHECK_TRUE(b.bound(A::Punch, 1, 0x10));  // Q
}

// controls.txt written while the viewer's own keys were the defaults: every
// slot is in the file, so it wins over the retail factory table, including the
// slots the user left empty.
OPENUSM_TEST(InputBindings, a_mapping_saved_under_the_old_defaults_survives) {
    using A = in::Action;
    in::Bindings old;
    old.apply(in::Preset::USMProject);
    CHECK_TRUE(old.assign(A::Jump, 1, {1, 0x22, false}) == in::AssignResult::Assigned);  // G: Kick 1st is now empty
    CHECK_TRUE(old.slot(A::Kick, 0).empty());
    in::Bindings loaded;  // factory table = retail
    loaded.parse(old.serialize());
    CHECK_TRUE(loaded == old);
    CHECK_TRUE(loaded.slot(A::Kick, 0).empty());
    CHECK_TRUE(loaded.bound(A::Punch, 1, 0x21));
    CHECK_FALSE(loaded.bound(A::Punch, 1, 0x10));
    in::Bindings fresh;  // no file: the factory table stays
    fresh.parse("");
    CHECK_TRUE(fresh == in::Bindings{});
}

OPENUSM_TEST(InputBindings, assign_steals_the_key_and_refuses_reserved_keys) {
    in::Bindings b;
    CHECK_TRUE(b.bound(in::Action::Punch, 1, 0x10));
    // Bind Q (Punch 1st) to Jump 2nd: Punch loses it (0x586EE0).
    CHECK_TRUE(b.assign(in::Action::Jump, 1, {1, 0x10, false}) == in::AssignResult::Assigned);
    CHECK_TRUE(b.bound(in::Action::Jump, 1, 0x10));
    CHECK_FALSE(b.bound(in::Action::Punch, 1, 0x10));
    CHECK_TRUE(b.slot(in::Action::Punch, 0).empty());
    // ESC (reserved by Pause) and SysRq are refused.
    CHECK_TRUE(b.assign(in::Action::Kick, 0, {1, 0x01, false}) == in::AssignResult::Reserved);
    CHECK_TRUE(b.assign(in::Action::Kick, 0, {1, in::kDikSysRq, false}) == in::AssignResult::Reserved);
    CHECK_TRUE(b.bound(in::Action::Kick, 1, 0x12));
    // The reserved slot itself cannot be rebound.
    CHECK_TRUE(b.assign(in::Action::Pause, 0, {1, 0x19, false}) == in::AssignResult::Reserved);
    // A mouse button is not keyboard, so it is never "reserved".
    CHECK_TRUE(b.assign(in::Action::Kick, 2, {2, 9, false}) == in::AssignResult::Assigned);
    CHECK_FALSE(b.bound(in::Action::BlackButton, 2, 9));
    b.reset();
    CHECK_TRUE(b.bound(in::Action::Punch, 1, 0x10));
    CHECK_TRUE(b.bound(in::Action::BlackButton, 2, 9));
}

OPENUSM_TEST(InputBindings, serialize_round_trips_and_ignores_bad_lines) {
    in::Bindings b;
    CHECK_TRUE(b.assign(in::Action::Jump, 1, {1, 0x2C, false}) == in::AssignResult::Assigned);
    const auto text = b.serialize();
    in::Bindings c;
    CHECK_FALSE(b == c);
    c.parse(text);
    CHECK_TRUE(b == c);
    in::Bindings d;
    d.parse("Nonsense 0 1 2\nJump 7 1 44\nJump 1 99 44\nPause 0 1 30\nJump 1 1 45\n");
    CHECK_TRUE(d.bound(in::Action::Jump, 1, 45));
    CHECK_TRUE(d.slot(in::Action::Pause, 0).reserved);  // reserved slot untouched
    CHECK_EQ(d.slot(in::Action::Pause, 0).code, 0x01);
}

// The pad: retail's table names its buttons and leaves the webs without one.
OPENUSM_TEST(InputBindings, the_pad_has_a_button_for_every_action_and_they_can_change) {
    using A = in::Action;
    CHECK_EQ(in::info(A::StickToWalls).defaults[2].code, 0x16);  // retail: button 2
    CHECK_TRUE(in::info(A::ThrowWeb).defaults[2].empty());
    in::Bindings b;
    const auto label = [](const in::Bindings& of, A action) {
        const auto code = of.pad_button(action);
        return code ? std::string(in::pad_label(*code)) : std::string("-");
    };
    CHECK_EQ(label(b, A::Jump), std::string("A"));
    CHECK_EQ(label(b, A::BlackButton), std::string("B"));
    CHECK_EQ(label(b, A::Punch), std::string("X"));
    CHECK_EQ(label(b, A::Kick), std::string("Y"));
    CHECK_EQ(label(b, A::StickToWalls), std::string("LT"));
    CHECK_EQ(label(b, A::ThrowWeb), std::string("RT"));
    CHECK_EQ(label(b, A::Forward), std::string("-"));  // the stick
    // A new button is stolen from who had it, who stays without.
    CHECK_TRUE(b.assign(A::Jump, 2, {3, 0x16, false}) == in::AssignResult::Assigned);
    CHECK_EQ(label(b, A::Jump), std::string("B"));
    CHECK_EQ(label(b, A::BlackButton), std::string("-"));
    in::Bindings loaded;
    loaded.parse(b.serialize());
    CHECK_TRUE(loaded == b);
    // A key in the third column does not take the pad's button away.
    in::Bindings keys;
    keys.apply(in::Preset::USMProject);
    CHECK_EQ(keys.slot(A::BlackButton, 2).device, 1);
    CHECK_EQ(label(keys, A::BlackButton), std::string("B"));
    // A file from before: its pad slots were never read.
    in::Bindings old;
    old.parse("StickToWalls 2 3 22\nThrowWeb 2 0 65535\nBlackButton 2 1 16\nPunch 0 1 33\n");
    CHECK_EQ(label(old, A::StickToWalls), std::string("LT"));
    CHECK_EQ(label(old, A::ThrowWeb), std::string("RT"));
    CHECK_EQ(label(old, A::BlackButton), std::string("B"));
    CHECK_TRUE(old.bound(A::Punch, 1, 33));
    CHECK_TRUE(in::pad_code({0x0010, false, false}) == std::nullopt);  // START stays with the menus
    CHECK_TRUE(in::pad_code({0, false, true}) == in::kPadRightTrigger);
    CHECK_TRUE(in::pad_holds({0x0100, false, false}, 0x19));
}

OPENUSM_TEST(InputBindings, names_follow_0x8208b0_and_0x820a3a) {
    in::LocalizedTable table{{"NONE", "NONE"}, {"ESC", "ESC"}, {"MouseLeft", "LEFT CLICK"},
                             {"MouseRight", "RIGHT CLICK"}, {"MouseBtn", "BTN %s"}, {"MouseAxis", "AXIS %s"},
                             {"GamepadAxis", "AXIS %s"}, {"GamepadPoV", "POV %s"}, {"GamepadBtn", "BTN %s"},
                             {"PGDWN", "PGDN"}};
    CHECK_EQ(in::binding_text({1, 0x01, true}, table, no_char), std::string("ESC"));
    CHECK_EQ(in::binding_text({1, 0xD1, false}, table, no_char), std::string("PGDN"));
    CHECK_EQ(in::binding_text({1, 0x11, false}, table, us_char), std::string("W"));
    CHECK_EQ(in::binding_text({1, 0x1A, false}, table, us_char), std::string(1, static_cast<char>(0xAB)));
    CHECK_EQ(in::binding_text({2, 9, false}, table, no_char), std::string("LEFT CLICK"));
    CHECK_EQ(in::binding_text({2, 10, false}, table, no_char), std::string("RIGHT CLICK"));
    CHECK_EQ(in::binding_text({2, 12, false}, table, no_char), std::string("BTN 4"));
    CHECK_EQ(in::binding_text({2, 8, false}, table, no_char), std::string("AXIS X+"));
    CHECK_EQ(in::binding_text({3, 4, false}, table, no_char), std::string("AXIS LY-"));
    CHECK_EQ(in::binding_text({3, 5, false}, table, no_char), std::string("AXIS 3+"));
    CHECK_EQ(in::binding_text({3, 6, false}, table, no_char), std::string("AXIS 3-"));
    CHECK_EQ(in::binding_text({3, 0x11, false}, table, no_char), std::string("POV X+"));
    CHECK_EQ(in::binding_text({3, 0x15, false}, table, no_char), std::string("BTN 1"));
    CHECK_EQ(in::binding_text({}, table, no_char), std::string("NONE"));
}

OPENUSM_TEST(InputBindings, dik_and_vk_round_trip) {
    CHECK_EQ(*in::dik_to_vk(0x11), int('W'));
    CHECK_EQ(*in::dik_to_vk(0x39), 0x20);  // SPACE
    CHECK_EQ(*in::dik_to_vk(0xC8), 0x26);  // UP
    CHECK_EQ(*in::dik_to_vk(0x1D), 0xA2);  // LCTRL
    CHECK_EQ(*in::vk_to_dik(0x11), 0x1D);  // VK_CONTROL reads the left key
    for (std::uint16_t dik = 0; dik < in::kCaptureScanEnd; ++dik)
        if (const auto vk = in::dik_to_vk(dik)) CHECK_EQ(*in::vk_to_dik(*vk), dik);
    CHECK_FALSE(in::dik_to_vk(0xB7).has_value());
    CHECK_EQ(*in::mouse_code_to_vk(9), 0x01);
    CHECK_EQ(*in::vk_to_mouse_code(0x02), 10);
    CHECK_FALSE(in::mouse_code_to_vk(1).has_value());
}

OPENUSM_TEST(InputBindings, corpus_usm_lte_names_every_action_and_named_key) {
    const auto text = data_file("../../usm_lte.usm");
    if (!text) SKIP_AT("OPENUSM_CORPUS not set");
    const auto table = in::parse_localized(*text);
    std::printf("    usm_lte.usm entries=%zu\n", table.size());
    CHECK_TRUE(table.size() > 100);
    for (const auto& action : in::actions()) {
        CHECK_TRUE(table.count(action.name) == 1);
        if (action.venom_name) CHECK_TRUE(table.count(action.venom_name) == 1);
    }
    CHECK_EQ(table.at("StickToWalls"), std::string("STICK TO WALLS / GRAPPLE"));
    CHECK_EQ(table.at("OPT_CTRL_PRIMARY"), std::string("1ST"));
    CHECK_EQ(table.at("HARDCODED"), std::string("THIS KEY IS RESERVED AND CAN NOT\nBE BIND TO ANOTHER ACTION."));
    // Every name a default binding produces resolves in the table.
    for (const auto& action : in::actions())
        for (const auto& slot : action.defaults) {
            const auto name = in::binding_name(slot, no_char);
            if (!name || name->literal) continue;
            CHECK_MSG(table.count(name->key) == 1, "unnamed key " + name->key);
        }
}

OPENUSM_TEST(Credits, unescape_and_parse_follow_0x633f00) {
    const auto text = cr::unescape("\\f[1]\\2[1.5]ULTIMATE\r\n\r\n\\f[4]\\2[0.8]Name\\x!\r\n");
    CHECK_EQ(text, std::string("\x0c[1]\x02[1.5]ULTIMATE\r\n\r\n\x0c[4]\x02[0.8]Name!\r\n"));
    const auto lines = cr::parse(text);
    CHECK_EQ(lines.size(), std::size_t{3});
    CHECK_EQ(lines[0].text, std::string("ULTIMATE"));
    CHECK_EQ(lines[0].font, 1u);
    CHECK_NEAR(lines[0].scale, 1.5f, 1e-6);
    CHECK_TRUE(lines[1].text.empty());
    CHECK_EQ(lines[2].font, 4u);
    CHECK_NEAR(lines[2].scale, 0.8f, 1e-6);
}

OPENUSM_TEST(Credits, rate_and_scroll_follow_0x633500_and_0x60a1a0) {
    CHECK_EQ(cr::rate(0, 0), -75.0f);
    CHECK_EQ(cr::rate(0.5f, 0), -350.0f);
    CHECK_EQ(cr::rate(-0.5f, 0), 350.0f);
    CHECK_EQ(cr::rate(0.3f, 0), -75.0f);
    CHECK_EQ(cr::rate(0.00001f, -0.9f), 350.0f);  // secondary axis under the dead zone
    CHECK_EQ(cr::rate(0.001f, -0.9f), -75.0f);
    cr::Scroll scroll(10, 20.0f);
    CHECK_EQ(scroll.line_top(0), 480.0f);
    CHECK_EQ(scroll.progress(), 0.0f);
    scroll.advance(100);
    CHECK_EQ(scroll.offset(), 480.0f);  // clamped to the window
    scroll.advance(-480 - 100);
    CHECK_NEAR(scroll.progress(), 0.5f, 1e-6);
    CHECK_FALSE(scroll.finished());
    scroll.advance(-100);
    CHECK_TRUE(scroll.finished());
    scroll.advance(-100000);
    CHECK_EQ(scroll.offset(), -(200.0f + 960.0f));
    cr::Scroll skipped(10, 20.0f);
    skipped.skip();
    CHECK_TRUE(skipped.finished());
    CHECK_TRUE(cr::Scroll(0, 20.0f).finished());
}

OPENUSM_TEST(Credits, corpus_bcfusm_has_the_beenox_and_treyarch_credits) {
    const auto raw = data_file("../bcfusm.dat");
    if (!raw) SKIP_AT("OPENUSM_CORPUS not set");
    const auto lines = cr::parse(cr::unescape(*raw));
    std::size_t titles = 0, roles = 0, names = 0, fonts = 0;
    for (const auto& line : lines) {
        titles += line.scale == 1.5f;
        roles += line.scale == 1.0f && !line.text.empty();
        names += line.scale == 0.8f;
        fonts += line.font == 1;
    }
    std::printf("    bcfusm.dat lines=%zu titles=%zu roles=%zu names=%zu font1=%zu\n", lines.size(), titles, roles,
                names, fonts);
    CHECK_EQ(lines.size(), std::size_t{748});
    CHECK_EQ(lines[0].text, std::string("ULTIMATE SPIDER-MAN"));
    CHECK_NEAR(lines[0].scale, 1.5f, 1e-6);
    CHECK_EQ(lines[2].text, std::string("Port by BEENOX"));
    CHECK_EQ(names, std::size_t{419});
    CHECK_EQ(fonts, lines.size());  // every line carries \f[1]
    CHECK_EQ(titles, std::size_t{6});
}

OPENUSM_TEST(Hints, flavor_picks_the_gradient_quad) {
    CHECK_EQ(hn::mission_text_gradient(1), std::string_view("tb_small_gradient_hints"));
    CHECK_EQ(hn::mission_text_gradient(2), std::string_view("tb_small_gradient_reward"));
    CHECK_EQ(hn::mission_text_gradient(0), std::string_view("tb_small_gradient_text"));
    CHECK_EQ(hn::mission_text_gradient(8), std::string_view("tb_small_gradient_text"));
    CHECK_EQ(hn::dialog_gradient(1), std::string_view("tb_big_gradient_hints"));
    CHECK_EQ(hn::dialog_gradient(2), std::string_view("tb_big_gradient_m_completed"));
    CHECK_EQ(hn::dialog_gradient(3), std::string_view("tb_big_gradient_m_failed"));
    CHECK_EQ(hn::dialog_gradient(4), std::string_view("tb_big_gradient_reward"));
    CHECK_EQ(hn::dialog_gradient(0), std::string_view("tb_big_gradient_generic_text"));
    CHECK_EQ(hn::dialog_gradient(5), std::string_view("tb_big_gradient_generic_text"));
}

OPENUSM_TEST(Hints, catalog_names_the_retail_hint_scripts) {
    const auto feed = hn::find("venom", "venom_feed_hint()");
    CHECK_TRUE(feed.has_value());
    CHECK_EQ(feed->text, 37u);
    CHECK_EQ(feed->seconds, 5.0f);
    CHECK_TRUE(feed->box == hn::Box::MissionText);
    const auto camera = hn::find("v08_electro_finale", "targeting_hint_dialog()");
    CHECK_TRUE(camera && camera->box == hn::Box::Dialog && camera->title == 259u && camera->text == 260u);
    const auto goals = hn::find("s10_spidey_vs_sable", "city_goals_hint()");
    CHECK_TRUE(goals && goals->delay_before == 180.0f && goals->text == 275u);
    // Every mission text hint uses the hints flavor.
    for (const auto& hint : hn::catalog()) CHECK_EQ(hint.flavor, hn::kHintFlavor);
    CHECK_EQ(*hn::s10_hint_message_text(1), 32u);
    CHECK_EQ(*hn::s10_hint_message_text(2), 34u);
    CHECK_FALSE(hn::s10_hint_message_text(5).has_value());
    CHECK_FALSE(hn::find("venom", "nothing()").has_value());
}

// ---------------------------------------------------------------------------
// N21 corpus: each retail hint function runs from its own mission script
// bytecode on the CHUCK VM with the mission natives, and the test records
// what it does to the two text boxes over time (text id, flavor, box and how
// long it stays). The script's other threads are stopped after the first
// frame so only the hint function drives the boxes.
// ---------------------------------------------------------------------------
#include <cstring>
#include <optional>
#include <vector>

#include "core/chuck_vm.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/pc_mission_table.h"
#include "format/pc_panel.h"
#include "world/mission_natives.h"
#include "world/mission_world.h"

namespace {

std::optional<std::vector<std::uint8_t>> hint_payload(const std::string& pack, std::uint32_t hash,
                                                      std::optional<std::uint32_t> type) {
    const auto bytes = openusm::fs::read_file(pack);
    if (!bytes) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != hash || (type && e.key_type != *type) || !e.payload_size) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

struct HintSample {
    float time = 0;
    std::optional<int> text;
    float flavor = 0;
    std::optional<openusm::world::WorldDialog> dialog;
};

struct HintRun {
    std::vector<HintSample> samples;  // one per change of the boxes
    std::size_t faults = 0, unbound = 0;
    bool found = false, alive = false;  // the hint thread still runs at the end
    std::string why;                    // why the function did not run / the faults
};

// Script state a hint's retail condition reads: a float written into the
// owner object's static data before the call (type-8 SDR operands).
using HintStatics = std::vector<std::pair<std::uint32_t, float>>;

// Runs `function` of `script` (pack file `pack`) for `seconds`.
std::optional<HintRun> run_hint(const std::string& root, const std::string& pack, const std::string& script,
                                const std::string& function, std::optional<float> argument, float seconds,
                                const HintStatics& statics = {}) {
    using namespace openusm;
    const auto table = hint_payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
    const auto game = hint_payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    const auto shared = hint_payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
    const auto code = hint_payload(root + "/" + pack + ".PCPACK", retail_hash(script.c_str()), 15u);
    HintRun out;
    if (!table || !game || !shared || !code) {
        out.why = !code ? "script payload not found" : "library or globals not found";
        return out;
    }
    const auto library = chuck::parse_library_table(table->data(), table->size());
    auto image = chuck::parse_program_image(code->data(), code->size());
    if (!library || !image) {
        out.why = "script image does not parse";
        return out;
    }
    world::MissionWorld world;
    world.set_auto_close_dialogs(false);
    chuck::Vm vm;
    vm.set_library(*library);
    vm.set_global_variables(*chuck::parse_global_variable_block(game->data(), game->size()));
    vm.set_global_variables(*chuck::parse_global_variable_block(shared->data(), shared->size()));
    world::bind_mission_natives(vm, world);
    world::bind_mission_world_natives(vm, world);
    world.attach(vm);
    const auto exe = vm.load(std::move(*image));
    if (!exe) {
        out.why = "script does not load";
        return out;
    }
    world.set_hero_hit_points(100, 100);
    constexpr float dt = 1.0f / 30.0f;
    // first_run creates the script's instances; runtime flag 8 keeps the
    // frame from running any of their threads, which are then dropped, so
    // the globals keep their initial values and only the hint runs.
    (*exe)->runtime_flags |= 8u;
    vm.run_frame(dt);
    for (auto& object : (*exe)->objects)
        for (auto& instance : object->instances) vm.massacre_threads(*instance, std::nullopt, nullptr);
    (*exe)->runtime_flags &= ~8u;
    const auto ref = vm.find_function(**exe, retail_hash(function.c_str()));
    if (!ref) {
        out.why = "function not found";
        return out;
    }
    chuck::Instance* instance = nullptr;
    for (auto& object : (*exe)->objects)
        if (object->image->name == ref->function().owner) {
            instance = !object->instances.empty() ? object->instances.front().get()
                     : object->global_instance ? object->global_instance
                     : vm.add_plain_instance(*object, object->image->name);
            for (const auto& [offset, value] : statics) {
                std::uint32_t bits = 0;
                std::memcpy(&bits, &value, 4);
                vm.memory().write_u32(object->static_data + offset, bits);
            }
        }
    if (!instance) {
        out.why = "no instance of the owner object";
        return out;
    }
    out.found = true;
    auto* thread = vm.add_thread(*instance, *ref);
    if (argument) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &*argument, 4);
        vm.memory().write_u32(thread->sp, bits);
        thread->sp += 4;
    }
    HintSample last;
    last.time = -1;
    for (int f = 0; static_cast<float>(f) * dt < seconds; ++f) {
        vm.run_frame(dt);
        world.step(dt);
        HintSample now{static_cast<float>(f + 1) * dt, world.mission_text(), world.mission_text_flavor(), world.dialog()};
        const bool changed = out.samples.empty() || now.text != last.text || now.flavor != last.flavor ||
                             now.dialog.has_value() != last.dialog.has_value();
        if (changed) out.samples.push_back(now);
        last = now;
    }
    out.faults = vm.faults().size();
    out.unbound = vm.unbound_natives().size();
    for (const auto& fault : vm.faults()) out.why += fault.reason + " @" + std::to_string(fault.word) + "; ";
    for (const auto& t : instance->threads) out.alive |= t->function == *ref;
    return out;
}

// The first time `text` is shown and how long it stays.
struct Shown { float at = -1, seconds = -1; float flavor = 0; };
Shown shown(const HintRun& run, int text) {
    Shown s;
    for (std::size_t i = 0; i < run.samples.size(); ++i) {
        if (run.samples[i].text != text) continue;
        s.at = run.samples[i].time;
        s.flavor = run.samples[i].flavor;
        for (std::size_t j = i + 1; j < run.samples.size(); ++j)
            if (run.samples[j].text != text) { s.seconds = run.samples[j].time - s.at; break; }
        break;
    }
    return s;
}

}  // namespace

OPENUSM_TEST(HintsCorpus, retail_hint_functions_drive_the_text_boxes) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    struct Case {
        const char* pack; const char* script; const char* function;
        int text; float flavor; float seconds;  // seconds < 0: stays on
        float earliest;                          // first allowed time (delays)
        HintStatics statics;                     // the retail condition, met
    };
    // Expectations come from the bytecode (mission_hints.cpp word addresses);
    // the run checks the natives produce them.
    const Case cases[]{
        {"PK_S10_SPIDEY_VS_SABLE", "s10_spidey_vs_sable", "city_goals_hint()", 275, 1, 5, 180, {}},
        // @279e: shown once the static death counter (+116) passes 8 and the
        // hint is not already up (+120); the call increments the counter.
        {"PK_V08_ELECTRO_FINALE", "v08_electro_finale", "hint_spidey_death()", 118, 1, 5, 0, {{116, 8.0f}}},
        {"PK_V08_ELECTRO_FINALE", "v08_electro_finale", "hint_break_signs()", 116, 1, 8, 0, {}},
        {"PK_PN12_MED_AMB_EMERGENCY", "pn12_med_amb_emergency", "show_mission_hint()", 319, 1, 2.5f, 0, {}},
        // @3fe2: only once is_picked_up() (static +152) is true.
        {"PK_PN12_MED_AMB_EMERGENCY", "pn12_med_amb_emergency", "show_help_hint()", 141, 1, -1, 0, {{152, 1.0f}}},
        {"PK_S05_SKY_CHASE", "s05_sky_chase", "hints_to_medic()", 99, 1, -1, 0.1f, {}},
        {"VENOM", "venom", "venom_feed_hint()", 37, 1, 5, 0, {}},
    };
    std::string failures;
    const auto expect = [&](bool ok, const std::string& what) { if (!ok) failures += what + "; "; };
    for (const auto& c : cases) {
        const float span = c.earliest + (c.seconds > 0 ? c.seconds : 2) + 3;
        const auto run = run_hint(root, c.pack, c.script, c.function, std::nullopt, span, c.statics);
        expect(run && run->found, std::string("not run: ") + c.function + " (" + (run ? run->why : "") + ")");
        if (!run || !run->found) continue;
        const auto s = shown(*run, c.text);
        std::printf("    %s %s text=%d at=%.2f for=%.2f flavor=%g faults=%zu unbound=%zu alive=%d changes=%zu\n",
                    c.script, c.function, c.text, static_cast<double>(s.at), static_cast<double>(s.seconds),
                    static_cast<double>(s.flavor), run->faults, run->unbound, run->alive ? 1 : 0, run->samples.size());
        expect(s.at >= 0, std::string("text not shown by ") + c.function);
        if (s.at < 0) continue;
        expect(s.at + 0.05f >= c.earliest && s.at <= c.earliest + 1.0f, std::string("wrong time for ") + c.function);
        expect(s.flavor == c.flavor, std::string("wrong flavor for ") + c.function);
        if (c.seconds > 0) expect(std::fabs(s.seconds - c.seconds) <= 0.1f, std::string("wrong duration for ") + c.function);
        else expect(s.seconds < 0, std::string("text should stay for ") + c.function);
        const auto entry = hn::find(c.script, c.function);
        expect(entry && entry->text == static_cast<std::uint32_t>(c.text) && static_cast<float>(entry->flavor) == c.flavor,
               std::string("catalog disagrees with the bytecode for ") + c.function);
        if (run->faults) std::printf("      faults after the hint (state main would have built): %s\n", run->why.c_str());
    }
    CHECK_MSG(failures.empty(), failures);
}

OPENUSM_TEST(HintsCorpus, targeting_hint_dialog_opens_the_big_box) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto run = run_hint(root, "PK_V08_ELECTRO_FINALE", "v08_electro_finale", "targeting_hint_dialog()",
                              std::nullopt, 2);
    CHECK_TRUE(run && run->found);
    if (!run || !run->found) return;
    std::optional<openusm::world::WorldDialog> dialog;
    for (const auto& s : run->samples) if (s.dialog) { dialog = s.dialog; break; }
    CHECK_TRUE(dialog.has_value());
    if (!dialog) return;
    std::printf("    targeting_hint_dialog flavor=%g args=", static_cast<double>(dialog->flavor));
    for (const auto a : dialog->args) std::printf("%g ", static_cast<double>(a));
    std::printf("\n");
    // bring_up_dialog_box_title(260, 1, 259, 3) @305d.
    CHECK_TRUE(dialog->args.size() >= 3 && dialog->args[0] == 260 && dialog->args[2] == 259);
    const auto entry = hn::find("v08_electro_finale", "targeting_hint_dialog()");
    CHECK_TRUE(entry && entry->box == hn::Box::Dialog && entry->flavor == static_cast<int>(dialog->flavor));
}

OPENUSM_TEST(HintsCorpus, s10_turn_on_hint_message_picks_its_text_by_number) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    for (int n = 1; n <= 4; ++n) {
        const auto run = run_hint(root, "PK_S10_SPIDEY_VS_SABLE", "s10_spidey_vs_sable", "turn_on_hint_message(num)",
                                  static_cast<float>(n), 1);
        CHECK_TRUE(run && run->found);
        if (!run || !run->found) continue;
        std::optional<int> text;
        float flavor = 0;
        for (const auto& s : run->samples) if (s.text) { text = s.text; flavor = s.flavor; break; }
        std::printf("    turn_on_hint_message(%d) text=%d flavor=%g\n", n, text ? *text : -1, static_cast<double>(flavor));
        CHECK_TRUE(text.has_value());
        CHECK_EQ(static_cast<std::uint32_t>(text ? *text : -1), *hn::s10_hint_message_text(n));
        CHECK_EQ(flavor, 1.0f);
    }
}

// N22 / RF-29: starting a mission shows TITLE_<tag> from TS_<tag> (0x5DA4B0).
// Every CITY_ARENA mission-table entry with a tag must find its pack, the
// type-18 panel and every texture its quads use; entries without a tag show
// no title screen (0x5DEF41 skips the call).
OPENUSM_TEST(LoadingScreenCorpus, every_tagged_mission_has_its_title_panel) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    using namespace openusm;
    const auto msn = hint_payload(std::string(root) + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 27u);
    CHECK_TRUE(msn.has_value());
    if (!msn) return;
    const auto table = format::parse_pc_mission_table(msn->data(), msn->size());
    CHECK_TRUE(static_cast<bool>(table));
    if (!table) return;
    std::set<std::string> tags, untagged;
    std::size_t tagged = 0, quads = 0;
    for (const auto& c : table->conditions) {
        if (c.tag.empty()) { untagged.insert(c.script); continue; }
        ++tagged;
        std::string upper = c.tag, lower = c.tag;
        for (auto& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        for (auto& ch : lower) ch = openusm::retail_ascii_lower(ch);
        CHECK_MSG(lower != "fade", "a fade tag would skip the title: " + c.script);
        if (!tags.insert(upper).second) continue;
        const auto pack = std::string(root) + "/TS_" + upper + ".PCPACK";
        const auto panel_bytes = hint_payload(pack, retail_hash(("title_" + lower).c_str()), 18u);
        CHECK_MSG(panel_bytes.has_value(), "missing TITLE panel in " + pack);
        if (!panel_bytes) continue;
        const auto panel = format::parse_pc_panel({panel_bytes->data(), panel_bytes->size()});
        CHECK_MSG(static_cast<bool>(panel) && !panel->quads.empty(), "unreadable TITLE panel in " + pack);
        if (!panel) continue;
        for (const auto& quad : panel->quads)
            for (const auto& section : quad.sections) {
                ++quads;
                CHECK_MSG(hint_payload(pack, retail_hash(section.texture.c_str()), 6u).has_value(),
                          "missing texture " + section.texture + " in " + pack);
            }
    }
    std::printf("    mission table entries=%zu tagged=%zu distinct_tags=%zu title_sections=%zu untagged=%zu\n",
                table->conditions.size(), tagged, tags.size(), quads, untagged.size());
    CHECK_EQ(tags.size(), std::size_t{19});
    // The two story chapters without a title screen.
    CHECK_TRUE(untagged.count("s09_igc1") == 1 && untagged.count("s07_ending_igc") == 1);
}
