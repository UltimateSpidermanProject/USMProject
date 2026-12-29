#include "test_harness.h"
#include "world/tube_profile.h"

#include <cmath>

using namespace openusm::world::tube_profile;

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 1.0e-4f; }
}  // namespace

OPENUSM_TEST(TubeProfile, VenomTapersToAPoint) {
    CHECK_TRUE(near(radius(kVenomTentacle, 0), 0.4212f));
    CHECK_TRUE(near(radius(kVenomTentacle, 4.523f / 5), 0.081f));
    CHECK_TRUE(near(radius(kVenomTentacle, 1), 0));
}

OPENUSM_TEST(TubeProfile, TongueFormsStraightCone) {
    CHECK_TRUE(near(radius(kVenomTongue, 0), 0.198f));
    CHECK_TRUE(near(radius(kVenomTongue, 0.5f), 0.099f));
    CHECK_TRUE(near(radius(kVenomTongue, 1), 0));
}

OPENUSM_TEST(TubeProfile, CarnageHasTwoWaists) {
    const auto at = [](float place) { return radius(kCarnageTentacle, place / 5); };
    CHECK_TRUE(at(2.4f) < at(2.2f) && at(2.4f) < at(2.6f));
    CHECK_TRUE(at(4) < at(3.8f) && at(4) < at(4.25f));
    CHECK_TRUE(near(radius(kCarnageFirst, 0), 0.75f * at(0)));
}
