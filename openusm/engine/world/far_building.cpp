#include "world/far_building.h"

namespace openusm::world::far_building {

Building build(const std::array<std::uint8_t, 3>& cells, std::uint8_t flags) {
    Building out;
    const float across = cells[0], deep = cells[1], tall = cells[2];
    const float x = across * kCell * 0.5f, z = deep * kCell * 0.5f, y = tall * kCell * 0.5f;
    using Corner = std::array<float, 2>;
    // The four sides in drawing order: +x, +z, -x, -z.
    const std::array<Corner, 5> outer{{{x, -z}, {x, z}, {-x, z}, {-x, -z}, {x, -z}}};
    const std::array<float, 4> length{deep, across, deep, across};
    const auto put = [&](const Corner& at, float height, float u, float v) {
        out.vertices.push_back({{at[0], height, at[1]}, {u, v}});
    };
    const auto part = [&](Material material, bool windows, bool lit, float bias, const auto& fill) {
        const auto first = out.vertices.size();
        fill();
        out.parts.push_back({material, windows, lit, bias, first, out.vertices.size() - first});
    };

    // The walls share eight vertices, so every side runs over the depth's
    // cells, also the ones that are `across` wide.
    const float spill = flags & kTrims ? 0.2f : 0.0f;
    constexpr std::array<std::uint8_t, 4> blank{kBlankPlusX, kBlankPlusZ, kBlankMinusX, kBlankMinusZ};
    for (std::size_t side = 0; side < 4; ++side) {
        const bool plain = (flags & blank[side]) != 0;
        part(plain ? kBlank : kWindowed, !plain, true, 0, [&] {
            const auto &a = outer[side], &b = outer[side + 1];
            const float ua = side % 2 ? deep + spill : -spill, ub = side % 2 ? -spill : deep + spill;
            put(a, -y, ua, tall), put(b, -y, ub, tall), put(a, y, ua, 0);
            put(a, y, ua, 0), put(b, -y, ub, tall), put(b, y, ub, 0);
        });
    }

    const bool parapet = (flags & kParapet) != 0;
    const float edge = parapet ? y + kParapetHeight : y;
    // Only with a top to cover the gap does the inside step in.
    const float depth = flags & kTop ? kParapetDepth : 0;
    const float ix = x - depth, iz = z - depth;
    const std::array<Corner, 5> inner{{{ix, -iz}, {ix, iz}, {-ix, iz}, {-ix, -iz}, {ix, -iz}}};
    if (parapet) {
        part(kOutside, false, true, 0, [&] {
            for (std::size_t side = 0; side < 4; ++side) {
                const auto &a = outer[side], &b = outer[side + 1];
                const float u = length[side] * 4;
                put(a, y, u, 1), put(b, y, 0, 1), put(a, edge, u, 0);
                put(a, edge, u, 0), put(b, y, 0, 1), put(b, edge, 0, 0);
            }
        });
        part(kInside, false, true, 0, [&] {
            for (std::size_t side = 0; side < 4; ++side) {
                const auto &a = inner[side], &b = inner[side + 1];
                const float u = length[side] * 4;
                put(b, y, u, 0), put(a, y, 0, 0), put(a, edge, 0, 1);
                put(b, y, u, 0), put(a, edge, 0, 1), put(b, edge, u, 1);
            }
        });
    }
    if (flags & kTrims) {
        part(kTrim, false, true, 1, [&] {
            const float v = tall * 4;
            const auto strip = [&](const Corner& a, float ua, const Corner& b, float ub) {
                put(a, y, ua, 0), put(a, -y, ua, v), put(b, y, ub, 0);
                put(b, y, ub, 0), put(a, -y, ua, v), put(b, -y, ub, v);
            };
            const auto corner = [&](const Corner& before, const Corner& at, const Corner& after) {
                strip(before, 1, at, 0);
                strip(at, 0, after, 1);
            };
            corner({x - kTrimWidth, -z}, {x, -z}, {x, -z + kTrimWidth});
            corner({x, z - kTrimWidth}, {x, z}, {x - kTrimWidth, z});
            corner({-x + kTrimWidth, z}, {-x, z}, {-x, z - kTrimWidth});
            corner({-x, -z + kTrimWidth}, {-x, -z}, {-x + kTrimWidth, -z});
        });
    }
    if (flags & kTop) {
        part(kParapetTop, false, false, parapet ? 0.0f : 1.0f, [&] {
            for (std::size_t side = 0; side < 4; ++side) {
                const auto &a = outer[side], &b = outer[side + 1], &c = inner[side], &d = inner[side + 1];
                const float u = length[side] * 4, cut = kParapetDepth * 0.2f;
                put(a, edge, 0, 0), put(b, edge, u, 0), put(c, edge, cut, 1);
                put(c, edge, cut, 1), put(b, edge, u, 0), put(d, edge, u - cut, 1);
            }
        });
    }
    part(kRoof, false, false, 0, [&] {
        put({x, -z}, y, 0, 0), put({x, z}, y, deep, 0), put({-x, -z}, y, 0, across);
        put({-x, -z}, y, 0, across), put({x, z}, y, deep, 0), put({-x, z}, y, deep, across);
    });
    return out;
}

}  // namespace openusm::world::far_building
