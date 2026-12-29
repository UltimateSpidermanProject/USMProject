#include "world/car_fights.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world {
namespace {

constexpr const char* kPack = "CITY_CAR_COMBAT_PACK";

// The last part of a script's path, lower case, without its extension.
std::string leaf(const std::string& path) {
    const auto slash = path.find_last_of("\\/");
    auto name = slash == std::string::npos ? path : path.substr(slash + 1);
    name = name.substr(0, name.find('.'));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

// vcl_modcar's skeleton (generic_rig.h reads the same numbers).
std::vector<format::RigRestNode> modcar_nodes() {
    std::vector<format::RigRestNode> out(3);
    out[0].name = "roof", out[0].position = {0.0257f, 0.8954f, -0.5141f};
    out[1].name = "hood", out[1].position = {0.0257f, 0.1978f, 2.1029f}, out[1].rotation = {0, 0.9914449f, 0.1305262f, 0};
    out[2].name = "trunk", out[2].position = {0.0257f, 0.6091f, -1.9476f};
    for (auto& node : out) node.name_hash = retail_hash(node.name);
    return out;
}

struct CarFrame {
    ScriptVector3 origin, x, z;
    ScriptVector3 out(const std::array<float, 3>& v) const {
        return {x.x * v[0] + z.x * v[2], v[1], x.z * v[0] + z.z * v[2]};
    }
};
CarFrame frame_of(const WorldEntity& car, float height) {
    CarFrame f;
    const float flat = std::hypot(car.facing.x, car.facing.z);
    f.z = flat > 1e-5f ? ScriptVector3{car.facing.x / flat, 0, car.facing.z / flat} : ScriptVector3{0, 0, 1};
    f.x = {f.z.z, 0, -f.z.x};
    f.origin = {car.position.x, car.position.y + height, car.position.z};
    return f;
}

}  // namespace

CarFights::Offer* CarFights::offer(EntityHandle car, std::uint32_t name) {
    const auto found = offers_.find(car);
    if (found == offers_.end()) return nullptr;
    for (auto& item : found->second)
        if (item.name == name) return &item;
    return nullptr;
}

void CarFights::create(EntityHandle car, std::uint32_t name, const std::string& path, const std::set<std::string>& pushed) {
    if (!car) return;
    const auto file = leaf(path);
    auto* data = &data_.try_emplace(file).first->second;
    const auto look = [&](const std::string& pack) {
        if (*data || !sources_.resource) return;
        if (const auto bytes = sources_.resource(pack, retail_hash(file.c_str()), format::kAiInteractionResourceType)) {
            auto parsed = format::parse_ai_interaction(bytes->data(), bytes->size());
            if (parsed && parsed->has_attach) *data = std::make_shared<format::AiInteractionData>(std::move(*parsed));
        }
    };
    look(kPack);
    for (const auto& pack : pushed) {
        std::string upper = pack;  // the files' own spelling
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        look(upper);
    }
    auto* item = offer(car, name);
    if (!item) item = &offers_[car].emplace_back();
    *item = {};
    item->name = name;
    item->data = *data;
}

void CarFights::enable(EntityHandle car, std::uint32_t name, bool on) {
    if (auto* item = offer(car, name)) {
        item->enabled = on;
        if (on) item->rest = 0;  // 0x4BF450
    }
}

void CarFights::set_box(EntityHandle car, std::uint32_t name, const ScriptVector3& a, const ScriptVector3& b) {
    if (auto* item = offer(car, name))
        item->box = {{{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
                      {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}}};
}

void CarFights::set_point(EntityHandle car, std::uint32_t name, const ScriptVector3& offset, float radius) {
    if (auto* item = offer(car, name)) item->point = {offset, radius};
}

void CarFights::set_button(EntityHandle car, std::uint32_t name, int button) {
    if (auto* item = offer(car, name)) item->button = button;
}

void CarFights::set_gun(EntityHandle car, int node, const std::array<float, 7>& values) {
    if (node < 0 || node > 2) return;
    guns_[car][static_cast<std::size_t>(node)].set(node, values, [] { return 0.5f; });  // the landing starts them over
}

const std::vector<format::RigRestNode>& CarFights::rig(const std::string& vehicle) {
    auto [found, fresh] = rigs_.try_emplace(vehicle);
    static_cast<void>(fresh);
    if (found->second.size() <= 3) {  // not read yet: its pack may have come since
        if (const auto bytes = sources_.rig ? sources_.rig(vehicle) : std::nullopt)
            if (auto parsed = format::parse_generic_rig(bytes->data(), bytes->size())) found->second = std::move(*parsed);
        if (found->second.empty()) found->second = modcar_nodes();
    }
    return found->second;
}

float CarFights::height(const WorldEntity& car) const {
    return (sources_.height ? sources_.height(leaf(car.type_name)) : std::nullopt).value_or(kCarOriginHeight);
}

std::optional<CarFights::Pose> CarFights::node_pose(EntityHandle car, const std::string& bone, const MissionWorld& world) {
    const auto* e = world.entity(car);
    if (!e) return std::nullopt;
    const auto* node = format::find_rig_node(rig(leaf(e->type_name)), retail_hash(bone.c_str()));
    if (!node) return std::nullopt;
    const auto frame = frame_of(*e, height(*e));
    const auto offset = frame.out(node->position);
    Pose pose;
    pose.position = {frame.origin.x + offset.x, frame.origin.y + offset.y, frame.origin.z + offset.z};
    pose.up = frame.out(node->rotate({0, 1, 0}));
    pose.forward = frame.out(node->rotate({0, 0, 1}));
    return pose;
}

CarFights::Frame CarFights::step(float seconds, const Hero& hero, MissionWorld& world, ScriptTraffic& traffic) {
    Frame out;
    const auto rand01 = [&world] { return static_cast<float>(world.crt_rand()) * 3.05185094e-05f; };  // 0x87E690
    for (auto it = offers_.begin(); it != offers_.end();) {
        if (!world.entity(it->first)) {
            guns_.erase(it->first);
            it = offers_.erase(it);
            continue;
        }
        for (auto& item : it->second) item.rest = std::max(0.0f, item.rest - seconds);
        ++it;
    }

    bool landed = false;
    if (attach_ && !world.entity(attach_->car)) {
        attach_.reset();
        out.finished = true;
        return out;
    }
    if (!attach_ && hero.can_attach) {
        float best = 0;
        for (auto& [car, items] : offers_) {
            const auto& owner = *world.entity(car);
            const auto frame = frame_of(owner, height(owner));
            const ScriptVector3 d{hero.origin.x - frame.origin.x, hero.origin.y - frame.origin.y, hero.origin.z - frame.origin.z};
            const ScriptVector3 local{d.x * frame.x.x + d.z * frame.x.z, d.y, d.x * frame.z.x + d.z * frame.z.z};
            const float distance = d.x * d.x + d.y * d.y + d.z * d.z;
            for (const auto& item : items) {
                if (!item.enabled || item.rest > 0 || item.button != car_combat::kButtonNone || !item.data) continue;
                bool inside = false;
                if (item.box) {
                    const auto& [low, high] = *item.box;
                    inside = local.x >= low.x && local.x <= high.x && local.y >= low.y && local.y <= high.y && local.z >= low.z && local.z <= high.z;
                }
                if (item.point) {
                    const auto& [at, radius] = *item.point;
                    const float x = local.x - at.x, y = local.y - at.y, z = local.z - at.z;
                    inside = inside || x * x + y * y + z * z <= radius * radius;
                }
                if (!inside) continue;
                if (attach_ && distance >= best) continue;
                std::uint16_t nearest = 0;
                float reach = -1;
                for (std::size_t n = 0; n < item.data->attach_nodes.size(); ++n) {  // 0x69AB40
                    const auto pose = node_pose(car, item.data->attach_nodes[n].bone, world);
                    if (!pose) continue;
                    const float x = pose->position.x - hero.origin.x, y = pose->position.y - hero.origin.y,
                                z = pose->position.z - hero.origin.z, r = x * x + y * y + z * z;
                    if (reach >= 0 && r >= reach) continue;
                    reach = r;
                    nearest = static_cast<std::uint16_t>(n);
                }
                if (reach < 0) continue;
                best = distance;
                attach_.emplace(Running{car, item.name, item.data, car_combat::Attach(*item.data, nearest)});
                landed = true;
            }
        }
    }
    if (!attach_) return out;

    const auto car = attach_->car;
    auto& state = attach_->state;
    if (landed)
        if (const auto guns = guns_.find(car); guns != guns_.end())
            for (auto& gun : guns->second) gun.reset(rand01);  // 0x4667E0
    if (const auto* driven = traffic.car(car); !driven || driven->hit_points <= 0) state.car_destroyed();
    if (hero.damaged) state.hero_damaged();

    const auto act = state.step(landed ? car_combat::Input{} : hero.input);
    out.clip = act.clip;
    out.loop = act.loop;
    out.physical_hit = act.physical_hit;
    out.jumped_off = act.jumped_off;
    if (act.signal) world.raise(act.signal, car);
    if (act.car_damage > 0) {
        if (traffic.damage(car, act.car_damage, state.node_side())) world.raise("entity::TRAFFIC_CAR_KILLED", car);
        else traffic.set_value(car, 7, 1.0f);  // 0x6C4445: it swerves
    }

    // The gunman of the node nearest to him, while he is held (0x470D80).
    const auto* e = world.entity(car);
    const auto enabled = e->inode_float.find("TRAFFIC/car_combat_enabled");
    const auto guns = guns_.find(car);
    if (state.attached() && guns != guns_.end() && enabled != e->inode_float.end() && enabled->second != 0) {
        int nearest = 1;  // ROOF when neither is within reach
        float reach = 0;
        bool any = false;
        for (int n = 0; n < 2; ++n) {
            const auto pose = node_pose(car, n == 0 ? "HOOD" : "ROOF", world);
            if (!pose || std::fabs(hero.origin.y - pose->position.y) >= car_combat::kNodeReach) continue;
            const float x = pose->position.x - hero.origin.x, y = pose->position.y - hero.origin.y,
                        z = pose->position.z - hero.origin.z, r = x * x + y * y + z * z;
            if (any && r >= reach) continue;
            any = true;
            reach = r;
            nearest = n;
        }
        auto& gun = guns->second[static_cast<std::size_t>(nearest)];
        const bool from_left = gun.from_left;
        const float damage = gun.damage;
        const auto shot = gun.step(seconds, hero.input.stick_x, rand01);
        out.sensing = shot.sensing;
        if (shot.warned) world.raise(from_left ? "entity::CAR_COMBAT_LEFT_ATTACK" : "entity::CAR_COMBAT_RIGHT_ATTACK", car);
        if (shot.hit) out.hero_damage = damage;
        if (shot.missed) {
            out.shot_missed = true;
            world.raise("entity::CAR_COMBAT_DODGED", car);
        }
    }

    out.attached = state.attached();
    if (out.attached)
        if (const auto pose = node_pose(car, attach_->data->attach_nodes[state.node()].bone, world)) out.pose = *pose;
    if (state.done()) {
        if (auto* item = offer(car, attach_->name)) item->rest = car_combat::kInteractionRest;
        attach_.reset();
        out.finished = true;
    }
    return out;
}

}  // namespace openusm::world
