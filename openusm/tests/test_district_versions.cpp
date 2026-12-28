#include "test_harness.h"
#include "world/district_versions.h"

using namespace openusm::world;

OPENUSM_TEST(DistrictVersions, a_loaded_city_shows_the_damage_of_its_story) {
    int wrecked = 0;
    for (int story = 0; story < 60; ++story) wrecked += wreck_version_on_load(story).has_value();
    CHECK_EQ(wrecked, 20);
    CHECK_TRUE(district_versions_on_load(5).empty());   // Rhino's rampage breaks them itself
    CHECK_TRUE(district_versions_on_load(9).empty());
    CHECK_TRUE(district_versions_on_load(24).empty());  // the story is over
    const auto city = district_versions_on_load(6);
    CHECK_EQ(city.size(), kWreckedDistricts.size());
    CHECK_EQ(city.at("IL"), 1);
}

OPENUSM_TEST(DistrictVersions, only_two_stories_change_the_city_when_they_end) {
    DistrictVersions left{{"IL", 2}, {"KG", 1}};
    CHECK_TRUE(district_versions_after(left, 5) == left);
    auto city = district_versions_after(left, 30);
    CHECK_EQ(city.at("IL"), 1);
    CHECK_EQ(city.at("GN"), 1);
    CHECK_EQ(city.at("KG"), 1);  // not one of the six
    city = district_versions_after(city, 8);
    CHECK_EQ(city.at("IL"), 0);
    CHECK_EQ(city.at("KG"), 1);
}
