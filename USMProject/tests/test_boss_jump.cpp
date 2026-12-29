// N07: the leaps of the bosses (world/boss_jump). Each arc is integrated here
// and must come down where it was aimed.
#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "test_harness.h"
#include "world/boss_jump.h"

using namespace openusm;
using namespace openusm::world;

namespace {

struct Flight {
    ai::JumpPoint at{};
    float top = 0.0f;
};
// Closed form of the arc after its own time.
Flight fly(const ai::JumpPoint& from, const ai::JumpArc& arc) {
    const float g = 9.8f * arc.gravity;
    Flight f;
    for (std::size_t i = 0; i < 3; ++i) f.at[i] = from[i] + arc.velocity[i] * arc.time;
    f.at[1] -= 0.5f * g * arc.time * arc.time;
    f.top = from[1] + arc.velocity[1] * arc.velocity[1] / (2.0f * g);
    return f;
}
bool close(float a, float b, float e = 0.02f) { return std::abs(a - b) <= e; }

}  // namespace

OPENUSM_TEST(BossJump, ramp_is_clamped_at_both_ends) {
    CHECK_TRUE(close(ai::jump_ramp(5, 4, 60, 8, 0), 4));
    CHECK_TRUE(close(ai::jump_ramp(5, 4, 60, 8, 32.5f), 6));
    CHECK_TRUE(close(ai::jump_ramp(5, 4, 60, 8, 500), 8));
}

OPENUSM_TEST(BossJump, arcs_reach_their_height_and_their_landing) {
    const ai::JumpPoint from{1, 2, 3}, to{11, 2, -5};
    const auto timed = ai::arc_by_time(from, to, 5.0f, 0.8f);
    const auto a = fly(from, timed);
    CHECK_TRUE(close(a.at[0], 11) && close(a.at[1], 2) && close(a.at[2], -5) && close(a.top, 7));
    CHECK_TRUE(close(timed.time, 0.8f));
    const ai::JumpPoint up{11, 6, -5};
    const auto over = ai::arc_by_apex(from, up, 9.0f, 3.0f);
    const auto b = fly(from, over);
    CHECK_TRUE(close(b.at[0], 11) && close(b.at[1], 6) && close(b.at[2], -5) && close(b.top, 9));
    const auto rise = ai::arc_by_height(from, up, 7.0f, 1.0f);
    const auto c = fly(from, rise);
    CHECK_TRUE(close(c.at[1], 6) && close(c.at[2], -5) && close(c.top, 9));
}

OPENUSM_TEST(BossJump, time_to_ground_is_parameter_122) {
    CHECK_TRUE(ai::time_to_ground(0.0f, -5.0f, 1.0f) == 0.0f);
    CHECK_TRUE(ai::time_to_ground(-1.0f, -5.0f, 1.0f) == 0.0f);
    CHECK_TRUE(close(ai::time_to_ground(4.9f, 0.0f, 1.0f), 1.0f));
    CHECK_TRUE(close(ai::time_to_ground(4.9f, 0.0f, 4.0f), 0.5f));
    CHECK_TRUE(close(ai::time_to_ground(0.001f, 9.8f, 1.0f), 2.0f));  // up first
}

OPENUSM_TEST(BossJump, each_boss_uses_his_own_numbers) {
    const ai::JumpPoint self{0, 0, 0};
    // Venom: 60 m or more take 1.5 s and rise 8 m.
    const auto venom = ai::venom_jump(self, {0, 0, 80});
    CHECK_TRUE(close(venom.arc.time, 1.5f) && close(fly(self, venom.arc).top, 8.0f) && venom.hit.attack);
    // His high jump passes 8 m over the higher of the two.
    const auto high = ai::venom_high_jump(self, {0, 10, 5});
    CHECK_TRUE(close(fly(self, high.arc).top, 18.0f) && close(fly(self, high.arc).at[1], 10.0f) && high.arc.gravity == 3.0f);
    // Carnage: 4 m near, 10 m from 30 m on, plus what the target stands above him.
    CHECK_TRUE(close(fly(self, ai::carnage_jump(self, {0, 0, 40}).arc).top, 10.0f));
    CHECK_TRUE(close(fly(self, ai::carnage_jump(self, {0, 3, 4}).arc).top, 7.0f));
    // Goblin: 0.6 s, 6.5 m high from 15 m on, at most 30 m.
    const auto goblin = ai::goblin_jump(self, {0, 0, 20}, {});
    CHECK_TRUE(close(goblin.arc.time, 0.6f) && close(fly(self, goblin.arc).top, 6.5f));
    CHECK_TRUE(close(goblin.landing[1], 1.2f) && goblin.hit.radius == 1.5f);
    CHECK_EQ(goblin.hit.reaction, retail_hash("Wounded_Fireball_GG"));
    CHECK_TRUE(close(fly(self, ai::goblin_jump(self, {0, 0, 50}, {}).arc).at[2], 30.0f));
    CHECK_TRUE(close(ai::goblin_aim({0, 0, 0}, {20, 0, 0}, 0.4f)[0], 6.0f));  // 10 m/s at most, half as much again
}

OPENUSM_TEST(BossJump, wolverine_comes_down_before_or_past_the_target) {
    const ai::JumpPoint self{0, 0, 0}, target{0, 0, 10};
    const auto before = ai::dodge_jump_point(self, target, 3.0f, 3.5f);
    CHECK_TRUE(close(before[2], 7.0f));
    CHECK_TRUE(close(ai::dodge_jump_point(self, {0, 0, 4}, 3.0f, 3.5f)[2], 3.5f));  // never a hop on the spot
    const auto past = ai::flip_over_point(self, target, {0, 0, 1}, 5.0f);
    CHECK_TRUE(close(past[2], 15.0f));
    const auto plan = ai::wolverine_jump(self, past, {});
    CHECK_TRUE(close(fly(self, plan.arc).at[2], 15.0f) && close(fly(self, plan.arc).top, 3.0f) && plan.arc.gravity == 8.0f);
    // From a ledge: the arc still starts upwards.
    const auto down = ai::wolverine_jump({0, 10, 0}, {0, 0, 5}, {});
    CHECK_TRUE(down.arc.velocity[1] > 0.0f && std::isfinite(down.arc.velocity[2]));
}

OPENUSM_TEST(BossJump, launches_on_the_signal_and_hits_once) {
    ai::JumpRun run;
    CHECK_TRUE(!run.active() && !run.action(false));
    run.start(ai::venom_jump({0, 0, 0}, {0, 0, 20}));
    CHECK_TRUE(!run.action(true) && run.phase() == ai::JumpRun::Phase::kWindUp);  // a flying state's signal is not his
    CHECK_TRUE(run.action(false).has_value() && run.phase() == ai::JumpRun::Phase::kFlight);
    CHECK_TRUE(!run.contact(0.5f));  // no window yet
    run.attack_window(true);
    CHECK_TRUE(!run.contact(1.5f));
    CHECK_TRUE(run.contact(0.5f).has_value());
    CHECK_TRUE(!run.contact(0.5f));
    CHECK_TRUE(!run.action(false) && run.phase() == ai::JumpRun::Phase::kLanded);
}
