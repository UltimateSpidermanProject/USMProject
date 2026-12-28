#pragma once

#include <optional>
#include <string>

#include "format/pcmesh_decode.h"

namespace openusm::format {

struct PcanimEvent {
    std::size_t frame = 0;
    std::uint32_t name_hash = 0, target_hash = 0;
    std::vector<std::uint32_t> arguments;
};

struct PcanimCameraSample {
    std::array<float,3> position{};
    std::array<float,4> rotation{};
    float field_of_view = 0;
    float far_plane = 0;  // the bit-2 lens value; UNKNOWN: no view reads it as a distance (0x73A2D7 takes the angle alone)
};

// One bounded type 0x10000 scene clip. The low flag bits at +0x40 select the
// channel groups (PC 0x5F20C0 / 0x5F3990 / 0x5F3B30):
//   bit 0  six pose channels, rotation XYZ then position XYZ
//   bit 1  one lens channel, written to field_of_view
//   bit 2  one lens channel, written to far_plane
// A group whose bit is clear is not stored in the clip. The retail update
// (0x5F5C60) copies its caller's incoming pose and overwrites only the driven
// fields, so an undriven field keeps the caller's value. Here an undriven
// field is left at its PcanimCameraSample default (zero, and an all-zero
// rotation); use pcanim_camera_channels to tell it from a decoded zero.
[[nodiscard]] Result<std::vector<PcanimCameraSample>> decode_pcanim_camera(PcmeshBytes clip) noexcept;

// The clip's low flag bits (+0x40 & 0xF). Bit 3 is the retail gate that
// publishes the bit-2 channel into the camera pose (0x5F5E30); bits 0-2 are
// the stored channel groups above.
[[nodiscard]] Result<std::uint32_t> pcanim_camera_channels(PcmeshBytes clip) noexcept;

struct PcanimPanelSample {
    std::array<float,3> position{};
    std::array<float,4> rotation{};
    std::array<float,2> size{};
    float opacity = 0;
    std::uint32_t flags = 0;
};

// What a panel shows besides its camera: the other component slots of 0x736220
// (table 0x7365CC). Texture (slots 3, 4), its frame 0x735750 and names 0x7356B0.
struct PcanimPanelImage {
    struct Sample {
        std::array<float,4> rect{};  // where the picture lies in the panel, y up (0x7357F0)
        std::uint32_t index = 0;     // which of `names`
        float opacity = 0;
        std::uint32_t flags = 0;     // 1 shown, 2 the rect is in page units (0x743E80)
    };
    std::vector<std::string> names;  // four at most
    std::vector<Sample> samples;
};
// Colour (slots 7, 8; 0x735CD0): rgba, flags 2 = drawn. Gutter (slot 2; 0x7355D0):
// the border's width on each side, flags 1 outer line, 2 fill, 4 inner line.
struct PcanimPanelQuad {
    struct Sample {
        std::array<float,4> value{};
        std::uint32_t flags = 0;
    };
    std::vector<Sample> samples;
};
// Scissor (slot 1; 0x735560): two rects, flags 1 = the first one is on the page.
struct PcanimPanelScissor {
    struct Sample {
        std::array<float,4> rect{}, inner{};
        std::uint32_t flags = 0;
    };
    std::vector<Sample> samples;
};

// Colour map (slot 9; 0x735D60, 0x735E00): what the panel shows so far is turned
// into grey and the grey looked up in `texture` (0x73DA60).
struct PcanimPanelGrade {
    struct Sample {
        std::uint32_t index = 0;
        float opacity = 0;        // 0: off (0x735E23)
        std::uint32_t flags = 0;  // 1 on
    };
    std::uint32_t technique = 0;  // of the "Panel" shader 0x91E460; 4 in every panel
    std::string texture;
    std::vector<Sample> samples;
};
// How the actors of some cast lists are drawn (slots 10, 11; 0x735E80, 0x733680).
struct PcanimPanelCast {
    struct Sample {
        std::array<float,3> outline{}, fill{};
        float outline_width = 0;
        // 1 on, 2 their own ink line stays, 4 a second outline, 8 a flat
        // silhouette of `fill`, 16 one of the default colour, 64..1024 cast lists 0..4.
        std::uint32_t flags = 0;
    };
    std::vector<Sample> samples;
};

struct PcanimPanel {
    std::uint32_t name = 0;
    std::uint32_t first_frame = 0, last_frame = 0;
    std::uint32_t frame_count = 0;
    std::array<std::uint32_t,4> cameras{};
    std::size_t camera_count = 0;
    std::vector<PcanimPanelSample> samples;
    std::uint32_t slots = 0;            // bit i: component slot i is there
    std::vector<std::uint8_t> order;    // slots in drawing order (0x736540)
    std::array<PcanimPanelImage,2> images;
    // The camera components (slots 5, 6) hold the same record (0x735B20); their
    // names are `cameras`, the first camera_first[1] of them of slot 5.
    std::array<std::vector<PcanimPanelImage::Sample>,2> views;
    std::array<std::size_t,2> camera_first{};
    std::array<PcanimPanelQuad,2> colours;
    PcanimPanelQuad gutter;
    PcanimPanelScissor scissor;
    PcanimPanelGrade grade;
    std::array<PcanimPanelCast,2> casts;
};

// Public component data and PanelBase poses from one bounded type 0x300 scene clip.
[[nodiscard]] Result<PcanimPanel> decode_pcanim_panel(PcmeshBytes clip) noexcept;

struct PcanimPageSample {
    std::array<float,3> position{}, background{};
    std::array<float,4> rotation{};
    float field_of_view = 0, aspect = 0, near_plane = 0, far_plane = 0;
    bool orthographic = false;
};

// The type 0x10200 scene track using the page_camera skeleton from GAME.
[[nodiscard]] Result<std::vector<PcanimPageSample>> decode_pcanim_page(
    PcmeshBytes clip, PcmeshBytes skeleton) noexcept;

struct PcanimRigidTrack {
    std::size_t bones = 0;
    std::vector<std::array<float,16>> poses; // Frame-major world matrices.
    std::vector<std::uint16_t> action_frames; // ENTITY_EVENT's FAKEROOT/ANIM_ACTION records.
    struct Event {
        std::uint16_t frame = 0;
        std::uint32_t name = 0, target = 0;  // hashes: ANIM_ACTION, ATTACK...; the node
    };
    std::vector<Event> events; // Every record of ENTITY_EVENT, in file order.
};

struct PcanimTentaclePose {
    std::array<std::array<float,3>,6> points{};
    float diameter = 0;
};
// In the order used by TentaclesPoseDesc, with the tongue last (five controls
// for Venom, six for Carnage).
using PcanimTentacleFrame = std::array<PcanimTentaclePose,5>;
// Script CARNAGE, setup_tenticles(entity): "Bip01 " + each of these names.
enum class CarnageTubeBone : std::uint8_t { RCalf, LCalf, RHand, LHand, RClavicle, LClavicle, Spine2, Spine1, Spine,
                                            RUpperArm, LUpperArm, Head };

// The matrices a rigid clip of this skeleton gives (1 for a lone "ENTITY").
[[nodiscard]] Result<std::size_t> pcanim_rigid_matrices(PcmeshBytes skeleton) noexcept;
[[nodiscard]] Result<PcanimRigidTrack> decode_pcanim_rigid_track(
    PcmeshBytes clip, PcmeshBytes skeleton) noexcept;
[[nodiscard]] Result<std::vector<std::array<float,16>>> decode_pcanim_rig_rest(PcmeshBytes skeleton) noexcept;
// The joint of a generic skeleton that drives each bone of a skinned mesh.
// Eddie Brock's mesh keeps the prop hands beside the hands and his skeleton at
// the end. VERIFIED against the entity's own table (+0x40 bone, +0x42 joint + 1)
// wherever a pack has that entity.
[[nodiscard]] Result<std::vector<std::size_t>> decode_pcanim_mesh_bones(
    PcmeshBytes skeleton, PcmeshBytes mesh_bytes, const PcmeshMesh& mesh) noexcept;

// Skeleton output of each mesh bone, for the character files whose mesh lists
// its bones in another order (empty: the same order).
[[nodiscard]] std::vector<std::size_t> pcanim_moved_mesh_bones(std::uint32_t model, std::size_t bones);

// CPU skinning preview for compatible character, generic and pedestrian clips.
// The caller selects the TL8 and TL11 resources and checks the TL2/TL11 identity.
struct PcanimPreview {
    std::size_t frames = 0;
    std::size_t animated_bones = 0;            // Driven output slots in the mesh's palette.
    std::size_t animated_auxiliary_bones = 0;  // Driven outputs outside that palette.
    std::size_t influenced_vertices = 0;
    float duration = 0;
    bool torso_head = false;
    bool generic = false;
    bool pedestrian = false;
    // The clip supplies an arm layer. Its absent body pose uses the mesh bind pose.
    bool partial_pose = false;
    bool fk_arms = false;
    bool ik_arms = false;
    bool ik_legs = false;
    bool auxiliary_pose = false;
    bool finger_curls = false;
    std::string clip_name;
    std::vector<PcanimEvent> events;
    // Frame-major positions in the PCMESH coordinate space.
    std::vector<std::array<float, 3>> positions;
    // Optional frame-major normals. Vertices without a decoded normal have zeros.
    std::vector<std::array<float, 3>> normals;
    // Optional upper-spine origins for an inspector attachment, one per frame.
    std::vector<std::array<float, 3>> upper_spine;
    // BIP01 SPINE1 of the same chain: what the webs of his web attacks end on.
    std::vector<std::array<float, 3>> mid_spine;
    // Head joint origins from the torso chain, in the same space as positions.
    std::vector<std::array<float, 3>> head;
    // N05: the pelvis, the head and the upper spine (Bip01 Spine2) in full,
    // kBoneRows rows per frame (X, Y, Z, position of each; row vectors, the
    // space of positions). Empty without a torso chain, or without those names
    // in a generic skeleton (Rhino's).
    static constexpr std::size_t kBoneRows = 12;
    std::vector<std::array<float, 3>> bone_rows;
    // The other bones a blow or the hero's capsule asks for (ATTACK_BEGIN,
    // 0x68A440), one position per frame, by the hash of their name: thighs,
    // calves and feet, and in a generic skeleton also hands and neck.
    struct Joint {
        std::uint32_t name = 0;
        std::vector<std::array<float, 3>> at;
    };
    std::vector<Joint> joints;
    // The "camera_root" and "shake_root" helpers of the ArbitraryPO component
    // (character_anim_controller 0x4982D0 / 0x498310): the point the gameplay
    // camera follows and its shake offset, one per frame, in the actor's space.
    // Empty when the skeleton has no such helper.
    std::vector<std::array<float, 3>> camera_root, shake_root;
    // Final world-space pelvis matrix for a decoded torso clip.
    std::optional<std::array<float,16>> final_pelvis;
    std::vector<PcanimTentacleFrame> tentacles;
    // Carnage: the mesh-space matrices of the bones his script hangs its
    // twenty small tubes from (kCarnageTubeBones order), one set per frame.
    std::vector<std::array<std::array<float,16>,12>> script_tube_bones;
    // Finger component parents, one world-space attachment per frame.
    std::vector<std::array<float, 3>> left_hand;
    std::vector<std::array<float, 3>> right_hand;
    // What the hands hang from (BIP01 L / R FOREARM), one per frame.
    std::vector<std::array<float, 3>> left_forearm, right_forearm;
    // The ArbitraryPO nodes "bip01_l_prop_hand" / "bip01_r_prop_hand", what a
    // held item is attached to (item+0x100, attach 0x4C3760): one row-major
    // row-vector matrix per frame in mesh space. A skeleton without the node
    // (Silver Sable) gives the hand itself, which her items name.
    std::vector<std::array<float, 16>> left_prop, right_prop;
    // Clip header word 13 bit 0 (the clip loops).
    bool looping = false;
    // Root-motion node: the "fakeroot" component (FakerootEntCompDecomp,
    // vtable 0x8921C0), one ABSOLUTE transform per frame in the clip's root
    // space, row-major row-vector like PcrigJoint (rows 0-2 basis, row 3
    // position; the basis is built with the same quaternion convention as
    // the game's po, 0x588550). Empty when the clip stores no transform.
    // VERIFIED: the component writes no bone matrix (its BuildBoneMatrices
    // 0x5FB8A0 is `ret 0x10`), so `positions`/`normals` are NOT expressed
    // through it; they are already root-relative (PCANIM_REAL_CORPUS: the
    // pelvis carries no root translation). Retail only feeds the frame to
    // frame DELTA of this node to the actor (see pcanim_root_delta).
    std::vector<std::array<float,16>> fakeroot;
    // PerAnimData +0x00..+0x18: the root pose at t = duration (for a loop,
    // one frame past the last sample), used on a loop wrap.
    std::optional<std::array<float,16>> fakeroot_end;
    // The optional seventh fakeroot channel (StdPoseData +0x1C):
    // AE_Floor_Offset, how high the actor's origin stands over the floor, which
    // the anim controller gives to physical_interface 0x4BCC50 through
    // actor 0x4C0D90. PCANIM_REAL_CORPUS: 0.78223 in usmidl and usmrun, whose
    // meshes reach 0.779 and 0.786 below the origin. INFERENCE that the names
    // AE_Floor_Offset and "fakeroot" (generic controller) name this lane.
    std::vector<float> fakeroot_scalar;
    // Kept only on request (build_pcanim_preview keep_skin): the linear skin
    // behind `positions`, so a caller can deform a bind-space offset such as
    // a vertex morph (nglBlendMorphs 0x7789B0 moves the mesh's bind-space
    // positions, which the bones then deform). Per vertex up to four palette
    // slots and weights; per frame skin_slots row-vector deformation
    // matrices (inverse_bind * animated), frame-major.
    std::vector<std::array<std::uint16_t, 4>> skin_bones;
    std::vector<std::array<float, 4>> skin_weights;
    std::size_t skin_slots = 0;
    // The mesh the skin deforms, per vertex (pose_blend.h).
    std::vector<std::array<float, 3>> skin_base, skin_normal;
    std::vector<std::array<float, 16>> skin_deformation;
    // The slot of each PCMESH bone, where the rig orders them its own way.
    std::vector<std::size_t> skin_order;
};

// The height over the floor a clip tells at a frame cursor.
[[nodiscard]] std::optional<float> clip_floor_offset(const PcanimPreview& clip, float cursor) noexcept;

// The posed offset of a bind-space position offset at one vertex and frame
// of a preview built with keep_skin (unchanged offset without a kept skin).
[[nodiscard]] std::array<float, 3> pcanim_skin_offset(const PcanimPreview& preview, std::size_t frame,
                                                      std::size_t vertex, const std::array<float, 3>& offset) noexcept;

// The root delta the animation controller reports through vt+0x74
// (character_anim_controller vtable 0x880F90 -> 0x497FC0 ->
// skeleton vt+0x1C 0x7345A0 -> fakeroot GetTrajectoryData 0x5FBA30):
// current * inverse(previous), row-vector. The actor is then moved as
// actor = delta * actor (0x4A9410 / 0x4A93D6 -> 0x415A30).
[[nodiscard]] std::array<float,16> pcanim_root_delta(const std::array<float,16>& previous,
                                                     const std::array<float,16>& current) noexcept;
// The same delta across a loop wrap of a looping clip (whole-number part of
// the normalized time changed, previous time not 0): current * end *
// inverse(previous), with the clip's start pose taken as identity.
[[nodiscard]] std::array<float,16> pcanim_root_wrap_delta(const std::array<float,16>& previous,
                                                          const std::array<float,16>& end,
                                                          const std::array<float,16>& current) noexcept;

// Shared character banks carry the source skeleton identity. Verify the
// ordered component grammar before decoding on a different target rig.
[[nodiscard]] bool pcanim_character_layout_matches(PcmeshBytes source, PcmeshBytes target) noexcept;

// Source skeleton name for the observed NPC animation families.
[[nodiscard]] const char* pcanim_shared_npc_rig(std::uint32_t model_hash) noexcept;

struct PcrigJoint {
    std::string name;
    int parent = -1;
    // Native row-vector matrices. Bind is in mesh space, local is relative
    // to the parent, and inverse_bind maps mesh space to joint space.
    std::array<float, 16> bind{}, local{}, inverse_bind{};
};

// Render hierarchy for supported PC character component layouts.
// The caller matches the PCSKEL identity to the mesh resource.
// Output indices equal native palette indices.
[[nodiscard]] Result<std::vector<PcrigJoint>> export_classic_pc_rig(
    PcmeshBytes skeleton, PcmeshBytes mesh_bytes, const PcmeshMesh& mesh) noexcept;

// PCMESH supplies bind matrices and palette indices independently of PCSKEL.
// Export those slots in native order without inferring any parent links.
[[nodiscard]] Result<std::vector<PcrigJoint>> export_pcmesh_bind_rig(
    PcmeshBytes mesh_bytes, const PcmeshMesh& mesh) noexcept;

[[nodiscard]] Result<PcanimPreview> build_pcanim_preview(
    PcmeshBytes bank, std::size_t clip_index, PcmeshBytes skeleton,
    PcmeshBytes mesh_bytes, const PcmeshMesh& mesh, const DecodedPcMesh& geometry,
    PcmeshBytes source_skeleton = {}, bool include_normals = false, bool keep_skin = false) noexcept;

}  // namespace openusm::format
