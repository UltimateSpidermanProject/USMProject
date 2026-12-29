#pragma once

// How thick the tubes on a character are: Venom's tentacles and tongue and
// Carnage's five. Each has a record in his ENTITY (0x4E0460 builds it): colour,
// profile, index, radius, texture, nodes. The renderer 0x5A5B10 scales every
// ring by profile(t) * 4.5 [0x9363FC] * the pose's own value (+0x134, set at
// 0x4E0411 and 0x4F30F6), over a section of the record's radius (0x5A2BE8).
// VERIFIED: 0x4037D0 and its tables at 0x8711E0 and 0x870F40, and the records
// in VENOM.PCPACK and PK_V12_VENVSCAR.PCPACK.

#include <algorithm>
#include <array>
#include <cstddef>

namespace openusm::world::tube_profile {

struct Record {
    int profile;
    float radius;
    std::size_t controls;  // nodes; the curve takes as many samples a stretch (0x4E07DB)
};
inline constexpr Record kVenomTentacle{0, 0.4f, 6}, kVenomTongue{5, 0.22f, 5};
inline constexpr Record kCarnageTentacle{6, 0.2f, 6}, kCarnageFirst{6, 0.15f, 6};
inline constexpr std::size_t kSides = 5;       // 0x4E05CB
inline constexpr float kScale = 4.5f;          // 0x9363FC
inline constexpr float kSmallest = 0.01f;      // 0x5A5D71: below it nothing is drawn

struct Row { float at, radius; };

// Radius of a tube whose pose value is 1, `along` from 0 (the root) to 1.
[[nodiscard]] inline float radius(const Record& record, float along) {
    static constexpr std::array<Row, 4> venom{{{0, 0.234f}, {4.523f, 0.045f}, {4.85f, 0.028f}, {5, 0}}};
    static constexpr std::array<Row, 2> tongue{{{0, 0.2f}, {0.6f, 0}}};
    static constexpr std::array<Row, 8> carnage{{{0, 0.21f}, {2.2f, 0.2f}, {2.4f, 0.11f}, {2.6f, 0.19f},
                                                 {3.8f, 0.18f}, {4, 0.09f}, {4.25f, 0.16f}, {5, 0}}};
    const Row* rows = record.profile == 0 ? venom.data() : record.profile == 5 ? tongue.data() : carnage.data();
    const std::size_t count = record.profile == 0 ? venom.size() : record.profile == 5 ? tongue.size() : carnage.size();
    const float at = std::clamp(along, 0.0f, 1.0f) * rows[count - 1].at;
    std::size_t i = 0;
    while (i + 2 < count && at > rows[i + 1].at) ++i;
    const float t = (at - rows[i].at) / (rows[i + 1].at - rows[i].at);
    return record.radius * kScale * (rows[i].radius + (rows[i + 1].radius - rows[i].radius) * t);
}

}  // namespace openusm::world::tube_profile
