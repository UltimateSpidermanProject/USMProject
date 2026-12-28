#pragma once

// Resource type 46: path_graph, the route an AI character follows
// (set_path_graph 0x67CD00). Unmash 0x5DC3E0.
//
// Layout (VERIFIED on the 32 shipped graphs: every edge length equals the
// distance between its two nodes):
//   0x00 id (hash, type), 0x08 vector of nodes (+0x04 count), 0x1C vector of
//   edges (+0x04 count), 0x30, then
//   `nodes` pointer slots, and per node (0x5E6EB0, 0x5D31D0) 0x30 bytes:
//     +0x00 position, +0x14 non-zero when an action object follows,
//     +0x18 vector of u16 edge indices (+0x04 count),
//     then the indices, padded to 4, then the action object;
//   `edges` pointer slots, and per edge (0x5E5A00) 0x14 bytes:
//     +0x04 length, +0x0C i16 node, +0x0E i16 node.
// The action object is what the character does once he is at the node, a state
// of his graph with its parameters (VERIFIED: walking them lands on the next
// node in every shipped graph): 12 words (+0x08 state name, +0x10 count of
// parameter blocks, +0x28 0x15BADBAD, +0x24 length of a closing string), a slot per block, and per block
// 3 words (+0x04 parameters present), the 6-word array (+0x04 count), a slot
// per parameter and the parameters (value, type, name, tail by type) laid out
// as in the state graphs (format/ai_state_graph).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kPathGraphResource = 46;

struct PathGraph {
    struct Param {
        std::uint32_t name = 0, type = 0, bits = 0;  // type 0 float, 1 integer, 2 hash, 3 string
        std::string text;
        std::array<float, 3> vector{};  // type 4
        [[nodiscard]] float number() const noexcept;
    };
    struct Node {
        std::array<float, 3> position{};
        std::vector<std::uint16_t> edges;
        bool action = false;
        std::uint32_t state = 0;  // name hash of the action's state
        std::vector<Param> params;
        std::string script;  // the closing string: a function of the mission's script
        [[nodiscard]] const Param* find(std::uint32_t name) const noexcept;
    };
    struct Edge {
        float length = 0;
        std::int16_t a = -1, b = -1;
        std::int16_t closed = -1;  // +0x10: the end (0 = a, 1 = b) nobody leaves by this edge, -1 = both ways (0x5D8D54)
    };
    std::vector<Node> nodes;
    std::vector<Edge> edges;
};

[[nodiscard]] Result<PathGraph> parse_path_graph(const std::uint8_t* data, std::size_t size);

}  // namespace openusm::format
