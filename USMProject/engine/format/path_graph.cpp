#include "format/path_graph.h"

#include <cmath>
#include <cstring>

namespace openusm::format {

float PathGraph::Param::number() const noexcept {
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

const PathGraph::Param* PathGraph::Node::find(std::uint32_t name) const noexcept {
    for (const auto& param : params)
        if (param.name == name) return &param;
    return nullptr;
}

Result<PathGraph> parse_path_graph(const std::uint8_t* data, std::size_t size) {
    const auto word = [&](std::size_t at) {
        std::uint32_t v = 0;
        if (at + 4 <= size) std::memcpy(&v, data + at, 4);
        return v;
    };
    const auto number = [&](std::size_t at) {
        const auto bits = word(at);
        float v;
        std::memcpy(&v, &bits, 4);
        return v;
    };
    const auto half = [&](std::size_t at) {
        std::uint16_t v = 0;
        if (at + 2 <= size) std::memcpy(&v, data + at, 2);
        return v;
    };
    constexpr std::size_t kHeader = 0x34, kNode = 0x30, kEdge = 0x14;
    if (!data || size < kHeader) return Error::TruncatedInput;
    if (word(4) != kPathGraphResource) return Error::ValidationFailed;
    const std::size_t nodes = word(0xC), edges = word(0x20);
    if (!nodes || nodes > size / kNode || edges > size / kEdge) return Error::ValidationFailed;
    const std::size_t edges_at = size - edges * kEdge;  // the last thing in the resource

    PathGraph out;
    std::size_t at = kHeader + 4 * nodes;
    const auto is_node = [&](std::size_t p) {
        const std::size_t count = word(p + 0x1C);
        if (p + kNode + 2 * count > edges_at || count > edges || word(p + 0x24) != count || word(p + 0x2C) != 0xFFFFFFFFu)
            return false;
        for (std::size_t i = 0; i < count; ++i)
            if (half(p + kNode + 2 * i) >= edges) return false;
        return std::isfinite(number(p)) && std::isfinite(number(p + 4)) && std::isfinite(number(p + 8));
    };
    // The action object at `p`; false when it does not fit.
    const auto read_action = [&](std::size_t& p, PathGraph::Node& node) {
        constexpr std::size_t kTails[8] = {0, 0, 0, 32, 12, 8, 0, 0};
        if (p + 0x30 > edges_at || word(p + 0x28) != 0x15BADBADu) return false;
        node.state = word(p + 8);
        const std::size_t blocks = word(p + 0x10), text = word(p + 0x24);
        if (blocks > 16 || text > 255) return false;
        p += 0x30 + 4 * blocks;
        for (std::size_t b = 0; b < blocks; ++b) {
            const bool present = p + 12 <= edges_at && word(p + 4) != 0;
            p += 12;
            if (!present) continue;
            const std::size_t count = word(p + 4);
            if (p + 24 > edges_at || count > 64) return false;
            p += 24 + 4 * count;
            for (std::size_t i = 0; i < count; ++i) {
                PathGraph::Param param{word(p + 8), word(p + 4), word(p), {}, {}};
                if (p + 12 > edges_at || param.type > 7 || p + 12 + kTails[param.type] > edges_at) return false;
                if (param.type == 3)
                    for (std::size_t c = 0; c < 32 && data[p + 12 + c]; ++c) param.text += static_cast<char>(data[p + 12 + c]);
                if (param.type == 4) param.vector = {number(p + 12), number(p + 16), number(p + 20)};
                p += 12 + kTails[param.type];
                node.params.push_back(std::move(param));
            }
        }
        if (text) {  // with its NUL, padded
            if (p + text > edges_at) return false;
            node.script.assign(reinterpret_cast<const char*>(data + p), text);
            p += (text + 4) & ~std::size_t{3};
        }
        return p <= edges_at;
    };
    for (std::size_t n = 0; n < nodes; ++n) {
        if (at + kNode > edges_at || !is_node(at)) return Error::ValidationFailed;
        PathGraph::Node node;
        node.position = {number(at), number(at + 4), number(at + 8)};
        node.action = word(at + 0x14) != 0;
        const std::size_t count = word(at + 0x1C);
        for (std::size_t i = 0; i < count; ++i) node.edges.push_back(half(at + kNode + 2 * i));
        at = (at + kNode + 2 * count + 3) & ~std::size_t{3};
        if (node.action && !read_action(at, node)) return Error::ValidationFailed;
        out.nodes.push_back(std::move(node));
    }
    for (std::size_t e = 0; e < edges; ++e) {
        const std::size_t p = edges_at + e * kEdge;
        PathGraph::Edge edge;
        edge.length = number(p + 4);
        edge.a = static_cast<std::int16_t>(half(p + 0xC));
        edge.b = static_cast<std::int16_t>(half(p + 0xE));
        edge.closed = static_cast<std::int16_t>(half(p + 0x10));
        const auto inside = [&](std::int16_t i) { return i >= 0 && static_cast<std::size_t>(i) < nodes; };
        if (!inside(edge.a) || !inside(edge.b)) return Error::ValidationFailed;
        out.edges.push_back(edge);
    }
    return out;
}

}  // namespace openusm::format
