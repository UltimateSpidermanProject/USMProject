#include "format/placed_entities.h"

#include <cmath>
#include <cstring>

#include "core/byte_reader.h"
#include "format/conglomerate_nodes.h"

namespace openusm::format {

namespace {

bool rigid(const std::array<float, 16>& m) {
    bool ok = std::abs(m[15] - 1.0f) < 1e-4f && std::abs(m[3]) + std::abs(m[7]) + std::abs(m[11]) < 1e-4f;
    for (std::size_t r = 0; r < 3; ++r)
        ok = ok && std::abs(m[r * 4] * m[r * 4] + m[r * 4 + 1] * m[r * 4 + 1] + m[r * 4 + 2] * m[r * 4 + 2] - 1.0f) < 0.02f;
    for (const float v : m) ok = ok && std::isfinite(v);
    return ok;
}

}  // namespace

std::vector<PlacedEntity> parse_placed_entities(const std::uint8_t* data, std::size_t size) {
    std::vector<PlacedEntity> out;
    const ByteReader in(data, size);
    constexpr std::size_t kRecord = 0x70 + 16 * 4;
    for (std::size_t at = 0; at + kRecord <= size; at += 4) {
        if (*in.u32_at(at) != kMashVtablePlaceholder || (*in.u32_at(at + 4) & ~0x80u) != 0x200u) continue;
        if ((*in.u32_at(at + 8) & ~0x10000000u) != 0x80000340u) continue;
        PlacedEntity e;
        e.name_hash = *in.u32_at(at + 0x10);
        std::memcpy(e.matrix.data(), data + at + 0x70, sizeof e.matrix);  // both little endian
        if (e.name_hash && rigid(e.matrix)) out.push_back(e);
    }
    return out;
}

std::optional<NamedPlacement> find_named_placement(const std::uint8_t* data, std::size_t size, std::uint32_t name_hash) {
    const ByteReader in(data, size);
    constexpr std::size_t kMatrix = 0xC0, kRecord = kMatrix + 16 * 4;
    for (std::size_t at = 0; name_hash && at + kRecord <= size; at += 4) {
        if (*in.u32_at(at) != kMashVtablePlaceholder || *in.u32_at(at + 0x10) != name_hash) continue;
        const auto flags = *in.u32_at(at + 4);
        NamedPlacement found;
        found.entity.name_hash = name_hash;
        found.visible = (flags & 0x200u) != 0;
        const auto pose_at = [&](std::size_t offset) {
            if (at + offset + sizeof found.entity.matrix > size) return false;
            std::memcpy(found.entity.matrix.data(), data + at + offset, sizeof found.entity.matrix);
            return rigid(found.entity.matrix);
        };
        std::size_t place = (flags & 0x146u) == 0 ? 0x70 : kMatrix, bones = 0;  // an empty one: no visual, no bones
        if (flags & 4u) {
            // One with bones or members (V08's signs, V12's doors, the lamps): his
            // own pose stands shortly before the first 5BADF00D whose next byte
            // is 0, as in pc_scene's composites. PCPACK_DIRECTORY: 3762 of the
            // 3769 the districts name; the last three by the bones' count, 11
            // bones from +0x130 -> +0x5E0.
            for (std::size_t mark = 0x130; mark < 0x4000 && at + mark + 8 <= size; mark += 4) {
                if (*in.u32_at(at + mark) == 0x7BADBDEEu) break;  // the next group
                if (*in.u32_at(at + mark) != 0x5BADF00Du || (*in.u32_at(at + mark + 4) & 0xFFu)) continue;
                for (auto own = (mark - 0x40) & ~std::size_t{15}; own >= 0x130 && own + 0x90 >= mark; own -= 0x10)
                    if (pose_at(own)) return found;
            }
            place = 0x130;
            while (pose_at(place)) place += 0x40;
            bones = place;
            place += 0x1F0;
        }
        const auto placed = [&] {
            const auto& m = found.entity.matrix;
            return std::abs(m[12]) + std::abs(m[14]) > 1.0f;
        };
        if (pose_at(place) && (!bones || placed())) return found;
        // V08's lamps and signs hold other entities between their bones and
        // their own pose, so many bytes that no rule fits: the first pose away
        // from the origin is it (the 24 lamps and 8 signs of KG_INT_A, on the street).
        for (place = bones; bones && place < bones + 0x1000 && at + place + 64 <= size; place += 4)
            if (pose_at(place) && placed()) return found;
    }
    return std::nullopt;
}

}  // namespace openusm::format
