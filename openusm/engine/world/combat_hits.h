#pragma once

// Retail melee hit test and the victim's reaction request, ported from the PC
// executable (USM.exe, image base 0x400000). Evidence labels:
// VERIFIED = read from the disassembly; INFERENCE = argued from names or usage;
// UNKNOWN = not recovered, never defaulted here.
//
// ---------------------------------------------------------------------------
// 1. The hit window (combat_state, vtable 0x87AFC0)
// ---------------------------------------------------------------------------
// VERIFIED, PC_EXE: combat_state activate (0x456CD0) calls vt+0x5C = 0x4721E0,
// which registers event callbacks on the owner actor (0x4EE860):
//   ATTACK_BEGIN (string_hash 0x95B780) -> 0x472160
//   ATTACK_END   (0x95AC10)             -> 0x468330
//   ATTACK (0x95AAAC) and ANIM_ACTION (0x95A968) -> 0x456390
//   (see TargetedStrike in combat_rules.h for the separate incoming path).
// The event carries a string_hash parameter (event+0xC, read by 0x55E840)
// naming a child node of the actor; 0x4CCC90 looks it up in the actor's
// sorted named-child table (actor+0xC8, count u16 at +0xCC, binary search
// 0x4C19C0). ATTACK_BEGIN pushes {node, node world position} onto the vector
// combat_state+0xC4 (count +0xC8, data +0xCC, 16-byte entries, push_back
// 0x48E1B0, no duplicate check); ATTACK_END erases the first entry whose node
// matches (0x468330). A node name that does not resolve is ignored by both.
// The names are in the packs' clips: hands, feet, the bosses' PELVIS, THIGH,
// SPINE2, tentacles... No enemy of the street has one: they strike directed.
//
// check_for_hits (0x477290, combat_state vt+0x44) runs every combat_state
// frame (0x456AD0, after the homing update vt+0x40) and returns at once while
// the node vector is empty (+0xC8 <= 0): the hit window is exactly the time
// between ATTACK_BEGIN and ATTACK_END. There is no frame range, no reach
// constant and no facing test anywhere in this path.
//
// 0x468410 samples the hit points (cap 100, the caller's stack buffer): for
// each node in order, append its current world position (abs_po row +0x30);
// if |previous - current|^2 > (1.5 * r)^2 (0x87E708 = 1.5) also append the
// midpoint previous + (current - previous) * 0.5 (0x870D44, 0x4684E4); then
// store previous = current. r = results.field_3c (move+0x40).
//
// For every damage_interface in the global vector 0x95A660 whose owner is not
// the attacker, 0x468740 (vt+0x48) tests:
//   a. |attacker_position - victim_position|^2 < (r + 30)^2       (0x87EEC0)
//   b. victim id (entity+0x1C) not in the hit set combat_state+0xD4
//   c. the sample nearest the victim position (strictly smaller wins, first
//      on ties, seeded with 1e8 = 0x87EEBC) has distance^2 < (r + 10)^2
//      (0x871D34)
//   d. 0x4685B0: a sphere of radius r at that sample overlaps the victim's
//      collision volume (0x447FC0: |p - c|^2 < (r + R)^2, strict):
//        - victim has a collision geometry (entity+0x54): one sphere at the
//          victim position, R = geometry vt+0x1C;
//        - else if entity flag byte +0x4 bit 2 and the child list +0xFC is
//          not empty: every child with a geometry, centre = child position +
//          geometry vt+0x18 (an offset), R = geometry vt+0x1C; any overlap;
//        - else the entity's own sphere: R = vt+0x28, centre = vt+0x2C.
//      A character's geometry is a collision_capsule (vtable 0x882CE0, ctor
//      0x524CD0). compute_dimensions 0x515F20 builds it from the entity's
//      visual sphere (centre C, radius V): base = C + up * V/8, end = base +
//      up * V/2, radius = V/4; its bounding radius 0x516080 is half the axis
//      plus the radius, so R = V/2 (capsule_hit_radius). V (0x4CC780) is the
//      mesh sphere radius (nglMesh+0x30) times the render scale times a flag
//      factor that is 1 for every character read (GANG_SKIN_BASE, GMU_COP_THIN,
//      SHOCKER, RHINO, VENOM, ULTIMATE_SPIDERMAN). The hero replaces his own
//      capsule every locomotion activate (0x68A440), and the ends follow the
//      bones each frame (0x5D7170). For Spidey the base is the mean of L CALF
//      0.5, R CALF 0.5 and PELVIS 1, the end that of HEAD 3 and SPINE 1, radius
//      0.65; 0x687B70 is everybody else's (CALF 0.5 + 0.5, PELVIS 2.5, SPINE2).
//      Only a boss's sweep on the hero uses it (hero_capsule_hit_radius).
// On success 0x4567B0 applies the combo hit (world/combat_rules.h) with that
// sample as the hit point, and check_for_hits appends the victim id to +0xD4
// (push_back 0x48E8B0). When the victim is the actor named by the attacker's
// brain parameter COMBAT_TARGET (0x96C1B4), it also sends {0x36, 2.0f}
// through ALS layer 0 vt+0xC (meaning UNKNOWN, not ported).
//
// Hit-set reset: UNKNOWN. +0xD4 is written only by that push_back, and
// emptied only by the constructors (0x471DE0, 0x471EC0), un_mash (0x471F60)
// and the destructor (0x4681F0). activate 0x456CD0, deactivate 0x4573C0,
// frame 0x456AD0, 0x4689E0 and the event callbacks never touch it. State
// objects are created once per AI graph (0x6C4C60 -> factory 0x42AB60).
// HitSet::reset() is provided; when to call it is the caller's decision and
// is NOT retail evidence.
//
// Pedestrians (0x72E100, called by check_for_hits with the same samples): for
// each entry of the list 0x96D274..0x96D278 whose PEDESTRIAN inode
// (0x96C16C) is not dead (+0xD1):
//   |attacker - pedestrian|^2 < (r + 30)^2, id not in the second set
//   combat_state+0xE4, then the FIRST sample with
//   |sample - pedestrian position|^2 < (0.75 + r)^2 (0x9391CC = 0.75) hits:
//   hit points (+0xB4) -= results.field_20 (no DAMAGE_MOD), <= 0 -> 0 and
//   dead; the pedestrian's combat_inode (if any) gets react vt+0x124 with
//   category "Wounded_Upper" (0x96C034), not forced; the id joins +0xE4.
//
// ---------------------------------------------------------------------------
// 2. The victim's reaction request (combat_inode)
// ---------------------------------------------------------------------------
// VERIFIED: apply_damage (0x4FDBD0) finds the victim's combat_inode and calls
// vt+0x124 = 0x467700 (shared by every combat_inode vtable) with
//   (results.field_8, results.field_4, results.field_c, move_class,
//    attacker id, &direction, force = 1)
// where direction is the global 0x95A764 for a type-1 hit with an attacker
// (a .bss vector; INFERENCE: zero). 0x467700:
//   1. category = vt+0xF4(field_8, field_4, move_class); the default 0x445390
//      returns field_8 unchanged, and so do Silver Sable's 0x6F0D90 (vtable
//      0x87D460) and Wolverine's 0x6F89B0 (0x87E088).
//   2. 0x454B60 request_hit_reaction(category, field_4, move_class, attacker,
//      direction, false, force)  -> see request_hit_reaction().
//   3. vt+0x128(field_8, field_4, field_c, move_class, attacker, &direction,
//      0, force). The base 0x4677F0 (vtables 0x87BBD0, 0x87BD00, 0x87D700) is
//      ported in base_react(); 11 other combat_inode classes override it. The
//      bosses' are in world/boss_graph: Carnage 0x72A120, Electro 0x7085D0,
//      the Shocker 0x71E980, Venom 0x728900, Wolverine 0x72CC80, and the
//      Rhino's punch 0x6E36F0 in world/enemy_ai. The Goblin's 0x6E9360 only
//      adds what his flag 0x4000 does (GoblinInode). 0x467D40 is the
//      thug's block (world/enemy_combat), 0x7115C0 Silver Sable's and 0x726EF0
//      the Beetle's dodge (both in world/boss_graph); 0x68F8C0, a pedestrian's,
//      is the base one plus the word to who feeds on him (0x104, 0x454EA0).
// The pending category is read back by combat_inode vt+0xF0 (0x445310 ->
// 0x48AF10: +0x90 when +0x88 != -1) and vt+0xF8 (0x4453A0 -> 0x48AF60: +0x94
// when +0x8C != -1); 0x690540 copies the pending record into the reacting AI
// state. How long the victim stays in the reaction (stun), and whether a
// reaction becomes a knockdown or a launch, is decided by the ALS category the
// move data names (field_8 e.g. "Wounded_Big_Right") and its clip: no code in
// this chain converts one category into another. The states that play it, its
// end, the get-up and the defeat are in world/victim_reaction.h.
//
// ---------------------------------------------------------------------------
// 3. als::orientated_react (mocomp class 0x204, vtable 0x878690)
// ---------------------------------------------------------------------------
// VERIFIED: activate (vt+0x18 = 0x4A24B0) stores the actor, sets +0x10 = 10.0
// (use UNKNOWN) and a first-frame flag. The per-frame body (vt+0x24 =
// 0x4A2240), on the first frame only, reads ALS float params 55 and 57
// (0x37, 0x39; 56 is read and discarded) and, when |(-p55, 0, -p57)|^2 > 1e-4
// after normalising, rebuilds the actor matrix looking along that direction
// with up = (0,1,0) at the current position (0x5BD050 -> 0x4E1100); otherwise
// it calls 0x49FBC0, which changes nothing. Every frame it then applies the clip's root
// motion (vt+0x2C) and records the frame delta (actor vt+0x280). So the
// victim snaps once to face along -(p55, p57) and the knockback distance and
// speed are the animation's own root motion. VERIFIED: hit_react writes params
// 55..57 with the stored direction +0xA4, victim - attacker (0x6AF55C), so the
// victim faces the attacker (world/victim_reaction.h).
//
// ---------------------------------------------------------------------------
// 4. Subdual
// ---------------------------------------------------------------------------
// VERIFIED: 0x4C8AF0 only adds and clamps (max +0x224 first, then min +0x220);
// nothing fires when it fills. Its one predicate found, 0x4C8B90, is
//   subdual > 1e-4 && hit_points < 1e-4.
// VERIFIED: hit_react and unconscious ask it to choose the final subdued state
// over unconscious (0x6B00F0, 0x6A4C1A); see world/victim_reaction.h.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "world/combat_motion.h"
#include "world/combo_system.h"

namespace openusm::world::combat {

// ---- constants ------------------------------------------------------------
inline constexpr std::size_t kMaxHitSamples = 100;   // 0x47732F push 0x64
inline constexpr float kSampleGapScale = 1.5f;       // 0x87E708
inline constexpr float kSampleMidpoint = 0.5f;       // 0x870D44
inline constexpr float kBroadPhasePad = 30.0f;       // 0x87EEC0
inline constexpr float kNearestSamplePad = 10.0f;    // 0x871D34
inline constexpr float kNearestSeed = 1.0e8f;        // 0x87EEBC
inline constexpr float kPedestrianHitRadius = 0.75f; // 0x9391CC
inline constexpr float kRetailRadiusDefault = 0.3f;  // results.field_3c ctor default (combo_system.h)
inline constexpr float kReactionDirEpsilon = 1.0e-4f;  // 0x8711FC (|dir|^2 test)
inline constexpr float kNormalizeEpsilon = 1.0e-10f;   // 0x86F854 (0x4016C0)
inline constexpr std::int32_t kClearedMoveClass = 0x12;  // 0x454E50
inline constexpr std::uint32_t kOrientatedReactClass = 0x204;
inline constexpr std::uint32_t kReactDirParamX = 55;  // 0x37
inline constexpr std::uint32_t kReactDirParamZ = 57;  // 0x39

// ---- 1. hit window --------------------------------------------------------

// One entry of combat_state+0xC4 (16 bytes: node, previous position).
struct HitNode {
    std::uint32_t node = 0;  // the ATTACK_BEGIN parameter (child-node name hash)
    Vec3 previous{};
};

class HitWindow {
public:
    // ATTACK_BEGIN: push {node, its current world position}. Pass nothing when
    // the actor has no child of that name (0x472189 skips).
    void attack_begin(std::uint32_t node, const Vec3& world_position);
    // ATTACK_END: erase the first entry with this node (none: no-op).
    void attack_end(std::uint32_t node);
    [[nodiscard]] bool open() const noexcept { return !nodes_.empty(); }
    [[nodiscard]] const std::vector<HitNode>& nodes() const noexcept { return nodes_; }
    void clear() noexcept { nodes_.clear(); }  // ctor / dtor only in retail

    // 0x468410. `current` holds the current world position of nodes()[i]
    // (same order, same size). Updates every previous position.
    std::vector<Vec3> sample(const std::vector<Vec3>& current, float radius,
                             std::size_t cap = kMaxHitSamples);

private:
    std::vector<HitNode> nodes_;
};

// combat_state+0xD4 (combo victims) / +0xE4 (pedestrians): entity ids.
class HitSet {
public:
    [[nodiscard]] bool contains(std::uint32_t id) const noexcept;
    void insert(std::uint32_t id);  // push_back, as retail (no dedupe)
    void reset() noexcept { ids_.clear(); }  // retail reset site UNKNOWN
    [[nodiscard]] std::size_t size() const noexcept { return ids_.size(); }

private:
    std::vector<std::uint32_t> ids_;
};

struct Sphere {
    Vec3 center{};
    float radius = 0.0f;
};

// The victim as 0x468740 / 0x4685B0 see it. Fill `volumes` with:
//   collision geometry:  { {position, geometry radius} }
//   compound (children): one sphere per child with geometry
//   neither:             { {entity sphere centre, entity sphere radius} }
struct HitVictim {
    std::uint32_t id = 0;   // entity+0x1C
    Vec3 position{};        // abs_po row +0x30
    std::vector<Sphere> volumes;
};

enum class HitReject : std::uint8_t {
    None,
    OutOfBroadPhase,   // a
    AlreadyHit,        // b
    NoSampleNear,      // c
    NoOverlap,         // d
};

struct HitTest {
    bool hit = false;
    HitReject reject = HitReject::None;
    std::size_t sample_index = 0;  // valid when hit
    Vec3 hit_point{};              // samples[sample_index]
};

// 0x447FC0: |p - c|^2 < (r1 + r2)^2.
[[nodiscard]] bool spheres_overlap(const Vec3& p, float r1, const Vec3& c, float r2) noexcept;

// 0x468740 without the side effects (does not insert into `hit_set`).
[[nodiscard]] HitTest test_hit_candidate(const std::vector<Vec3>& samples, const Vec3& attacker_position,
                                         float radius, const HitVictim& victim, const HitSet& hit_set) noexcept;

struct ComboHit {
    std::size_t victim_index = 0;
    Vec3 hit_point{};
    bool is_combat_target = false;  // the {0x36, 2.0} ALS message is sent
};

// check_for_hits 0x477290, victims part: one call per combat_state frame.
// Victims whose id equals `attacker_id` are skipped. Each hit is appended to
// `hit_set`; the caller then applies world::combat::apply_combo_hit and
// react_to_hit for each returned victim, in order.
std::vector<ComboHit> check_for_hits(HitWindow& window, const std::vector<Vec3>& node_positions,
                                     std::uint32_t attacker_id, const Vec3& attacker_position, float radius,
                                     const std::vector<HitVictim>& victims, HitSet& hit_set,
                                     std::optional<std::uint32_t> combat_target_id = std::nullopt);

struct Pedestrian {
    std::uint32_t id = 0;
    Vec3 position{};
    float hit_points = 0.0f;  // PEDESTRIAN inode +0xB4
    bool dead = false;        // +0xD1
    bool skipped = false;     // list entry byte +5 set, or 0x68F680 false: not tested
};

struct PedestrianHit {
    std::size_t index = 0;
    Vec3 hit_point{};
    bool killed = false;
};

// 0x72E100 with the samples of the same frame. `damage` = results.field_20.
std::vector<PedestrianHit> check_pedestrian_hits(const std::vector<Vec3>& samples, const Vec3& attacker_position,
                                                 float radius, float damage, std::vector<Pedestrian>& pedestrians,
                                                 HitSet& pedestrian_set);

// 0x515F20 / 0x516080: the bounding radius of a character's capsule, from the
// radius of his mesh sphere. Its centre is the actor's position.
[[nodiscard]] constexpr float capsule_hit_radius(float mesh_radius) noexcept {
    const float half_axis = 0.5f * mesh_radius * 0.5f;     // 0x870D44, 0x5160AA
    return half_axis + 0.25f * mesh_radius;                // 0x87E6F0
}

// The hero's own capsule (0x68A440), whose ends follow his bones each frame
// (0x5D7170): from the mean of L CALF 0.5, R CALF 0.5 and PELVIS 1 to that of
// HEAD 3 and SPINE 1, radius 0.65. The bounding radius, as above (0x516080).
inline constexpr float kHeroCapsuleRadius = 0.65f;
[[nodiscard]] float hero_capsule_hit_radius(const Vec3& left_calf, const Vec3& right_calf, const Vec3& pelvis, const Vec3& head,
                                            const Vec3& spine) noexcept;

// 0x4685B0 for a victim that is one entity (no children with geometry).
// The shape is what its ENTITY resource carries (format/entity_geometry.h):
//   Capsule: 0x4685BE, the entity position and vt+0x1C of the capsule;
//   Mesh:    0x4685BE too, and vt+0x1C of a cg_mesh is 0x5603E0, the radius of
//            node 0 of its COLL image (+0x1C). The offset of that sphere is not
//            applied here (only the children branch reads vt+0x18);
//   Visual:  0x468703, no geometry: the entity's own sphere, vt+0x28 = 0x4CC780
//            (the mesh sphere radius, nglMesh+0x30) and vt+0x2C = 0x4E31F0 (its
//            centre, nglMesh+0x20, in the world). The flag factor of 0x4CC780
//            (1, 0.75, 0.6 or 0.4) is taken as 1: UNKNOWN for props.
enum class VictimShape : std::uint8_t { Capsule, Mesh, Visual };
[[nodiscard]] constexpr Sphere victim_volume(VictimShape shape, const Vec3& entity_position, float mesh_sphere_radius,
                                             const Vec3& mesh_sphere_center, float collision_radius) noexcept {
    if (shape == VictimShape::Capsule) return {entity_position, capsule_hit_radius(mesh_sphere_radius)};
    if (shape == VictimShape::Mesh) return {entity_position, collision_radius};
    return {mesh_sphere_center, mesh_sphere_radius};
}

// The move fields the hit test reads.
[[nodiscard]] inline float hit_radius(const combo::ComboMove& move) noexcept { return move.results_field_3c; }

// ---- 2. reaction request --------------------------------------------------

// combat_inode +0x81..+0xB0 (pending reaction record).
struct PendingReaction {
    bool busy = false;               // +0x81: base_react cancels and returns true
    bool hit_gate = false;           // +0x82: blocks unforced hit requests
    bool special_gate = false;       // +0x83: blocks unforced special requests
    bool hit_latch = false;          // +0x85 (copied from +0x82)
    bool special_latch = false;      // +0x86 (copied from +0x83)
    std::int32_t hit_stamp = -1;     // +0x88 frame stamp, -1 = none
    std::int32_t special_stamp = -1; // +0x8C
    std::uint32_t hit_category = 0;      // +0x90 ALS category to play
    std::uint32_t special_category = 0;  // +0x94
    std::uint32_t attacker_category = 0; // +0x98 (results.field_4)
    std::int32_t move_class = 0;         // +0x9C
    std::uint32_t attacker_id = 0;       // +0xA0
    Vec3 direction{0.0f, 0.0f, 1.0f};    // +0xA4
    bool flag_b0 = false;                // +0xB0
};

struct ReactionRequest {
    std::uint32_t category = 0;           // string_hash; 0 = empty (INFERENCE: hash of null)
    std::uint32_t attacker_category = 0;
    std::int32_t move_class = 0;
    std::uint32_t attacker_id = 0;
    Vec3 direction{};                     // zero for combo hits
    bool flag_b0 = false;
    bool force = true;                    // combo hits pass 1
    // Resolved attacker position; when absent the zero-direction fallback is
    // skipped (0x454C08).
    std::optional<Vec3> attacker_position;
    Vec3 victim_position{};
    std::int32_t frame_stamp = 0;         // ds:0x95C770 +0x164
};

// 0x4016C0: normalise when |v|^2 > 1e-10, else unchanged.
[[nodiscard]] Vec3 retail_normalize(const Vec3& v) noexcept;

// 0x454B60. Returns false when nothing was stored.
bool request_hit_reaction(PendingReaction& r, const ReactionRequest& q) noexcept;
// 0x454CE0 (same shape on +0x8C/+0x94/+0x83/+0x86). Unlike 0x454B60 it
// stores the payload (+0x98..+0xB0) unconditionally (0x454DFF).
bool request_special_reaction(PendingReaction& r, const ReactionRequest& q) noexcept;
// 0x454E50.
void clear_hit_reaction(PendingReaction& r) noexcept;

struct HitReactionInput {
    std::uint32_t reaction = 0;           // results.field_8
    std::uint32_t attacker_category = 0;  // results.field_4
    std::uint32_t avoid_category = 0;     // results.field_c
    std::int32_t move_class = 0;          // results.field_24
    std::uint32_t attacker_id = 0;
    Vec3 direction{};
    bool force = true;
    std::optional<Vec3> attacker_position;
    Vec3 victim_position{};
    std::int32_t frame_stamp = 0;
    // vt+0xE8 (0x4547E0): the victim's ALS has a category == attacker_category.
    bool victim_has_attacker_category = false;
    // BASE_AI of the victim: feed_reject_als_cat (0x9587E4; 0 without it) and
    // feed_burst_damage (0x958E28).
    std::uint32_t feed_reject_category = 0;
    float feed_burst_damage = 15.0f;
};

enum class BaseReact : std::uint8_t {
    Busy,             // +0x81: cleared, vt+0x100 (not ported), true
    Special,          // special request with avoid_category, then cleared, true
    FeedRejected,     // Feed_Loop_By_Venom on a victim with feed_reject_als_cat, true
    None,             // false
};

struct HitReactionResult {
    bool hit_requested = false;  // 0x454B60 stored
    BaseReact base = BaseReact::None;
    bool returned = false;       // vt+0x128's return value
    float attacker_burst = 0.0f;  // FeedRejected: hit points the attacker loses
};

// 0x467700 with the default category remap and the base vt+0x128 (0x4677F0).
HitReactionResult react_to_hit(PendingReaction& r, const HitReactionInput& in) noexcept;

// Build the input from a move (combat_rules' field names).
[[nodiscard]] HitReactionInput reaction_input_for(const combo::ComboMove& move, std::uint32_t attacker_id,
                                                  const Vec3& attacker_position, const Vec3& victim_position,
                                                  std::int32_t frame_stamp) noexcept;

// ---- 3. orientated_react --------------------------------------------------

// 0x4A2240 first frame: the facing the actor snaps to, from ALS params 55/57,
// or nullopt when the 0x49FBC0 branch (UNKNOWN) runs instead.
[[nodiscard]] std::optional<Vec3> orientated_react_facing(float param55, float param57) noexcept;

// ---- 4. subdual -----------------------------------------------------------

// 0x4C8B90.
[[nodiscard]] bool subdual_defeat(float subdual, float hit_points) noexcept;

}  // namespace openusm::world::combat
