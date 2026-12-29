#include "format/generic_rig.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <string_view>

namespace openusm::format {
namespace {

constexpr std::size_t kRow = 0x30;

using Quat = std::array<float, 4>;
Quat multiply(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

struct Row {
    std::string name;
    std::uint32_t hash = 0;
    std::int32_t kind = 0, position = 0, rotation = 0, parent = -1;
};

std::optional<std::size_t> find_name(const std::uint8_t* data, std::size_t size, std::string_view name, std::size_t from) {
    std::string key(name);
    key.push_back('\0');
    const auto at = std::search(data + std::min(from, size), data + size, key.begin(), key.end());
    if (at == data + size) return std::nullopt;
    return static_cast<std::size_t>(at - data);
}

}  // namespace

std::array<float, 3> RigRestNode::rotate(const std::array<float, 3>& v) const noexcept {
    // The game's quaternions turn the other way round (0x5FC820, as in the
    // clips): with this the front wheel of vcl_wolvcycle, which hangs from the
    // tilted handlebar, stands as high as the rear one.
    const Quat back{-rotation[0], -rotation[1], -rotation[2], rotation[3]};
    const auto r = multiply(multiply(back, {v[0], v[1], v[2], 0}), rotation);
    return {r[0], r[1], r[2]};
}

Result<std::vector<RigRestNode>> parse_generic_rig(const std::uint8_t* data, std::size_t size) {
    using Nodes = Result<std::vector<RigRestNode>>;
    if (!data) return Nodes(Error::TruncatedInput);
    const auto root = find_name(data, size, "conglom", 4);
    if (!root || *root < 4) return Nodes(Error::ValidationFailed);
    std::vector<Row> rows;
    std::size_t at = *root - 4;
    for (; at + kRow <= size; at += kRow) {
        Row row;
        const auto* name = reinterpret_cast<const char*>(data + at + 4);
        const auto length = static_cast<std::size_t>(std::find(name, name + 28, '\0') - name);
        std::memcpy(&row.hash, data + at, 4);
        std::memcpy(&row.kind, data + at + 0x20, 4);
        std::memcpy(&row.position, data + at + 0x24, 4);
        std::memcpy(&row.rotation, data + at + 0x28, 4);
        std::memcpy(&row.parent, data + at + 0x2C, 4);
        if (length == 0 || length == 28 || (row.kind != 0 && row.kind != 1) || row.parent < -1 || row.parent >= 512) break;
        row.name.assign(name, length);
        rows.push_back(std::move(row));
    }
    auto rotations = find_name(data, size, "nal_entropyfloat1", at);
    // The rows of the animated components come first and carry no data.
    const auto positions = rotations ? find_name(data, size, "nal_entropyfloat3", *rotations) : std::nullopt;
    if (rows.empty() || !rotations || !positions) return Nodes(Error::ValidationFailed);
    // The rotations follow the last component row, and that may be the "usmevent"
    // one (vcl_sablecopter, vcl_tam_carwreck; before it in vcl_hummer).
    if (const auto event = find_name(data, size, "usmevent", *rotations); event && *event < *positions) rotations = event;

    std::vector<RigRestNode> nodes(rows.size());
    std::vector<int> state(rows.size());  // 1 = its parents are being placed, 2 = done
    for (std::size_t i = 0; i < rows.size(); ++i) {
        std::vector<std::size_t> chain;
        for (std::size_t n = i; state[n] == 0;) {
            state[n] = 1;
            chain.push_back(n);
            if (rows[n].parent < 0) break;
            const auto parent = static_cast<std::size_t>(rows[n].parent);
            if (parent >= rows.size() || state[parent] == 1) return Nodes(Error::ValidationFailed);
            n = parent;
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            const auto& row = rows[*it];
            auto& node = nodes[*it];
            node.name = row.name;
            node.name_hash = row.hash;
            node.parent = row.parent;
            state[*it] = 2;
            if (row.kind == 0) {
                node.animated = true;
                if (row.parent < 0) continue;
                const auto& parent = nodes[static_cast<std::size_t>(row.parent)];
                node.position = parent.position;
                node.rotation = parent.rotation;
                const auto pose = static_cast<std::int64_t>(*rotations) - 4 + 0x30;
                const bool together = row.position - row.rotation == 16;
                const auto p = pose + row.position - (together ? 28 : 12), q = pose + row.rotation - (together ? 28 : 16);
                const auto end = static_cast<std::int64_t>(*positions) - 4;
                if (p < pose || q < pose || p + 12 > end || q + 16 > end) continue;
                std::array<float, 3> local{};
                Quat turn{};
                std::memcpy(local.data(), data + p, 12);
                std::memcpy(turn.data(), data + q, 16);
                float norm = 0;
                for (const float c : turn) norm += c * c;
                if (!(std::fabs(norm - 1.0f) < 0.01f)) continue;
                local = parent.rotate(local);
                for (std::size_t axis = 0; axis < 3; ++axis) node.position[axis] += local[axis];
                node.rotation = multiply(turn, parent.rotation);
                continue;
            }
            const auto p = static_cast<std::int64_t>(*positions) - 4 + 0x30 + row.position;
            const auto q = static_cast<std::int64_t>(*rotations) - 4 + 0x20 + row.rotation;
            const auto limit = static_cast<std::int64_t>(size);
            if (p < 0 || q < 0 || p + 12 > limit || q + 16 > limit) return Nodes(Error::OffsetOutOfRange);
            std::array<float, 3> local{};
            Quat turn{};
            std::memcpy(local.data(), data + p, 12);
            std::memcpy(turn.data(), data + q, 16);
            float norm = 0;
            for (const float c : turn) norm += c * c;
            if (!(std::fabs(norm - 1.0f) < 0.01f)) return Nodes(Error::ValidationFailed);
            if (row.parent >= 0) {
                const auto& parent = nodes[static_cast<std::size_t>(row.parent)];
                local = parent.rotate(local);
                for (std::size_t axis = 0; axis < 3; ++axis) local[axis] += parent.position[axis];
                turn = multiply(turn, parent.rotation);
            }
            node.position = local;
            node.rotation = turn;
        }
    }
    return Nodes(std::move(nodes));
}

const RigRestNode* find_rig_node(const std::vector<RigRestNode>& rig, std::uint32_t name_hash) noexcept {
    for (const auto& node : rig)
        if (node.name_hash == name_hash) return &node;
    return nullptr;
}

}  // namespace openusm::format
