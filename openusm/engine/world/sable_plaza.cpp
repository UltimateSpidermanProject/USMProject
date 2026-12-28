#include "world/sable_plaza.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/retail_string_hash.h"

namespace openusm::world::ai {
namespace {
using Vec3 = BossSenses::Vec3;

constexpr std::array<PlazaBox, 17> kBoxes{{
    {-501.0f, 1029.0f, -489.0f, 1041.0f, true},   // 0
    {-505.0f, 950.0f, -484.0f, 1029.0f, false},   // 1
    {-505.0f, 1041.0f, -482.0f, 1110.0f, false},  // 2
    {-615.0f, 1023.0f, -501.0f, 1050.0f, false},  // 3
    {-489.0f, 1021.0f, -415.0f, 1050.0f, false},  // 4
    {-615.0f, 1048.0f, -566.0f, 1075.0f, false},  // 5
    {-549.0f, 1048.0f, -520.0f, 1066.0f, true},   // 6
    {-530.0f, 1065.0f, -500.0f, 1100.0f, true},   // 7
    {-465.0f, 1040.0f, -415.0f, 1080.0f, true},   // 8
    {-470.0f, 1000.0f, -442.0f, 1030.0f, true},   // 9
    {-490.0f, 950.0f, -445.0f, 995.0f, false},    // 10
    {-518.0f, 985.0f, -500.0f, 1005.0f, true},    // 11
    {-577.0f, 1000.0f, -523.0f, 1030.0f, false},  // 12
    {-486.0f, 1098.0f, -464.0f, 1112.0f, true},   // 13, a way out
    {-425.0f, 1000.0f, -415.0f, 1022.0f, true},   // 14
    {-535.0f, 950.0f, -504.0f, 956.0f, true},     // 15
    {-620.0f, 1000.0f, -593.0f, 1024.0f, true},   // 16
}};
// The street each box hangs from; 0 is the crossing.
constexpr std::array<int, 17> kHub{0, 0, 0, 0, 0, 3, 3, 2, 4, 4, 1, 1, 3, 2, 4, 1, 3};
constexpr float kNear = 3.5f;  // 0x8A5D38

[[nodiscard]] float chance(combo::RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.05185094e-05f; }
[[nodiscard]] float square(const Vec3& a, const Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}
[[nodiscard]] Vec3 unit(Vec3 v) noexcept {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length > 1e-6f) for (auto& c : v) c /= length;
    return v;
}
[[nodiscard]] int box_of(const Vec3& at) noexcept {
    for (std::size_t i = 0; i < kBoxes.size(); ++i)
        if (kBoxes[i].holds(at[0], at[2])) return static_cast<int>(i);
    return -1;
}
// Neither along nor across: she runs parallel to the streets.
[[nodiscard]] float askew(const Vec3& a, const Vec3& b) noexcept {
    return std::min(std::abs(a[0] - b[0]), std::abs(a[2] - b[2])) > 4.0f ? 5000.0f : 0.0f;
}

// 0x70EC60: of the places of a box, the nearest to `to` within 20 m of her.
[[nodiscard]] Vec3 step_into(int box, const Vec3& from, const Vec3& to) noexcept {
    static constexpr std::array<std::array<float, 2>, 4> kWaysOut{{{-486.0f, 1107.0f}, {-418.0f, 1024.0f}, {-502.0f, 952.0f}, {-610.0f, 1035.0f}}};
    if (box < 0 || box > 16) return from;
    if (box >= 13) {
        const auto& way = kWaysOut[static_cast<std::size_t>(box - 13)];
        return {way[0], from[1], way[1]};
    }
    const auto& b = kBoxes[static_cast<std::size_t>(box)];
    Vec3 best = from;
    float least = 1e6f;
    bool found = false;
    for (int i = 0; i < b.places(); ++i) {
        const auto p = b.place(i);
        float score = square(p, to) + askew(from, p);
        const float leap = square(p, from);
        if (score >= least || (found && leap >= 400.0f)) continue;
        if (leap > 400.0f) score += leap - 400.0f;
        found = true;
        least = score;
        best = p;
    }
    return best;
}

// 0x724220 over 0x70EB80 and 0x70EA60: of the places of her box and of those
// beside it, the one that is `ideal` away from him, rather to a side.
[[nodiscard]] Vec3 stand_off(const Vec3& from, const Vec3& target, float ideal) noexcept {
    const int own = box_of(from);
    const auto ahead = unit({target[0] - from[0], target[1] - from[1], target[2] - from[2]});
    Vec3 best = from;
    float least = 1e6f;
    for (int i = 0; i < 17; ++i) {
        if (own >= 0 && !plaza_linked(own, i)) continue;
        const auto& b = kBoxes[static_cast<std::size_t>(i)];
        for (int k = 0; k < b.places(); ++k) {
            const auto p = b.place(k);
            const float gap = square(p, target);
            if (gap < (ideal - 3.0f) * (ideal - 3.0f)) continue;
            const auto way = unit({p[0] - from[0], p[1] - from[1], p[2] - from[2]});
            const float along = way[0] * ahead[0] + way[1] * ahead[1] + way[2] * ahead[2];
            const float off = std::abs(ideal * ideal - gap);
            const float score = (along < 0.0f ? (1.0f + 0.5f * along) * off : off + 0.2f * along * ideal * ideal) + askew(from, p);
            if (score >= least) continue;
            least = score;
            best = p;
        }
    }
    return best;
}
}  // namespace

const std::array<PlazaBox, 17>& plaza_boxes() noexcept { return kBoxes; }

int PlazaBox::places() const noexcept {
    if (single) return 1;
    const float length = std::max(max_x - min_x, max_z - min_z);
    return static_cast<int>(std::floor((length - 5.0f) / 10.0f)) + 1;
}
std::array<float, 3> PlazaBox::place(int i) const noexcept {
    const float x = 0.5f * (min_x + max_x), z = 0.5f * (min_z + max_z), step = 5.0f + 10.0f * static_cast<float>(i);
    if (single) return {x, 0.0f, z};
    return max_x - min_x > max_z - min_z ? std::array<float, 3>{min_x + step, 0.0f, z} : std::array<float, 3>{x, 0.0f, min_z + step};
}

bool plaza_linked(int a, int b) noexcept {
    if (a == b) return true;
    if (a < 0 || b < 0 || a > 16 || b > 16) return false;
    return (a != 0 && kHub[static_cast<std::size_t>(a)] == b) || (b != 0 && kHub[static_cast<std::size_t>(b)] == a);
}
int plaza_next(int from, int to) noexcept {
    if (from < 0 || to < 0 || from > 16 || to > 16) return from;
    if (plaza_linked(from, to)) return to;
    return from == 0 ? kHub[static_cast<std::size_t>(to)] : kHub[static_cast<std::size_t>(from)];
}

void SablePlaza::tick(const BossSenses& in, int thrown) noexcept {
    here = in.self[0] > -640.0f && in.self[0] < -395.0f && in.self[2] > 930.0f && in.self[2] < 1132.0f;
    stunned = in.target_reacting ? 0.25f : std::max(0.0f, stunned - in.dt);
    if (!leaving && shoot_wait >= 0.0f) shoot_wait -= in.dt;  // 0x7246D9
    footing = std::min(1.0f, footing + in.dt / 10.0f);
    if (alarm_wait < 0.0f) {
        alarmed = thrown == 1 || thrown == 2;
        if (alarmed) alarm_wait = 2.0f;
    } else {
        alarm_wait -= in.dt;
    }
    if (const int box = box_of(in.self); box >= 0) own_box = box;
    if (!in.target_alive) return;
    hero_box = box_of(in.target);
    if (hero_box >= 0) hero_seen = in.target;
}

bool SablePlaza::outside(const Vec3& at) const noexcept {
    const int box = box_of(at);
    return here && (box < 0 || box >= 13);
}
SablePlaza::Vec3 SablePlaza::back_inside(const Vec3& from) const noexcept {
    if (own_box >= 13) {
        const auto to = step_into(kHub[static_cast<std::size_t>(own_box)], from, from);
        const float x = to[0] - from[0], z = to[2] - from[2];
        if (x * x + z * z > 2.25f) return to;
    }
    return step_into(own_box, from, from);
}
bool SablePlaza::out_of_reach(const BossSenses& in) noexcept {
    return in.target_climbing || in.target_swinging || in.target[1] > 7.0f;
}

void SablePlaza::idle_enter(combo::RetailRand& rand) noexcept {
    shoot_wait = 2.0f + 1.5f * chance(rand);
    unseen = 0.0f;
    leaving = false;
}

std::optional<int> SablePlaza::idle_check(const BossSenses& in, int blows, combo::RetailRand& rand) noexcept {
    if (outside(in.self)) {
        destination = back_inside(in.self);
        return code::kJump;
    }
    if (stunned > 0.0f) return std::nullopt;
    if (alarmed) return shoot_or_flee();
    if (!in.target_alive) return code::kFailure;
    if (!in.target_visible) {
        unseen += in.dt;
        return unseen > 2.0f ? std::optional<int>(code::kChase) : std::nullopt;
    }
    const auto from_afar = [&] { return chance(rand) < 0.25f ? code::kRanged1 : code::kRanged3; };  // 0x6F3530
    if (out_of_reach(in)) return from_afar();
    unseen = 0.0f;
    const float d = in.target_distance();
    if (d <= close && shoot_wait >= 0.0f) {  // 0x7139C0
        const float pick = chance(rand);
        if (d >= 4.0f) return d < 10.0f ? code::kMelee6 : shoot_or_flee();
        if (blows > 5) return code::kMelee7;
        if (pick < 0.2f) return code::kMelee1;
        if (pick < 0.4f) return code::kMelee2;
        if (pick < 0.6f) return code::kMelee3;
        if (pick < 0.8f) return code::kMelee4;
        return pick < 0.95f ? code::kMelee7 : code::kMelee5;
    }
    if (d <= flee) return shoot_or_flee();
    if (d <= ideal) return code::kRanged1;
    return from_afar();
}

std::optional<int> SablePlaza::leave_check(const BossSenses& in, float too_close, float too_far, combo::RetailRand& rand) noexcept {
    if (!leaving || !in.target_alive) return code::kSuccess;
    // 0x726021: alarmed, once, she takes a point half a metre from her for him.
    if (std::exchange(alarmed, false)) return code::kMelee;
    const float d = in.target_distance();
    if (d < kNear) return code::kMelee;
    if (d >= too_close && d <= too_far && in.target_visible) return code::kSuccess;
    auto to = stand_off(in.self, in.target, too_close + 0.5f * std::abs(too_far - too_close));
    if (!here) to = in.self;  // NATIVE
    to[0] += 6.0f * chance(rand) - 3.0f;
    to[2] += 6.0f * chance(rand) - 3.0f;
    destination = to;
    const int box = box_of(to);
    if ((box < 0 || box == own_box) && square(to, in.self) <= kNear * kNear) return code::kSuccess;
    leaving = false;
    const float ahead = (to[0] - in.self[0]) * in.forward[0] + (to[2] - in.self[2]) * in.forward[2];
    return ahead < 0.0f ? code::kFleeNear2 : code::kFleeNear1;
}

std::optional<int> SablePlaza::chase_check(const BossSenses& in) noexcept {
    if (in.target_visible) return code::kSuccess;
    if (outside(in.self)) {
        destination = back_inside(in.self);
        return code::kChase;
    }
    if (out_of_reach(in)) return code::kSuccess;
    const auto to = here ? step_into(hero_box < 0 ? own_box : plaza_next(own_box, hero_box), in.self, hero_seen) : in.target;
    const float x = to[0] - in.self[0], z = to[2] - in.self[2], square_gap = x * x + z * z;
    if (square_gap <= 9.0f) return std::nullopt;
    destination = to;
    if (square_gap > 400.0f) {
        const float part = 20.0f / std::sqrt(square_gap);
        destination = {in.self[0] + x * part, in.self[1], in.self[2] + z * part};
    }
    return code::kChase;
}

void SablePlaza::strafe(const BossSenses& in, float least, float most, combo::RetailRand& rand) noexcept {
    destination = in.self;
    if (!in.target_alive) return;
    const auto side = unit({in.self[2] - in.target[2], 0.0f, in.target[0] - in.self[0]});
    const float way = chance(rand) < 0.5f ? -1.0f : 1.0f, amount = way * (least + (most - least) * chance(rand));
    for (std::size_t i = 0; i < 3; ++i) destination[i] += side[i] * amount;
    const float d = std::sqrt(square(destination, in.target));
    if (d >= medium && d <= ideal) return;
    const float wanted = d < medium ? medium + 2.0f : ideal - 2.0f;
    const auto out = unit({destination[0] - in.target[0], destination[1] - in.target[1], destination[2] - in.target[2]});
    for (std::size_t i = 0; i < 3; ++i) destination[i] = in.target[i] + out[i] * wanted;
}

bool SablePlaza::falls(std::uint32_t category) noexcept {
    const auto is = [&](const char* name) { return category == retail_hash(name); };
    footing -= is("Tentacle_Step_1") || is("Tentacle_1") ? 0.4f
        : is("Tentacle_2") || is("Tentacle_3") || is("Tentacle_4") || is("Tentacle_5") ? 0.5f
        : is("Jump_Tentacle") ? 0.6f : is("Claw_3") ? 0.8f : 0.3f;
    if (footing >= 0.0f) return false;
    footing = 1.0f;
    return true;
}

}  // namespace openusm::world::ai
