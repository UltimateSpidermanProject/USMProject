#pragma once

// Terrain decals (stomp / landing marks, claw marks, bullet holes), ported
// from the PC executable (USM.exe, image base 0x400000) and the VENOM pack.
// Evidence labels: VERIFIED = read from the disassembly or measured in
// the corpus; INFERENCE = argued; UNKNOWN = not recovered, never defaulted.
//
// ---------------------------------------------------------------------------
// 1. The pool (decal_morphs::frame_advance 0x4CE1E0, creation 0x4EB470)
// ---------------------------------------------------------------------------
// VERIFIED: 30 slots of 16 bytes at 0x95AD50..0x95AF30 (both loops stop at
// 0x95AF30 / 0x95AF3C): +0x0 entity vhandle, +0x4 remaining seconds,
// +0x8 lifetime, +0xC "active" byte, +0xD "permanent" byte.
//
// Creation 0x4EB470(string_hash name, vector3d position, num lifetime,
// vector3d direction, entity* attach). Called by the script natives
// create_decal(str,vector3d,num,vector3d) 0x664340 (attach = 0) and
// attach_decal(str,vector3d,num,vector3d,entity) 0x6643B0, by the gun
// impact 0x466EF8 ("fx_dcl_bullethole", 30 s, VERIFIED push 0x41F00000) and
// by the per-surface footprint table 0x4EDCD0. In order:
//   a. probe_surface(position, 0.5) (0x4CE2C0, push 0x3F000000 at 0x4EB4E8):
//      no surface -> nothing is created.
//   b. angle = acos(n . (0,1,0)) (0x822320 = _CIacos), c = n x (0,1,0)
//      (0x4EB58D..0x4EB5D2, YVEC at 0x91FEBC).
//   c. the decal entity is spawned (0x5E0D40) and r = its radius (vt+0x28).
//   d. too close: any ACTIVE slot (+0xC, permanent ones included) whose
//      entity position p_old has |p_old - hit|^2 < 2 r^2 (r of the NEW decal)
//      -> the new entity is destroyed (0x4EB6BD..0x4EB762).
//   e. support axes: |angle| > 0.01 (0x870F1C): T = c x n, B = c (both NOT
//      normalised: their length is sin(angle)); otherwise T = (1,0,0)
//      (0x91FEB0), B = (0,0,1) (0x91FEC8) (0x4EB6E8..0x4EB7AC).
//   f. support: the four corners hit +- r T +- r B are each tested with a
//      segment from corner + 0.1 n to corner - 0.1 n (0x8820A4) against the
//      world (0x52EE20); one miss -> the entity is destroyed (0x4EBD04..0x4EBD6B).
//   g. the entity is placed at hit + 0.01 n (0x870F1C, 0x4EBD71).
//   h. orientation (row-vector matrix, p * M): M = identity; when the angle
//      is > 0.01 (double 0x882D68) M = rotation(c or, if |c|^2 == 0, X,
//      angle) (0x5BD4D0); a nonzero direction then spins the decal about
//      the surface (0x4EBE6E..0x4EC0E2, see orientation()).
//   i. slot: the first inactive slot; otherwise the non-permanent slot with
//      the smallest remaining time below 99999 (0x883C9C); otherwise slot 0.
//      The previous occupant's entity is destroyed. remaining = lifetime =
//      the argument; permanent = (lifetime == -1.0) (0x871934)
//      (0x4EC1D8..0x4EC2A1).
//
// Frame advance 0x4CE1E0(dt), every world frame (wds frame advance):
//   permanent slots are skipped; an active slot counts remaining -= dt; an
//   active slot with remaining < 0 destroys its entity and goes inactive
//   (fcomp 0.0 / test ah,5 / jp: equal to 0 is kept one more frame);
//   otherwise the entity's render colour alpha (vt+0x1C4 / vt+0x1C0, byte 3)
//   is set to ftol((1 - (1 - remaining/lifetime)^4) * 255 + 0.5)
//   (0x86F840 = 1, 0x871978 = 255, 0x870D44 = 0.5; 0x822160 truncates).
//
// ---------------------------------------------------------------------------
// 2. Who asks for a stomp / landing mark (Venom)
// ---------------------------------------------------------------------------
// VERIFIED, PCANIM_REAL_CORPUS (VENOM.PCPACK): the clips venbigjmplnd and
// venbigjmplnd2slide raise TERRAIN_FX at frame 2 on BIP01 L TOE0; the clip
// venfacepound raises TERRAIN_FX at frame 19 on BIP01 R PROPHAND.
// VERIFIED, PC_EXE: the terrain fx interface (vtable ending 0x883E08) queues
// the event's bone (callback 0x4ED9E0 on TERRAIN_FX 0x95AF60) and its frame
// advance 0x4EDA00 probes the bone's world position with probe_surface(pos,
// 0.5), reads the hit's terrain type (0x4BC9E0; INVALID_TERRAIN when the
// hit carries none) and calls the owner's script function
// terrain_fx_event(vector3d hit, string_hash terrain).
// VERIFIED, script VENOM.PCPACK "venom" (bytecode):
//   terrain_fx_event: terrain == "CONCRETE" ? concrete_landing(hit) :
//                                              default_landing(hit)
//   concrete_landing: create_decal("fx_decal_land", hit, 30, NULL_VECTOR)
//     then create_entity("effects\aeps\fx_vnm_jumpimpact") at hit
//   default_landing: only fx_vnm_jumpimpact
//   damageEffect (from make_wall_damage(entity)): the entity
//     fx_vnm_wallcrawldebris at each hand (a ring of 7), then per hand
//     create_decal("fx_venomclaw", hand, 60, hand - foot of that side).
// VERIFIED, who calls it: the hero entity (VENOM and VENOM_SPIDER.PCPACK,
//   type 8 record: event FX_SMALL, flags 0x00100020, function
//   make_wall_damage). 0x4DDB90 answers the animation event; flag 0x100000
//   lets it through only for the hero while his player controller's
//   locomotion mode (+0xC) is 2, crawling (0x449A50); 0x4D8D00 then runs
//   <function>(entity).
// NULL_VECTOR is shared script variable +0x1C0 = (0,0,0) (GAME.PCPACK
// script_sv "master").

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

namespace openusm::world::decal {

using Vec3 = std::array<float, 3>;
// Row-major, row-vector convention (p' = p * M): rows 0-2 the basis, row 3
// the translation, like the retail po.
using Matrix = std::array<float, 16>;

inline constexpr std::size_t kPoolSlots = 30;          // 0x95AD50..0x95AF30 / 16
inline constexpr float kProbeHalfExtent = 0.5f;        // 0x4EB4E8 push 0x3F000000
inline constexpr float kFlatAngle = 0.01f;             // 0x870F1C
inline constexpr float kSurfaceLift = 0.01f;           // 0x870F1C (0x4EBD71)
inline constexpr float kSupportReach = 0.1f;           // 0x8820A4
inline constexpr float kNoCandidate = 99999.0f;        // 0x883C9C
inline constexpr float kPermanentLifetime = -1.0f;     // 0x871934
inline constexpr float kNormaliseEpsilon = 1e-10f;     // 0x86F854 (0x4016C0)

// Venom script constants (VERIFIED, VENOM.PCPACK script "venom").
inline constexpr const char* kVenomLandDecal = "fx_decal_land";        // concrete_landing
inline constexpr float kVenomLandLifetime = 30.0f;                       // push 30 at 0x045F
inline constexpr const char* kVenomLandImpact = "fx_vnm_jumpimpact";     // effects\aeps\...
inline constexpr const char* kVenomLandTerrain = "CONCRETE";             // terrain_fx_event
inline constexpr const char* kVenomClawDecal = "fx_venomclaw";           // damageEffect
inline constexpr float kVenomClawLifetime = 60.0f;                       // push 60 at 0x043B
inline constexpr const char* kVenomClawEvent = "FX_SMALL";
inline constexpr const char* kVenomClawPuff = "fx_vnm_wallcrawldebris";  // effects\aeps\...
inline constexpr std::size_t kVenomClawPuffs = 7;                        // push 7 at 0x03C9

// US_Decal3D render node 0x407260 switches on the material's u32 +0x68:
//   0 -> 0x407715: no colour, no depth; where it passes LESSEQUAL the stencil
//        becomes 1, both faces
//   1 -> 0x4074FC: no colour; where the stencil is 1 it writes its own depth
//        whatever was there (ZFUNC ALWAYS) and the stencil becomes 0
//   2 -> 0x4072CB: ALPHABLENDENABLE 1, ALPHATESTENABLE 1 (ALPHAREF 0),
//        CULLMODE CW; drawn only when the byte 0x91E716 is set.
// Only mode 2 writes colour, inside the hole the others dug. VERIFIED
// (render/frame.h DecalMark, DecalHole).
inline constexpr std::size_t kDecalModeOffset = 0x68;
inline constexpr std::uint32_t kDecalColourMode = 2;
[[nodiscard]] std::optional<std::uint32_t> us_decal3d_mode(const std::uint8_t* material, std::size_t size) noexcept;

struct SurfaceHit {
    Vec3 point{}, normal{};
};
// A segment test against the world (retail 0x52EE20 on a line_info): the
// first surface between start and end, or nothing.
using SegmentQuery = std::function<std::optional<SurfaceHit>(const Vec3& start, const Vec3& end)>;

// 0x4CE2C0: the four segments tried, in order, until one hits: the cube
// diagonal (+h,+h,+h) -> (-h,-h,-h), its reverse, the diagonal
// (-h,+h,+h) -> (+h,-h,-h) and its reverse (0x48CA60 swaps the ends).
[[nodiscard]] std::array<std::array<Vec3, 2>, 4> probe_segments(const Vec3& position, float half_extent);
[[nodiscard]] std::optional<SurfaceHit> probe_surface(const Vec3& position, float half_extent,
                                                      const SegmentQuery& query);

// 0x5BD4D0: rotation matrix about `axis` (normalised inside) by `angle`,
// stored row-major as the column-vector rotation, so under p * M it turns
// points by -angle.
[[nodiscard]] Matrix rotation(const Vec3& axis, float angle);
[[nodiscard]] Matrix multiply(const Matrix& a, const Matrix& b);  // a then b (p * a * b)
[[nodiscard]] Vec3 transform_point(const Matrix& m, const Vec3& p);  // 0x501B20

// Steps e/h of the creation: the support axes and the orientation.
struct SupportAxes {
    Vec3 tangent{}, bitangent{};
};
[[nodiscard]] SupportAxes support_axes(const Vec3& normal);
[[nodiscard]] std::array<Vec3, 4> support_corners(const Vec3& hit, const Vec3& normal, float radius);
// The 3x3 rotation (translation zero) of a decal on `normal`, spun by
// `direction` (zero: no spin).
[[nodiscard]] Matrix orientation(const Vec3& normal, const Vec3& direction);

// 0x4CE26F..0x4CE292: the render-colour alpha byte.
[[nodiscard]] std::uint8_t fade_alpha(float remaining, float lifetime);

struct Decal {
    bool active = false;      // slot +0xC
    bool permanent = false;   // slot +0xD
    std::uint32_t name = 0;   // decal entity (retail string hash)
    float remaining = 0, lifetime = 0;
    float radius = 0;
    Matrix transform{};       // entity po: orientation + translation
    Vec3 position{};          // translation row (hit + 0.01 n)
    std::uint8_t alpha = 255; // render colour byte 3
};

enum class Outcome { Placed, NoSurface, TooClose, Unsupported, NoCapacity, InvalidLifetime, MissingModel };

[[nodiscard]] constexpr const char* outcome_name(Outcome result) noexcept {
    switch (result) {
    case Outcome::Placed: return "placed";
    case Outcome::NoSurface: return "no_surface";
    case Outcome::TooClose: return "too_close";
    case Outcome::Unsupported: return "unsupported";
    case Outcome::NoCapacity: return "no_capacity";
    case Outcome::InvalidLifetime: return "invalid_lifetime";
    case Outcome::MissingModel: return "missing_model";
    }
    return "unknown";
}
struct CreateResult {
    Outcome outcome = Outcome::NoSurface;
    std::optional<std::size_t> slot;
    bool evicted = false;  // the slot held an active decal that was destroyed
};

class Pool {
public:
    // 0x4EB470 for a world decal (attach == null). `radius` is the decal
    // entity's radius (vt+0x28).
    CreateResult create(std::uint32_t name, const Vec3& position, float lifetime, const Vec3& direction,
                        float radius, const SegmentQuery& query);
    // 0x4CE1E0.
    void frame_advance(float dt);
    [[nodiscard]] const std::array<Decal, kPoolSlots>& slots() const noexcept { return slots_; }
    [[nodiscard]] std::size_t live() const noexcept;

private:
    std::array<Decal, kPoolSlots> slots_{};
};

}  // namespace openusm::world::decal
