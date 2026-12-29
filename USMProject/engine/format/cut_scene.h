#pragma once

// CUT resource (generic PCPACK key type 57) and the rules of the retail
// cut_scene_player that plays it. A CUT is a real-time in-game cutscene (IGC):
// a cast of entities plus an ordered list of segments, each segment naming the
// scene-animation streams (TL10 / SCENE_ANIM 26) it plays.
//
// Provenance (PC USM.exe, recovered by disassembly; addresses are provenance
// only):
//   cut_scene::unmash                0x742930  (object 0x54 bytes)
//   cut_scene_segment::unmash        0x742680  (object 0xB0 bytes)
//   entity_class_entry::unmash       0x73F0F0  (object 0x88 bytes)
//   mAvlTree<entity_class_entry>     0x748A40  (node 0x14 + entry 0x88)
//   mVector<T>::unmash               0x748C90 / 0x6DBE70 / 0x7467F0 / 0x747CA0
//                                    / 0x747890 / 0x747920 / 0x4B1690
//   mString::unmash                  0x4209F0
//   mash_info_struct take/align      0x4208F0 / 0x41F7C0 / 0x41F780
//   cut_scene_player::play           0x742190
//   cut_scene_player::play_current_segment 0x7414E0
//   cut_scene_player::frame_advance  0x741EC0  (+ start gate 0x741220)
//   cut_scene_player::clean_up_finished_segment 0x73FFB0
//   cut_scene_player::stop           0x740660
//   scene-anim instance binder       0x73F9A0  (callback 0x7410B0)
//   entity name resolver             0x73A630 / entry lookup 0x73A500
//   cast spawner                     0x73E440
//   SLF natives: create_cut_scene 0x670AF0, end_cut_scenes 0x670C80,
//     is_cut_scene_playing 0x670CA0, cut_scene::wait_play() 0x670CF0,
//     cut_scene::wait_play(entity_list) 0x670D40.
//
// Every claim below carries a tag: VERIFIED (disassembly and/or a corpus
// measurement), INFERENCE (structure verified, meaning deduced) or UNKNOWN.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kCutSceneKeyType = 57;     // resource key type of a CUT (VERIFIED: create_cut_scene pushes 0x39)
inline constexpr std::uint32_t kSceneAnimKeyType = 26;    // SCENE_ANIM (VERIFIED: every streamed key carries 0x1A)
inline constexpr std::uint32_t kSceneAnimTlType = 10;     // TL10 rows of a PCPACK / SCNANIMS_PC.PAK
inline constexpr std::size_t kCutSceneObjectSize = 0x54;
inline constexpr std::size_t kCutSegmentObjectSize = 0xB0;
inline constexpr std::size_t kCutEntityEntrySize = 0x88;
inline constexpr std::size_t kCutTreeNodeSize = 0x14;

struct CutResourceKey {
    std::uint32_t hash = 0;  // string_hash
    std::uint32_t type = 0;  // resource key type
};

// Dialogue / lip-sync cue (entity_class_entry +0x74, 8-byte elements).
struct CutDialogueCue {
    std::uint32_t sound_hash = 0;  // +0 sound name hash, e.g. S02_01CN01_PET_INeedIt (VERIFIED by dictionary)
    std::uint32_t frame = 0;       // +4 INFERENCE: start frame (30 Hz); strictly follows the CNnn line order across actors
};

// entity_class_entry (0x88 bytes). Lives in the cut-wide cast tree (cut +0x00)
// and in each segment's tree (segment +0x84). Lookup by name hash searches the
// CURRENT SEGMENT's tree first, then the cut's (0x73A500, VERIFIED).
struct CutEntityEntry {
    std::size_t offset = 0;            // payload offset of the 0x88-byte image
    std::uint32_t name_hash = 0;       // +0x00 key of the tree (usually hash(name); LIST_n keys differ)
    std::uint32_t class_hash = 0;      // +0x04 entity type spawned when absent (0x73E440, VERIFIED); 0 = never spawned
    std::string name;                  // +0x08 mString: instance name (e.g. MARY_JANE, hero, LIST_0)
    std::uint32_t end_anim_hash = 0;   // +0x18 animation applied when the entity is released (vfunc +0x21C, 0x73FFB0) INFERENCE: e.g. Idle_No_Blend
    std::uint32_t end_anim_set_hash = 0; // +0x1C second argument of that call (e.g. usmIdl) INFERENCE: anim set
    std::uint32_t variant_hash = 0;    // +0x20 applied through variant_interface::apply_variant 0x4E0920 when non-zero (VERIFIED)
    bool keep_after_cut = false;       // +0x24 spawned entity survives the segment (else despawned) (VERIFIED 0x7400E7)
    bool has_end_placement = false;    // +0x25 set an absolute placement from +0x28/+0x34 at release (VERIFIED; 0 in the corpus)
    std::array<std::uint32_t, 6> end_placement_words{};  // +0x28..+0x3F raw (only meaningful with has_end_placement)
    std::uint32_t spawn_flags = 0;     // +0x40 bit0/bit1 select extra spawn setup in 0x73E440 (UNKNOWN meaning)
    std::string model_path;            // +0x44 mString e.g. characters\mary_jane\mary_jane
    std::string model_part;            // +0x54 mString e.g. body   (used by "slider" instances, 0x73F9A0)
    std::string model_variant;         // +0x64 mString e.g. 000    (used by "slider" instances)
    std::vector<CutDialogueCue> dialogue;  // +0x74 mVector
};

// camera_setup_entry (0x38 bytes, segment +0x5C).
struct CutCameraSetup {
    std::size_t offset = 0;
    std::string camera;          // +0x00 mString, e.g. camera02
    std::string target;          // +0x10 mString, e.g. ELECTRO_UNSUITED
    std::uint32_t hash_20 = 0;   // +0x20 string_hash (0 in the corpus) UNKNOWN
    std::array<std::uint32_t, 5> words_24{};  // +0x24..+0x37 raw; +0x34 is 1.0f in the corpus
};

// tracking_panel (0x7C bytes, segment +0x70): a comic panel that frames an entity.
struct CutTrackingPanel {
    std::size_t offset = 0;
    std::string entity;          // +0x00 mString, e.g. GREENGOBLIN, HERO, LIST_0
    CutResourceKey bone;         // +0x10 resource_key, e.g. BIP01 HEAD
    std::uint32_t panel_hash = 0;  // +0x18 string_hash, e.g. green_closeup
    std::array<std::uint32_t, 24> words_1c{};  // +0x1C..+0x7B raw floats/flags (layout UNKNOWN)
};

// cut_scene_segment (0xB0 bytes).
struct CutSegment {
    std::size_t offset = 0;
    // +0x00..+0x06 bools (VERIFIED uses in 0x7414E0):
    bool flag_0 = false;      // f0||f6: disable glass house (0x5104E0(0)); else marks 0x96F7C1 (INFERENCE)
    bool flag_1 = false;      // +1: player +0x08 list survives into the next segment (0x740072); list meaning UNKNOWN
    bool keep_list_8 = false; // +2: when false the player's +0x08 list is cleared at segment start
    bool flag_3 = false;      // UNKNOWN (always 0)
    bool keep_pedestrians = false;  // +4: when false 0x6C3240(0,0) at start, restored at stop (INFERENCE: peds)
    bool keep_traffic = false;      // +5: when false traffic::enable_traffic(false) 0x6D33C0 (VERIFIED callee)
    bool hero_suspended = false;    // +6: hero physics disabled for the segment (INFERENCE from 0x4BDE50/0x4BDE70)
    std::int32_t lighting_preset = -1;  // +0x08 when >= 0 passed to 0x408790 at segment start (INFERENCE: lighting)
    std::uint32_t replay_token = 0;     // +0x0C replay_info*; non-zero consumes 4 more bytes (0 in the corpus)
    std::vector<std::uint32_t> scene_anims;   // +0x10 table: hashes of resident TL10 scene anims (VERIFIED)
    std::vector<CutResourceKey> streamed_scene_anims;  // +0x20 keys streamed from SCNANIMS when cut.streamed
    std::vector<std::string> regions;   // +0x34 terrain region names that must be loaded (terrain::find_region 0x534920)
    std::vector<std::vector<std::string>> entity_groups;  // +0x48 four name lists (group 1..4; group 0 is the hero) INFERENCE: render/light groups
    std::vector<CutCameraSetup> cameras;     // +0x5C
    std::vector<CutTrackingPanel> panels;    // +0x70
    std::vector<CutEntityEntry> entities;    // +0x84 per-segment cast (model paths, dialogue)
    std::uint32_t sound_hash = 0;  // +0x94 segment audio (dialogue track); 0 = none (VERIFIED 0x7418B3)
    std::string name_98;           // +0x98 mString (empty in the corpus) UNKNOWN
    bool preload_regions = false;  // +0xA8 regions are loaded as one group before start (0x7395C0, VERIFIED)
    std::int32_t region_group = -1;  // +0xAC runtime id of that group (-1 serialized)
};

// cut_scene (0x54 bytes).
struct CutScene {
    std::vector<CutEntityEntry> cast;  // +0x00 mAvlTree<entity_class_entry>: entities spawned on demand
    std::vector<CutSegment> segments;  // +0x10 mVector<cut_scene_segment>, played in order
    bool skippable = false;       // +0x24 skip button ends the cut (0x741F9F, VERIFIED)
    bool keep_panel_overlay = false;  // +0x25 play() writes !this to panel system +0x65 (INFERENCE)
    bool disable_physics = false; // +0x26 game::enable_physics(false) during the cut (VERIFIED callee 0x515230)
    bool hide_hud = false;        // +0x27 HUD widgets hidden (fe_health_widget::SetShown 0x61A3F0) (VERIFIED callee)
    bool raise_events = false;    // +0x28 event_manager::raise_event at start and end (VERIFIED callee 0x4EE9F0)
    bool flag_29 = false;         // +0x29 panel-system +0x67 / camera setup (0x7409CA, 0x739906) UNKNOWN meaning
    float speed = 1.0f;           // +0x2C multiplies every frame dt (VERIFIED 0x74202D); 1.0 in the corpus
    bool capture = false;         // +0x30 debug "cut_scene_capture" at 30 fps; forces play_count 1 (VERIFIED)
    bool streamed = false;        // +0x31 scene anims streamed from SCNANIMS_PC.PAK by key (VERIFIED 0x741642)
    bool flag_32 = false;         // +0x32 UNKNOWN
    CutResourceKey end_camera;    // +0x34 entity switched to as game camera at stop when non-zero (VERIFIED 0x74074B)
    std::string anchor;           // +0x3C mString: entity every bound actor is parented to (0x73FEF6) e.g. hero
    std::int32_t play_count = 1;  // +0x4C times the segment list is played (VERIFIED 0x7421ED / 0x742138)
    std::size_t end = 0;          // bytes consumed: equals the payload size for every corpus row
};

// Unmashes a CUT payload exactly as cut_scene::unmash does. Fails unless the
// walk consumes every byte of the payload.
[[nodiscard]] Result<CutScene> parse_cut_scene(const std::uint8_t* data, std::size_t size) noexcept;

// ---------------------------------------------------------------------------
// Playback rules (pure).

// play() returns without playing when the cut has play_count 0 or no segment
// (0x7421B5..0x7421C5, VERIFIED).
[[nodiscard]] bool cut_scene_can_play(const CutScene& cut) noexcept;

// Remaining plays of the segment list: 1 when capture, else play_count (0x7421ED).
[[nodiscard]] std::int32_t cut_scene_play_count(const CutScene& cut) noexcept;

enum class SceneAnimSource {
    ResidentInPack,  // TL10 row of the CUT's own pack, matched by name hash (segment +0x10 table)
    StreamedPak,     // SCNANIMS_PC.PAK (cut::stream_anim_pack 0x96FB90), matched by key (segment +0x20)
};
[[nodiscard]] SceneAnimSource scene_anim_source(const CutScene& cut) noexcept;

// Name hashes of the scene-animation streams the segment starts together
// (all of them advance in parallel; 0x7414E0 / 0x741EC0).
[[nodiscard]] std::vector<std::uint32_t> segment_scene_anim_hashes(const CutScene& cut, const CutSegment& segment);

// Frame step: dt clamped to 0.1 s then multiplied by cut.speed (0x741EEF, 0x74202D).
inline constexpr float kCutSceneMaxFrameDt = 0.1f;
[[nodiscard]] float cut_scene_frame_dt(const CutScene& cut, float dt) noexcept;

// A segment is over when its panel animations report done AND every scene-anim
// instance has finished, or when a skip was accepted (0x7420C4..0x7420FB).
[[nodiscard]] bool cut_segment_finished(bool panel_anims_done, std::size_t active_streams, bool skipped) noexcept;

// What frame_advance does after clean_up_finished_segment (0x742102..0x742156).
struct CutAdvance {
    bool stop = false;            // stop(cut): end of the cut scene
    std::size_t next_segment = 0;  // valid when !stop
    std::int32_t plays_left = 0;
};
[[nodiscard]] CutAdvance cut_scene_after_segment(std::size_t finished_segment, std::size_t segment_count,
                                                 std::int32_t plays_left, bool skipped) noexcept;

// Skip is only honoured for skippable cuts (0x741F9F).
[[nodiscard]] bool cut_scene_accepts_skip(const CutScene& cut) noexcept;

// Instance-name binding of a scene-anim clip (0x73F9A0 on the clip's name
// string at clip +0x0C; prefixes compared case-sensitively with strncmp).
enum class CutBindingKind {
    Slider,      // "slider..."  -> morph slider object built from the entry's model strings
    PanelGame,   // "panel_game" -> the game-view panel
    Panel,       // "panel..."   -> comic panel by name
    PageCamera,  // "pagecam..." -> the page camera
    Entity,      // anything else -> world entity (existing, LIST_n, or spawned from the cast)
};
[[nodiscard]] CutBindingKind classify_cut_instance(std::string_view instance_name) noexcept;

// Name -> entity resolution for an Entity binding (0x73A630): the name is
// replaced by its entry's name when an entry exists (segment tree, then cast);
// a resolved name "LIST_<n>" selects element n of the entity_list passed to
// cut_scene::wait_play(entity_list). Other names are world entity names.
[[nodiscard]] const CutEntityEntry* find_cut_entity(const CutScene& cut, std::size_t segment,
                                                    std::uint32_t name_hash) noexcept;
[[nodiscard]] std::optional<std::size_t> cut_list_index(std::string_view resolved_name) noexcept;

enum class CutActorSource {
    ScriptList,      // LIST_n -> wait_play(entity_list)[n]
    WorldOrSpawn,    // existing world entity of that name; else spawned from the cast entry's class
    WorldOnly,       // existing world entity required (no entry with a class): "couldn't figure out" otherwise
};
struct CutActorBinding {
    CutActorSource source = CutActorSource::WorldOnly;
    std::string resolved_name;
    std::optional<std::size_t> list_index;
    const CutEntityEntry* entry = nullptr;
    std::uint32_t spawn_class = 0;  // class_hash when source == WorldOrSpawn
};
[[nodiscard]] CutActorBinding bind_cut_actor(const CutScene& cut, std::size_t segment, std::string_view instance_name);
// Same, with the clip's own name hash (clip +0x08); the retail looks entries up
// by hash, so e.g. clip BLACK_WEB finds the entry named LIST_0.
[[nodiscard]] CutActorBinding bind_cut_actor(const CutScene& cut, std::size_t segment, std::uint32_t name_hash,
                                             std::string_view instance_name);

// End of a segment for an actor (0x73FFB0). Actors spawned by the cut are
// despawned unless their entry says keep; kept and pre-existing actors are
// detached from the anchor at their current world pose and given the entry's
// end animation.
enum class CutActorEnd { DespawnSpawned, KeepDetached };
[[nodiscard]] CutActorEnd cut_actor_end(const CutEntityEntry* entry, bool spawned_by_cut) noexcept;

}  // namespace openusm::format
