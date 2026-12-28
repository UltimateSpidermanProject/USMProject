#include "world/race_natives.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace openusm::world {
namespace {

using chuck::NativeContext;
using chuck::NativeEntry;

ScriptVector3 pop_vector(NativeContext& n) {
    ScriptVector3 v;
    v.z = n.pop_num().value_or(0.0f);
    v.y = n.pop_num().value_or(0.0f);
    v.x = n.pop_num().value_or(0.0f);
    return v;
}
bool pop_cells(NativeContext& n, int count) {
    while (count-- > 0)
        if (!n.pop_u32()) return false;
    return true;
}
NativeCaller caller_of(NativeContext& n) { return native_caller(n.thread()); }

}  // namespace

std::string format_time_string(float seconds) {
    // [0x89BC8C] = 1/60 and [0x87EA00] = 100.0; each step truncates.
    const int minutes = retail_ftol(seconds * 0.016666667535901070f);
    const float rest = seconds - static_cast<float>(minutes * 60);
    const int whole = retail_ftol(rest);
    const int hundredths = retail_ftol((rest - static_cast<float>(whole)) * 100.0f);
    char text[0x40];
    std::snprintf(text, sizeof text, "%d:%02d.%02d", minutes, whole, hundredths);
    return text;
}

bool greater_or_equal_rounded(float a, float b) noexcept { return retail_ftol(a * 100.0f) >= retail_ftol(b * 100.0f); }

void CityScriptState::step(MissionWorld& world, float seconds) {
    for (auto it = expiries.begin(); it != expiries.end();) {
        it->second -= seconds;
        if (it->second <= 0 || !world.entity(it->first)) {
            world.destroy_entity({}, it->first);
            it = expiries.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = spins.begin(); it != spins.end();) it = world.entity(it->first) ? std::next(it) : spins.erase(it);
}

void bind_race_natives(chuck::Vm& vm, MissionWorld& world, CityScriptHost& host, CityScriptState& state) {
    const auto number = [&vm](std::uint16_t slot, std::function<float()> value) {
        vm.bind_native(0, slot, [value = std::move(value)](NativeContext& n) {
            n.push_num(value());
            return true;
        });
    };
    const auto fill = [&vm](std::uint16_t library_class, std::uint16_t slot, chuck::NativeFunction function) {
        if (!vm.is_bound(library_class, slot)) vm.bind_native(library_class, slot, std::move(function));
    };
    const auto ignore = [&fill](std::uint16_t library_class, std::uint16_t slot, int cells) {
        fill(library_class, slot, [cells](NativeContext& n) {
            pop_cells(n, cells);
            return true;
        });
    };

    // ---- mission manager ([0x968518])
    number(247, [&host] { return host.mission_active() ? 1.0f : 0.0f; });   // 0x676F20
    number(248, [&host] { return host.mission_loading() ? 1.0f : 0.0f; });  // 0x676F60
    // unload_script 0x6762B0: yields while the streamer is busy (0x5BB640).
    vm.bind_native(0, 439, [&host](NativeContext&) {
        if (!host.streamer_idle()) return false;
        host.unload_script();
        return true;
    });
    fill(0, 264, [&host](NativeContext& n) {  // lock_mission_manager(num) 0x676FA0
        host.lock_mission_manager(n.pop_num().value_or(0.0f) != 0.0f);
        return true;
    });
    fill(0, 199, [&host](NativeContext& n) {  // get_mission_key_position() 0x6762E0
        const auto po = host.mission_key_po();
        n.push_num(po[12]);
        n.push_num(po[13]);
        n.push_num(po[14]);
        return true;
    });

    // ---- hero
    fill(0, 232, [&host](NativeContext& n) {  // hero_exists() 0x668A10
        n.push_num(host.hero_kind() != ScriptHero::None ? 1.0f : 0.0f);
        return true;
    });
    const auto is_hero = [&](std::uint16_t slot, ScriptHero kind) {
        fill(0, slot, [&host, kind](NativeContext& n) {
            n.push_num(host.hero_kind() == kind ? 1.0f : 0.0f);
            return true;
        });
    };
    is_hero(243, ScriptHero::PeterParker);  // 0x668B40
    is_hero(244, ScriptHero::SpiderMan);    // 0x668AA0
    is_hero(245, ScriptHero::Venom);        // 0x668AF0
    fill(0, 39, [&host](NativeContext&) {   // clear_controls() 0x673B70
        host.clear_controls();
        return true;
    });
    fill(0, 353, [&host](NativeContext& n) {  // spiderman_camera_enable_lookaround(num) 0x6795F0
        host.enable_lookaround(n.pop_num().value_or(0.0f) != 0.0f);
        return true;
    });
    ignore(0, 356, 1);  // spiderman_camera_set_hero_underwater(num) 0x679760 (camera +0x1CF)
    fill(0, 152, [&host](NativeContext& n) {  // exit_water(entity) 0x682390
        host.exit_water(n.pop_u32().value_or(0));
        return true;
    });

    // ---- tokens (world +0x188)
    fill(0, 141, [&host](NativeContext& n) {  // enable_tokens_of_type(num,num) 0x66F420
        const auto on = n.pop_num().value_or(0.0f) != 0.0f;
        host.enable_tokens_of_type(retail_ftol(n.pop_num().value_or(-1.0f)), on);
        return true;
    });
    fill(0, 226, [&host](NativeContext& n) {  // get_token_index_from_id(num,num) 0x66F470
        const int token = retail_ftol(n.pop_num().value_or(0.0f));
        const int type = retail_ftol(n.pop_num().value_or(0.0f));
        n.push_num(static_cast<float>(host.token_index_from_id(type, token)));
        return true;
    });

    // get_ini_flag(str) 0x67AC20: os_developer_options. The shipped
    // Data/game.ini holds one flag, FORCE_PROGRESSION=1, and no script asks for another.
    fill(0, 192, [](NativeContext& n) {
        const auto name = n.pop_string();
        n.push_num(name && *name == "FORCE_PROGRESSION" ? 1.0f : 0.0f);
        return true;
    });

    // ---- game_data_meat ([0x9682E0]+0xC0)
    fill(0, 303, [&state](NativeContext& n) {  // set_game_info_num(str,num) 0x663B90
        const float value = n.pop_num().value_or(0.0f);
        if (const auto name = n.pop_string()) state.game_info[*name] = value;
        return true;
    });
    fill(0, 188, [&state](NativeContext& n) {  // get_game_info_num(str) 0x663C00: 0 when unknown
        const auto name = n.pop_string();
        const auto found = name ? state.game_info.find(*name) : state.game_info.end();
        n.push_num(found == state.game_info.end() ? 0.0f : found->second);
        return true;
    });

    // ---- HUD widgets
    fill(0, 121, [&world, &state](NativeContext&) {  // distance_race_widget_turn_on() 0x672A20
        state.hud.meter.turn(true);
        world.play_sound(RaceMeter::kOpenSound);
        return true;
    });
    fill(0, 120, [&world, &state](NativeContext&) {  // distance_race_widget_turn_off() 0x672A40
        state.hud.meter.turn(false);
        world.play_sound(RaceMeter::kCloseSound);
        return true;
    });
    fill(0, 119, [&state](NativeContext& n) {  // distance_race_widget_set_types(num,num) 0x672AC0
        const int rival = retail_ftol(n.pop_num().value_or(0.0f));
        state.hud.meter.set_types(retail_ftol(n.pop_num().value_or(0.0f)), rival);
        return true;
    });
    fill(0, 118, [&state](NativeContext& n) {  // distance_race_widget_set_hero_pos(num) 0x672A60
        state.hud.meter.set_hero_pos(n.pop_num().value_or(0.0f));
        return true;
    });
    fill(0, 117, [&state](NativeContext& n) {  // distance_race_widget_set_boss_pos(num) 0x672A90
        state.hud.meter.set_rival_pos(n.pop_num().value_or(0.0f));
        return true;
    });
    fill(0, 33, [&state](NativeContext& n) {  // bring_up_race_announcer() 0x6726B0, no stack effect
        if (n.entry() != NativeEntry::First) return !state.hud.announcer.running();
        state.hud.announcer.start();
        return false;
    });
    fill(0, 32, [&world, &state](NativeContext& n) {  // bring_up_medal_award_box(num) 0x6726E0, pushes nothing
        const float medal = n.pop_num().value_or(0.0f);
        if (n.entry() != NativeEntry::First) return !state.hud.medal.running();
        if (state.hud.medal.open(retail_ftol(medal))) world.play_sound(MedalBox::kOpenSound);
        return false;
    });
    fill(0, 300, [&host](NativeContext& n) {  // set_dialog_box_lockout_time(num) 0x673670
        host.dialog_lockout(n.pop_num().value_or(0.0f));
        return true;
    });
    fill(0, 238, [&host](NativeContext&) {  // invoke_pause_menu_unlockables() 0x6737C0
        host.open_unlockables();
        host.lock_mission_manager(false);  // 0x5BB5C0
        return true;
    });
    fill(0, 280, [&state](NativeContext&) {  // raise_hotpursuit_indicator_level() 0x6725F0
        state.hud.pursuit.raise();
        return true;
    });
    fill(0, 339, [&state](NativeContext& n) {  // show_hotpursuit_indicator(num) 0x6725B0
        state.hud.pursuit.show(n.pop_num().value_or(0.0f) != 0.0f);
        return true;
    });
    // These two have a row in engine_natives() without an answer: replace it.
    vm.bind_native(0, 340, [&state](NativeContext& n) {  // show_score_widget(num) 0x672520
        state.hud.score.show(n.pop_num().value_or(0.0f) != 0.0f);
        return true;
    });
    vm.bind_native(0, 316, [&state](NativeContext& n) {  // set_score_widget_score(num) 0x672570
        state.hud.score.set(retail_ftol(n.pop_num().value_or(0.0f)));
        return true;
    });
    ignore(0, 3, 9);    // add_2d_debug_str(vector3d,vector3d,num,str,num): debug text, nothing is drawn
    fill(0, 210, [](NativeContext& n) {  // get_neighborhood_name(num) 0x677220: debug names [0x937010]
        (void)n.pop_num();
        n.push_u32(n.vm().install_temp_string(""));
        return true;
    });
    fill(0, 69, [](NativeContext& n) {  // create_progression_menu_entry(str,str) 0x678210: pushes 0
        pop_cells(n, 2);
        n.push_u32(0);
        return true;
    });

    // ---- text and arithmetic
    fill(0, 165, [](NativeContext& n) {  // format_time_string(num) 0x6736A0
        n.push_u32(n.vm().install_temp_string(format_time_string(n.pop_num().value_or(0.0f))));
        return true;
    });
    fill(0, 228, [](NativeContext& n) {  // greater_than_or_equal_rounded(num,num) 0x673750
        const float b = n.pop_num().value_or(0.0f);
        n.push_num(greater_or_equal_rounded(n.pop_num().value_or(0.0f), b) ? 1.0f : 0.0f);
        return true;
    });
    fill(0, 124, [](NativeContext& n) {  // dot(vector3d,vector3d)
        const auto b = pop_vector(n), a = pop_vector(n);
        n.push_num(a.x * b.x + a.y * b.y + a.z * b.z);
        return true;
    });
    fill(0, 265, [&host](NativeContext& n) {  // los_check(vector3d,vector3d) 0x6813E0: 1 = clear
        const auto to = pop_vector(n), from = pop_vector(n);
        n.push_num(host.line_of_sight(from, to) ? 1.0f : 0.0f);
        return true;
    });
    // ---- line_info (class 16). The filter bits of check_collision(num,num)
    // choose the retail obbfinder / filter objects (1|2|0x4000: 0x960064 and
    // 0x960068); the port traces the static city for all of them. INFERENCE:
    // vehicles and actors are not in it.
    fill(0, 62, [&state](NativeContext& n) {  // create_line_info(vector3d,vector3d) 0x67E440
        ScriptLine line;
        line.end = pop_vector(n);
        line.start = pop_vector(n);
        line.hit_pos = line.end;
        const auto handle = state.next_line++;
        state.lines[handle] = line;
        n.push_u32(handle);
        return true;
    });
    fill(0, 96, [&state](NativeContext& n) {  // destroy_line_info(line_info)
        state.lines.erase(n.pop_u32().value_or(0));
        return true;
    });
    fill(16, 0, [&host, &state](NativeContext& n) {  // check_collision(num,num) 0x67E530: 1 = hit
        n.pop_num();  // radius: 0 in every script that calls it; > 0 sweeps a sphere (0x53BB00), not ported
        n.pop_num();  // filter bits
        const auto line = state.lines.find(n.pop_u32().value_or(0));
        n.push_num(line != state.lines.end() && host.trace_line(line->second) ? 1.0f : 0.0f);
        return true;
    });
    const auto line_vector = [&fill, &state](std::uint16_t slot, ScriptVector3 ScriptLine::*member) {
        fill(16, slot, [&state, member](NativeContext& n) {
            const auto line = state.lines.find(n.pop_u32().value_or(0));
            const auto v = line == state.lines.end() ? ScriptVector3{} : line->second.*member;
            n.push_num(v.x);
            n.push_num(v.y);
            n.push_num(v.z);
            return true;
        });
    };
    line_vector(6, &ScriptLine::hit_normal);  // get_hit_normal()
    line_vector(7, &ScriptLine::hit_pos);     // get_hit_pos()
    const auto set_line = [&fill, &state](std::uint16_t slot, ScriptVector3 ScriptLine::*member) {
        fill(16, slot, [&state, member](NativeContext& n) {
            const auto v = pop_vector(n);
            const auto line = state.lines.find(n.pop_u32().value_or(0));
            if (line != state.lines.end()) line->second.*member = v;
            return true;
        });
    };
    set_line(9, &ScriptLine::end);     // set_end_pos(vector3d)
    set_line(10, &ScriptLine::start);  // set_start_pos(vector3d)
    fill(0, 258, [&host](NativeContext& n) {  // is_point_under_water(vector3d)
        n.push_num(host.under_water(pop_vector(n)) ? 1.0f : 0.0f);
        return true;
    });
    fill(41, 0, [](NativeContext& n) {  // critical_section(num) 0x6784C0: INFERENCE, one script thread at a time runs
        const auto id = n.pop_num();
        n.push_u32(static_cast<std::uint32_t>(retail_ftol(id.value_or(0.0f))));
        return true;
    });
    fill(42, 1, [&host](NativeContext& n) {  // district(num) 0x678530
        n.push_u32(host.district_by_id(retail_ftol(n.pop_num().value_or(0.0f))));
        return true;
    });

    // ---- num_list (class 20)
    fill(0, 64, [&state](NativeContext& n) {  // create_num_list() 0x685FD0
        const auto id = state.next_list++;
        state.num_lists[id];
        n.push_u32(id);
        return true;
    });
    fill(20, 0, [&state](NativeContext& n) {  // add(num) 0x686640
        const float value = n.pop_num().value_or(0.0f);
        if (const auto id = n.pop_u32()) state.num_lists[*id].push_back(value);
        return true;
    });
    fill(20, 3, [&state](NativeContext& n) {  // get_index(num) 0x682610: the element there, 0 outside
        const float index = n.pop_num().value_or(0.0f);
        const auto id = n.pop_u32();
        const auto& list = state.num_lists[id.value_or(0)];
        const bool inside = index >= 0 && index < static_cast<float>(list.size());
        n.push_num(inside ? list[static_cast<std::size_t>(retail_ftol(index))] : 0.0f);
        return true;
    });
    fill(20, 4, [&state](NativeContext& n) {  // remove(num) 0x682D90: every equal element
        const float value = n.pop_num().value_or(0.0f);
        if (const auto id = n.pop_u32()) {
            auto& list = state.num_lists[*id];
            list.erase(std::remove(list.begin(), list.end(), value), list.end());
        }
        return true;
    });
    fill(20, 7, [&state](NativeContext& n) {  // size() 0x680250
        n.push_num(static_cast<float>(state.num_lists[n.pop_u32().value_or(0)].size()));
        return true;
    });

    // ---- entities and triggers
    fill(0, 104, [&world](NativeContext& n) {  // destroy_trigger(trigger) 0x67FD20
        const auto trigger = n.pop_u32();
        if (trigger && world.entity(*trigger) && world.entity(*trigger)->kind == WorldEntity::Kind::Trigger)
            world.destroy_entity({}, *trigger);
        return true;
    });
    fill(0, 159, [&world](NativeContext& n) {  // find_trigger(entity) 0x67F9B0: the trigger on it (0x51E5B0)
        const auto on = n.pop_u32().value_or(0);
        EntityHandle found = 0;
        for (const auto& [handle, e] : world.entities())
            if (on && e.kind == WorldEntity::Kind::Trigger && e.trigger_follows == on) found = handle;
        n.push_u32(found);
        return true;
    });
    fill(34, 9, [&world](NativeContext& n) {  // trigger::set_radius(num) 0x671720
        const float radius = n.pop_num().value_or(0.0f);
        if (auto* t = world.entity(n.pop_u32().value_or(0))) t->trigger_radius = radius;
        return true;
    });
    fill(0, 14, [&world](NativeContext& n) {  // add_glass_house(str,num) 0x661FC0
        const int list = retail_ftol(n.pop_num().value_or(0.0f));
        if (const auto name = n.pop_string()) world.add_glass_house(*name, list);
        return true;
    });
    fill(0, 78, [&world, &state](NativeContext& n) {  // create_time_limited_entity(str,num) 0x668C60
        const float seconds = n.pop_num().value_or(0.0f);
        const auto type = n.pop_string();
        const auto handle = world.create_entity(caller_of(n), type.value_or(std::string{}), std::nullopt);
        state.expiries[handle] = seconds;
        n.push_u32(handle);
        return true;
    });
    fill(7, 32, [&world, &state](NativeContext& n) {  // apply_continuous_rotation(vector3d,num,num) 0x67B3A0
        CityScriptState::Spin spin;
        spin.world = n.pop_num().value_or(0.0f) > 0.0f;
        spin.speed = n.pop_num().value_or(0.0f);
        spin.axis = pop_vector(n);
        const auto self = n.pop_u32().value_or(0);
        if (world.entity(self)) state.spins[self] = spin;
        return true;
    });
    fill(7, 33, [&world](NativeContext& n) {  // apply_damage(num) 0x666E20: 0x4FDBD0, type 1, no attacker. VERIFIED
        const float amount = n.pop_num().value_or(0.0f);
        const auto self = n.pop_u32().value_or(0);
        world.damage(self, amount);
        world.damage_object(self, amount);
        return true;
    });
    fill(7, 38, [&world](NativeContext& n) {  // apply_subdue(num) 0x666F20
        (void)n.pop_num();
        world.subdue(n.pop_u32().value_or(0));
        return true;
    });
    fill(7, 132, [&world](NativeContext& n) {  // is_a_car() 0x666850: entity +4 bit 11
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_num(e && e->type_name.rfind("vehicles", 0) == 0 ? 1.0f : 0.0f);  // INFERENCE: by directory
        return true;
    });
    fill(7, 140, [&world](NativeContext& n) {  // look_at(vector3d) 0x665F30
        const auto at = pop_vector(n);
        if (auto* e = world.entity(n.pop_u32().value_or(0))) {
            const ScriptVector3 d{at.x - e->position.x, at.y - e->position.y, at.z - e->position.z};
            const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (length > 0) e->facing = {d.x / length, d.y / length, d.z / length};
        }
        return true;
    });
    fill(7, 193, [&world, &state](NativeContext& n) {  // set_ai_param_str(str,str) 0x66A000
        const auto value = n.pop_string();
        const auto name = n.pop_string();
        const auto self = n.pop_u32().value_or(0);
        if (name && value && world.entity(self)) state.ai_strings[self][*name] = *value;
        return true;
    });
    ignore(7, 204, 2);  // set_hires_shadow(num) 0x666740
    ignore(7, 227, 2);  // set_physical(num) 0x666CE0 -> 0x4BDE50
    // wait_translate_WCS(vector3d,num) 0x684A00: each frame moves by
    // vector * (dt / seconds), the last one by what is left.
    fill(7, 280, [&world](NativeContext& n) {
        const float seconds = n.pop_num().value_or(0.0f);
        const auto by = pop_vector(n);
        const auto self = n.pop_u32().value_or(0);
        auto* e = world.entity(self);
        if (!e) return true;
        // Scratch past the arguments, as delay 0x663120 keeps its clock.
        const chuck::Address scratch = n.thread().sp + 20;
        std::uint32_t bits = 0;
        float elapsed = 0;
        if (n.entry() == NativeEntry::First) {
            n.vm().memory().write_u32(scratch, 0);
            return false;
        }
        n.vm().memory().read_u32(scratch, bits);
        std::memcpy(&elapsed, &bits, sizeof elapsed);
        const float step = std::min(n.vm().time_inc(), seconds - elapsed);
        const float share = seconds > 0 ? step / seconds : 1.0f;
        const ScriptVector3 to{e->position.x + by.x * share, e->position.y + by.y * share, e->position.z + by.z * share};
        world.entity_set_rel_position(caller_of(n), self, to);
        elapsed += n.vm().time_inc();
        std::memcpy(&bits, &elapsed, sizeof bits);
        n.vm().memory().write_u32(scratch, bits);
        return !(elapsed < seconds);
    });
}

}  // namespace openusm::world
