// ---------------------------------------------------------------------------
// openusm - vertex morphs: PCMORPH sets, scene-anim morph sliders, VISEMEs
//
// Ultimate Spider-Man animates faces with vertex morph targets, never with
// face bones. Three formats feed one blend:
//
//   PCMORPH (generic key type 22)  the morph targets of a mesh, one named set
//                                  per mesh ("mary_jane000"), 40 frames each
//                                  in every IGC pack measured.
//   slider clip (scene anim)       a cut scene's "slider<entity>" clip on the
//                                  "morph" rig: one 12-byte pose per frame,
//                                  up to six (frame, weight/255) pairs.
//   VISEME (generic key type 50)   lip sync: per frame, 15 float weights,
//                                  weight i drives morph frame i+1.
//
// Retail (PC USM.exe), VERIFIED by disassembly:
//   nglBlendMorphs 0x7789B0(mesh, n, entries): for every mesh section and
//     every entry, nglMorphFrame::Apply 0x778950(section, i, weight, mask)
//     -> the section's vertex definition vt+0x10 (0x412D20 / 0x412A90 /
//     0x412FB0) -> run decoder 0x412DD0: position += weight * delta.
//     mask = morph section +4 (GetComponentMask 0x503A30); bit 0 = positions.
//   cut slider apply 0x7385D0 (vtable 0x8AA278 slot 2): pose from 0x744740,
//     bytes 0..5 frame indices (0xFF ends the list), bytes 6..11 weights,
//     weight = byte * (1/255) (0x871938). An index >= the set's frame count
//     aborts the whole apply.
//   lip sync apply 0x6C0EE0: frame = ftol(fps * time); past the last frame
//     the line is done; every nonzero weight i -> morph frame i+1, the raw
//     float as the weight. No interpolation between frames.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"
#include "format/pcmesh_decode.h"

namespace openusm::format {

inline constexpr std::uint32_t kPcmorphMagic = 0x204d4350u;  // "PCM "
inline constexpr std::uint32_t kPcmorphVersion = 0x601u;
inline constexpr std::uint32_t kPcmorphKeyType = 22u;
inline constexpr std::uint32_t kVisemeKeyType = 50u;

// One 136-byte section record of a morph frame.
struct PcmorphSection {
    std::uint32_t vertex_count = 0;  // +0
    std::uint32_t mask = 0;          // +4, bit 0: positions
    // Kind 2 (frame 0 of every set measured): absolute positions, which equal
    // the PCMESH bind positions (CORPUS, checked by bind_pcmorph).
    std::vector<std::array<float, 3>> absolute;
    // Kind 1: sparse deltas (vertex index within the section, delta).
    std::vector<std::pair<std::uint32_t, std::array<float, 3>>> deltas;
};

struct PcmorphFrame {
    std::uint32_t kind = 0;  // 2 = absolute, 1 = run-length deltas
    std::vector<PcmorphSection> sections;
};

struct PcmorphSet {
    std::uint32_t name_hash = 0;
    std::string name;
    std::vector<PcmorphFrame> frames;
};

struct Pcmorph {
    std::vector<PcmorphSet> sets;
};

// Strict parse of a PCMORPH payload (all offsets payload-relative).
// Directory entries whose type (word 0 >> 24) is not 3 are skipped.
[[nodiscard]] Result<Pcmorph> parse_pcmorph(const std::uint8_t* data, std::size_t size) noexcept;

[[nodiscard]] const PcmorphSet* find_pcmorph_set(const Pcmorph& morph, std::uint32_t name_hash) noexcept;

// A morph set bound to one decoded mesh: morph section i is PCMESH section i.
struct PcmorphBinding {
    std::vector<std::size_t> first_vertex;  // per morph section, in the decoded mesh
    std::size_t vertex_count = 0;           // decoded mesh vertices
    std::size_t morphed_vertices = 0;       // vertices any frame moves
};

// Checks every masked section of every frame against the mesh's section
// vertex counts, every delta index against its section, and that kind-2
// absolute positions equal the PCMESH positions.
[[nodiscard]] Result<PcmorphBinding> bind_pcmorph(const PcmorphSet& set, const DecodedPcMesh& mesh) noexcept;

struct MorphWeight {
    std::uint32_t frame = 0;
    float weight = 0;
};

// nglBlendMorphs positions: offsets[v] += weight * delta for every weighted
// kind-1 frame and every section whose mask bit 0 is set. offsets must hold
// binding.vertex_count entries. Kind-2 frames are not blended (UNKNOWN: no
// slider or viseme in the corpus selects one). Out-of-range frames are skipped.
void blend_pcmorph(const PcmorphSet& set, const PcmorphBinding& binding,
                   const std::vector<MorphWeight>& weights,
                   std::vector<std::array<float, 3>>& offsets) noexcept;

// ---- scene-anim morph slider ----------------------------------------------

using MorphSliderPose = std::array<std::uint8_t, 12>;

// Decodes a slider clip (scene clip bytes, rig "morph", kind 0x10200) whose
// rig has `tracks` tracks (1 for USMMorph). Generic block layout: frames
// +0x44, blocks +0x64, frames per block +0x68, track mask at +0x80, constants
// (u32 +0x54 bytes, aligned to u32 +0x58; content UNKNOWN), a block offset
// table, then raw 12-byte poses (CORPUS: 1,212 clips, every block exactly
// 12 bytes per frame).
[[nodiscard]] Result<std::vector<MorphSliderPose>> decode_morph_slider(const std::uint8_t* clip, std::size_t size,
                                                                     std::size_t tracks = 1) noexcept;

// True when a slider clip instance names this entity instance: the cut
// binds "slider<entity>" to the entity named by the rest of the string
// (INFERENCE from the classifier 0x73F9A0 and the corpus names, e.g.
// "slidermary_jane" / "mary_jane", "sliderhero" / "hero"). With only the
// retail hashes at hand: hash("slider" + X) = hash("slider") * 33^len(X)
// + hash(X) (mod 2^32), tried for len(X) 1..64.
[[nodiscard]] bool morph_slider_targets(std::uint32_t slider_instance, std::uint32_t entity_instance) noexcept;

// The 0x7385D0 weights of one pose. Empty when any listed index is >=
// set_frames (the retail apply aborts).
[[nodiscard]] std::vector<MorphWeight> morph_slider_weights(const MorphSliderPose& pose, std::size_t set_frames);

// ---- VISEME -----------------------------------------------------------------

struct Viseme {
    std::uint32_t count = 0;   // +0, weights per frame (15)
    std::uint32_t word1 = 0;   // +4 (11, meaning UNKNOWN)
    std::uint32_t frames = 0;  // +8
    std::uint32_t fps = 0;     // +0xC
    float threshold = 0;       // +0x10, 0x6C0BC0 tests it < time (meaning UNKNOWN)
    std::vector<float> weights;  // frames * count, from +0x18
};

[[nodiscard]] Result<Viseme> parse_viseme(const std::uint8_t* data, std::size_t size) noexcept;

// The 0x6C0EE0 weights at `seconds` into the line (empty when the row is
// all zero); *done is set once `seconds` is past the last frame.
[[nodiscard]] std::vector<MorphWeight> viseme_weights(const Viseme& viseme, float seconds, bool* done = nullptr);

}  // namespace openusm::format
