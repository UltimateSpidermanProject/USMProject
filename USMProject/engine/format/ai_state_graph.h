// PC generic type-55 state graphs and type-56 BASE_AI metadata.
// SOURCE_CODE: base_ai_res_state_graph.h, mashed_state.h, param_block.h.
// DIFFERENTIAL: analysis/p2_n8_asg_field20_field1c_audit.py and its nested
// param walker. See docs/raw/P2-N8-STREAM-CONSTRUCTION-AND-BUFFER-PROVENANCE.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct AsgRange {
    std::size_t offset = 0;  // Relative to the explicitly bounded payload.
    std::size_t size = 0;
};

struct AsgParam {
    AsgRange range;
    std::uint32_t value_bits = 0;  // Raw union; never dereferenced as a pointer.
    std::uint32_t type = 0;
    std::uint32_t name_hash = 0;
    std::size_t tail_size = 0;
    std::array<std::uint8_t, 32> tail{};  // Only tail_size bytes are serialized.
};

struct AsgState {
    AsgRange range;
    // field_0, param-array presence token, field_8, name hash, flags, vtype.
    std::array<std::uint32_t, 6> words{};
    std::optional<std::array<std::uint32_t, 6>> param_array_words;
    std::vector<std::uint32_t> param_pointer_words;  // Opaque serialized slots.
    std::vector<AsgParam> params;
};

struct AsgBaseState {
    AsgRange range;
    // Includes raw vtype and word1/word4, whose meanings remain UNKNOWN.
    std::array<std::uint32_t, 7> words{};
};

struct AiStateGraph {
    std::size_t payload_size = 0;
    std::array<std::uint32_t, 13> header_words{};
    std::vector<AsgState> states;  // Serialized order; duplicates survive.
    std::size_t cursor_after_states = 0;
    std::vector<AsgBaseState> base_states;
    std::optional<AsgState> field_1c;
    // All byte-identical serialized states, not a retail-selected index.
    std::vector<std::size_t> field_1c_matches;
};

// Input: ONE pristine PC generic type-55 payload, with its exact directory
// size. Walks header 0x34, pointer slots, nested states/params, base_state and
// optional field_1C. Requires exact end. Tokens indicate presence only.
// The graph and parameter-array counts are signed on disk. Outer state/base
// pointer arrays must be zero, as in the audited offline CH_VWR population.
// Parameter types 0..7 use tails {0,0,0,32,12,8,0,0}; unknown types fail.
// Reader limits, NOT format guarantees: 64 MiB, 65536 states/base_states,
// 256 params/state. No alignment/base-address assumption, pointer fixup,
// vtable construction, dictionary join, AI execution or resource selection.
// Output owns all metadata and tails; no pointers into input survive.
[[nodiscard]] Result<AiStateGraph> parse_ai_state_graph(
    const std::uint8_t* data, std::size_t size) noexcept;

struct BaseAiGraphKey {
    std::uint32_t name_hash = 0;
    std::uint32_t key_type = 0;
};

struct ComboMove {
    AsgRange image;
    AsgRange string;  // Serialized bytes excluding the terminator.
    AsgRange links;
};

struct ComboChain {
    AsgRange image;
    AsgRange telegraphs;
    AsgRange integers;
};

struct ComboSystem {
    AsgRange image;  // Complete header and nested stream.
    std::vector<ComboMove> moves;
    std::vector<ComboChain> chains;
    AsgRange weapons;
    std::vector<std::uint32_t> hashes;
};

struct BaseAi {
    std::array<std::uint32_t, 18> header_words{};
    std::optional<std::array<std::uint32_t, 6>> param_array_words;
    std::vector<std::uint32_t> param_pointer_words;
    std::vector<AsgParam> params;
    std::vector<BaseAiGraphKey> base_graphs, locomotion_graphs;
    std::optional<ComboSystem> combo;
    AsgRange arena;
};

// Supply the exact payload of one pristine PC generic type-56 directory row.
// Ranges are payload-relative coordinates. Opaque records and the arena remain
// in the supplied image. The offline layout assumes a 16-byte-aligned retail
// cursor base. The input buffer itself can be at any address.
[[nodiscard]] Result<BaseAi> parse_base_ai(
    const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format
