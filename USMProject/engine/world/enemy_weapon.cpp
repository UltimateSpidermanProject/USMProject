#include "world/enemy_weapon.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include "core/retail_string_hash.h"

namespace openusm::world::weapon {

bool WeaponRecord::in_left_hand() const noexcept {
    return active_bone == retail_hash("BIP01_L_PROP_HAND") || active_bone == retail_hash("BIP01 L HAND");
}

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kGravity = 9.8f;  // 0x921E3C

std::uint32_t u32(const std::uint8_t* p) noexcept {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
float f32(const std::uint8_t* p) noexcept {
    float v;
    std::memcpy(&v, p, 4);
    return v;
}
float dot(const Vec3& a, const Vec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 unit(const Vec3& v) noexcept {
    const float length = std::sqrt(dot(v, v));
    if (length < 1e-6f) return v;
    return {v[0] / length, v[1] / length, v[2] / length};
}
Vec3 along(const Vec3& p, const Vec3& d, float t) noexcept {
    return {p[0] + d[0] * t, p[1] + d[1] * t, p[2] + d[2] * t};
}
Vec3 rotate(const Vec3& v, const Vec3& axis, float angle) noexcept {
    const float c = std::cos(angle), s = std::sin(angle);
    const auto x = cross(axis, v);
    const float k = dot(axis, v) * (1.0f - c);
    return {v[0] * c + x[0] * s + axis[0] * k, v[1] * c + x[1] * s + axis[1] * k, v[2] * c + x[2] * s + axis[2] * k};
}
float unit_rand(RetailRand& rand) noexcept { return static_cast<float>(rand.next()) / 32767.0f; }

constexpr std::size_t kImage = 0x10;      // the object image inside the payload
constexpr std::size_t kImageEnd = kImage + 0x374;

GunData read_gun(const std::uint8_t* o) noexcept {
    GunData g;
    g.flags = u32(o + 0x10C);
    g.damage = f32(o + 0x118);
    g.clip_size = static_cast<std::int32_t>(u32(o + 0x11C));
    g.ammo = static_cast<std::int32_t>(u32(o + 0x120));
    g.knock = f32(o + 0x130);
    g.rate = f32(o + 0x134);
    g.range = f32(o + 0x13C);
    g.delay = f32(o + 0x144);
    g.spread = f32(o + 0x154);
    g.pellets = static_cast<std::int32_t>(u32(o + 0x158));
    g.fire_sound = u32(o + 0x1EC);
    g.fire_effect = u32(o + 0x1EC + 8);
    g.fire_seconds = f32(o + 0x1EC + 0x10);
    g.ricochet_sound = u32(o + 0x22C);
    g.ricochet_effect = u32(o + 0x22C + 8);
    g.ricochet_seconds = f32(o + 0x22C + 0x10);
    g.body_sound = u32(o + 0x2AC);
    g.body_effect = u32(o + 0x2AC + 8);
    g.body_seconds = f32(o + 0x2AC + 0x10);
    g.explosion_radius = f32(o + 0x2EC);
    g.trail_length = f32(o + 0x2F4);
    std::copy_n(o + 0x308, 4, g.trail_color.begin());
    g.trail_width = f32(o + 0x30C);
    g.streak_length = f32(o + 0x31C);
    g.bullet_speed = f32(o + 0x318);
    g.aim_cone = f32(o + 0x370);
    return g;
}

ProjectileData read_projectile(const std::uint8_t* o) noexcept {
    ProjectileData p;
    const auto flags = u32(o + 0x10C);
    p.direct = (flags >> 16 & 1u) != 0 || (flags >> 31 & 1u) != 0;
    p.team_check = (flags >> 18 & 1u) != 0;
    p.damage = static_cast<std::int32_t>(u32(o + 0x114));
    p.damage_scale = f32(o + 0x118);
    p.radius = f32(o + 0x11C);
    p.knock = f32(o + 0x128);
    p.fuse = f32(o + 0x12C);
    p.fuse_random = f32(o + 0x130);
    p.bounce = f32(o + 0x138);
    p.explode_effect = u32(o + 0x140 + 8);
    p.launch_effect = u32(o + 0x1C0 + 8);
    p.speed = f32(o + 0x28C);
    p.gravity = f32(o + 0x290);
    p.homing = f32(o + 0x2CC);
    return p;
}

std::string entity_name(const std::string& path) {
    const auto slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

std::vector<WeaponRecord> decode_weapon_records(const std::uint8_t* payload, std::size_t size,
                                                const format::ComboSystem& combo) {
    std::vector<WeaponRecord> out;
    if (!payload || combo.weapons.offset > size || combo.weapons.size > size - combo.weapons.offset) return out;
    for (std::size_t i = 0; i + 0x24 <= combo.weapons.size; i += 0x24) {
        const auto* r = payload + combo.weapons.offset + i;
        out.push_back({u32(r), u32(r + 0x08), u32(r + 0x10), u32(r + 0x18), u32(r + 0x1C), r[0x20], r[0x21] != 0});
    }
    return out;
}

combo::ComboMove bullet_hit(combo::ComboMove shot) {
    shot.category_hash = 0;     // 0x4FFA90
    shot.results_field_c = 0;   // 0x4FFA9F
    shot.move_class = kBulletMoveClass;
    return shot;
}

bool bullet_may_hit(bool team_check, std::optional<ai_team::Team> shooter, std::optional<ai_team::Team> victim) noexcept {
    if (!team_check) return true;                                       // 0x4C3316
    return shooter && victim && !ai_team::friendly(*shooter, *victim);  // 0x4C339C..0x4C33A8
}

bool blast_may_hit(bool team_check, std::optional<ai_team::Team> shooter, std::optional<ai_team::Team> victim) noexcept {
    if (!team_check || !victim) return true;  // 0x50C0BC, 0x50C154
    return !shooter || !ai_team::friendly(*shooter, *victim);
}

std::optional<std::size_t> fired_weapon(std::int32_t field_28) noexcept {
    if (field_28 == 16) return 0;
    if (field_28 >= 3 && field_28 <= 12) return static_cast<std::size_t>(field_28 - 3);
    return std::nullopt;
}

std::optional<WeaponData> parse_weapon_entity(const std::uint8_t* data, std::size_t size) noexcept {
    if (!data || size < 0x10) return std::nullopt;
    WeaponData out;
    switch (u32(data + 0x0C) & 0xFFu) {
    case 0x0B: out.kind = WeaponKind::kMelee; return out;
    case 0x0A:
        if (size < kImageEnd) return std::nullopt;
        out.kind = WeaponKind::kGun;
        out.gun = read_gun(data + kImage);
        return out;
    case 0x0C:
        if (size < kImageEnd) return std::nullopt;
        out.kind = WeaponKind::kProjectile;
        out.projectile = read_projectile(data + kImage);
        return out;
    default: return std::nullopt;
    }
}

std::uint32_t weapon_script(const std::uint8_t* data, std::size_t size) noexcept {
    for (std::size_t at = kImageEnd; data && at + 8 <= size; at += 4)
        if (u32(data + at + 4) == 15u && u32(data + at) > 0xFFFFu) return u32(data + at);
    return 0;
}

WeaponEffects read_weapon_effects(const format::PcScriptExecutable& script) {
    // The constructor is `field = create_entity("path")` per effect: PSH str,
    // BSL, PSH stack, POP field (bytes of @0056..@0072 in cop_pistol). The
    // *_effect functions then push that field to place and show it.
    constexpr std::uint8_t kPop = 28, kPsh = 29, kLt = 20, kBsl = 4;
    constexpr std::uint8_t kNum = 1, kStr = 3, kField = 7;
    using Code = std::vector<format::PcScriptInstruction>;
    const auto body_of = [&](const char* name) -> Code {
        const auto hash = retail_hash(name);
        for (const auto& f : script.functions) {
            if (f.full_name != hash) continue;
            if (auto code = format::decode_pc_script_function(script, f)) return std::move(*code);
        }
        return {};
    };
    const auto text = [&](const format::PcScriptInstruction& i) -> std::string {
        return i.arguments[0] < script.strings.size() ? script.strings[i.arguments[0]] : std::string{};
    };
    const auto number = [](const format::PcScriptInstruction& i) {
        const auto bits = static_cast<std::uint32_t>(i.arguments[0]) << 16 | i.arguments[1];
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    };

    WeaponEffects out;
    std::vector<std::pair<std::uint16_t, std::string>> fields;
    const auto ctor = body_of("ENX_MASTER_OBJECT(entity)");
    float limit = 0.0f;  // of the loop being entered
    for (std::size_t i = 0; i < ctor.size(); ++i) {
        const auto& op = ctor[i];
        if (op.opcode == kLt && i && ctor[i - 1].opcode == kPsh && ctor[i - 1].argument_type == kNum)
            limit = number(ctor[i - 1]);
        if (op.opcode != kPsh || op.argument_type != kStr || i + 1 >= ctor.size() || ctor[i + 1].opcode != kBsl) continue;
        const auto path = text(op);
        if (i + 3 < ctor.size() && ctor[i + 3].opcode == kPop && ctor[i + 3].argument_type == kField)
            fields.emplace_back(ctor[i + 3].arguments[0], entity_name(path));
        else if (limit > 0.0f && path.find("\\entities\\") != std::string::npos) {
            // MP5: ten fx_bullet_hole entities, moved to the newest impact.
            out.decal = entity_name(path);
            out.decal_pool = static_cast<int>(limit);
        }
    }
    // The nth entity the function places, in order.
    const auto shown = [&](const Code& code, std::size_t nth = 0) -> std::string {
        std::vector<std::uint16_t> seen;
        for (const auto& op : code)
            if (op.opcode == kPsh && op.argument_type == kField)
                for (const auto& [field, name] : fields)
                    if (field == op.arguments[0] && std::find(seen.begin(), seen.end(), field) == seen.end()) {
                        if (seen.size() == nth) return name;
                        seen.push_back(field);
                    }
        return {};
    };
    const auto muzzle = body_of("muzzle_effect(item,entity,vector3d,vector3d)");
    out.muzzle = shown(muzzle);
    for (const auto& op : muzzle) {
        if (op.opcode != kPsh || op.argument_type != kField) continue;
        for (const auto& [field, name] : fields)
            if (field == op.arguments[0] && name != out.muzzle &&
                std::find(out.muzzle_more.begin(), out.muzzle_more.end(), name) == out.muzzle_more.end())
                out.muzzle_more.push_back(name);
    }
    const auto body = body_of("body_effect(item,entity,vector3d,vector3d)");
    out.body = shown(body);
    // SABLE_MERCENERGYRIFLE @026f: is_hero_venom() and hit_hero(entity) first.
    if (auto other = shown(body, 1); !other.empty() && out.body.rfind("fx_vnm_", 0) == 0) out.body_on_venom = std::exchange(out.body, std::move(other));
    for (std::size_t i = 2; i < body.size(); ++i) {
        const auto is_number = [&](std::size_t at) { return body[at].opcode == kPsh && body[at].argument_type == kNum; };
        if (body[i].opcode != kBsl || body[i].arguments[0] != 7 || body[i].arguments[1] != 171 || !is_number(i - 2) || !is_number(i - 1)) continue;
        out.poison = number(body[i - 2]);
        out.poison_seconds = number(body[i - 1]);
    }
    const auto ricochet = body_of("ricochet_effect(item,entity,vector3d,vector3d)");
    out.ricochet = shown(ricochet);
    // create_decal("name", position, seconds, normal)
    for (std::size_t i = 0; i + 2 < ricochet.size(); ++i) {
        if (ricochet[i].opcode != kPsh || ricochet[i].argument_type != kStr) continue;
        if (ricochet[i + 2].opcode != kPsh || ricochet[i + 2].argument_type != kNum) continue;
        out.decal = text(ricochet[i]);
        out.decal_seconds = number(ricochet[i + 2]);
        out.decal_pool = 0;
        break;
    }
    return out;
}

bool item_uses_script(const std::uint8_t* item, std::size_t size, std::uint32_t script_name,
                      const format::PcScriptExecutable& script) noexcept {
    const auto fires = retail_hash("muzzle_effect(item,entity,vector3d,vector3d)");
    if (std::none_of(script.functions.begin(), script.functions.end(), [&](const auto& f) { return f.full_name == fires; }))
        return false;
    for (std::size_t i = 0; i + 4 <= size; i += 4) {
        std::uint32_t word;
        std::memcpy(&word, item + i, 4);
        if (word == script_name) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------

GunImpact gun_impact(const GunData& gun, std::uint32_t item, bool boss) noexcept {
    if (item == retail_hash("skins_flamethrower")) return GunImpact::Flame;
    // Street pistols, rifles and shotguns have a spread cone and no impulse.
    // Keep boss attacks, energy beams and stun weapons on their own reactions.
    if (!boss && (gun.flags & GunData::kGunFacing) && gun.spread > 0 && gun.knock == 0 && gun.damage <= 8)
        return GunImpact::SmallArms;
    return GunImpact::Heavy;
}

void HeroGunResponse::advance(float seconds) noexcept {
    flame_wait = std::max(0.0f, flame_wait-seconds);
}

bool HeroGunResponse::takes(GunImpact impact) noexcept {
    if (impact != GunImpact::Flame) return true;
    if (flame_wait > 0) return false;
    // NATIVE balance: a continuous flame can burn once per third of a second.
    // The weapon still fires every 75 ms for its collision and visual effects.
    flame_wait = 1.0f/3.0f;
    return true;
}

Vec3 GunState::burst_aim(GunImpact impact, const Vec3& aim, RetailRand& aim_rand) noexcept {
    if (impact == GunImpact::Heavy) return aim;
    if (held_aim) return *held_aim;
    // A small horizontal sight error is shared by the pellets, and by all
    // rounds of a burst. At 8 m the outer rays pass 0.70 m either side.
    const auto direction = impact == GunImpact::SmallArms ?
        rotate(aim,{0,1,0},(2.0f*unit_rand(aim_rand)-1.0f)*kPi/36.0f) : aim;
    if (firing) held_aim = direction;
    return direction;
}

GunState::Result GunState::shoot(const GunData& gun) noexcept {
    pending.reset();
    wait = gun.rate;  // 0x50083D, 0x501143
    if (gun.clip_size > 0) {
        if (ammo <= 0) {
            ammo = gun.clip_size;  // 0x4E9290
            return Result::kReload;
        }
        --ammo;  // 0x501128
    }
    firing = (gun.flags & GunData::kLoopMuzzle) != 0;
    return Result::kFire;
}

GunState::Result GunState::trigger(const GunData& gun) noexcept {
    // An ATTACK marker can coincide with the loop's automatic tick.
    if (pending || (firing && wait > 0.0f)) return Result::kNothing;
    if (gun.delay > 0.0f) {
        pending = gun.delay;
        return Result::kNothing;
    }
    return shoot(gun);
}

GunState::Result GunState::tick(const GunData& gun, float dt) noexcept {
    if (pending) {
        *pending -= dt;
        return *pending <= 0.0f ? shoot(gun) : Result::kNothing;
    }
    wait = std::max(0.0f, wait - dt);
    return firing && wait <= 0.0f ? trigger(gun) : Result::kNothing;
}

Vec3 aim_direction(const GunData& gun, const Vec3& to_target, const Vec3& gun_facing) noexcept {
    const auto aim = unit(to_target);
    if (!(gun.flags & GunData::kGunFacing)) return aim;
    const auto facing = unit(gun_facing);
    if (gun.aim_cone > 0.0f && dot(aim, facing) > std::cos(gun.aim_cone)) return aim;
    return facing;
}

Vec3 spread_direction(const Vec3& direction, const Vec3& up, float spread, RetailRand& rand) noexcept {
    if (!(spread > 0.0f)) return direction;
    const auto d = unit(direction);
    const float tilt = (2.0f * unit_rand(rand) - 1.0f) * spread * 0.5f;
    const float roll = 2.0f * kPi * unit_rand(rand);
    auto axis = unit(up);
    if (std::abs(dot(axis, d)) > 0.99f) axis = {1, 0, 0};
    return unit(rotate(rotate(d, axis, tilt), d, roll));
}

Bullet make_bullet(const GunData& gun, const Vec3& muzzle, const Vec3& direction) noexcept {
    Bullet b;
    b.position = b.origin = muzzle;
    b.direction = unit(direction);
    b.speed = gun.bullet_speed;
    b.remaining = gun.bullet_reach();
    return b;
}

bool Bullet::advance(float dt, Vec3& from, Vec3& to) noexcept {
    from = to = position;
    if (hold > 0) {
        --hold;
        return true;
    }
    const float step = speed * dt;
    remaining -= step;
    position = to = along(position, direction, step);
    return remaining > 0.0f;
}

Vec3 Bullet::tail(float length) const noexcept {
    const Vec3 d{position[0] - origin[0], position[1] - origin[1], position[2] - origin[2]};
    return dot(d, d) > length * length ? along(position, direction, -length) : origin;
}

std::optional<float> segment_hits_capsule(const Vec3& from, const Vec3& to, const Vec3& feet, float height,
                                          float radius) noexcept {
    // Closest approach of the segment to the vertical axis, sampled exactly in
    // the plane and clamped to the capsule's height.
    const float dx = to[0] - from[0], dz = to[2] - from[2];
    const float px = from[0] - feet[0], pz = from[2] - feet[2];
    const float a = dx * dx + dz * dz, b = 2.0f * (px * dx + pz * dz), c = px * px + pz * pz - radius * radius;
    float enter = 0.0f, leave = 1.0f;
    if (a < 1e-12f) {
        if (c > 0.0f) return std::nullopt;
    } else {
        const float disc = b * b - 4.0f * a * c;
        if (disc < 0.0f) return std::nullopt;
        const float root = std::sqrt(disc);
        enter = std::max(enter, (-b - root) / (2.0f * a));
        leave = std::min(leave, (-b + root) / (2.0f * a));
        if (enter > leave) return std::nullopt;
    }
    const float dy = to[1] - from[1], low = feet[1] - from[1], high = feet[1] + height - from[1];
    if (std::abs(dy) < 1e-9f) {
        if (low > 0.0f || high < 0.0f) return std::nullopt;
    } else {
        const float t0 = std::min(low / dy, high / dy), t1 = std::max(low / dy, high / dy);
        enter = std::max(enter, t0);
        leave = std::min(leave, t1);
        if (enter > leave) return std::nullopt;
    }
    return enter;
}

// ---------------------------------------------------------------------------

Vec3 projectile_aim(const ProjectileData& data, const Vec3& from, const Vec3& target, const Vec3& v) noexcept {
    if (!(data.homing > 0.0f) || !(data.speed > 0.0f)) return target;
    const Vec3 d{target[0] - from[0], target[1] - from[1], target[2] - from[2]};
    return along(target, v, std::min(std::sqrt(dot(d, d)) / data.speed, 0.75f));  // 0x9224E4
}

Vec3 ballistic_velocity(const Vec3& from, const Vec3& to, float speed, float gravity) noexcept {
    const Vec3 d{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    const float g = kGravity * gravity, flat = d[0] * d[0] + d[2] * d[2];
    Vec3 v = d;
    if (g > 0.0f) {
        // (g/2)^2 T^2 + (dy g - v^2) T + |d|^2 = 0 with T = t^2.
        const float a = g * g * 0.25f, b = d[1] * g - speed * speed, c = flat + d[1] * d[1];
        const float disc = b * b - 4.0f * a * c;
        float squared = 0.0f;
        if (disc >= 0.0f) {
            const float root = std::sqrt(disc), low = (-b - root) / (2.0f * a), high = (-b + root) / (2.0f * a);
            squared = low > 0.0f ? low : high;
        }
        if (squared > 0.0f) {
            const float t = std::sqrt(squared);
            v = {d[0] / t, (d[1] + 0.5f * g * squared) / t, d[2] / t};
        } else {
            v = {d[0], std::max(std::sqrt(flat), std::abs(d[1])), d[2]};  // 0x4C9FEB
        }
    }
    v = unit(v);
    return {v[0] * speed, v[1] * speed, v[2] * speed};
}

bool Projectile::advance(float dt) noexcept {
    velocity[1] -= kGravity * gravity * dt;
    position = along(position, velocity, dt);
    fuse -= dt;
    return fuse <= 0.0f;
}

Projectile launch(const ProjectileData& data, const Vec3& from, const Vec3& aim, RetailRand& rand) noexcept {
    Projectile p;
    p.position = from;
    p.gravity = data.gravity;
    p.velocity = ballistic_velocity(from, aim, data.speed, data.direct ? 0.0f : data.gravity);
    p.fuse = data.fuse + (2.0f * unit_rand(rand) - 1.0f) * data.fuse_random;
    return p;
}

}  // namespace openusm::world::weapon
