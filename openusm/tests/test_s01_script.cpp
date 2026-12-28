// Tests for engine/world/s01_script.h. The mission itself is covered by the
// viewer's --mission-s01 --mission-test, which plays the retail script.

#include <cmath>

#include "test_harness.h"
#include "world/s01_script.h"

using namespace openusm::world::s01;

OPENUSM_TEST(S01Script, beacon_flicker) {
    CHECK_TRUE(std::abs(beacon_alpha(0.0f) - 0.9f) < 1e-5f);
    CHECK_TRUE(beacon_alpha(0.3f) < 0.3f);
    CHECK_EQ(beacon_alpha(0.9f), 1.0f);
}

OPENUSM_TEST(S01Script, feed_loop_heals_below_the_maximum) {
    CHECK_EQ(feed_loop_end_hp(100, 150), 101.5f);
    CHECK_EQ(feed_loop_end_hp(150, 150), 150.0f);
}
