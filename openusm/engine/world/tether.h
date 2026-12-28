// entity::setup_tether(vector3d,num) 0x66B540 -> 0x687AD0 and cancel_tether()
// 0x66B5D0 -> 0x687B00: the leash a script puts on somebody (S02's Shocker, 5 m;
// S03's Rhino, 25 m; the cops of Venom's races). It lives in the character's
// goto inode (+0x44 middle, +0x50 metres, -1 for none), and every goto takes its
// destination through 0x68B3F0 (calls at 0x6AE63D and 0x69537C). VERIFIED.
#pragma once

#include <array>
#include <cmath>

namespace openusm::world {

struct Tether {
    std::array<float, 3> middle{};
    float metres = -1.0f;
    // 0x68B3F0: outside the ball, the point of its surface towards it; a leash
    // of 0 m keeps him in the middle.
    [[nodiscard]] std::array<float, 3> hold(const std::array<float, 3>& to) const noexcept {
        if (metres < 0.0f) return to;
        if (metres == 0.0f) return middle;
        const std::array<float, 3> d{to[0] - middle[0], to[1] - middle[1], to[2] - middle[2]};
        const float far2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (far2 <= metres * metres) return to;
        const float k = metres / std::sqrt(far2);
        return {middle[0] + d[0] * k, middle[1] + d[1] * k, middle[2] + d[2] * k};
    }
};

}  // namespace openusm::world
