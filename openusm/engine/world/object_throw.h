#pragma once

// N11: objects and cars that are lifted over the head and thrown: Venom's (the
// player) and those of the bosses' layer prop_throw_layer (states 0xBD, 0xBA,
// 0xBB, 0x142). The props of a path node (THROW_PROPS, 0xB9) are world/prop_throw.
//
// VERIFIED (USM.exe):
//  * who: the interaction inode takes the interactions of mode 3 only with the
//    AI parameter interact_throwable_enabled (0x46E1B0 -> 0x463980, 0x958508).
//    AI tables: VENOM and RHINO_PHASE2 have it; Spider-Man's have not, so he
//    never throws an object;
//  * which: 0x479900 -> 0x4DFEE0, the nearest object whose box holds the hero
//    and that is ahead of him, with button 0 pressed;
//  * how (state 0x142: activate 0x450F00, frame 0x463130): Prep_Throw_Prop up
//    to its ANIM_ACTION or its end (0x4632B0), the object goes to the left prop
//    hand; Throw_Prop up to its ANIM_ACTION (0x485D60), it leaves with the
//    velocity of 0x463520 and the gravity factor 2; the state ends with that
//    category (0x4755E0). Whoever is struck first drops it (0x475400).

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace openusm::world::object_throw {

using Vec3 = std::array<float, 3>;

inline constexpr float kGravityFactor = 2.0f;   // physical_interface +0xD0, 0x485D60
inline constexpr float kGravity = 9.8f;
inline constexpr float kGoneAfter = 60.0f;      // 0x463490 (0x42700000): a lifted vehicle's life

// PCPACK_DIRECTORY: the interaction box (its corner and the opposite one, in
// the object's frame), the mass and the hit points of an entity.
struct Kind {
    std::string_view name;
    Vec3 high, low;
    float mass;
    float hit_points;  // 0: it has no damage_interface and never breaks
    bool vehicle;
};
// By entity name without its directory, any case. Null: the packs give it no
// throw interaction.
[[nodiscard]] const Kind* find_kind(std::string_view entity) noexcept;
// The same for what a room places, known by hashes only: the entity that takes
// its place when it breaks (<kind>_PROP) or its mesh (<kind>000).
// PCPACK_DIRECTORY: they name all 56 of CE_INT_A and ZG_INT_A..D.
[[nodiscard]] const Kind* find_furniture(std::uint32_t broken, std::uint32_t mesh) noexcept;

// 0x4DFEE0: the point is inside the box of an object that stands at `object`
// and looks along `yaw`.
[[nodiscard]] bool in_reach(const Kind& kind, const Vec3& object, float yaw, const Vec3& self) noexcept;
// ... and the object is not behind him (0x87EEF0, cosine of 90 degrees).
[[nodiscard]] bool is_ahead(const Vec3& self, const Vec3& forward, const Vec3& object) noexcept;

// 0x463520: 15 m/s up to 10 m, 30 m/s from 20 m on; the target's own speed is
// not looked at.
[[nodiscard]] Vec3 velocity(const Vec3& object, const Vec3& target) noexcept;
// 0x4829A0: with no target, 30 m ahead and 10 m up.
[[nodiscard]] Vec3 open_aim(const Vec3& self, const Vec3& forward) noexcept;
// 0x46DA10: which of the targets the script offers (add_selectable_target) a
// throw goes to: the scripted one when it is among them, else the one nearest
// to the middle of the picture, left or right. INFERENCE: the angle about the
// world's up axis; retail turns it about the camera's.
struct Offered {
    std::uint32_t id = 0;
    Vec3 position{};
};
[[nodiscard]] std::optional<std::uint32_t> choose_offered(const Vec3& eye, const Vec3& look, const std::vector<Offered>& offered,
                                                          std::uint32_t scripted) noexcept;
// 0x4EC730: what a body of that mass takes from a contact, by the speed along
// its normal.
[[nodiscard]] float impact_damage(float mass, float normal_speed) noexcept;

// The scripts' prop_physics_collision(entity,entity,vector3d,vector3d), which
// 0x4EC730 calls on who is struck (PCPACK bytecode).
struct Response {
    std::string_view who;       // character directory, a prefix
    float damage;
    const char* category;
    bool cars_only;
    int remembers;              // the last objects that struck him do so once
};
[[nodiscard]] const Response* response(std::string_view character) noexcept;

// An explosion: CAR_PROP_PHYSICS_FX of CITY_ARENA (apply_radius_damage
// 0x54A670, apply_radius_subdue).
inline constexpr float kExplosionRadius = 6.0f, kBlastDamage = 15.0f, kBlastSubdue = 0.5f;
inline constexpr const char* kBlastCategory = "Wounded_Upper_Big";

// A car with no hit points left (0x4FD5B0 -> 0x4FACA0): entity::DESTROYED, its
// script's begin_smoking(entity), and its damage_interface's +0xF8 seconds
// later start_prop_physics_action, the explosion. PCPACK_DIRECTORY: 1.5 s in
// vcl_modcar, vcl_checkercab and vcl_hummer.
inline constexpr float kBurnSeconds = 1.5f;
// begin_smoking: fx_fire_1m on the member HOOD, up to half a metre off along x
// and z, and whoever plays loses 1 every three frames within 1 m of it.
inline constexpr float kFireRadius = 1.0f, kFireDamage = 1.0f, kFireEvery = 3.0f / 60.0f;
inline constexpr Vec3 kHood{0.0257f, 0.1978f, 2.1029f};  // vcl_modcar's skeleton

// The unsuited Electro listens to what is thrown (throw_event 0x485F42, inode
// 0x71F6E0): faster than 0.5 m/s and within 3 m of him it takes his shield
// (0x708A00 -> 0x707D70, entity flag 0x4000) and calls his script's
// vehicle_collision(entity,vector3d): 25 - 1 of WOUNDED_CAR, once per thing.
inline constexpr float kUnshieldRadius = 3.0f, kUnshieldSpeed = 0.5f, kUnshieldDamage = 24.0f;
[[nodiscard]] bool takes_shield(const Vec3& from, const Vec3& to, const Vec3& speed, const Vec3& him) noexcept;

// ---- The state 0x142 ------------------------------------------------------

struct Lift {
    enum class Phase : std::uint8_t { kIdle, kPrepare, kHeld, kFree, kOver };
    Phase phase = Phase::kIdle;
    bool threw = false;
    void start() noexcept { phase = Phase::kPrepare; threw = false; }
    void stop() noexcept { phase = Phase::kIdle; }
    [[nodiscard]] bool running() const noexcept { return phase != Phase::kIdle && phase != Phase::kOver; }
    // One frame: `action` when the clip crosses ANIM_ACTION, `done` when its
    // category has ended. True when the phase changed.
    bool step(bool action, bool done) noexcept;
};

// ---- prop_throw_layer -----------------------------------------------------

struct Candidate {
    std::uint32_t id = 0;
    Vec3 position{};
    float up = 1.0f;          // its up axis, y
    bool broken = false;      // no hit points left
    float yaw = 0.0f;
    float half_width = 1.0f, half_length = 1.0f;  // from its middle to its sides
};
struct SelectInput {
    Vec3 self{}, target{};
    float min_distance = 0.0f, max_distance = 30.0f;  // min_dist, max_dist of the state
    // Something solid between two points, and a free place to stand on.
    std::function<bool(const Vec3&, const Vec3&)> clear;
    std::function<bool(const Vec3&)> standable;
};
struct Selection {
    std::uint32_t id = 0;
    Vec3 object{}, stand{};  // where to pick it up from
};
// 0x6C9540 / 0x6C91E0.
[[nodiscard]] std::optional<Selection> select(const std::vector<Candidate>& objects, const SelectInput& in);

inline constexpr float kApproachRadius = 1.5f;    // 0x6CF850 approach_radius
inline constexpr float kApproachTime = 10.0f;     // time_out
inline constexpr float kApproachSplit = 10.0f;    // approach_dist
[[nodiscard]] float approach_speed(float distance) noexcept;  // approach_speed_fast 3, _slow 1

}  // namespace openusm::world::object_throw
