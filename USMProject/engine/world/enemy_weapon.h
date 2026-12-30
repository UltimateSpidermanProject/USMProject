#pragma once

// Enemy weapons: the gun and the thrown/launched projectile items that AI
// characters carry (BASE_AI combo_system weapon records, weapon_inode).
//
// Retail chain (VERIFIED, USM.exe):
//   weapon_inode::create_weapons 0x6CC150 spawns one item entity per weapon
//   record. When a move whose results.field_28 is 3..12 (weapon index =
//   field_28 - 3) or 16 (weapons 0 and 1) delivers its ATTACK / ANIM_ACTION
//   signal, 0x471310 -> 0x4544B0 calls the item's vtable+0x2F4 instead of
//   damaging the target. So the shots of a burst are the ATTACK signals of the
//   move's clip. A gun with +0x10C bit 12 also keeps shooting on its own, one
//   shot every `rate` (0x5012E0), until the move stops firing (GunState).
//   gun  (vtable 0x886D10): +0x2F4 = 0x5016D0 aims at the target, 0x501260
//        waits `delay`, 0x5007B0 fires.
//   projectile (vtable 0x889160): +0x2F4 = 0x52F7D0 -> 0x51DD90 -> 0x5298C0.
//   melee item (0x1D0-byte image): no fire method that does anything.
//
// The item entity (resource key type 4) carries the C++ object as an in-place
// image at payload + 0x10; every field offset below is the object offset read
// by the cited function. VERIFIED by reading the 63 weapon entities the packs
// reference (docs: N10).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "format/ai_state_graph.h"
#include "format/pc_script.h"
#include "world/ai_team.h"
#include "world/combo_system.h"

namespace openusm::world::weapon {

using Vec3 = std::array<float, 3>;
using combo::RetailRand;

// One combo_system weapon record (0x24 bytes). VERIFIED consumer 0x6CC150 /
// 0x6C8D80.
struct WeaponRecord {
    std::uint32_t entity = 0;         // +0x00 item entity (key type 4)
    std::uint32_t active_bone = 0;    // +0x08 attach bone in the hand
    std::uint32_t holster_bone = 0;   // +0x10
    std::uint32_t draw_category = 0;  // +0x18 ALS category that draws it
    std::uint32_t holster_category = 0;  // +0x1C
    std::uint8_t index = 0;           // +0x20
    bool drawn = false;               // +0x21 already in the hand when created
    // Items name the prop node ("BIP01_L_PROP_HAND") or the hand itself
    // ("BIP01 L HAND": the Beetle's mines).
    [[nodiscard]] bool in_left_hand() const noexcept;
};

[[nodiscard]] std::vector<WeaponRecord> decode_weapon_records(const std::uint8_t* payload, std::size_t size,
                                                              const format::ComboSystem& combo);

// Which weapon a move fires. field_28 3..12 -> index field_28-3, 16 -> 0 and
// then 1 (0x4544B0, 0x454516, 0x454584).
[[nodiscard]] std::optional<std::size_t> fired_weapon(std::int32_t results_field_28) noexcept;
[[nodiscard]] constexpr bool fires_both(std::int32_t results_field_28) noexcept { return results_field_28 == 16; }

// What a gun's bullet asks of who it hits, VERIFIED 0x500287 -> 0x4FFA80 ->
// 0x4FDBD0: the reaction of the shot, but an empty attacker category, an empty
// avoid category and class 0x11. So nobody dodges a bullet, not even one who
// has the shot among his own categories (0x4547E0).
inline constexpr std::int32_t kBulletMoveClass = 0x11;
[[nodiscard]] combo::ComboMove bullet_hit(combo::ComboMove shot);

// 0x4C3270, a gun's bullet or ray: a weapon without the flag hits anyone; one
// with it needs both teams known and not friendly (0x6BDB30).
[[nodiscard]] bool bullet_may_hit(bool team_check, std::optional<ai_team::Team> shooter,
                                  std::optional<ai_team::Team> victim) noexcept;
// 0x50C090, a blast: as above, but a victim without a team is caught too.
[[nodiscard]] bool blast_may_hit(bool team_check, std::optional<ai_team::Team> shooter,
                                 std::optional<ai_team::Team> victim) noexcept;

enum class WeaponKind { kMelee, kGun, kProjectile };

struct GunData {
    // +0x10C flag bits, VERIFIED readers in 0x5007B0 / 0x4F65A0 / 0x4C3270.
    static constexpr std::uint32_t kTracer = 1u << 9;       // draws the bullet trail (+0x2F8)
    static constexpr std::uint32_t kBullet = 1u << 11;      // flies (0x4F5D50) instead of hitting at once
    static constexpr std::uint32_t kLoopMuzzle = 1u << 12;  // keeps firing until its release; one muzzle effect and sound
    static constexpr std::uint32_t kGunFacing = 1u << 14;   // shoots along the gun unless the aim is within the cone
    static constexpr std::uint32_t kTeamCheck = 1u << 15;   // spares its own team (0x4C3270)

    std::uint32_t flags = 0;
    float damage = 0.0f;            // +0x118, amount given to 0x4FDBD0 per hit
    std::int32_t clip_size = -1;    // +0x11C, <= 0: never reloads
    std::int32_t ammo = -1;         // +0x120
    float rate = 0.0f;              // +0x134 seconds between the shots of a held kLoopMuzzle gun
    float range = -1.0f;            // +0x13C, <= 0: 1000 m hit ray, 2000 m bullet
    float delay = 0.0f;             // +0x144 trigger to shot
    float spread = 0.0f;            // +0x154 full cone angle, radians
    std::int32_t pellets = 1;       // +0x158
    float knock = 0.0f;             // +0x130 impulse
    float explosion_radius = -1.0f; // +0x2EC
    float trail_length = 8.0f;      // +0x2F4 metres of trail behind a bullet
    std::array<std::uint8_t, 4> trail_color{};  // +0x308, byte order as stored
    float trail_width = 0.0f;       // +0x30C
    float streak_length = 0.0f;     // +0x31C the bullet's own streak (0x4DCF68)
    float bullet_speed = 0.0f;      // +0x318 m/s
    float aim_cone = 0.0f;          // +0x370 radians
    std::uint32_t fire_sound = 0;     // +0x1EC FIRE event
    std::uint32_t ricochet_sound = 0; // +0x22C
    std::uint32_t body_sound = 0;     // +0x2AC
    // Effect entities named directly by the cached_special_effect records
    // (+0x08); 0 when the weapon's script plays the effect instead.
    std::uint32_t fire_effect = 0;
    std::uint32_t ricochet_effect = 0;
    std::uint32_t body_effect = 0;
    // Record +0x10: 0x4EFC00 destroys the entity after so many seconds. With
    // kLoopMuzzle the shot's stays instead, on the gun, until vtable +0x300
    // (0x4CD6A0): the attack state ends (0x454AFD) or the clip is empty (0x500868).
    float fire_seconds = 1.0f, ricochet_seconds = 1.0f, body_seconds = 1.0f;

    [[nodiscard]] float reach() const noexcept { return range > 0.0f ? range : 1000.0f; }         // 0x883D98
    [[nodiscard]] float bullet_reach() const noexcept { return range > 0.0f ? range : 2000.0f; }  // 0x883A14
};

struct ProjectileData {
    std::int32_t damage = 0;      // +0x114
    float damage_scale = 1.0f;    // +0x118, only for the body it struck (0x541497)
    float radius = 0.0f;          // +0x11C blast radius (0x541178)
    float knock = 0.0f;           // +0x128
    float fuse = 0.0f;            // +0x12C seconds to explode (0x5499E8)
    float fuse_random = 0.0f;     // +0x130, fuse += (2r-1)*random
    float bounce = 0.0f;          // +0x138, copied to the body's physics (+0x90). INFERENCE: restitution
    float speed = 0.0f;           // +0x28C launch speed
    float gravity = 0.0f;         // +0x290 multiplier of 9.8 (0x549640, 0x4C9E98)
    float homing = 0.0f;          // +0x2CC (0x549431); > 0 also leads the target (0x51DDFF)
    bool direct = false;          // +0x10C bit 16 or 31: thrown straight at the aim (0x5299BC, 0x5299C3)
    bool team_check = false;      // +0x10C bit 18 (0x50C0B2): spares the owner's team
    std::uint32_t explode_effect = 0;  // +0x148
    std::uint32_t launch_effect = 0;   // +0x1C8

    // 0x541489: the struck body takes int(damage * scale), every other actor
    // within `radius` the plain damage. No falloff with distance.
    [[nodiscard]] float amount(bool struck) const noexcept {
        return static_cast<float>(struck ? static_cast<std::int32_t>(static_cast<float>(damage) * damage_scale) : damage);
    }
};

struct WeaponData {
    WeaponKind kind = WeaponKind::kMelee;
    GunData gun;
    ProjectileData projectile;
};

// Reads an item entity payload. nullopt when it is not one of the three item
// classes (the class is the low byte of the word at +0x0C: 0x0B item, 0x0A
// gun, 0x0C projectile; VERIFIED over the 63 weapon entities).
[[nodiscard]] std::optional<WeaponData> parse_weapon_entity(const std::uint8_t* data, std::size_t size) noexcept;

// The script the entity names: the resource_key (name, type 15) after its
// image, 0 without one. PCPACK_DIRECTORY: fou_SMG runs MP5, shield_energyrifle
// and sable_mercstunrifle run SABLE_MERCENERGYRIFLE, the others their own name.
[[nodiscard]] std::uint32_t weapon_script(const std::uint8_t* data, std::size_t size) noexcept;

// The effects the weapon's own script plays (the type-15 script of
// weapon_script): muzzle_effect / ricochet_effect / body_effect show the entities its
// constructor creates, and ricochet_effect also calls create_decal(name,
// position, seconds, normal). VERIFIED by disassembly of cop_pistol, MP5,
// merc_24mmAR, rich_fullauto, SABLE_MERCENERGYRIFLE and shield_energyrifle.
struct WeaponEffects {
    std::string muzzle, ricochet, body;  // entity names without the path
    // What muzzle_effect shows besides `muzzle`: fx_ratatat, the word of
    // SABLE_MERCENERGYRIFLE, sable_lift_gun and sable_merc_saw.
    std::vector<std::string> muzzle_more;
    std::string body_on_venom;           // instead of `body` when the hero hit is Venom: fx_vnm_nrghit
    std::string decal;
    float decal_seconds = 0.0f;  // 0 with a pool: stays until the pool reuses it
    int decal_pool = 0;
    // body_effect of SABLE_DARTGUN (CH_VWR_SABLE, S10_P4, V09_EXTRA_PACK): a
    // body hit less than kDartReach from the hero gets hero().poison(5, 2) and
    // raises kDartSignal. poison 0x66B650 -> 0x4C9130 with -|amount|: his hit
    // points go down that much over those seconds, and a new dart starts again.
    float poison = 0.0f, poison_seconds = 0.0f;
};
inline constexpr float kDartReach = 1.5f;
inline constexpr const char* kDartSignal = "S10_HIT_FROM_DARTGUN";
[[nodiscard]] WeaponEffects read_weapon_effects(const format::PcScriptExecutable& script);
// Whether an item without a script of its own name uses this one: four items
// hold the hash of another's (fou_SMG MP5, shield_energyrifle and
// sable_mercstunrifle SABLE_MERCENERGYRIFLE, SABLE_MERCSAW sable_merc_saw).
// VERIFIED, corpus. INFERENCE: that word is the item's script name.
[[nodiscard]] bool item_uses_script(const std::uint8_t* item, std::size_t size, std::uint32_t script_name,
                                    const format::PcScriptExecutable& script) noexcept;

// ---------------------------------------------------------------------------
// Firing.
// ---------------------------------------------------------------------------

// NATIVE: separate the street weapon's damage response from the ALS attack
// category. A flame stream ticks much faster than a victim can recover.
enum class GunImpact { Heavy, SmallArms, Flame };
[[nodiscard]] GunImpact gun_impact(const GunData& gun, std::uint32_t item, bool boss) noexcept;
struct HeroGunResponse {
    float flame_wait = 0;
    void advance(float seconds) noexcept;
    bool takes(GunImpact impact) noexcept;
};

struct GunState {
    std::int32_t ammo = -1;
    std::optional<float> pending;  // seconds left of `delay` (0x501260)
    bool firing = false;           // +0x10C bit 13, only a kLoopMuzzle gun
    float wait = 0.0f;             // +0x138 seconds to the next shot of the burst

    explicit GunState(const GunData& gun = {}) noexcept : ammo(gun.ammo) {}

    enum class Result { kNothing, kFire, kReload };
    // 0x501260: starts the delay; a trigger while one is pending is ignored.
    Result trigger(const GunData& gun) noexcept;
    // 0x5012E0, once per frame: the delay, then the next shot of a burst every
    // `rate`. The wait starts again whole after each shot, so a frame holds one
    // shot at most and the cadence rounds up to whole frames.
    Result tick(const GunData& gun, float dt) noexcept;
    // vt+0x300 = 0x4CD6A0: ends the burst. 0x454A90 calls it when the current
    // move stops (0x4573C0, 0x4569B6, 0x467100), unless the next one fires too.
    // True when a burst was running.
    bool release() noexcept {
        held_aim.reset();
        return std::exchange(firing, false);
    }

    // Resolve the attacker's aim once per burst, before per-pellet spread.
    Vec3 burst_aim(GunImpact impact, const Vec3& aim, RetailRand& aim_rand) noexcept;

private:
    std::optional<Vec3> held_aim;
    // Head of 0x5007B0: an empty clip refills (event RELOAD) and that trigger
    // shoots nothing; both wait `rate` before the next shot.
    Result shoot(const GunData& gun) noexcept;
};

// 0x4F66AB: with kGunFacing the shot leaves along the gun's facing unless the
// target direction lies within aim_cone; otherwise exactly at the target.
[[nodiscard]] Vec3 aim_direction(const GunData& gun, const Vec3& to_target, const Vec3& gun_facing) noexcept;

// 0x4F6B50: tilt by (2r-1)*spread/2 about the up axis, then roll by 2*pi*r
// about the original direction. Draws two rand().
[[nodiscard]] Vec3 spread_direction(const Vec3& direction, const Vec3& up, float spread, RetailRand& rand) noexcept;

// A bullet in flight (0x4DCEE0 spawn, 0x4F5D50 advance).
struct Bullet {
    Vec3 position{}, origin{}, direction{};
    float speed = 0.0f;
    float remaining = 0.0f;
    int hold = 2;  // frames before it moves (0x4DCF3F)

    // Returns false once its reach is spent. `from`/`to` is the segment to
    // test this frame (empty while it holds).
    bool advance(float dt, Vec3& from, Vec3& to) noexcept;
    // Start of the visible trail: `length` metres behind, never before the origin.
    [[nodiscard]] Vec3 tail(float length) const noexcept;
};
[[nodiscard]] Bullet make_bullet(const GunData& gun, const Vec3& muzzle, const Vec3& direction) noexcept;

// First hit of a segment with a vertical capsule standing at `feet`; the
// fraction along the segment. The victim volume is the caller's.
[[nodiscard]] std::optional<float> segment_hits_capsule(const Vec3& from, const Vec3& to, const Vec3& feet,
                                                        float height, float radius) noexcept;

// 0x51DD90: aim point of a thrown item. With homing > 0 the target is led by
// its own velocity for min(distance / speed, 0.75) seconds.
[[nodiscard]] Vec3 projectile_aim(const ProjectileData& data, const Vec3& from, const Vec3& target,
                                  const Vec3& target_velocity) noexcept;

// 0x4C9E60 / 0x5019B0: launch velocity of magnitude `speed` that lands on
// `to` under 9.8 * gravity; the shorter of the two flight times. Out of reach:
// 45 degrees up.
[[nodiscard]] Vec3 ballistic_velocity(const Vec3& from, const Vec3& to, float speed, float gravity) noexcept;

struct Projectile {
    Vec3 position{}, velocity{};
    float fuse = 0.0f;
    float gravity = 0.0f;
    // Returns true when the fuse runs out this step.
    bool advance(float dt) noexcept;
};
// 0x5298C0: the first launch direction (straight, or the arc). Draws one
// rand() for the fuse (0x5499BD).
[[nodiscard]] Projectile launch(const ProjectileData& data, const Vec3& from, const Vec3& aim, RetailRand& rand) noexcept;

}  // namespace openusm::world::weapon
