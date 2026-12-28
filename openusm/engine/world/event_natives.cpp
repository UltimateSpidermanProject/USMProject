#include "world/event_natives.h"
#include "world/ai_team.h"

#include <algorithm>
#include <cmath>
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
void push_vector(NativeContext& n, const ScriptVector3& v) {
    n.push_num(v.x);
    n.push_num(v.y);
    n.push_num(v.z);
}
bool pop_cells(NativeContext& n, int count) {
    while (count-- > 0)
        if (!n.pop_u32()) return false;
    return true;
}
ScriptVector3 cross(const ScriptVector3& a, const ScriptVector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
ScriptVector3 unit(const ScriptVector3& v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 0 ? ScriptVector3{v.x / length, v.y / length, v.z / length} : v;
}
ScriptVector3 place_of(const MissionWorld& world, EntityHandle handle) {
    const auto* e = world.entity(handle);
    return e ? e->position : ScriptVector3{};
}

}  // namespace

float posfacing_angle(const ScriptVector3& facing) noexcept {
    const float flat = facing.x * facing.x + facing.z * facing.z;
    if (!(flat > 1e-10f)) return 0.0f;
    const float scale = 1.0f / std::sqrt(flat);
    const float x = facing.x * scale, z = facing.z * scale;
    if (std::fabs(x) < 0.001f && std::fabs(z) < 0.001f) return 0.0f;
    return -std::atan2(x, z);
}

void bind_event_natives(chuck::Vm& vm, MissionWorld& world, CityScriptHost& host, CityScriptState& state) {
    const auto fill = [&vm](std::uint16_t library_class, std::uint16_t slot, chuck::NativeFunction function) {
        if (!vm.is_bound(library_class, slot)) vm.bind_native(library_class, slot, std::move(function));
    };
    const auto ignore = [&fill](std::uint16_t library_class, std::uint16_t slot, int cells) {
        fill(library_class, slot, [cells](NativeContext& n) {
            pop_cells(n, cells);
            return true;
        });
    };

    // ---- text
    fill(0, 230, [](NativeContext& n) {  // has_substring(str,str) 0x6625D0
        const auto part = n.pop_string();
        const auto text = n.pop_string();
        n.push_num(text && part && text->find(*part) != std::string::npos ? 1.0f : 0.0f);
        return true;
    });
    ignore(0, 430, 1);  // trace(str) 0x6794C0: retail drops it too
    fill(0, 204, [](NativeContext& n) {  // get_mission_strings() 0x676570: the instance's string list
        n.push_u32(1);  // one list, that of the running mission
        return true;
    });
    fill(27, 3, [&host](NativeContext& n) {  // str_list::get_index(num) 0x682840
        const int index = retail_ftol(n.pop_num().value_or(0.0f));
        (void)n.pop_u32();
        n.push_u32(n.vm().install_temp_string(host.mission_string(index)));
        return true;
    });

    // ---- the mission key and posfacing3d
    fill(37, 7, [](NativeContext&) { return true; });  // posfacing3d(num,num,num,num) 0x6794B0: the cells stay
    fill(0, 198, [&host](NativeContext& n) {  // get_mission_key_posfacing3d() 0x676330
        const auto po = host.mission_key_po();
        push_vector(n, {po[12], po[13], po[14]});
        n.push_num(posfacing_angle({po[8], po[9], po[10]}));
        return true;
    });
    fill(0, 308, [&host](NativeContext& n) {  // set_mission_key_pos_facing(vector3d,vector3d) 0x676430
        const auto z = unit(pop_vector(n));
        const auto at = pop_vector(n);
        const auto x = unit(cross({0, 1, 0}, z)), y = cross(z, x);  // 0x5BD050 with (0, 1, 0)
        host.set_mission_key_po({x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, at.x, at.y, at.z, 1});
        return true;
    });

    // ---- entities
    fill(7, 80, [&world](NativeContext& n) {  // get_debug_name() 0x66DFA0: its name, "" for no entity
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_u32(n.vm().install_temp_string(e ? e->name : std::string{}));
        return true;
    });
    fill(7, 86, [&world](NativeContext& n) {  // get_hash_name() 0x66E030
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_u32(e ? e->name_hash : script_string_hash(std::string{}));
        return true;
    });
    fill(7, 69, [&world](NativeContext& n) {  // get_ai_base_machine_name() 0x66B020
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_u32(script_string_hash(e && !e->base_machines.empty() ? e->base_machines.back() : std::string{}));
        return true;
    });
    fill(7, 102, [&world](NativeContext& n) {  // get_last_attacker() 0x67AE80: damage interface +0x138
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_u32(e && world.entity(e->last_attacker) ? e->last_attacker : 0);
        return true;
    });
    fill(7, 118, [&world](NativeContext& n) {  // get_x_facing() 0x665680: the first row of its placement
        const auto* e = world.entity(n.pop_u32().value_or(0));
        push_vector(n, e ? unit(cross({0, 1, 0}, unit(e->facing))) : ScriptVector3{});
        return true;
    });
    fill(7, 202, [&world](NativeContext& n) {  // set_facing(vector3d,vector3d) 0x67B250: forward, up
        (void)pop_vector(n);  // the world keeps the forward direction only
        const auto forward = unit(pop_vector(n));
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->facing = forward;
        return true;
    });
    fill(7, 222, [&world](NativeContext& n) {  // set_parent_rel(entity) 0x665D30: keeps its place in the world
        const auto parent = n.pop_u32().value_or(0);
        if (auto* e = world.entity(n.pop_u32().value_or(0))) {
            e->parent = parent;
            e->parent_offset.reset();  // INFERENCE: it stays where it is from then on
        }
        return true;
    });
    // randomize_position(vector3d,num,num,num) 0x66EAA0 -> 0x4E2460: up to 50
    // draws of an angle and a distance up to `radius` around the centre,
    // `lift` above it; the first one over a navigation cell within `drop` of
    // the centre's height and with nobody within 5 m wins, else the centre.
    // VERIFIED: no other ground will do, so nobody lands inside a building.
    fill(7, 175, [&world, &host](NativeContext& n) {
        const float lift = n.pop_num().value_or(0.0f), drop = n.pop_num().value_or(0.0f);
        const float radius = n.pop_num().value_or(0.0f);
        const auto centre = pop_vector(n);
        const auto self = n.pop_u32().value_or(0);
        if (!world.entity(self)) return true;
        ScriptVector3 chosen = centre;
        for (int draw = 0; draw < 50; ++draw) {
            const float angle = static_cast<float>(world.crt_rand()) * 3.05185094e-05f * 6.28318548f;
            const float distance = static_cast<float>(world.crt_rand()) * 3.05185094e-05f * radius;
            const ScriptVector3 at{centre.x + std::cos(angle) * distance, centre.y + lift,
                                   centre.z + std::sin(angle) * distance};
            const auto cell = host.walk_cell(at);
            if (!cell || std::fabs(centre.y - *cell) > drop) continue;
            bool free = true;
            for (const auto& [handle, e] : world.entities()) {
                if (handle == self || e.type_name.rfind("characters", 0) != 0) continue;
                const float dx = e.position.x - at.x, dy = e.position.y - at.y, dz = e.position.z - at.z;
                free &= dx * dx + dy * dy + dz * dz > 25.0f;
            }
            if (!free) continue;
            chosen = at;
            break;
        }
        world.entity_set_rel_position(native_caller(n.thread()), self, chosen);
        return true;
    });
    // find_entities_in_radius(entity_list,vector3d,num,num) 0x686C60 -> 0x4E2010.
    // The last number is a mask of entity kinds (1 when 0). INFERENCE: the
    // port answers with the characters and the entities the district places
    // (pn17 looks for its storefront's marker this way).
    fill(0, 155, [&world, &host](NativeContext& n) {
        (void)n.pop_num();
        const float radius = n.pop_num().value_or(0.0f);
        const auto at = pop_vector(n);
        const auto list = n.pop_u32().value_or(0);
        int count = 0;
        for (const auto& placed : host.placed_entities()) {
            const auto p = placed.position(), f = placed.facing();
            const float dx = p[0] - at.x, dy = p[1] - at.y, dz = p[2] - at.z;
            if (dx * dx + dy * dy + dz * dz > radius * radius) continue;
            entity_list_add(n.vm(), list, world.map_entity(placed.name_hash, {p[0], p[1], p[2]}, {f[0], f[1], f[2]}));
            ++count;
        }
        for (const auto& [handle, e] : world.entities()) {
            if (e.kind != WorldEntity::Kind::Created || e.type_name.rfind("characters", 0) != 0) continue;
            const auto p = place_of(world, handle);
            const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
            if (dx * dx + dy * dy + dz * dz > radius * radius) continue;
            entity_list_add(n.vm(), list, handle);
            ++count;
        }
        n.push_num(static_cast<float>(count));
        return true;
    });
    const auto flag = [&fill, &world](std::uint16_t slot, bool WorldEntity::*member) {
        fill(7, slot, [&world, member](NativeContext& n) {
            const bool on = n.pop_num().value_or(0.0f) != 0.0f;
            if (auto* e = world.entity(n.pop_u32().value_or(0))) e->*member = on;
            return true;
        });
    };
    flag(236, &WorldEntity::special_target);   // set_special_target(num) 0x66E0C0: +4 bit 12
    flag(219, &WorldEntity::kill_on_destroy);  // set_kill_ent_on_destroy(num) 0x66E330: +0x1F8 bit 17
    fill(7, 56, [&world](NativeContext& n) {  // disable_as_target() 0x66AC50: combat_target node vfunc +0x30
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->not_a_target = true;
        return true;
    });
    // inhibit_universal_soldier_ability(str,num) 0x67C9E0: node +0x60, one bit
    // per ability name.
    fill(7, 130, [&world](NativeContext& n) {
        const bool on = n.pop_num().value_or(0.0f) != 0.0f;
        const auto ability = n.pop_string();
        auto* e = world.entity(n.pop_u32().value_or(0));
        if (e && ability) on ? static_cast<void>(e->inhibited.insert(*ability)) : static_cast<void>(e->inhibited.erase(*ability));
        return true;
    });
    // add_collision_ignorance 0x67C210 / remove_collision_ignorance 0x67C270:
    // the list at entity +0x78 (S03's woman and the wreck she lies under).
    const auto ignorance = [&world](bool add) {
        return [&world, add](NativeContext& n) {
            const auto other = n.pop_u32().value_or(0);
            auto* e = world.entity(n.pop_u32().value_or(0));
            if (!e) return true;
            if (add) e->passes_through.insert(other);
            else e->passes_through.erase(other);
            return true;
        };
    };
    fill(7, 1, ignorance(true));
    fill(7, 178, ignorance(false));
    fill(7, 164, [&world](NativeContext& n) {  // physical_ifc_set_pendulum(vector3d,num) 0x66CC50
        const float length = n.pop_num().value_or(0), z = n.pop_num().value_or(0), y = n.pop_num().value_or(0), x = n.pop_num().value_or(0);
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->pendulum = {0, {x, y, z}, length};
        return true;
    });
    fill(7, 77, [&world](NativeContext& n) {  // get_carry_slave() 0x67CC70: who it carries
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_u32(e && world.entity(e->carries) ? e->carries : 0);
        return true;
    });

    // ---- voices (VOICE_BOX node)
    const auto gab = [&world](NativeContext& n, EntityHandle& self) {
        const int priority = retail_ftol(n.pop_num().value_or(0.0f));
        const int mode = retail_ftol(n.pop_num().value_or(0.0f));
        const auto name = n.pop_string();
        self = n.pop_u32().value_or(0);
        if (n.entry() != NativeEntry::First || !name || !world.entity(self)) return;
        world.say_gab(self, *name, mode, priority);
    };
    fill(7, 11, [&world, gab](NativeContext& n) {  // ai_say_gab(str,num,num) 0x66DBB0: 1 when it speaks
        EntityHandle self = 0;
        gab(n, self);
        n.push_num(world.talking(self) ? 1.0f : 0.0f);
        return true;
    });
    fill(7, 27, [&world, gab](NativeContext& n) {  // ai_wait_say_gab(str,num,num) 0x66DCE0
        EntityHandle self = 0;
        gab(n, self);
        if (n.entry() == NativeEntry::First || world.talking(self)) return false;
        n.push_num(1.0f);
        return true;
    });
    fill(7, 8, [&world](NativeContext& n) {  // ai_is_speaking() 0x66D7F0
        n.push_num(world.talking(n.pop_u32().value_or(0)) ? 1.0f : 0.0f);
        return true;
    });
    // ai_voice_box_set_team_respect(string_hash,num) 0x66D0F0: byte +0x30+team
    // of his voice box. While somebody of that team speaks he keeps quiet:
    // 0x6D1220 drops his request, or keeps it when its mode is to wait.
    fill(7, 25, [&world](NativeContext& n) {
        const bool on = n.pop_num().value_or(0.0f) != 0.0f;
        const auto team = ai_team::team_by_hash(n.pop_u32().value_or(0));
        auto* e = world.entity(n.pop_u32().value_or(0));
        if (!e || !team) return true;
        const auto bit = 1u << static_cast<unsigned>(*team);
        e->respects = on ? e->respects | bit : e->respects & ~bit;
        return true;
    });

    // ---- civilian slots, spider sense
    fill(0, 282, [&world](NativeContext& n) {  // remove_civilian_info(num) 0x677870 -> 0x6BD150
        n.push_num(static_cast<float>(world.remove_civilian_slot(retail_ftol(n.pop_num().value_or(-1.0f)))));
        return true;
    });
    fill(0, 391, [&host](NativeContext& n) {  // spiderman_set_spidey_sense_level(num) 0x6793C0 -> 0x4EAD00
        host.spidey_sense(n.pop_num().value_or(0.0f));
        return true;
    });

    // ---- traffic
    // get_closest_point_on_lane_with_facing(num,vector3d,vector3d_list)
    // 0x687180: adds the lane's point and its direction (0x6D0910); without a
    // lane, the point itself and nothing for the direction.
    fill(0, 175, [&host](NativeContext& n) {
        const auto list = n.pop_u32().value_or(0);
        auto at = pop_vector(n);
        const bool parked = n.pop_num().value_or(0.0f) > 0.0f;
        ScriptVector3 facing;
        static_cast<void>(parked);  // UNKNOWN use inside 0x5CE2D0
        if (const auto lane = host.traffic().closest_lane(at)) {
            at = lane->position;
            facing = lane->facing;
        }
        vector_list_add(n.vm(), list, at);
        vector_list_add(n.vm(), list, facing);
        return true;
    });
    fill(7, 18, [&host](NativeContext& n) {  // ai_traffic_get_value(num) 0x67DA20 -> 0x6C4510
        const int what = retail_ftol(n.pop_num().value_or(0.0f));
        n.push_num(host.traffic().value(n.pop_u32().value_or(0), what));
        return true;
    });
    fill(7, 22, [&host](NativeContext& n) {  // ai_traffic_spawn_away_from(vector3d,num) 0x67DBD0
        const float distance = n.pop_num().value_or(0.0f);
        const auto from = pop_vector(n);
        host.traffic().spawn_away_from(n.pop_u32().value_or(0), from, distance, host.camera_axes());
        return true;
    });
    fill(7, 23, [&host, &world](NativeContext& n) {  // ai_traffic_spawn_behind(entity) 0x67DC20
        const auto lead = n.pop_u32().value_or(0);
        // INFERENCE: 0x6D5F70 puts it on the lane behind the lead.
        const auto* e = world.entity(lead);
        auto at = place_of(world, lead);
        if (e) at = {at.x - e->facing.x * 15.0f, at.y, at.z - e->facing.z * 15.0f};
        host.traffic().spawn_near(n.pop_u32().value_or(0), at);
        return true;
    });
    const auto order = [&vm](std::uint16_t slot, chuck::NativeFunction function) {
        vm.bind_native(7, slot, std::move(function));  // over the mission table's empty rows
    };
    order(5, [&host, &world](NativeContext& n) {  // add_vehicle_to_traffic_system(num) 0x67DDD0
        n.pop_num();
        const auto car = n.pop_u32().value_or(0);
        if (const auto* e = world.entity(car)) host.traffic().add(car, e->position, e->facing);
        return true;
    });
    order(181, [&host](NativeContext& n) {  // remove_vehicle_from_traffic_system() 0x67DE30
        host.traffic().remove(n.pop_u32().value_or(0));
        return true;
    });
    order(21, [&host](NativeContext& n) {  // ai_traffic_set_value(num,num) 0x67DAA0 -> 0x6C7FC0
        const float value = n.pop_num().value_or(0.0f);
        const int what = retail_ftol(n.pop_num().value_or(0.0f));
        host.traffic().set_value(n.pop_u32().value_or(0), what, value);
        return true;
    });
    order(24, [&host](NativeContext& n) {  // ai_traffic_spawn_near(vector3d) 0x67DB80 -> 0x6D2E90
        const auto at = pop_vector(n);
        host.traffic().spawn_near(n.pop_u32().value_or(0), at);
        return true;
    });
    order(15, [&host](NativeContext& n) {  // ai_traffic_come_on_camera(vector3d,vector3d,num) 0x67DCC0
        const float radius = n.pop_num().value_or(0.0f);
        const auto to = pop_vector(n);
        const auto from = pop_vector(n);
        host.traffic().come_on_camera(n.pop_u32().value_or(0), from, to, radius);
        return true;
    });
    order(20, [&host](NativeContext& n) {  // ai_traffic_goto(vector3d,num,num,num) 0x67DB00 -> 0x6D8370
        n.pop_num();
        // 0x67DB00 passes both flags on and 0x6D8370 drops them; a new car
        // (+0x1C8 = 6) would then never raise the signal S10 waits for.
        // INFERENCE: the first flag asks for it.
        const bool tells = n.pop_num().value_or(0.0f) == 1.0f;
        const float radius = n.pop_num().value_or(0.0f);
        const auto to = pop_vector(n);
        const auto handle = n.pop_u32().value_or(0);
        if (auto* car = host.traffic().car(handle); car && tells) car->stop_flags |= 1;
        host.traffic().go_to(handle, to, radius);
        return true;
    });
    order(16, [&host](NativeContext& n) {  // ai_traffic_follow_entity(entity,num) 0x67DD10
        const float distance = n.pop_num().value_or(0.0f);
        const auto target = n.pop_u32().value_or(0);
        host.traffic().follow(n.pop_u32().value_or(0), target, distance);
        return true;
    });
    order(17, [&host](NativeContext& n) {  // ai_traffic_follow_vehicle(entity) 0x67DD70
        const auto target = n.pop_u32().value_or(0);
        host.traffic().follow(n.pop_u32().value_or(0), target, kScriptCarFollowVehicle);
        return true;
    });
    order(220, [&world](NativeContext& n) {  // set_member_hidden(num) 0x668400
        const bool hidden = n.pop_num().value_or(0.0f) != 0.0f;
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->visible = !hidden;
        return true;
    });
    order(125, [&world](NativeContext& n) {  // ifl_damage_lock(num) 0x669560
        const int level = retail_ftol(n.pop_num().value_or(0.0f)) & 3;
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->damage_level = level;
        return true;
    });
    order(126, [&world](NativeContext& n) {  // ifl_lock(num) 0x6695E0
        const int frame = retail_ftol(n.pop_num().value_or(0.0f));
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->ifl_frame = frame;
        return true;
    });
    vm.bind_native(0, 45, [&host](NativeContext& n) {  // clear_traffic_within_radius(vector3d,num) 0x6778F0
        const float radius = n.pop_num().value_or(0.0f);
        host.clear_traffic(pop_vector(n), radius);
        return true;
    });
    fill(7, 197, [&host](NativeContext& n) {  // set_car_combat_info(8 nums) 0x66B3D0 -> 0x466830
        std::array<float, 7> values{};
        for (std::size_t i = values.size(); i-- > 0;) values[i] = n.pop_num().value_or(0.0f);
        const int node = retail_ftol(n.pop_num().value_or(0.0f));
        host.car_fights().set_gun(n.pop_u32().value_or(0), node, values);
        return true;
    });

    // ---- interactable_interface (class 4). An interface is its entity here.
    // The fight on a car has rules of its own (car_fights.h); every other
    // .interact is a world/interaction session of the host.
    for (const std::uint16_t slot : {std::uint16_t{52}, std::uint16_t{97}})  // create_ / get_interactable_ifc() 0x66F7C0 / 0x66F840
        order(slot, [](NativeContext& n) {
            n.push_u32(n.pop_u32().value_or(0));
            return true;
        });
    vm.bind_native(4, 4, [&host, &world](NativeContext& n) {  // create_interaction(string_hash,num,str) 0x66FA00
        const auto path = n.pop_string().value_or(std::string{});
        const int mode = retail_ftol(n.pop_num().value_or(0.0f));
        const auto name = n.pop_u32().value_or(0);
        const auto owner = n.pop_u32().value_or(0);
        if (path.find("carcombat") != std::string::npos) {
            host.car_fights().create(owner, name, path, world.pushed_packs());
            return true;
        }
        auto stem = path.substr(path.find_last_of("\\/") + 1);
        if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
        auto& ifc = host.interface_of(owner);
        if (!ifc.find(name)) ifc.create(name, static_cast<std::uint32_t>(mode), host.interaction_data(stem));
        return true;
    });
    for (const bool on : {false, true})  // disable_ / enable_interaction(string_hash) 0x66F950 / 0x66F900
        vm.bind_native(4, on ? 6 : 5, [&host, on](NativeContext& n) {
            const auto name = n.pop_u32().value_or(0);
            const auto owner = n.pop_u32().value_or(0);
            host.car_fights().enable(owner, name, on);
            if (auto* i = host.interface_of(owner).find(name)) i->enabled = on;  // 0x4CF3D0 / 0x4CF3F0
            return true;
        });
    vm.bind_native(4, 9, [&host](NativeContext& n) {  // set_activation_button(string_hash,num) 0x66FA80
        const int button = retail_ftol(n.pop_num().value_or(0.0f));
        const auto name = n.pop_u32().value_or(0);
        const auto owner = n.pop_u32().value_or(0);
        host.car_fights().set_button(owner, name, button);
        if (auto* i = host.interface_of(owner).find(name)) i->button = static_cast<std::uint32_t>(button);  // 0x4CF450
        return true;
    });
    vm.bind_native(4, 2, [&host](NativeContext& n) {  // add_point_trigger(string_hash,num,vector3d,num) 0x66FBE0
        const float radius = n.pop_num().value_or(0.0f);
        const auto offset = pop_vector(n);
        const bool relative = retail_ftol(n.pop_num().value_or(0.0f)) != 0;
        const auto name = n.pop_u32().value_or(0);
        const auto owner = n.pop_u32().value_or(0);
        host.car_fights().set_point(owner, name, offset, radius);
        if (auto* i = host.interface_of(owner).find(name))
            i->triggers.push_back({radius * radius, {offset.x, offset.y, offset.z}, relative});
        return true;
    });
    vm.bind_native(4, 8, [&host](NativeContext& n) {  // one_shot(string_hash) 0x66FAE0
        const auto name = n.pop_u32().value_or(0);
        if (auto* i = host.interface_of(n.pop_u32().value_or(0)).find(name)) i->one_shot = true;
        return true;
    });
    vm.bind_native(4, 7, [&host](NativeContext& n) {  // nondirectional(string_hash) 0x66FB30
        const auto name = n.pop_u32().value_or(0);
        if (auto* i = host.interface_of(n.pop_u32().value_or(0)).find(name)) i->nondirectional = true;
        return true;
    });
    // entity::add_exclusive_interactor(string_hash,interactable_interface) 0x67DF70
    vm.bind_native(7, 2, [&host](NativeContext& n) {
        const auto owner = n.pop_u32().value_or(0), name = n.pop_u32().value_or(0), self = n.pop_u32().value_or(0);
        if (auto* i = host.interface_of(owner).find(name)) i->exclusive = self;
        return true;
    });
    vm.bind_native(4, 0, [&host](NativeContext& n) {  // add_box_trigger(string_hash,num,vector3d,vector3d) 0x66FC50
        const auto b = pop_vector(n);
        const auto a = pop_vector(n);
        (void)n.pop_num();  // relative to the owner
        const auto name = n.pop_u32().value_or(0);
        host.car_fights().set_box(n.pop_u32().value_or(0), name, a, b);
        return true;
    });
    vm.bind_native(4, 10, [&host](NativeContext& n) {  // set_approach(string_hash,num) 0x66FB80 -> 0x4CF470
        const auto approach = static_cast<std::uint32_t>(retail_ftol(n.pop_num().value_or(0.0f)));
        const auto name = n.pop_u32().value_or(0);
        if (auto* i = host.interface_of(n.pop_u32().value_or(0)).find(name)) i->approach = approach;
        return true;
    });

    // ---- what only the story chapters call
    fill(0, 16, [&world](NativeContext& n) {  // add_glass_house(str,vector3d)
        (void)pop_vector(n);  // UNKNOWN: an offset for the resource's volume
        if (const auto name = n.pop_string()) world.add_glass_house(*name, 0);
        return true;
    });
    // calc_launch_vector(vector3d,vector3d,num,entity) 0x6641D0 -> 0x4BDCB0:
    // the speed that goes from the first point to the second over an apex `height`
    // above the higher of both. The entity scales gravity (its physical
    // interface +0xD0); 1 here.
    fill(0, 34, [](NativeContext& n) {
        (void)n.pop_u32();
        const float height = n.pop_num().value_or(0.0f);
        const auto to = pop_vector(n), from = pop_vector(n);
        const float half = 9.8f * 0.5f, apex = height + std::max(from.y, to.y);
        const float up = std::sqrt(std::max(0.0f, (apex - from.y) * half * 4.0f));
        const float seconds = std::sqrt(std::max(0.0f, (apex - to.y) / half)) + up / (half + half);
        const float inverse = seconds > 0 ? 1.0f / seconds : 0.0f;
        push_vector(n, {(to.x - from.x) * inverse, up, (to.z - from.z) * inverse});
        return true;
    });
    fill(0, 55, [&world](NativeContext& n) {  // create_decal(str,vector3d,num,vector3d) 0x664340
        WorldDecal decal;
        decal.direction = pop_vector(n);
        decal.seconds = n.pop_num().value_or(0.0f);
        decal.position = pop_vector(n);
        if (auto name = n.pop_string()) {
            decal.name = std::move(*name);
            world.add_decal(std::move(decal));
        }
        return true;
    });
    ignore(0, 130, 1);  // enable_interface(num) 0x662F40
    // find_entities_in_radius(entity_list,vector3d,num,num) 0x686C60: only
    // effects_common's impact_force asks, for the loose bodies (8 + 2) it then
    // pushes. The port has no loose bodies: none found.
    fill(0, 155, [](NativeContext& n) {
        pop_cells(n, 6);
        n.push_num(0.0f);
        return true;
    });
    // spiderman_camera_add_shake(num,num,num) 0x6796F0 fills one of four slots
    // (0x57A9B0) that only the free camera adds to its picture (0x57A830 from
    // 0x57F67D): the play camera (0x4B60B0) never reads them. VERIFIED: nothing
    // shakes in the PC game, so nothing does here.
    ignore(0, 349, 3);
    fill(0, 355, [&world](NativeContext& n) {  // spiderman_camera_set_follow(entity) 0x6796A0 -> 0x57CC50
        world.follow_with_camera(n.pop_u32().value_or(0));
        return true;
    });
    fill(0, 431, [&world](NativeContext& n) {  // trigger_is_valid(trigger) 0x671900
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_num(e && e->kind == WorldEntity::Kind::Trigger ? 1.0f : 0.0f);
        return true;
    });
    ignore(0, 433, 0);  // turn_off_hero_health() 0x672B20
    fill(0, 435, [&world](NativeContext&) {  // turn_off_third_party_health() 0x672B40
        world.turn_off_third_party();
        return true;
    });
    fill(7, 46, [&world](NativeContext& n) {  // cancel_tether() 0x66B5D0
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->tether.metres = -1.0f;
        return true;
    });
    fill(7, 119, [&world](NativeContext& n) {  // get_y_facing() 0x665730: the second row of its placement
        const auto* e = world.entity(n.pop_u32().value_or(0));
        push_vector(n, e ? ScriptVector3{0, 1, 0} : ScriptVector3{});  // the world keeps the forward direction only
        return true;
    });
    fill(7, 135, [&world](NativeContext& n) {  // is_throwable() 0x6668D0: it has an interaction of mode 3
        const auto* e = world.entity(n.pop_u32().value_or(0));
        n.push_num(e && e->throwable ? 1.0f : 0.0f);
        return true;
    });
    // physical_ifc_apply_force(vector3d,num) 0x66C720: the unit vector times the number.
    fill(7, 150, [&world](NativeContext& n) {
        const float strength = n.pop_num().value_or(0.0f);
        const auto push = unit(pop_vector(n));
        world.push_force(n.pop_u32().value_or(0), {push.x * strength, push.y * strength, push.z * strength});
        return true;
    });
    fill(7, 168, [&world](NativeContext& n) {  // physical_ifc_stop_prop_physics() 0x66E400
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->prop_physics = false;
        return true;
    });
    const auto selectable = [&vm, &world](std::uint16_t slot, bool on) {
        vm.bind_native(7, slot, [&world, on](NativeContext& n) {
            auto* e = world.entity(n.pop_u32().value_or(0));
            (void)n.pop_u32();  // the hero
            if (e) e->selectable = on;
            return true;
        });
    };
    selectable(4, true);     // add_selectable_target(entity) 0x67CAF0
    selectable(180, false);  // remove_selectable_target(entity) 0x67CB70
    vm.bind_native(7, 234, [&world](NativeContext& n) {  // set_scripted_target(entity) 0x67CBF0 -> 0x689590
        const auto target = n.pop_u32().value_or(0);
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->scripted_target = target;
        return true;
    });
    vm.bind_native(7, 239, [&world](NativeContext& n) {  // set_throwable(num) 0x666960
        const bool on = n.pop_num().value_or(0.0f) != 0.0f;
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->throwable = on;
        return true;
    });
    fill(7, 245, [&world](NativeContext& n) {  // set_visible_and_disable_fading(num) 0x666B70
        const bool on = n.pop_num().value_or(0.0f) != 0.0f;
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->visible = on;
        return true;
    });
    // wait_change_render_scale(vector3d,num) 0x67CF40: from the scale it had
    // on the first call to the given one, by the clock kept past the arguments.
    fill(7, 259, [&world](NativeContext& n) {
        const chuck::Address scratch = n.thread().sp;
        const float seconds = std::max(n.pop_num().value_or(0.0f), 0.0001f);
        const auto to = pop_vector(n);
        auto* e = world.entity(n.pop_u32().value_or(0));
        if (!e) return true;
        auto& memory = n.vm().memory();
        float kept[4]{e->render_scale.x, e->render_scale.y, e->render_scale.z, 0.0f};  // the start, then the clock
        std::uint32_t bits = 0;
        const bool first = n.entry() == NativeEntry::First;
        for (std::uint32_t i = 0; i < 4 && !first; ++i) {
            memory.read_u32(scratch + 4 * i, bits);
            std::memcpy(&kept[i], &bits, sizeof bits);
        }
        if (!first) {
            kept[3] = std::min(kept[3] + n.vm().time_inc(), seconds);
            const float t = kept[3] / seconds;
            e->render_scale = {kept[0] + (to.x - kept[0]) * t, kept[1] + (to.y - kept[1]) * t, kept[2] + (to.z - kept[2]) * t};
        }
        for (std::uint32_t i = 0; i < 4; ++i) {
            std::memcpy(&bits, &kept[i], sizeof bits);
            memory.write_u32(scratch + 4 * i, bits);
        }
        return !first && !(kept[3] < seconds);
    });
    // sound_inst::get_status() 0x67F170 -> its +0x14, 5 for none. INFERENCE: 3
    // plays; scripts compare with it before stop(), harmless on a finished one.
    fill(26, 10, [&world](NativeContext& n) {
        n.push_num(world.sound_known(n.pop_u32().value_or(0)) ? 3.0f : 5.0f);
        return true;
    });
    fill(34, 6, [&world](NativeContext& n) {  // trigger::set_active(num) 0x671560
        const bool on = n.pop_num().value_or(0.0f) != 0.0f;
        if (auto* e = world.entity(n.pop_u32().value_or(0))) e->active = on;
        return true;
    });
    static_cast<void>(state);
}

}  // namespace openusm::world
