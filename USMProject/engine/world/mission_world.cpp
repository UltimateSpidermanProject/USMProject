#include "world/mission_world.h"

#include "world/chopper_pilot.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"
#include "world/ai_team.h"
#include "world/hud_widgets.h"

namespace openusm::world {
namespace {

float f32(std::uint32_t bits) noexcept {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}
std::uint32_t u32(float value) noexcept {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
ScriptVector3 vec(const LibraryCall& call, std::size_t first) {
    ScriptVector3 v;
    if (call.args.size() >= first + 3) {
        v.x = f32(call.args[first]);
        v.y = f32(call.args[first + 1]);
        v.z = f32(call.args[first + 2]);
    }
    return v;
}
float num(const LibraryCall& call, std::size_t index) {
    return index < call.args.size() ? f32(call.args[index]) : 0.0f;
}
std::string str(const LibraryCall& call, std::size_t index) {
    return index < call.strings.size() && call.strings[index] ? *call.strings[index] : std::string{};
}
void put_vec(std::vector<std::uint32_t>& results, const ScriptVector3& v) {
    if (results.size() >= 3) {
        results[0] = u32(v.x);
        results[1] = u32(v.y);
        results[2] = u32(v.z);
    }
}
void put_num(std::vector<std::uint32_t>& results, float value) {
    if (!results.empty()) results[0] = u32(value);
}

}  // namespace

MissionWorld::MissionWorld() {
    WorldEntity hero;
    hero.handle = kHero;
    hero.kind = WorldEntity::Kind::Hero;
    hero.position = {0.0f, 0.0f, 0.0f};
    entities_.emplace(kHero, hero);
}

const WorldEntity* MissionWorld::entity(EntityHandle handle) const {
    const auto found = entities_.find(handle);
    return found == entities_.end() ? nullptr : &found->second;
}
WorldEntity* MissionWorld::entity(EntityHandle handle) {
    const auto found = entities_.find(handle);
    return found == entities_.end() ? nullptr : &found->second;
}

void MissionWorld::set_hero_position(const ScriptVector3& position) { entities_.at(kHero).position = position; }
void MissionWorld::set_hero_facing(const ScriptVector3& facing) { entities_.at(kHero).facing = facing; }
void MissionWorld::set_hero_hit_points(float hit_points, float max_hit_points) {
    auto& hero = entities_.at(kHero);
    hero.ifc[script_string_hash(std::string("HIT_POINTS"))] = hit_points;
    hero.ifc[script_string_hash(std::string("MAX_HIT_POINTS"))] = max_hit_points;
}
// The damage interface keeps HIT_POINTS within [0, MAX_HIT_POINTS], whichever
// of the two is written (0x4CE994..0x4CE9D1, 0x48D280). VERIFIED.
void MissionWorld::set_ifc(EntityHandle handle, const std::string& name, float value) {
    auto* e = entity(handle);
    if (!e) return;
    static const auto life = script_string_hash(std::string("HIT_POINTS")), most = script_string_hash(std::string("MAX_HIT_POINTS"));
    const auto key = script_string_hash(name);
    e->ifc[key] = value;
    if (key != life && key != most) return;
    const auto hp = e->ifc.find(life);
    const auto max = e->ifc.find(most);
    if (hp != e->ifc.end() && max != e->ifc.end()) hp->second = std::clamp(hp->second, 0.0f, std::max(0.0f, max->second));
}

std::optional<ScriptVector3> MissionWorld::take_hero_teleport() { return std::exchange(hero_teleport_, std::nullopt); }
std::vector<WorldSound> MissionWorld::take_sounds() { return std::exchange(sounds_, {}); }
std::string resource_name(const std::string& path) {
    auto name = path.substr(path.find_last_of("\\/") + 1);
    name = name.substr(0, std::min<std::size_t>(name.find_last_of('.'), 30));
    for (auto& c : name) c = static_cast<char>(retail_ascii_lower(c));
    return name;
}

std::vector<WorldRumble> MissionWorld::take_rumbles() { return std::exchange(rumbles_, {}); }

std::optional<std::int32_t> MissionWorld::hero_ai_int(const std::string& name) const {
    const auto& ai = entities_.at(kHero).ai_int;
    const auto found = ai.find(script_string_hash(name));
    if (found == ai.end()) return std::nullopt;
    return found->second;
}

EntityHandle MissionWorld::new_entity(WorldEntity::Kind kind) {
    WorldEntity e;
    e.handle = next_handle_++;
    e.kind = kind;
    const auto handle = e.handle;
    entities_.emplace(handle, std::move(e));
    return handle;
}

ScriptVector3 MissionWorld::position_of(EntityHandle handle) const {
    const auto* e = entity(handle);
    if (!e) return {};
    // A trigger created on an entity sits on that entity; a member (bone)
    // sits on its owner (INFERENCE: no skeleton offsets are modelled).
    if (e->kind == WorldEntity::Kind::Trigger && e->trigger_follows) return position_of(e->trigger_follows);
    // Those of a composite of the map stand still where the map has them.
    if (e->member_place) return *e->member_place;
    if (e->kind == WorldEntity::Kind::Member && e->parent) {
        if (bone_place_)
            if (const auto bone = bone_place_(e->parent, e->member)) return bone->at;
        return position_of(e->parent);
    }
    return e->position;
}

ScriptVector3 MissionWorld::root_of(EntityHandle handle) const {
    auto at = position_of(handle);
    if (const auto* e = entity(handle)) at.y += e->root_height;
    return at;
}

EntityHandle MissionWorld::add_cut_actor(const std::string& name) {
    const auto handle = new_entity(WorldEntity::Kind::Created);
    auto& e = entities_.at(handle);
    e.name = name;
    e.name_hash = script_string_hash(name);
    return handle;
}

void MissionWorld::remove_cut_actor(EntityHandle handle) {
    for (auto& [other, e] : entities_) {  // what hangs from him stays where it is
        const auto* parent = e.parent && e.kind == WorldEntity::Kind::Created ? entity(e.parent) : nullptr;
        if (!parent || (e.parent != handle && parent->parent != handle)) continue;
        e.parent = 0;
        e.parent_offset.reset();
    }
    for (auto it = entities_.begin(); it != entities_.end();) {
        const bool his = it->first == handle || (it->second.kind == WorldEntity::Kind::Member && it->second.parent == handle);
        it = his ? entities_.erase(it) : std::next(it);
    }
}

// A body with a gravity of its own (the balloons: up, on a string of 2 m).
// INFERENCE: velocity gains GRAVITY_VECTOR * 9.8 * GRAVITY_MULTIPLIER and loses
// DRAG_COEFFICIENT of itself a second; the string only ever pulls.
void MissionWorld::step_bodies(float seconds) {
    const auto key = [](const char* name) { return script_string_hash(std::string(name)); };
    static const auto kUp = key("GRAVITY_VECTOR"), kGravity = key("GRAVITY"), kEnabled = key("ENABLED"), kSuspended = key("SUSPENDED"),
                      kMultiplier = key("GRAVITY_MULTIPLIER"), kDrag = key("DRAG_COEFFICIENT");
    for (auto& [handle, e] : entities_) {
        if (e.kind != WorldEntity::Kind::Created || e.immobile || e.parent) continue;
        const auto up = e.ifc_vec.find(kUp);
        if (up == e.ifc_vec.end()) continue;
        const auto value = [&body = e.ifc](std::uint32_t name, float missing) {
            const auto found = body.find(name);
            return found == body.end() ? missing : found->second;
        };
        if (value(kEnabled, 0) != 1 || value(kSuspended, 0) != 0) continue;
        const float pull = value(kGravity, 0) != 0 ? 9.8f * value(kMultiplier, 1) * seconds : 0.0f;
        const float keep = std::max(0.0f, 1 - value(kDrag, 0) * seconds);
        const auto& g = up->second;
        auto& v = e.body_velocity;
        v = {(v.x + g.x * pull) * keep, (v.y + g.y * pull) * keep, (v.z + g.z * pull) * keep};
        e.position = {e.position.x + v.x * seconds, e.position.y + v.y * seconds, e.position.z + v.z * seconds};
        if (!e.pendulum) continue;
        const auto at = e.pendulum->anchor ? root_of(e.pendulum->anchor) : e.pendulum->at;
        const float length = e.pendulum->length;
        const ScriptVector3 d{e.position.x - at.x, e.position.y - at.y, e.position.z - at.z};
        const float away = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (away <= length || away < 1e-4f) continue;
        const ScriptVector3 n{d.x / away, d.y / away, d.z / away};
        const float out = std::max(0.0f, v.x * n.x + v.y * n.y + v.z * n.z);
        v = {v.x - n.x * out, v.y - n.y * out, v.z - n.z * out};
        e.position = {at.x + n.x * length, at.y + n.y * length, at.z + n.z * length};
    }
}

bool MissionWorld::initialize_encounter_objects(const NativeCaller&) {
    // Only reached when encounter_instance_info() returned nullopt; retail
    // answers true when the executable has no instance-info key (0x5ABCC0).
    return true;
}

void MissionWorld::add_glass_house(const std::string& name, int list) {
    glass_houses_.add(lower(cut_scene_resource_name(name)), list);
}

bool MissionWorld::run_script_function(const std::string& name, const std::string& executable) {
    if (!vm_) return false;
    const auto full_name = retail_hash((name + "()").c_str());
    const auto start = [&](chuck::Executable& program) {
        const auto function = vm_->find_function(program, full_name);
        if (!function) return false;
        for (const auto& object : program.objects) {
            const auto& own = object->image->functions;
            if (!object->instances.empty() && std::find(own.begin(), own.end(), function->index) != own.end())
                return vm_->add_thread(*object->instances.front(), *function) != nullptr;
        }
        return false;
    };
    for (const auto& program : vm_->executables())
        if (program->image.name == executable && start(*program)) return true;
    for (const auto& program : vm_->executables())
        if (program->image.name != executable && start(*program)) return true;
    return false;
}

void MissionWorld::release_executable(const std::string& name) {
    std::vector<EntityHandle> owned;
    for (const auto& [handle, e] : entities_)
        if (!e.owner.empty() && e.owner == name) owned.push_back(handle);
    for (const auto handle : owned) destroy_entity({}, handle);
    callbacks_.erase(std::remove_if(callbacks_.begin(), callbacks_.end(),
                                    [this](const ScriptCallback& c) { return vm_ && !vm_->instance_at(c.instance); }),
                     callbacks_.end());
}

EntityHandle MissionWorld::map_entity(std::uint32_t name_hash, const ScriptVector3& position, const ScriptVector3& facing) {
    for (const auto& [handle, e] : entities_)
        if (e.type_name == "map" && e.name_hash == name_hash && e.position.x == position.x && e.position.z == position.z) return handle;
    const auto handle = new_entity(WorldEntity::Kind::Created);
    auto& e = entities_.at(handle);
    e.type_name = "map";
    e.name_hash = name_hash;
    e.position = position;
    e.facing = facing;
    return handle;
}

EntityHandle MissionWorld::create_entity(const NativeCaller& caller, const std::string& full_name,
                                         const std::optional<std::string>& entity_name) {
    const auto type_name = without_pack(full_name);
    const auto handle = new_entity(WorldEntity::Kind::Created);
    auto& e = entities_.at(handle);
    e.owner = caller.executable;
    e.type_name = type_name;
    if (entity_name) {
        e.name = *entity_name;
        e.name_hash = script_string_hash(*entity_name);
    }
    if (type_name == "polytube") polytubes_[handle];  // create_polytube() 0x680510
    return handle;
}

void MissionWorld::entity_set_rel_position(const NativeCaller&, EntityHandle handle, const ScriptVector3& position) {
    // 0x67AFF0: a stale or null handle does nothing.
    auto* e = entity(handle);
    if (e) e->position = position;
    if (handle == kHero) hero_teleport_ = position;
    if (e) e->parent_offset.reset();
    // With a parent the place is in the parent's own frame (pn05 measures its
    // spots round the armoured car with a marker): x to the side, z ahead.
    // INFERENCE: only entities the script made; a member keeps its raw offset.
    if (e && e->kind == WorldEntity::Kind::Created && e->parent) {
        e->parent_offset = position;
        place_child(*e);
    }
    if (e) carry_children(handle);
}

namespace {
using Axes = std::array<ScriptVector3, 3>;  // the rows of its matrix: side, up, ahead

// v * m, for a row vector as the original has them.
ScriptVector3 through(const ScriptVector3& v, const Axes& m) {
    return {v.x * m[0].x + v.y * m[1].x + v.z * m[2].x, v.x * m[0].y + v.y * m[1].y + v.z * m[2].y,
            v.x * m[0].z + v.y * m[1].z + v.z * m[2].z};
}
Axes product(const Axes& a, const Axes& b) { return {through(a[0], b), through(a[1], b), through(a[2], b)}; }

ScriptVector3 scaled(const ScriptVector3& v, const ScriptVector3& otherwise) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 1e-6f ? ScriptVector3{v.x / length, v.y / length, v.z / length} : otherwise;
}
Axes axes_of(const WorldEntity& e) {
    const auto z = scaled(e.facing, {0, 0, 1});
    const auto over = e.up ? *e.up : ScriptVector3{0, 1, 0};
    const auto x = scaled({over.y * z.z - over.z * z.y, over.z * z.x - over.x * z.z, over.x * z.y - over.y * z.x}, {1, 0, 0});
    return {x, {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x}, z};
}
void take_axes(WorldEntity& e, const Axes& m) {
    e.facing = m[2];
    if (m[1].y > 0.99999f) e.up.reset();
    else e.up = m[1];
}
// 0x5BD4D0: the matrix that turns by `angle` about `axis`.
Axes turned_about(const ScriptVector3& axis, float angle) {
    const auto [x, y, z] = scaled(axis, {0, 1, 0});
    const float c = std::cos(angle), s = std::sin(angle), k = 1.0f - c;
    return {{{x * x * k + c, x * y * k - z * s, x * z * k + y * s},
             {x * y * k + z * s, y * y * k + c, y * z * k - x * s},
             {x * z * k - y * s, y * z * k + x * s, z * z * k + c}}};
}
}  // namespace

// wait_rotate 0x683380: R * the entity's own matrix (0x415A30), so it turns
// about its own axes and stays where it is.
void MissionWorld::rotate_entity(WorldEntity& e, const ScriptVector3& axis, float angle) {
    const auto by = turned_about(axis, angle);
    if (e.parent_offset) {
        e.parent_turn = product(by, e.parent_turn.value_or(Axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}));
        place_child(e);
    } else take_axes(e, product(by, axes_of(e)));
    if (e.handle == kHero) hero_turn_ = e.facing;
    carry_children(e.handle);
}

void MissionWorld::place_child(WorldEntity& e) {
    const auto* parent = entity(e.parent);
    if (!parent || !e.parent_offset) return;
    const auto at = position_of(e.parent);
    const auto offset = *e.parent_offset;
    if (parent->kind == WorldEntity::Kind::Member && bone_place_)
        if (const auto bone = bone_place_(parent->parent, parent->member); bone && bone->axes) {
            const auto& [bx, by, bz] = *bone->axes;
            // Somebody's own place is his root: the feet, `position`, are below.
            e.position = {at.x + bx.x * offset.x + by.x * offset.y + bz.x * offset.z,
                          at.y + bx.y * offset.x + by.y * offset.y + bz.y * offset.z - e.root_height,
                          at.z + bx.z * offset.x + by.z * offset.y + bz.z * offset.z};
            const Axes bone_axes{bx, by, bz};
            take_axes(e, e.parent_turn ? product(*e.parent_turn, bone_axes) : bone_axes);
            return;
        }
    const auto& f = parent->facing;
    const float length = std::sqrt(f.x * f.x + f.z * f.z);
    const float x = length > 1e-4f ? f.x / length : 0.0f, z = length > 1e-4f ? f.z / length : 1.0f;
    e.position = {at.x + z * offset.x + x * offset.z, at.y + parent->root_height + offset.y, at.z - x * offset.x + z * offset.z};
    if (e.parent_turn) take_axes(e, product(*e.parent_turn, Axes{{{z, 0, -x}, {0, 1, 0}, {x, 0, z}}}));
}

void MissionWorld::carry_children(EntityHandle parent, int depth) {
    if (depth > 4) return;  // INFERENCE: no script nests deeper; a cycle ends here
    for (auto& [handle, e] : entities_) {
        if (e.parent != parent || handle == parent) continue;
        if (e.kind == WorldEntity::Kind::Member) carry_children(handle, depth + 1);
        else if (e.parent_offset) {
            place_child(e);
            carry_children(handle, depth + 1);
        }
    }
}

void MissionWorld::destroy_entity(const NativeCaller&, EntityHandle handle) {
    if (handle == kHero || !entities_.count(handle)) return;
    entities_.erase(handle);
    polytubes_.erase(handle);
    for (auto it = trackers_.begin(); it != trackers_.end();)
        it = it->second.entity == handle ? trackers_.erase(it) : std::next(it);
    callbacks_.erase(std::remove_if(callbacks_.begin(), callbacks_.end(),
                                    [handle](const ScriptCallback& c) { return c.source == handle; }),
                     callbacks_.end());
    if (boss_ == handle) {
        boss_ = 0;
        boss_icon_ = -1;
    }
    if (third_ == handle) third_ = 0;
}

EntityHandle MissionWorld::chase_camera() {
    if (!chase_camera_ || !entity(chase_camera_)) {
        chase_camera_ = new_entity(WorldEntity::Kind::Created);
        auto& e = entities_.at(chase_camera_);
        e.type_name = "camera";
        e.position = position_of(kHero);
        e.facing = entities_.at(kHero).facing;
    }
    return chase_camera_;
}
void MissionWorld::set_chase_camera(const ScriptVector3& position, const ScriptVector3& facing) {
    auto* e = chase_camera_ ? entity(chase_camera_) : nullptr;
    if (!e) return;  // no script asked for it
    e->position = position;
    e->facing = facing;
}

std::uint32_t MissionWorld::create_cut_scene(const NativeCaller&, const std::string& script_name,
                                             std::uint32_t resource_name_hash) {
    cut_by_value_[resource_name_hash] = cut_scene_resource_name(script_name);
    return resource_name_hash;
}

void MissionWorld::play_cut_scene(std::uint32_t cut_scene, const std::optional<std::uint32_t>&) {
    if (!cut_scene) return;
    ++cuts_started_;
    const auto found = cut_by_value_.find(cut_scene);
    cut_names_.push_back(found == cut_by_value_.end() ? std::string{} : found->second);
    cut_playing_ = true;
}

std::int32_t MissionWorld::crt_rand() {  // MSVC rand(): seed*214013+2531011, bits 16..30
    rand_seed_ = rand_seed_ * 214013u + 2531011u;
    return static_cast<std::int32_t>((rand_seed_ >> 16) & 0x7FFFu);
}

EntityHandle MissionWorld::find_entity_by_name(std::uint32_t name_hash) {
    for (const auto& [handle, e] : entities_)
        if (e.name_hash && e.name_hash == name_hash) return handle;
    const auto of_map = map_triggers_.find(name_hash);
    if (of_map == map_triggers_.end()) return 0;
    const auto handle = new_entity(WorldEntity::Kind::Trigger);
    auto& t = entities_.at(handle);
    t.name = of_map->second->name;
    t.name_hash = name_hash;
    t.volume = of_map->second;
    t.position = {t.volume->position[0], t.volume->position[1], t.volume->position[2]};
    return handle;
}

EntityHandle MissionWorld::find_named(const std::string& name) {
    const auto hash = script_string_hash(name);
    if (const auto handle = find_entity_by_name(hash)) return handle;
    const auto place = map_place ? map_place(name) : std::nullopt;
    if (!place) return 0;
    const auto handle = map_entity(hash, place->position, place->facing);
    auto& e = entities_.at(handle);
    e.name = name;
    e.visible = place->visible;
    e.map_up = place->up;
    e.members = place->members;
    if (place->hit_points > 0) {
        e.ifc[script_string_hash(std::string("HIT_POINTS"))] = place->hit_points;
        e.ifc[script_string_hash(std::string("MAX_HIT_POINTS"))] = place->hit_points;
    }
    return handle;
}

void MissionWorld::set_map_triggers(const std::vector<format::MapTrigger>& triggers) {
    for (const auto& t : triggers) map_triggers_[script_string_hash(t.name)] = std::make_shared<const format::MapTrigger>(t);
}

bool MissionWorld::trigger_holds(EntityHandle trigger, const ScriptVector3& point) const {
    const auto* t = entity(trigger);
    if (!t) return false;
    if (t->volume) return t->volume->contains({point.x, point.y, point.z});
    const auto at = position_of(trigger);
    const float dx = point.x - at.x, dy = point.y - at.y, dz = point.z - at.z;
    return dx * dx + dy * dy + dz * dz < t->trigger_radius * t->trigger_radius;
}

EntityHandle MissionWorld::member_of(EntityHandle parent, const std::string& member_name) {
    if (!entity(parent)) return 0;
    const auto name = lower(member_name);
    for (const auto& [h, m] : entities_)
        if (m.kind == WorldEntity::Kind::Member && m.parent == parent && m.member == name) return h;
    const auto member = new_entity(WorldEntity::Kind::Member);
    auto& m = entities_.at(member);
    m.parent = parent;
    m.member = name;
    const auto& known = entities_.at(parent).members;
    if (const auto place = known.find(script_string_hash(name)); place != known.end()) m.member_place = place->second;
    return member;
}

// ---- events -----------------------------------------------------------------

void MissionWorld::create_event_callback(const chuck::EventCallbackRequest& request) {
    ScriptCallback c;
    c.id = next_callback_++;
    c.signal = request.signal;
    c.source = request.signal_source;
    c.instance = request.target_instance;
    c.function = request.function;
    c.once = request.flag;
    if (vm_ && request.parameter_bytes) {
        c.parameters.resize(request.parameter_bytes);
        for (std::uint32_t i = 0; i + 4 <= request.parameter_bytes; i += 4) {
            std::uint32_t cell = 0;
            vm_->memory().read_u32(request.parameters + i, cell);
            std::memcpy(c.parameters.data() + i, &cell, 4);
        }
    }
    callbacks_.push_back(std::move(c));
}

bool MissionWorld::thread_alive(chuck::Address instance, std::uint32_t thread) const {
    if (!vm_ || !thread) return false;
    const auto* in = vm_->instance_at(instance);
    if (!in) return false;
    for (const auto& t : in->threads)
        if (t->id == thread) return true;
    return false;
}

void MissionWorld::dispatch(std::uint32_t signal, EntityHandle source) {
    raised_.emplace_back(signal, source);
    if (signal == retail_signal_hash("MISSION_END") && end_ == End::None) end_ = End::Success;
    if (signal == retail_signal_hash("MISSION_END_FAIL") && end_ == End::None) end_ = End::Failure;
    if (!vm_) return;
    // 0x4D4090: in list order; a callback added while dispatching (a fired
    // thread registers another) is not visited in this pass (INFERENCE: the
    // retail list walk stops at the end node read at entry for appended
    // nodes only when the new node lands after it; the copy below keeps the
    // pass to the callbacks that existed when the signal was raised).
    std::vector<std::uint32_t> ids;
    for (const auto& c : callbacks_)
        if (c.signal == signal && c.source == source) ids.push_back(c.id);
    for (const auto id : ids) {
        auto it = std::find_if(callbacks_.begin(), callbacks_.end(), [id](const ScriptCallback& c) { return c.id == id; });
        if (it == callbacks_.end()) continue;
        // 0x4C0390: a persistent callback whose thread still runs is marked
        // dead (+0xC) and is skipped.
        if (!it->once && thread_alive(it->instance, it->running_thread)) continue;
        auto* instance = vm_->instance_at(it->instance);
        if (!instance) continue;
        auto* thread = vm_->add_thread(*instance, it->function);  // 0x5AAD00 / 0x5AAD50
        for (std::size_t i = 0; i + 4 <= it->parameters.size(); i += 4) {
            std::uint32_t cell;
            std::memcpy(&cell, it->parameters.data() + i, 4);
            vm_->memory().write_u32(thread->sp + static_cast<std::uint32_t>(i), cell);
        }
        thread->sp += static_cast<std::uint32_t>(it->parameters.size());
        if (it->once) {
            callbacks_.erase(it);  // 0x4D40C3
        } else {
            it->running_thread = thread->id;
        }
    }
}

void MissionWorld::raise_event(chuck::Thread&, std::uint32_t signal, chuck::ArgType, chuck::Address target) {
    dispatch(signal, target);
}

void MissionWorld::raise_all_event(chuck::Thread&, std::uint32_t signal) {
    // 0x4DB9B0: every recipient of the signal (INFERENCE: the global entry
    // and each entity entry that holds callbacks for it).
    std::set<EntityHandle> sources;
    for (const auto& c : callbacks_)
        if (c.signal == signal) sources.insert(c.source);
    if (sources.empty()) sources.insert(0);
    for (const auto source : sources) dispatch(signal, source);
}

void MissionWorld::raise(const std::string& signal, EntityHandle source) { dispatch(retail_signal_hash(signal), source); }

void MissionWorld::raise_signal(std::uint32_t signal, EntityHandle source) {
    if (signal) dispatch(signal, source);
}

void MissionWorld::say(EntityHandle speaker, GabKind kind, const std::string& name, int mode, int priority) {
    auto& box = voices_[speaker];
    box.queue.push_back({retail_hash(name), static_cast<GabMode>(std::clamp(mode, 0, 2)),
                         static_cast<GabPriority>(std::clamp(priority, 0, 2)), kind, name});
    run_voice(speaker, box);
}
// 0x6CFD90: somebody else of a team he respects is speaking.
bool MissionWorld::holds_his_tongue(EntityHandle speaker) const {
    const auto* self = entity(speaker);
    if (!self || !self->respects) return false;
    for (const auto& [other, box] : voices_) {
        const auto* e = other == speaker || box.remaining <= 0 ? nullptr : entity(other);
        if (e && e->team >= 0 && (self->respects >> e->team & 1u)) return true;
    }
    return false;
}
void MissionWorld::run_voice(EntityHandle speaker, VoiceBox& box) {
    box.hushed = holds_his_tongue(speaker);
    const auto turn = GabManager::next(box);
    if (!turn) return;
    const auto& line = turn->request;
    if (line.kind == GabKind::file) {
        sounds_.push_back({line.text, speaker, true});  // it takes the place of his last line
        GabManager::started(box, voice_length_ ? voice_length_(line.text) : 0.0f);
        return;
    }
    const float length = line_speaker_ ? line_speaker_(speaker, line) : 0.0f;
    if (length <= 0 && turn->interrupts) sounds_.push_back({std::string{}, speaker, true, true});
    GabManager::started(box, length);
}
void MissionWorld::hush(EntityHandle speaker) {
    sounds_.push_back({std::string{}, speaker, true, true});
    voices_.erase(speaker);
}
bool MissionWorld::talking(EntityHandle speaker) const {
    const auto box = voices_.find(speaker);
    return box != voices_.end() && box->second.remaining > 0;
}
int MissionWorld::remove_civilian_slot(int slot) {
    if (!civilian_zones_.at(slot)) return -1;
    civilian_zones_.remove(slot);
    return slot;
}

void MissionWorld::damage(EntityHandle handle, float amount, EntityHandle attacker) {
    auto* e = entity(handle);
    if (!e) return;
    if (attacker) e->last_attacker = attacker;
    auto& hp = e->ifc[script_string_hash(std::string("HIT_POINTS"))];
    const bool alive = hp > 0.0f;
    if (!e->invulnerable) hp = std::max(0.0f, hp - amount);
    // The hero's own hit points are the host's: apply_damage (0x666E20) is
    // 0x4FDBD0 with type 1, no attacker and no reaction category.
    if (handle == kHero && !attacker) blows_.push_back({handle, amount, {}, {}});
    // 0x4FE0EA -> 0x4FD5B0: the blow that takes the last hit point.
    const bool dies = alive && hp <= 0.0f;
    raise("entity::DAMAGED", handle);
    if (dies) raise("entity::DESTROYED", handle);
}

void MissionWorld::damage_object(EntityHandle handle, float amount) {
    if (const auto* e = entity(handle); e && e->type_name == "map") object_damage_.push_back({e->name_hash, amount});
}

void MissionWorld::subdue(EntityHandle handle, EntityHandle attacker) {
    auto* e = entity(handle);
    if (!e) return;
    if (attacker) e->last_attacker = attacker;
    auto& hp = e->ifc[script_string_hash(std::string("HIT_POINTS"))];
    if (std::exchange(hp, 0.0f) > 0.0f) raise("entity::DESTROYED", handle);
    raise("entity::SUBDUED", handle);
}

void MissionWorld::close_dialog(int choice) {
    if (dialog_) dialog_choice_ = choice;
}

void MissionWorld::step_shapes(float seconds) {
    for (auto& [handle, look] : polytubes_)
        if (auto* points = vm_ && !look.anims.empty() ? polytube_points(*vm_, handle) : nullptr)
            polytube::advance(look, *points, seconds, [this] { return crt_rand(); });
    for (auto& [handle, e] : entities_)  // the hosts move the parents
        if (e.parent_offset && e.kind == WorldEntity::Kind::Created) place_child(e);
    step_bodies(seconds);
    for (const auto& [handle, look] : polytubes_) {  // the tethers follow their entities
        auto* points = vm_ && look.tether ? polytube_points(*vm_, handle) : nullptr;
        if (!points || !entity(look.tether->from) || !entity(look.tether->to)) continue;
        const auto from = root_of(look.tether->from), to = root_of(look.tether->to);
        polytube::hang(*points, {from.x, from.y, from.z}, {to.x, to.y, to.z}, look.tether->length);
    }
}

void MissionWorld::step(float seconds) {
    clock_ += static_cast<double>(seconds);
    // 0x6D1530, per frame. UNKNOWN: which dead actors it hushes (+0x50).
    for (auto it = voices_.begin(); it != voices_.end();) {
        auto& [speaker, box] = *it;
        box.remaining = std::max(0.0f, box.remaining - seconds);
        run_voice(speaker, box);
        it = box.remaining > 0 || !box.queue.empty() ? std::next(it) : voices_.erase(it);
    }
    timer_.step(seconds);
    chase_meter_.step(seconds);
    step_shapes(seconds);
    for (int i = 0; i < static_cast<int>(peds::Zones::kSlots); ++i) {
        const auto* zone = civilian_zones_.at(i);
        if (!zone || !zone->owner) continue;
        const auto who = static_cast<EntityHandle>(zone->owner);
        if (!entity(who)) {
            civilian_zones_.remove(i);
            continue;
        }
        const auto at = position_of(who);
        civilian_zones_.move_owner(who, {at.x, at.y, at.z});
    }
    // 0x53C470, once per trigger and frame. The candidates are the hero and, with
    // set_use_any_char, the script's characters (INFERENCE: the actors under the
    // characters directory); the dead do not count (no script calls set_sees_dead_people).
    // A plain trigger tells when the first one is in and when nobody is left; one
    // with set_multiple_entrance tells of each, one a frame.
    std::vector<std::pair<EntityHandle, bool>> people{{kHero, true}};
    const auto life = script_string_hash(std::string("HIT_POINTS"));
    for (const auto& [who, e] : entities_) {
        if (e.kind != WorldEntity::Kind::Created || lower(e.type_name).rfind("characters\\", 0) != 0) continue;
        const auto left = e.ifc.find(life);
        people.emplace_back(who, left == e.ifc.end() || left->second > 0.0f);
    }
    std::vector<std::pair<const char*, EntityHandle>> events;
    for (auto& [handle, t] : entities_) {
        if (t.kind != WorldEntity::Kind::Trigger || !t.active) continue;
        bool enters = false, leaves = false;
        for (std::size_t i = 0; i < (t.any_character ? people.size() : 1) && !enters && !leaves; ++i) {
            const auto [who, alive] = people[i];
            auto at = position_of(who);
            if (who != kHero) at.y += entities_.at(who).root_height;
            const bool in = alive && trigger_holds(handle, at);
            if (who == kHero) t.hero_inside = in;
            const bool known = t.one_by_one && t.inside.count(who) != 0;
            if (in == known) continue;
            (in ? enters : leaves) = in || t.one_by_one;
            if (enters || leaves) t.entered_last = who;
        }
        if (t.one_by_one) {
            if (enters) t.inside.insert(t.entered_last);
            if (leaves) t.inside.erase(t.entered_last);
            if (enters || leaves) events.emplace_back(enters ? "trigger::ENTER" : "trigger::LEAVE", handle);
        } else if (enters != std::exchange(t.occupied, enters)) {
            events.emplace_back(enters ? "trigger::ENTER" : "trigger::LEAVE", handle);
        }
    }
    for (const auto& [signal, handle] : events) raise(signal, handle);
}

// ---- engine natives ---------------------------------------------------------

bool MissionWorld::library_call(const NativeCaller& caller, const LibraryCall& call, std::vector<std::uint32_t>& results) {
    const std::string sig = call.signature;
    const auto self = call.args.empty() ? EntityHandle{0} : call.args[0];
    const auto is = [&sig](const char* s) { return sig == s; };
    // Timed natives (first_entry_yields): the binding already yielded on the
    // first entry; each recall adds the frame time until `seconds` passed.
    const auto timed = [&](float seconds) {
        const auto key = std::make_pair(call.address, self);
        if (!call.recall) {
            waits_[key] = 0.0f;
            return false;
        }
        auto& elapsed = waits_[key];
        elapsed += vm_ ? vm_->time_inc() : 0.0f;
        if (elapsed < seconds) return false;
        waits_.erase(key);
        return true;
    };

    // -- global (class 0)
    if (call.library_class == 0) {
        if (is("get_current_view_cam_z_facing()")) {
            // 0x6628D0: the view camera's z axis. INFERENCE: without a
            // camera, the hero's facing.
            put_vec(results, entities_.at(kHero).facing);
            return true;
        }
        if (is("get_current_view_cam_pos()")) {
            // 0x662930: the current view camera's position (camera +0x14,
            // +0x30). INFERENCE: a world without a camera answers with the
            // hero's position; the viewer's host answers with its camera.
            put_vec(results, position_of(kHero));
            return true;
        }
        if (is("malor(vector3d,num)")) {  // 0x664180: place the hero
            const auto p = vec(call, 0);
            entities_.at(kHero).position = p;
            hero_teleport_ = p;
            return true;
        }
        if (is("angle_between(vector3d,vector3d)")) {
            // 0x672070 -> 0x5E1E90: acos(a.b / (|a||b|)) (0x48A630); 0 when
            // either vector is zero or the cosine is above 1.0.
            const auto a = vec(call, 0), b = vec(call, 3);
            const float lengths = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z) * std::sqrt(b.x * b.x + b.y * b.y + b.z * b.z);
            float angle = 0.0f;
            if (lengths != 0.0f) {
                const float c = (a.x * b.x + a.y * b.y + a.z * b.z) / lengths;
                if (!(c > 1.0f)) angle = std::acos(std::max(-1.0f, c));  // INFERENCE: 0x48A630 clamps below -1
            }
            put_num(results, angle);
            return true;
        }
        if (is("cos(num)")) {  // 0x663F20: fcos
            put_num(results, std::cos(num(call, 0)));
            return true;
        }
        if (is("shut_up_all_ai_voice_boxes()")) {  // 0x66EC10 -> 0x6CD9C0
            while (!voices_.empty()) hush(voices_.begin()->first);
            return true;
        }
        if (is("spiderman_is_on_ground()")) {
            put_num(results, hero_on_ground_ ? 1.0f : 0.0f);
            return true;
        }
        if (is("create_polytube(str)")) {
            // 0x6805E0: a new polytube named by the string; its handle.
            const auto tube = create_entity(caller, "polytube", call.strings.empty() ? std::nullopt : call.strings[0]);
            if (vm_) add_polytube(*vm_, tube);
            if (!results.empty()) results[0] = tube;
            return true;
        }
        if (is("create_threat_assessment_meter()")) {
            // 0x678030: a new meter from the HUD (0x619A50); its handle, -1 past the fourth.
            const auto id = threat_meters_.size() < hud::kThreatMeterSlots ? next_list_++ : 0xFFFFFFFFu;
            if (id != 0xFFFFFFFFu) threat_meters_[id] = {};
            if (!results.empty()) results[0] = id;
            return true;
        }
        if (is("destroy_threat_assessment_meter(tam)")) {  // 0x678060 -> 0x60C7A0
            threat_meters_.erase(call.args.empty() ? 0u : call.args[0]);
            return true;
        }
        if (is("distance3d(vector3d,vector3d)")) {
            const auto a = vec(call, 0), b = vec(call, 3);
            const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
            put_num(results, std::sqrt(dx * dx + dy * dy + dz * dz));
            return true;
        }
        if (is("create_trigger(vector3d,num)") || is("create_trigger(str,vector3d,num)") ||
            is("create_trigger(entity,num)")) {
            const auto handle = new_entity(WorldEntity::Kind::Trigger);
            auto& t = entities_.at(handle);
            t.owner = caller.executable;
            if (is("create_trigger(entity,num)")) {
                t.trigger_follows = call.args.empty() ? 0 : call.args[0];
                t.trigger_radius = num(call, 1);
            } else if (is("create_trigger(vector3d,num)")) {
                t.position = vec(call, 0);
                t.trigger_radius = num(call, 3);
            } else {
                t.name = str(call, 0);
                t.name_hash = script_string_hash(t.name);
                t.position = vec(call, 1);
                t.trigger_radius = num(call, 4);
            }
            // The first step decides inside/outside; a hero already inside
            // gets ENTER then (INFERENCE).
            if (!results.empty()) results[0] = handle;
            return true;
        }
        if (is("find_entity(str)") || is("find_trigger(str)")) {
            if (!results.empty()) results[0] = find_named(str(call, 0));
            return true;
        }
        if (is("get_mission_marker(num)")) {  // 0x682F10
            const auto index = retail_ftol(num(call, 0));
            if (index < 0 || static_cast<std::size_t>(index) >= mission_markers_.size()) {
                ++unmodelled_[sig];  // retail reads past its list
                return true;
            }
            const auto& at = mission_markers_[static_cast<std::size_t>(index)];
            put_vec(results, {at[0], at[1], at[2]});
            return true;
        }
        if (is("get_platform()")) {  // 0x661F20: the PC is 1
            put_num(results, 1.0f);
            return true;
        }
        if (is("pre_roll_all_pfx(num)")) {  // 0x4D14A0: every effect there is
            for (auto& [other, effect] : entities_)
                if (effect.type_name.rfind("effects", 0) == 0) effect.pre_roll += std::max(0.0f, num(call, 0));
            return true;
        }
        if (is("entity_exists(str)")) {
            put_num(results, find_named(str(call, 0)) ? 1.0f : 0.0f);
            return true;
        }
        if (is("is_point_under_water(vector3d)")) {  // 0x664540 -> 0x52FFE0; the sea level of world/open_city
            const auto point = vec(call, 0);
            put_num(results, (under_water ? under_water(point) : point.y < -3.0f) ? 1.0f : 0.0f);
            return true;
        }
        if (is("create_entity_tracker(entity)")) {  // 0x677650
            // 0x641500: an entity that has a tracker gets that one back.
            for (const auto& [id, existing] : trackers_)
                if (existing.entity == self) {
                    if (!results.empty()) results[0] = id;
                    return true;
                }
            WorldTracker t;
            t.id = next_tracker_++;
            t.entity = self;
            trackers_[t.id] = t;
            if (!results.empty()) results[0] = t.id;
            return true;
        }
        if (is("entity_has_entity_tracker(entity)") || is("entity_get_entity_tracker(entity)")) {
            std::uint32_t found = 0;
            for (const auto& [id, t] : trackers_)
                if (t.entity == self) found = id;
            if (is("entity_has_entity_tracker(entity)")) put_num(results, found ? 1.0f : 0.0f);
            else if (!results.empty()) results[0] = found;
            return true;
        }
        if (is("is_mission_active()")) {  // 0x676F20 -> mission_manager+0x40
            put_num(results, end_ == End::None ? 1.0f : 0.0f);
            return true;
        }
        if (is("timer_widget_start()") || is("timer_widget_stop()")) {
            is("timer_widget_start()") ? timer_.start() : timer_.stop();
            return true;
        }
        if (is("timer_widget_turn_on()") || is("timer_widget_turn_off()")) {
            const bool on = is("timer_widget_turn_on()");
            if (timer_.turn(on)) {
                WorldSound sound;
                sound.name = on ? TimerWidget::kStartSound : TimerWidget::kStopSound;
                sounds_.push_back(std::move(sound));
            }
            return true;
        }
        if (is("distance_chase_widget_turn_on(num,num)") || is("distance_chase_widget_turn_off()")) {
            // 0x672980 / 0x6729D0.
            const bool on = is("distance_chase_widget_turn_on(num,num)");
            if (on ? chase_meter_.turn_on(static_cast<int>(num(call, 0)), static_cast<int>(num(call, 1)))
                   : chase_meter_.turn_off()) {
                WorldSound sound;
                sound.name = on ? ChaseMeter::kOpenSound : ChaseMeter::kCloseSound;
                sounds_.push_back(std::move(sound));
            }
            return true;
        }
        if (is("distance_chase_widget_set_pos(num)")) {  // 0x6729F0
            chase_meter_.set_pos(num(call, 0));
            return true;
        }
        if (is("timer_widget_set_count_up(num)")) {
            timer_.set_count_up(num(call, 0) != 0.0f);
            return true;
        }
        if (is("timer_widget_get_time()")) {
            put_num(results, timer_.time());
            return true;
        }
        if (is("get_time_inc()")) {
            put_num(results, vm_ ? vm_->time_inc() : 0.0f);
            return true;
        }
        if (is("set_mission_text(num,...)")) {
            mission_text_ = call.args.empty() ? std::nullopt : std::optional<int>(retail_ftol(num(call, 0)));
            return true;
        }
        if (is("turn_off_mission_text()")) {
            mission_text_.reset();
            return true;
        }
        if (is("set_mission_text_box_flavor(num)")) {
            mission_text_flavor_ = num(call, 0);
            return true;
        }
        if (is("set_dialog_box_flavor(num)")) {
            dialog_flavor_ = num(call, 0);
            return true;
        }
        if (is("bring_up_dialog_box_title(num,num,num,...)")) {
            if (!call.recall) {
                WorldDialog d;
                for (const auto a : call.args) d.args.push_back(f32(a));
                d.flavor = dialog_flavor_;
                dialog_ = std::move(d);
                dialog_choice_.reset();
                return false;
            }
            if (auto_close_dialogs_ && !dialog_choice_) dialog_choice_ = 2;
            // 0x673418: with no box up any longer every script that waited goes
            // on, two of them when one box came over the other.
            if (dialog_ && !dialog_choice_) return false;
            if (dialog_choice_) dialog_answered_ = *dialog_choice_;
            put_num(results, static_cast<float>(dialog_answered_));
            dialog_.reset();
            dialog_choice_.reset();
            return true;
        }
        if (is("add_civilian_info_entity(entity,num,num,num)")) {
            // 0x6810F0 -> 0x6CBE40: a zone (type, radius, weight) that follows
            // the entity; the slot is pushed, -1 when he has that type already
            // (0x6CC062) or the 0x4B slots are full.
            float slot = -1.0f;
            if (entity(self)) {
                const auto at = position_of(self);
                slot = static_cast<float>(civilian_zones_.add({{at.x, at.y, at.z}, retail_ftol(num(call, 1)), num(call, 3), num(call, 2), self}));
            }
            put_num(results, slot);
            return true;
        }
        if (is("spiderman_is_crawling()")) {  // 0x679160: the same +0x3C as spiderman_is_on_wall
            put_num(results, locomotion_.on_wall ? 1.0f : 0.0f);
            return true;
        }
        if (is("add_civilian_info(vector3d,num,num,num)")) {  // 0x680FE0: the same, on a fixed point
            put_num(results, static_cast<float>(civilian_zones_.add({{num(call, 0), num(call, 1), num(call, 2)}, retail_ftol(num(call, 3)),
                                                                     num(call, 5), num(call, 4), 0})));
            return true;
        }
        if (is("enable_traffic(num)")) {
            traffic_ = num(call, 0) != 0.0f;
            return true;
        }
        if (is("add_glass_house(str)")) {
            add_glass_house(str(call, 0), 0);
            return true;
        }
        if (is("remove_glass_house(str)")) {
            glass_houses_.remove(lower(cut_scene_resource_name(str(call, 0))));
            return true;
        }
        // 0x682B80 loads the pack in the memory of a free district slot (or
        // the slot it already took) instead of the mission stack; the script
        // sees no other difference. VERIFIED.
        if (is("push_pack(str)") || is("push_pack_into_district_slot(str)")) {
            packs_.insert(lower(str(call, 0)));
            return true;
        }
        if (is("pop_pack(str)")) {
            // 0x56BFA0: what is left of the entities a pack brought is destroyed
            // as it unloads (S10 leaves its first van to that).
            const auto name = lower(str(call, 0));
            packs_.erase(name);
            std::vector<EntityHandle> gone;
            for (const auto& [handle, e] : entities_)
                if (e.kind == WorldEntity::Kind::Created && e.from_pack == name) gone.push_back(handle);
            for (const auto handle : gone) {
                std::printf("SCRIPT_PACK_TOOK pack=%s entity=%u type=%s\n", name.c_str(), static_cast<unsigned>(handle), entities_.at(handle).type_name.c_str());
                destroy_entity({}, handle);
            }
            return true;
        }
        // N01: is_pack_pushed(str) 0x676190 answers the pack's pushed flag, so a
        // script-driven world answers from the packs the script pushed. S04's
        // checkpoint_phase_one pushes s04_rhino_phase1 only when it is not
        // pushed (@37E0); the resident answer "1" kept Rhino's pack out.
        if (is("is_pack_pushed(str)")) {
            put_num(results, packs_.count(lower(str(call, 0))) ? 1.0f : 0.0f);
            return true;
        }
        if (is("swap_hero_costume(str)")) {
            costume_ = str(call, 0);
            return true;
        }
        if (is("vibrate_controller(num,num)")) {  // 0x67A510
            rumbles_.push_back({num(call, 0), num(call, 1), false});
            return true;
        }
        if (is("stop_vibration()")) {  // 0x67A590
            rumbles_.push_back({0, 0, true});
            return true;
        }
        if (is("turn_on_boss_health(num,entity)")) {
            boss_ = call.args.size() > 1 ? call.args[1] : 0;
            boss_icon_ = boss_ ? retail_ftol(num(call, 0)) : -1;
            return true;
        }
        if (is("turn_on_hero_health(num,entity)")) {
            hero_health_type_ = retail_ftol(num(call, 0));
            return true;
        }
        if (is("turn_on_third_party_health(num,entity)")) {
            // 0x641BCB: a number without a panel leaves the bar as it was.
            const int icon = retail_ftol(num(call, 0));
            if (icon >= 0 && icon < static_cast<int>(kThirdPartyPanels.size())) {
                third_icon_ = icon;
                third_ = call.args.size() > 1 ? call.args[1] : 0;
            }
            return true;
        }
        if (is("turn_off_boss_health()")) {
            boss_ = 0;
            boss_icon_ = -1;
            return true;
        }
        if (is("create_sound_inst(str)") || is("create_stompable_music_sound_inst(str)")) {
            const auto id = next_sound_++;
            sound_names_[id] = str(call, 0);
            if (is("create_stompable_music_sound_inst(str)")) music_sounds_.insert(id);
            if (!results.empty()) results[0] = id;
            return true;
        }
        if (is("chase_cam()")) {  // 0x67BBD0
            if (!results.empty()) results[0] = chase_camera();
            return true;
        }
        if (resident_world_library_call(call, results)) return true;
    }

    // -- polytube (class 23), `this` first: world/polytube.h holds the rules
    if (call.library_class == 23) {
        if (!entity(self)) return true;
        const auto tube = polytubes_.find(self);  // another entity does not resolve (0x602260)
        if (tube != polytubes_.end() && !polytube::call(tube->second, vm_ ? polytube_points(*vm_, self) : nullptr, call))
            ++unmodelled_[sig];
        return true;
    }

    // -- entity (class 7), `this` first
    if (call.library_class == 7) {
        if (is("physical_ifc_is_biped_physics_running()")) {  // 0x66C990
            const auto* body = entity(self);
            put_num(results, body && body->biped_physics ? 1.0f : 0.0f);
            return true;
        }
        auto* e = entity(self);
        if (is("is_valid()")) {  // 0x66E1C0: the handle resolves (0x601580)
            put_num(results, e ? 1.0f : 0.0f);
            return true;
        }
        if (is("get_abs_position()") || is("get_rel_position()")) {
            put_vec(results, root_of(self));
            return true;
        }
        if (is("get_facing()")) {
            put_vec(results, e ? e->facing : ScriptVector3{});
            return true;
        }
        if (is("get_render_color()")) {
            // 0x66BE20: the entity's color bytes (b2,b1,b0) / 255, white for
            // a stale handle. INFERENCE: the float set_render_color stored
            // is returned without the 8-bit round trip.
            put_vec(results, e ? e->render_color : ScriptVector3{1.0f, 1.0f, 1.0f});
            return true;
        }
        if (is("ai_say_sound_group(str,num,num)") || is("ai_wait_say_sound_group(str,num,num)")) {
            // 0x66D8F0 / 0x66DA20: one line of a group of its sounds. The
            // result is 1.0 when it speaks after the call; the wait form
            // stays until it is quiet (0x6B9070).
            const bool wait = is("ai_wait_say_sound_group(str,num,num)");
            if (!e) {
                put_num(results, 0.0f);
                return true;
            }
            if (!call.recall) {
                say(self, GabKind::sound, str(call, 1), retail_ftol(num(call, 2)), retail_ftol(num(call, 3)));
                if (wait && line_speaker_) return false;
            } else if (talking(self)) {
                return false;
            }
            put_num(results, wait || talking(self) ? 1.0f : 0.0f);
            return true;
        }
        if (is("get_ifc_vec(str)")) {
            // 0x67D5B0: the named vector of the entity's interfaces. INFERENCE:
            // an unset name reads as zero.
            ScriptVector3 v{};
            if (e)
                if (const auto found = e->ifc_vec.find(script_string_hash(str(call, 1))); found != e->ifc_vec.end())
                    v = found->second;
            put_vec(results, v);
            return true;
        }
        if (is("physical_ifc_is_prop_physics_running()")) {
            put_num(results, e && e->prop_physics ? 1.0f : 0.0f);
            return true;
        }
        if (!e) return true;  // stale handle: retail resolves to null and does nothing
        if (is("physical_ifc_start_prop_physics(vector3d,num)")) {  // 0x681800; the number is its priority among the ten that move
            e->prop_launch = vec(call, 1);
            e->prop_physics = true;
            return true;
        }
        if (is("set_ifc_vec(str,vector3d)")) {
            e->ifc_vec[script_string_hash(str(call, 1))] = vec(call, 2);
            return true;
        }
        // 0x666B70 also fills the opacity (+0x2E = 0xFF) instead of fading in.
        if (is("set_visible(num)") || is("set_visible_and_disable_fading(num)")) {
            e->visible = num(call, 1) != 0.0f;
            if (e->visible) ++e->shown;
        }
        else if (is("is_visible()")) put_num(results, e->visible ? 1.0f : 0.0f);
        // Entity flag 0x4000 (0x668F10, 0x668F70, 0x66DE70): apart from visible.
        else if (is("set_ignore_limbo(num)")) e->ignores_limbo = num(call, 1) != 0.0f;
        else if (is("disable_collisions()")) e->solid = false;
        else if (is("enable_collisions()")) e->solid = true;
        else if (is("set_crawlable(num)")) e->crawlable = num(call, 1) != 0.0f;
        else if (is("enable_collisions(num)")) e->solid = num(call, 1) != 0.0f;
        else if (is("setup_tether(vector3d,num)")) {
            const auto at = vec(call, 1);
            e->tether = {{at.x, at.y, at.z}, num(call, 4)};
        }
        else if (is("set_render_color(vector3d)")) e->render_color = vec(call, 1);
        else if (is("reset_ai()")) hero_ai_reset_ |= self == kHero;
        else if (is("ifl_play()")) e->ifl_frame = -1;  // 0x6696B0 -> 0x4D0940: the frame word 0x3FFF, the clock
        else if (is("pre_roll(num)")) e->pre_roll += std::max(0.0f, num(call, 1));  // 0x66F4F0 -> 0x50A190
        else if (is("set_render_alpha(num)")) e->render_alpha = num(call, 1);
        else if (is("set_render_scale(vector3d)")) e->render_scale = vec(call, 1);
        else if (is("set_distance_clip(num)")) e->distance_clip = num(call, 1);
        else if (is("set_time_dilation(num)")) e->time_dilation = num(call, 1);
        else if (is("set_path_graph(str)")) {
            // 0x67CDC5 (filespec 0x5BBF90): sh02's come with their folder, "common\\paths\\bf_roofpath_0101".
            const auto file = str(call, 1);
            e->path_graph = file.substr(file.find_last_of("\\/") + 1);
        }
        else if (is("set_path_graph_start_node(num)")) e->path_start = retail_ftol(num(call, 1));
        else if (is("set_inode_param_float(str,str,num)"))
            e->inode_float[str(call, 1) + "/" + str(call, 2)] = num(call, 3);
        else if (is("set_inode_param_int(str,str,num)"))  // 0x67C7F0
            e->inode_float[str(call, 1) + "/" + str(call, 2)] = static_cast<float>(retail_ftol(num(call, 3)));
        else if (is("get_inode_param_int(str,str)") || is("get_inode_param_float(str,str)")) {  // 0x66A320 / 0x66A240: 0 when unset
            const auto found = e->inode_float.find(str(call, 1) + "/" + str(call, 2));
            put_num(results, found == e->inode_float.end() ? 0.0f : found->second);
        } else if (is("push_ai_base_machine(str)")) {  // 0x66AD70: 1 once pushed
            e->base_machines.push_back(str(call, 1));
            ++e->machine_changes;
            put_num(results, 1.0f);
        } else if (is("set_ai_param_float(str,num)")) {  // 0x669F40
            if (call.strings[1]) e->ai_float[*call.strings[1]] = num(call, 2);
        } else if (is("get_ai_param_float(str)")) {  // 0x669BC0
            const auto value = call.strings[1] ? chopper_param(*e, *call.strings[1]) : std::nullopt;
            if (!value) ++unmodelled_[sig];  // UNKNOWN: the entity's own BASE_AI value
            put_num(results, value.value_or(0.0f));
        } else if (is("apply_directed_damage_cat(num,vector3d,str,num)") || is("apply_explosive_damage(num,vector3d)")) {
            // 0x667190 names the reaction; 0x67B470 throws him away from the
            // point with "Enter_Prop_Physics" (0x8A4050).
            Blow blow{self, num(call, 1), {num(call, 2), num(call, 3), num(call, 4)}, "Enter_Prop_Physics"};
            if (call.args.size() > 6 && call.strings[5]) blow.category = *call.strings[5];
            else if (const auto at = position_of(self); call.args.size() <= 6)
                blow.direction = {at.x - blow.direction.x, at.y - blow.direction.y, at.z - blow.direction.z};
            blows_.push_back(blow);
        } else if (is("change_ai_base_machine(str)")) {  // 0x66AA20
            // It takes the place of the machine that runs; what it was pushed
            // over stays below (the list +0x4 is only 0x69F690's and 0x6A1300's).
            if (e->base_machines.empty()) e->base_machines.emplace_back();
            e->base_machines.back() = str(call, 1);
            ++e->machine_changes;
            put_num(results, 1.0f);
        } else if (is("pop_ai_base_machine()")) {  // 0x66AF20
            put_num(results, e->base_machines.empty() ? 0.0f : 1.0f);
            if (!e->base_machines.empty()) e->base_machines.pop_back();
            ++e->machine_changes;
        }
        else if (is("get_render_alpha()")) put_num(results, e->render_alpha);
        else if (is("wait_change_render_color(vector3d,num,num)")) {
            if (!timed(num(call, 5))) return false;
            e->render_color = vec(call, 1);
            e->render_alpha = num(call, 4);
        } else if (is("wait_change_color(vector3d,vector3d,num)")) {
            if (!timed(num(call, 7))) return false;
        } else if (is("wait_rotate(vector3d,num,num)")) {
            const auto axis = vec(call, 1);
            const float angle = num(call, 4), seconds = num(call, 5);
            const auto key = std::make_pair(call.address, self);
            if (!(seconds > 0.0f)) rotate_entity(*e, axis, angle);  // 0x6833BA: at once
            else if (!call.recall) {
                waits_[key] = 0.0f;
                return false;
            } else {
                const float before = waits_[key];
                const float after = std::min(seconds, before + (vm_ ? vm_->time_inc() : 0.0f));
                rotate_entity(*e, axis, angle * (after - before) / seconds);
                if (after < seconds) {
                    waits_[key] = after;
                    return false;
                }
                waits_.erase(key);
            }
        } else if (is("wait_translate(vector3d,num)")) {
            // 0x684120 moves the entity by the vector over the time; the
            // end state is the start plus the vector.
            if (!timed(num(call, 4))) return false;
            const auto by = vec(call, 1);
            e->position = {e->position.x + by.x, e->position.y + by.y, e->position.z + by.z};
            if (self == kHero) hero_teleport_ = e->position;
        } else if (is("teleport_to_point(vector3d)")) {
            e->position = vec(call, 1);
            // S07 @416D, 0x665E00. The new world position precedes the
            // switch to gg_phase_2 by a frame. It is not a node of the jump.
            if (e->path_graph == "s07_gg_path" && !e->base_machines.empty() && e->base_machines.back() == "gg_phase_1")
                e->path_placement = true;
            if (self == kHero) hero_teleport_ = e->position;
        } else if (is("set_abs_xz_facing(vector3d)") || is("set_xz_facing(vector3d)") || is("set_po_facing(vector3d)")) {
            e->facing = vec(call, 1);
            // VERIFIED. VENOM_TRICK_RACE @2771 (pad, field 44) and
            // @26BC (stationary helicopter, field 16) pass a world point.
            // PC 0x68314C..0x68316F subtracts the entity position in XZ.
            if (is("set_abs_xz_facing(vector3d)") && e->kind == WorldEntity::Kind::Created &&
                (e->type_name == "effects\\entities\\fx_tmvenompad" ||
                 (e->type_name == "vehicles\\entities\\vcl_sablecopter" && !e->parent &&
                  caller.executable == "VENOM_TRICK_RACE" && e->owner == caller.executable))) {
                const float dx = e->facing.x - e->position.x, dz = e->facing.z - e->position.z;
                const float norm2 = dx*dx + dz*dz;
                const float scale = norm2 > 9.99999944e-11f ? 1.0f / std::sqrt(norm2) : 1.0f;  // 0x4016DE
                e->facing = {dx * scale, 0.0f, dz * scale};
            }
            if (self == kHero) hero_turn_ = e->facing;
            carry_children(self);
        } else if (is("set_parent(entity)")) {
            if (!e->parent_offset) e->parent_turn = axes_of(*e);  // it had none: its own matrix
            e->parent = call.args.size() > 1 ? call.args[1] : 0;
            e->parent_offset.reset();
            // 0x67AF98: attached by 0x4E0E50, then 0x48C600 puts it at the zero
            // vector 0x96BB58 of its parent. NULL lets go of it where it is.
            if (e->kind == WorldEntity::Kind::Created && entity(e->parent)) {
                e->parent_offset = ScriptVector3{};
                place_child(*e);
                carry_children(self);
            } else e->parent_turn.reset();
        } else if (is("get_member(str)")) {
            const auto member = member_of(self, str(call, 1));
            if (!results.empty()) results[0] = member;
        } else if (is("physical_ifc_set_pendulum(entity,num)")) {
            e->pendulum = {call.args.size() > 1 ? call.args[1] : 0u, {}, num(call, 2)};
        } else if (is("physical_ifc_clear_pendulum()")) {
            e->pendulum.reset();
        } else if (is("set_invulnerable(num)")) e->invulnerable = num(call, 1) != 0.0f;
        else if (is("set_immobile(num)")) e->immobile = num(call, 1) != 0.0f;
        else if (is("set_velocity(vector3d)")) {  // given in the entity's own axes (0x5BD2B0)
            // UNKNOWN: the check against the thread's own +0x1E0 (0x665E8E) that can skip the hero.
            if (self == kHero) hero_velocity_ = through({num(call, 1), num(call, 2), num(call, 3)}, axes_of(*e));
        }
        else if (is("physical_ifc_stop_biped_physics()")) e->stop_ragdoll = e->biped_physics;  // 0x66CAC0
        else if (is("physical_ifc_cancel_all_velocity()")) {  // 0x66C920
            e->halt = true;
            if (self == kHero) hero_velocity_ = ScriptVector3{};
        }
        else if (is("suspend()")) e->suspended = true;
        else if (is("unsuspend()")) e->suspended = false;
        else if (is("get_ifc_num(str)")) {
            const auto found = e->ifc.find(script_string_hash(str(call, 1)));
            put_num(results, found == e->ifc.end() ? 0.0f : found->second);
        } else if (is("set_ifc_num(str,num)")) {
            set_ifc(self, str(call, 1), num(call, 2));
        } else if (is("set_ai_param_int(str,num)")) {
            e->ai_int[script_string_hash(str(call, 1))] = retail_ftol(num(call, 2));
        } else if (is("get_ai_param_int(str)")) {
            const auto found = e->ai_int.find(script_string_hash(str(call, 1)));
            put_num(results, found == e->ai_int.end() ? 0.0f : static_cast<float>(found->second));
        } else if (is("set_ai_param_hash(str,str)")) {
            // 0x66A080. "team" moves him to another ai::team (world/ai_team).
            if (call.strings[1] && call.strings[2] && *call.strings[1] == "team") {
                if (const auto team = ai_team::team_by_hash(script_string_hash(*call.strings[2])))
                    e->team = static_cast<int>(*team);
            } else {
                ++unmodelled_[sig];
            }
        } else if (is("set_inode_param_hash(str,str,str)")) {
            if (call.strings[1] && call.strings[2] && call.strings[3])
                inode_hashes_[{self,*call.strings[1] + "/" + *call.strings[2]}] = *call.strings[3];
        } else if (is("set_inode_param_entity(str,str,entity)")) {  // 0x67C890
            if (call.strings[1] && call.strings[2])
                inode_entities_[{self,*call.strings[1] + "/" + *call.strings[2]}] =
                    call.args.size() > 3 ? call.args[3] : 0;
        } else if (is("set_inode_param_vector3d(str,str,vector3d)")) {
            if (call.strings[1] && call.strings[2])
                inode_vectors_[{self,*call.strings[1] + "/" + *call.strings[2]}] = vec(call,3);
        } else if (is("ai_say_file(str,num,num)") || is("ai_wait_say_file(str,num,num)")) {
            // 0x66D1F0 / 0x66D320. The wait form polls the actor's voice box
            // (0x6B9070) and answers 1 when it spoke after the call. Without
            // voice_length, or for a line no bank holds, it completes on the
            // first recall.
            const auto line = str(call, 1);
            if (!call.recall) say(self, GabKind::file, line, retail_ftol(num(call, 2)), retail_ftol(num(call, 3)));
            if (is("ai_wait_say_file(str,num,num)")) {
                if (!call.recall || talking(self)) return false;
                put_num(results, !voice_length_ || voice_length_(line) > 0 ? 1.0f : 0.0f);
            } else if (!results.empty()) {
                put_num(results, !voice_length_ || talking(self) ? 1.0f : 0.0f);
            }
        } else {
            ++unmodelled_[sig];
        }
        return true;
    }

    // -- entity_tracker (class 12), `this` = tracker id
    if (call.library_class == 12) {
        const auto found = trackers_.find(self);
        if (found != trackers_.end()) {
            auto& t = found->second;
            if (is("set_poi_icon(num)")) {
                // 0x641120: another type rebuilds the dot, enabled again; the
                // POI flag stays.
                const float icon = num(call, 1);
                if (icon != t.poi_icon) t.mini_map_active = true;
                t.poi_icon = icon;
                if (icon == 2.0f) t.health_widget = true;  // 0x641225 -> 0x618E60(1)
            }
            // 0x677570 -> 0x618E60: only a POI of type 2 has the widget. Every
            // retail script that asks for type 2 turns it off at once.
            else if (is("set_health_widget_active(num)")) {
                if (t.poi_icon == 2.0f) t.health_widget = num(call, 1) != 0.0f;
            }
            else if (is("set_poi_active(num)")) t.poi_active = num(call, 1) != 0.0f;
            else if (is("set_mini_map_active(num)")) t.mini_map_active = num(call, 1) != 0.0f;
            else ++unmodelled_[sig];
        }
        return true;
    }

    // -- tam (class 30), `this` = the meter
    if (call.library_class == 30) {
        const auto found = threat_meters_.find(self);
        if (found == threat_meters_.end()) return true;
        auto& meter = found->second;
        if (is("set_entity(entity)")) {  // 0x60C7F0
            if (call.args.size() > 1 && call.args[1]) meter.entity = call.args[1];
        } else if (is("set_pos(vector3d)")) {
            meter.position = vec(call, 1);
        } else if (is("set_state(num)")) {  // 0x619B20
            const float state = num(call, 1);
            if (state < 0 || state > 1) return true;
            const auto ring = [&](const char* name, float pitch) {
                WorldSound sound;
                sound.name = name;
                sound.pitch = pitch;
                sound.position = meter.entity && entity(meter.entity) ? position_of(meter.entity) : meter.position;
                sounds_.push_back(std::move(sound));
            };
            if (hud::threat_meter_tick(state) != hud::threat_meter_tick(meter.state)) ring("FE_TAM_COUNTDOWN", 2 - state);
            if (meter.state > hud::kThreatRingerState && state <= hud::kThreatRingerState) ring("FE_TAM_RINGER", 1);
            meter.state = state;
        }
        return true;
    }

    // -- sound_inst (class 26)
    if (call.library_class == 26) {
        if (is("is_valid()")) {
            put_num(results, sound_names_.count(self) ? 1.0f : 0.0f);
            return true;
        }
        if ((is("play(num)") || is("play_3d(vector3d,num)")) && !call.recall) {
            const auto found = sound_names_.find(self);
            if (found != sound_names_.end()) {
                WorldSound sound;
                sound.name = found->second;
                sound.instance = self;
                sound.music = music_sounds_.count(self) != 0;
                if (is("play_3d(vector3d,num)")) {
                    sound.position = vec(call, 1);
                } else if (const auto owner = sound_owners_.find(self); owner != sound_owners_.end()) {
                    if (entity(owner->second)) sound.position = position_of(owner->second);
                }
                sounds_.push_back(std::move(sound));
            }
        } else if (is("set_entity(entity)")) {
            if (call.args.size() > 1) sound_owners_[self] = call.args[1];
        } else if ((is("stop(num)") && !call.recall) || is("fade_out(num)")) {
            WorldSound sound;
            sound.instance = self;
            sound.music = music_sounds_.count(self) != 0;
            sound.fade_out = is("stop(num)") ? 0.0f : num(call, 1);
            sound.stop = !(sound.fade_out > 0);
            sounds_.push_back(std::move(sound));
        }
        return true;
    }

    // -- signaller (class 25). The event registry (0x95BA4C..0x95BA50) holds
    // one entry per (event type, recipient handle); these walk every entry
    // whose recipient is `this` and destroy matching script callbacks.
    if (call.library_class == 25) {
        if (is("clear_callbacks()")) {  // 0x67E800 -> 0x4D4380(handle, 0) -> 0x4D4120
            callbacks_.erase(std::remove_if(callbacks_.begin(), callbacks_.end(),
                                            [self](const ScriptCallback& c) { return c.source == self; }),
                             callbacks_.end());
            return true;
        }
        if (is("clear_callback(str)")) {
            // 0x670DE0 -> 0x4D43E0(handle, string_hash(name)) -> 0x4D41A0: a
            // callback matches when its function's +0x4 (full name hash,
            // 0x4C03E0 -> 0x55E820) equals the hash.
            const auto hash = script_string_hash(str(call, 1));
            callbacks_.erase(std::remove_if(callbacks_.begin(), callbacks_.end(),
                                            [self, hash](const ScriptCallback& c) {
                                                return c.source == self && c.function.function().full_name == hash;
                                            }),
                             callbacks_.end());
            return true;
        }
    }

    // -- trigger (class 34), `this` = trigger
    if (call.library_class == 34) {
        const auto* t = entity(self);
        if (is("contains(entity)")) {
            // 0x671470: 1.0 when the entity's position is inside the trigger
            // (trigger vtable +0x16C on entity +0x14 +0x30), 0 for a null
            // trigger or entity. INFERENCE: the sphere of create_trigger.
            const auto other = call.args.size() > 1 ? call.args[1] : 0;
            float inside = 0.0f;
            if (const auto* e = entity(other); t && t->kind == WorldEntity::Kind::Trigger && e) {
                auto at = position_of(other);
                at.y += e->root_height;
                inside = trigger_holds(self, at) ? 1.0f : 0.0f;
            }
            put_num(results, inside);
            return true;
        }
        if (is("get_triggered_ent()")) {
            // 0x67F8B0: the entity that last set the trigger off (+0x1C of
            // 0x51E6D0's record), 0 when none. Only the hero sets triggers
            // off in this world, unless set_use_any_char let others in.
            if (!results.empty()) results[0] = !t ? 0 : t->any_character ? t->entered_last : t->hero_inside ? kHero : 0;
            return true;
        }
        if (is("set_multiple_entrance(num)")) {  // 0x53C390 starts with an empty list
            if (auto* trigger = entity(self); trigger && trigger->one_by_one != (num(call, 1) != 0.0f)) {
                trigger->one_by_one = !trigger->one_by_one;
                trigger->inside.clear();
            }
            return true;
        }
        if (is("set_use_any_char(num)")) {
            if (auto* trigger = entity(self)) trigger->any_character = num(call, 1) != 0.0f;
            return true;
        }
    }

    // -- po / pose (class 37): 0x672390 get_position, 0x67FF90 get_facing
    // (row 2 of the 0x64DE60 yaw matrix: (-sin yaw, 0, cos yaw)).
    if (call.library_class == 37) {
        if (is("get_position()")) {
            put_vec(results, vec(call, 0));
            return true;
        }
        if (is("get_facing()")) {
            const float yaw = num(call, 3);
            put_vec(results, {-std::sin(yaw), 0.0f, std::cos(yaw)});
            return true;
        }
    }

    if (city_settings_call(settings_, call)) return true;

    if (resident_world_library_call(call, results)) return true;
    ++unmodelled_[sig];
    return true;
}

void bind_mission_world_natives(chuck::Vm& vm, MissionWorld& world) {
    using chuck::NativeContext;
    // The polytube's other natives (world/polytube.h).
    const auto tube = [&vm, &world](std::uint16_t slot, std::function<bool(NativeContext&)> native) {
        if (!vm.is_bound(23, slot)) vm.bind_native(23, slot, std::move(native));
    };
    const auto look_of = [&world](std::optional<std::uint32_t> self) {
        const auto found = world.polytubes_.find(self.value_or(0));
        return found == world.polytubes_.end() ? nullptr : &found->second;
    };
    tube(14, [look_of](NativeContext& n) {  // get_tube_radius() 0x674A00: +0xF0
        const auto* look = look_of(n.pop_u32());
        n.push_num(look ? look->radius : 0.0f);
        return true;
    });
    tube(23, [look_of](NativeContext& n) {  // set_blend_mode(num) 0x674840
        const auto mode = retail_ftol(n.pop_num().value_or(2.0f));
        if (auto* look = look_of(n.pop_u32())) look->blend_mode = mode;
        return true;
    });
    tube(30, [look_of](NativeContext& n) {  // set_max_length(num) 0x674D00: +0xFC
        const auto length = n.pop_num().value_or(-1.0f);
        if (auto* look = look_of(n.pop_u32())) look->max_length = length;
        return true;
    });
    const auto animate = [&world, look_of](NativeContext& n, bool random) {
        const auto flags = static_cast<std::uint32_t>(retail_ftol(n.pop_num().value_or(0.0f)));
        const float seconds = n.pop_num().value_or(0.0f);
        polytube::Point amplitude{};
        if (random) {
            amplitude[0] = n.pop_num().value_or(0.0f);
        } else {
            for (std::size_t k = 3; k-- > 0;) amplitude[k] = n.pop_num().value_or(0.0f);
        }
        const auto index = retail_ftol(n.pop_num().value_or(-1.0f));
        const auto self = n.pop_u32();
        auto* look = look_of(self);
        const auto* points = look ? polytube_points(n.vm(), *self) : nullptr;
        if (points && index >= 0 && static_cast<std::size_t>(index) < points->size())
            polytube::animate_point(*look, points->size(), static_cast<std::size_t>(index),
                                    (*points)[static_cast<std::size_t>(index)], amplitude, seconds,
                                    random ? flags | polytube::PointAnim::Random : flags, [&world] { return world.crt_rand(); });
        return true;
    };
    tube(32, [animate](NativeContext& n) { return animate(n, false); });  // set_pt_anim(num,vector3d,num,num) 0x682A40
    tube(33, [animate](NativeContext& n) { return animate(n, true); });   // set_random_pt_anim(num,num,num,num) 0x682AC0
    if (!vm.is_bound(0, 95))
        vm.bind_native(0, 95, [&world](NativeContext& n) {
            const auto tracker = n.pop_u32();
            if (tracker) world.trackers_.erase(*tracker);
            return true;
        });
    if (!vm.is_bound(7, 13))
        vm.bind_native(7, 13, [&world](NativeContext& n) {
            const auto self = n.pop_u32();
            if (self && world.entity(*self)) world.hush(*self);
            return true;
        });
    if (!vm.is_bound(7, 242))
        vm.bind_native(7, 242, [&world](NativeContext& n) {
            const auto hash = n.pop_u32();
            const auto self = n.pop_u32();
            if (self && hash)
                if (auto* e = world.entity(*self)) e->variant = *hash;
            return true;
        });
    if (!vm.is_bound(0, 283))
        vm.bind_native(0, 283, [&world](NativeContext& n) {
            const auto id = n.pop_num();
            const auto self = n.pop_u32();
            float slot = -1.0f;
            if (self && id && world.entity(*self)) {
                for (int i = 0; i < static_cast<int>(peds::Zones::kSlots); ++i) {
                    const auto* zone = world.civilian_zones_.at(i);
                    if (!zone || zone->owner != *self || zone->type != retail_ftol(*id)) continue;
                    world.civilian_zones_.remove(i);
                    slot = static_cast<float>(i);
                    break;
                }
            }
            n.push_num(slot);
            return true;
        });
    const auto flag = [&vm, &world](std::uint16_t slot, bool MissionWorld::Locomotion::*field) {
        if (vm.is_bound(0, slot)) return;
        vm.bind_native(0, slot, [&world, field](NativeContext& n) {
            n.push_num(world.locomotion_.*field ? 1.0f : 0.0f);
            return true;
        });
    };
    flag(370, &MissionWorld::Locomotion::jumping);
    flag(373, &MissionWorld::Locomotion::on_wall);
    flag(374, &MissionWorld::Locomotion::running);
    flag(377, &MissionWorld::Locomotion::swinging);
}

}  // namespace openusm::world
