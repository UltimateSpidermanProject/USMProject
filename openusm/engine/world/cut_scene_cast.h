#pragma once

// ---------------------------------------------------------------------------
// openusm - what the retail cut_scene_player DOES with a CUT (format/cut_scene
// holds the resource layout). N05: the effects a segment applies when it
// starts and the release of its actors when it ends. U21: which scene-anim
// clips are drawable objects, which model a bound actor shows and which
// rigid-track matrix carries each child mesh of a conglomerate.
//
// Provenance (PC USM.exe, addresses are provenance only):
//   segment start gate            0x741220 (time of day at 0x74142F..0x74143F)
//   play_current_segment          0x7414E0
//   us_lighting_switch_time_of_day 0x408790 (g_TOD 0x91E000, index 0..3 only)
//   enable_civilians              0x6C3240 = game flag 0x88 (0x5B87D0); the SLF
//                                 native enable_civilians(num) 0x677940 calls it
//   traffic::enable_traffic       0x6D33C0 (0x937FF4; create 0x6D1CC0 / destroy 0x6CCF60)
//   stop                          0x740660 (restores both at 0x7407A9..0x7407D2)
//   clean_up_finished_segment     0x73FFB0 (release of bound actors)
//   cast spawner                  0x73E440 (spawn flags +0x40, vehicle children)
//   scene-anim instance binder    0x73F9A0 (via callback 0x7410B0)
//
// Every rule is tagged VERIFIED (read from the disassembly / measured on the
// corpus), INFERENCE (reasoned, the reason is given) or UNKNOWN.
// Pure logic module: no I/O, no retail process, no reference source.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "format/conglomerate_nodes.h"
#include "format/cut_scene.h"
#include "format/pcmesh.h"
#include "world/vehicle_appearance.h"

namespace openusm::world::cut_cast {

// ---------------------------------------------------------------------------
// N05: segment start.

// What starting a segment does to the world, in retail order.
struct SegmentEffects {
    // seg+0x08 when >= 0 is passed to us_lighting_switch_time_of_day 0x408790
    // (start gate 0x74142F..0x74143A, VERIFIED). That function writes g_TOD
    // and shows the matching sky dome only for 0..3 (0x4087B4..0x4087BB,
    // VERIFIED); any other value changes nothing.
    std::optional<std::size_t> time_of_day;
    // seg+0 || seg+6 -> 0x5104E0(0) and 0x96F7C0 = 1; else 0x96F7C1 = 1
    // (0x741521..0x741540, VERIFIED branch). Meaning of 0x5104E0 UNKNOWN.
    bool flag_5104e0_off = false;
    // !seg+2: the player's +0x08 list is cleared (0x74154D..0x741568, VERIFIED).
    bool clear_player_list = false;
    // !seg+4 -> enable_civilians(false) (0x741875..0x741880, VERIFIED).
    bool civilians_off = false;
    // !seg+5 -> enable_traffic(false) (0x74188D..0x741898, VERIFIED): the
    // traffic cars are destroyed (0x6D33DF -> 0x6CCF60).
    bool traffic_off = false;
    // seg+6 -> the hero is suspended (0x741815..0x74186B, VERIFIED calls):
    // AI +0x3DC = 0 and controller off (0x449350), vfunc +0x1B8(1), and on its
    // physical interface flags +0x0C bit 1 set (0x4BDE70) and bit 0 cleared
    // (0x4BDE50). The names of those bits are UNKNOWN.
    bool hero_suspended = false;
    // seg+0x94: segment audio, started when non-zero (0x7418B3, VERIFIED).
    std::uint32_t sound_hash = 0;
};
[[nodiscard]] SegmentEffects segment_effects(const format::CutSegment& segment) noexcept;

// enable_civilians / enable_traffic as the player sees them. play() saves the
// current values and stop() writes them back (0x7407A9..0x7407D2, VERIFIED
// restore; the save is the +0xD7..+0xD9 bytes it reads).
struct WorldToggles {
    bool civilians = true;
    bool traffic = true;
};
[[nodiscard]] WorldToggles apply_segment(WorldToggles current, const SegmentEffects& effects) noexcept;

// ---------------------------------------------------------------------------
// U21: scene-anim clip roles.

enum class ClipRole {
    Camera,       // kind 0x10000, rig "camera"
    Panel,        // kind 0x300, rig "panel"
    Character,    // kind 0x10003: a skinned actor
    PageCamera,   // kind 0x10200 on the GAME page_camera rig (comic page layout)
    MorphSlider,  // kind 0x10200 on the "morph" rig (morph slider poses)
    EventMarker,  // kind 0x10200 driving an ENTITY_EVENT (no mesh in the corpus)
    Object,       // kind 0x10200 driving an entity with geometry
    Other,
};
// rig_hash: first word of the clip's rig row; spawn_class: the class hash of
// the actor's CUT entry (0 when none). ENTITY_EVENT is a marker class: the
// corpus has 53 ENTITY rows and 55 skeletons named entity_event and no mesh
// of that name (VERIFIED, test_cut_scene_cast corpus case).
[[nodiscard]] ClipRole classify_clip(std::uint32_t kind, std::uint32_t rig_hash, std::uint32_t spawn_class) noexcept;

// Model names an actor bound by name is drawn with, most specific first.
// INFERENCE order: the retail spawns the entry class (0x73E440) or uses the
// world entity of that name; the viewer has no named world-entity registry,
// so the entity's model is looked up by resource name:
//   1. the entry's class (props: the mesh is named like the class, e.g. MP5_IGC)
//   2. the entry's model path basename (+0x44, e.g. characters\mary_jane\mary_jane)
//   3. the resolved instance name (e.g. VCL_REDCAR)
//   4. the clip's rig (the skeleton the clip was authored on, e.g. peter_parker)
struct ModelCandidate {
    enum class Source { SpawnClass, EntryModelPath, InstanceName, Rig };
    Source source = Source::Rig;
    std::uint32_t hash = 0;
};
// instance_hash is the clip's own name hash (clip +0x08), used when the
// binding found no entry (the clip may name a hash with no known string).
[[nodiscard]] std::vector<ModelCandidate> model_candidates(const format::CutActorBinding& binding,
                                                           std::uint32_t instance_hash, std::uint32_t rig_hash);
[[nodiscard]] const char* model_source_name(ModelCandidate::Source source) noexcept;

// The rigid-track matrix that carries a conglomerate child. The child record's
// bone (+0x42) counts the entity itself as 0, so child bone b is track matrix
// b-1. INFERENCE from two measurements: the largest DRAWN child bone of
// every corpus conglomerate with a same-named skeleton is within that
// skeleton's matrix count (test corpus case; helper nodes such as AI covers
// carry larger bones and are never drawn),
// and on VCL_MODCAR the hand-fitted S01 table equals b-1 for 14 of 14 meshes.
[[nodiscard]] std::optional<std::size_t> child_track_matrix(std::uint16_t child_bone,
                                                            std::size_t track_matrices) noexcept;

// ---------------------------------------------------------------------------
// U21: cast spawn setup for vehicles (0x73E440 after the spawn, spawn_flags
// = entity_class_entry +0x40). VERIFIED:
//   bit0 clear           nothing
//   bit0, bit1 clear     0x6C25D0: random colour (0x938190) and two group draws
//   bit0 and bit1        police: POLICE_GEAR shown (0x73E57F..0x73E58C) and the
//                        N1 / T2 groups shown, N2 / N5 / T1 / T3 hidden (0x7328C0
//                        hides: +4 |= 0x80000000; 0x732940 shows: &= 0x7FFFFFFF)
struct ChildVisibility {
    std::string name;
    bool visible = true;
};
enum class SpawnSetup { None, RandomVehicle, PoliceVehicle };
[[nodiscard]] SpawnSetup spawn_setup(std::uint32_t spawn_flags) noexcept;
// The named children 0x73E440 shows or hides for the police setup, in call
// order. Empty for the other setups.
[[nodiscard]] std::vector<ChildVisibility> police_vehicle_children();
// The IFL frame the police setup locks a child at: the whole entity gets
// ifl_lock(1) (vtable +0x268 = 0x4D08A0, called at 0x73E598 with 1; it
// recurses into the children at 0x4D08E4..0x4D0933, INFERENCE from the
// loop), then N1_XTRAS_NOTINT and T2_XTRAS_NOTINT are locked back to 0
// (0x732A00 with 0). child_name is the conglomerate child's name hash.
[[nodiscard]] std::uint16_t police_ifl_frame(std::uint32_t child_name) noexcept;

// The random vehicle setup 0x6C25D0 (cast spawner, spawn flags bit 0 without
// bit 1, VERIFIED call at 0x73E440's vehicle branch). Three rand() draws in
// order: colour ftol(rand * 13/32768) into car_colors 0x938190, then a front
// and a rear draw ftol(rand * 3/32768) (0x8A5AE4 / 0x8A4A38, VERIFIED).
// The front draw shows one of the rows N1 / N2 / N5 and hides the other two
// (0x6BB260, rows at 0x96CAB8: N_D, N_P and N take the colour, the windows
// and extras white); the rear draw one of T1 / T2 / T3 (0x6BB350, rows at
// 0x96D208: T_XTRAS white, then T with the colour). Then BODY is shown with
// the colour and POLICE_GEAR hidden (0x6BB1E0 with string_hash globals
// 0x96D35C "BODY", 0x96D358 "POLICE_GEAR"). Every child call is 0x6BB1E0
// (show/hide vfunc +0x44, +0x1F0, tint vfunc +0x1C0 when shown, damage 0):
// kSetPart in world/vehicle_appearance. All VERIFIED (0x6C25D0..0x6C27D5).
[[nodiscard]] VehicleAppearance cut_random_vehicle_appearance(const format::RandDraw& rand);

// The drawn pieces of a cut object: each non-LOD mesh with the rigid-track
// matrix that carries it. A conglomerate (an ENTITY with drawn children)
// gives one piece per child, bound to the non-LOD meshes in order
// (format/conglomerate_nodes) and carried by child_track_matrix; the police
// setup removes the children 0x73E440 hides. A model without drawn
// children (ROOKIE_COPGUN, BACKPACK: an ENTITY with none, or no ENTITY)
// is carried as a whole by matrix 0 of its single-bone "ENTITY" rig
// (INFERENCE: those rigs have exactly one matrix, corpus case).
// A model without an ENTITY whose rig has `matrices` = its pieces + 1 gives
// each piece the next bone after the root. VERIFIED on DG_INT_A_WOLV_DOOR
// (DG_INT_A), the bar's double door: fakeroot, frame, door01 (-1.25) and
// door02 (+1.25), and the leaves hang from x = 0 to 1.25 and 0 to -1.25.
// ValidationFailed when the children do not bind to the meshes or a child
// bone is 0.
struct ObjectPart {
    std::size_t mesh = 0;
    std::size_t matrix = 0;
    std::uint32_t child_name = 0;  // 0 when not a conglomerate child
    std::uint32_t color = kCarColors[0];  // render colour (vfunc +0x1C0), car_colors layout
};
// `look` (random setup) decides the children's visibility and colour; a
// child it does not name keeps the defaults (shown, white).
[[nodiscard]] Result<std::vector<ObjectPart>> object_parts(const std::vector<format::ConglomerateNode>& nodes,
                                                           const format::Pcmesh& mesh, SpawnSetup setup,
                                                           const VehicleAppearance* look = nullptr, std::size_t matrices = 1);

// ---------------------------------------------------------------------------
// N05: a cut camera's lens. Every view goes through 0x53A930 (reached from the
// fov setter 0x53FFF0/0x53FFF4, which stores 0x95FC5C): it builds the
// projection with 0x587DA0(fov, height/width of the view's viewport, ...),
// which writes _11 = 1/tan(fov/2) and _22 = _11 / (height/width). So the
// angle a cut camera clip carries is HORIZONTAL across its viewport
// (VERIFIED 0x53A9C4..0x53AA4C, 0x587DA0..0x587DE4). The full-screen view is
// the fixed 640x480 view (camera agent, 0x76E020/0x76E030); a comic panel's
// view is the panel. This returns the vertical angle of that viewport.
[[nodiscard]] float lens_vertical_fov(float horizontal_fov, float height_over_width) noexcept;
// The full-screen 4:3 case.
inline constexpr float kRetailViewHeightOverWidth = 480.0f / 640.0f;
// A comic panel's view takes only the angle of its camera, never a drawing
// distance (0x73A278..0x73A2D7), and a panel narrower than 1.333 (0x8AA8FC)
// narrows it: 2 atan(tan(fov/2) * 0.75 * width/height) (0x73A2AE..0x73A2CA),
// so it shows no more above and below than a 4:3 one. VERIFIED.
[[nodiscard]] float panel_horizontal_fov(float camera_fov, float height_over_width) noexcept;

// NATIVE: an actor a scene has no use for yet is parked in his rest pose, arms
// straight out, and does not move for the whole packet. In the PC corpus only
// Venom is (V01_IGC1_2_PACK 9 packets of 9, PK_V09_OPENING_IGC 29 of 30; every
// *CUTSCENE*, *IGC* and *PANEL* pack read, 2026-12-25). The first stands in a
// tree of Central Park, in view through a gap of its leaves. Retail binds him
// (0x73F9A0) and has no test for it: whether he shows there is UNKNOWN; here he
// is not drawn. Hand and chest positions of each frame, in the same space.
[[nodiscard]] bool parked_in_rest_pose(const std::vector<std::array<float, 3>>& left_hand,
                                       const std::vector<std::array<float, 3>>& right_hand,
                                       const std::vector<std::array<float, 3>>& chest) noexcept;

// ---------------------------------------------------------------------------
// N05: the cut's anchor (CUT +0x3C). play (0x742323..0x7423EA, VERIFIED)
// finds the named entity, creates a hidden "nullo" entity at +0xCC and copies
// the anchor's world matrix into it (0x48AC20 -> 0x48C5C0); every bound actor
// is parented to that null (0x73FEF6 -> 0x4E0E50). So an anchored cut plays
// in the anchor's frame as it was when the cut started. Only hero, a script
// dummy (PN12_ANIM_DUMMY) and SAW3 are anchors in the corpus. INFERENCE: the
// camera and rigid clips share that frame (they come from the same scene
// anim), and an upright entity's frame is its position and yaw.
struct AnchorFrame {
    std::array<float, 3> origin{};
    float yaw = 0;  // local +Z maps to (sin yaw, 0, cos yaw)
};
[[nodiscard]] std::array<float, 3> anchor_point(const AnchorFrame& frame, const std::array<float, 3>& p) noexcept;
[[nodiscard]] std::array<float, 3> anchor_vector(const AnchorFrame& frame, const std::array<float, 3>& v) noexcept;
// A cut camera sample's rotation (x, y, z, w) in the anchor's frame. The
// viewer reads a sample's axes as the rows of the quaternion's matrix, so
// the frame's yaw is applied as q * conj(yaw).
[[nodiscard]] std::array<float, 4> anchor_camera_rotation(const AnchorFrame& frame,
                                                          const std::array<float, 4>& q) noexcept;
// The inverse of anchor_point / anchor_camera_rotation: a world pose expressed
// in the anchor's frame, so that anchoring it again gives the world pose back.
[[nodiscard]] std::array<float, 3> unanchor_point(const AnchorFrame& frame, const std::array<float, 3>& p) noexcept;
[[nodiscard]] std::array<float, 4> unanchor_camera_rotation(const AnchorFrame& frame,
                                                            const std::array<float, 4>& q) noexcept;
// A cut camera rotation (x, y, z, w) whose matrix rows two and three are the
// given up and forward (the convention the viewer reads cut cameras with:
// camera::adjust_geometry_pipe uses rows two and one as forward and up).
[[nodiscard]] std::array<float, 4> camera_rotation_from_axes(const std::array<float, 3>& forward,
                                                             const std::array<float, 3>& up) noexcept;

// The districts a segment forces resident (segment +0x34: play_current_segment
// 0x7415C4 find_region, clears the lock bit at 0x7415D3, forces with 0x53FD30;
// undone at 0x740478 / 0x7404D9 / 0x7404FF), matched by name without case.
// Returns the indices of `district_names` that match, in segment order.
[[nodiscard]] std::vector<std::size_t> segment_region_indices(const format::CutSegment& segment,
                                                             const std::vector<std::string>& district_names);

// ---------------------------------------------------------------------------
// N05: release of an actor at the end of a segment (0x73FFB0, VERIFIED).
//   spawned by the cut, entry keep (+0x24)  -> detached at its world pose,
//                                             end animation (+0x18, +0x1C)
//   spawned by the cut, not kept            -> destroyed (0x5D6F70)
//   pre-existing (the hero, world entities) -> detached at its world pose,
//                                             end animation of its entry or
//                                             (0, 0) without one
//   either detached kind with +0x25          -> absolute placement +0x28/+0x34
struct ActorRelease {
    bool destroy = false;
    bool detach = false;
    std::uint32_t end_anim = 0, end_anim_set = 0;  // vfunc +0x21C(anim, set)
    bool end_placement = false;
};
[[nodiscard]] ActorRelease actor_release(const format::CutEntityEntry* entry, bool spawned_by_cut) noexcept;

}  // namespace openusm::world::cut_cast
