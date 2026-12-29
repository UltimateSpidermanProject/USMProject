// The rotation and shift that best carry one set of points onto another
// (Horn's closed form: the dominant eigenvector of a 4x4 matrix, by power
// iteration). NATIVE: the viewer poses baked vertices, so a clip that only
// drives the arms (usmcarry) is hung on the body's chest with it, where retail
// lets the arm bones follow their parent.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace openusm {

struct RigidFit {
    using Vec = std::array<float, 3>;
    std::array<Vec, 3> rows{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    Vec from{}, to{};  // the centres

    [[nodiscard]] Vec turn(const Vec& v) const noexcept {
        Vec out{};
        for (std::size_t r = 0; r < 3; ++r) out[r] = rows[r][0] * v[0] + rows[r][1] * v[1] + rows[r][2] * v[2];
        return out;
    }
    [[nodiscard]] Vec place(const Vec& p) const noexcept {
        auto out = turn({p[0] - from[0], p[1] - from[1], p[2] - from[2]});
        for (std::size_t k = 0; k < 3; ++k) out[k] += to[k];
        return out;
    }
};

inline RigidFit fit_rigid(const std::vector<RigidFit::Vec>& a, const std::vector<RigidFit::Vec>& b) {
    RigidFit fit;
    if (a.empty() || a.size() != b.size()) return fit;
    const auto count = static_cast<float>(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t k = 0; k < 3; ++k) {
            fit.from[k] += a[i][k] / count;
            fit.to[k] += b[i][k] / count;
        }
    if (a.size() < 3) return fit;  // a shift only
    double s[3][3] = {};
    double size = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t r = 0; r < 3; ++r)
            for (std::size_t c = 0; c < 3; ++c) {
                s[r][c] += static_cast<double>(a[i][r] - fit.from[r]) * static_cast<double>(b[i][c] - fit.to[c]);
                size += std::abs(static_cast<double>(a[i][r] - fit.from[r]) * static_cast<double>(b[i][c] - fit.to[c]));
            }
    if (!(size > 1e-12)) return fit;
    // The shift by `size` makes the largest eigenvalue the dominant one.
    const double n[4][4] = {
        {s[0][0] + s[1][1] + s[2][2] + size, s[1][2] - s[2][1], s[2][0] - s[0][2], s[0][1] - s[1][0]},
        {s[1][2] - s[2][1], s[0][0] - s[1][1] - s[2][2] + size, s[0][1] + s[1][0], s[2][0] + s[0][2]},
        {s[2][0] - s[0][2], s[0][1] + s[1][0], -s[0][0] + s[1][1] - s[2][2] + size, s[1][2] + s[2][1]},
        {s[0][1] - s[1][0], s[2][0] + s[0][2], s[1][2] + s[2][1], -s[0][0] - s[1][1] + s[2][2] + size}};
    double q[4] = {1, 0.01, 0.02, 0.03};  // off every axis, so no half turn is missed
    for (int turn = 0; turn < 256; ++turn) {
        double next[4] = {}, length = 0;
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) next[r] += n[r][c] * q[c];
            length += next[r] * next[r];
        }
        length = std::sqrt(length);
        if (!(length > 0)) return fit;
        double moved = 0;
        for (int r = 0; r < 4; ++r) {
            moved += std::abs(next[r] / length - q[r]);
            q[r] = next[r] / length;
        }
        if (moved < 1e-10) break;
    }
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    const double m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                            {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                            {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) fit.rows[r][c] = static_cast<float>(m[r][c]);
    return fit;
}

}  // namespace openusm
