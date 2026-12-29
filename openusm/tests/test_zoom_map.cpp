// The zoomed-out city map (engine/world/zoom_map): camera path, levels,
// legend and icon rules of USM.exe 0x619270, 0x619550, 0x63A760, 0x632360.

#include <cmath>
#include <vector>

#include "test_harness.h"
#include "world/zoom_map.h"

namespace zm = openusm::world::zoom_map;

#define CHECK_NEAR(actual, expected, tolerance) CHECK_TRUE(std::abs((actual) - (expected)) <= (tolerance))

namespace {
constexpr zm::Vec3 kRight{1, 0, 0}, kUp{0, 0, -1};
zm::ZoomMap opened() {
    zm::ZoomMap map;
    map.start({{10, 5, 20}, {10, 4, 16}, {0, 1, 0}}, {10, 2, 14}, {});
    return map;
}
void run(zm::ZoomMap& map, int frames, zm::Input input = {}) {
    for (int i = 0; i < frames; ++i) {
        map.step(input, zm::kFrame * 1.001f, kRight, kUp);
        input.toggle = input.close = input.zoom_in = input.zoom_out = input.legend = false;
        input.drag_x = input.drag_y = 0;
    }
}
}  // namespace

OPENUSM_TEST(ZoomMap, opens_to_500_metres_and_returns_to_the_game_camera) {
    auto map = opened();
    CHECK_TRUE(map.open() && map.level() == 1);
    run(map, 90);
    CHECK_NEAR(map.height(), 500.0f, 0.01f);
    CHECK_NEAR(map.pose().eye[0], 10.0f, 0.01f);
    CHECK_TRUE(map.splash_time().has_value());
    zm::Input pan;
    pan.pan_x = 1;
    run(map, 10, pan);
    CHECK_NEAR(map.pose().eye[0], 60.0f, 0.1f);  // level 1: 5 m per frame
    zm::Input close;
    close.toggle = true;
    run(map, 1, close);
    CHECK_TRUE(map.active() && !map.open());
    run(map, 300);
    CHECK_FALSE(map.active());
    CHECK_NEAR(map.pose().eye[1], 5.0f, 0.01f);
    CHECK_NEAR(map.pose().eye[0], 10.0f, 0.01f);
    CHECK_NEAR(map.pose().look[2], map.pose().eye[2] - 6.508f, 0.05f);  // the hero's distance along the view
}

OPENUSM_TEST(ZoomMap, zoom_levels_clamp_and_pan_limits_hold) {
    auto map = opened();
    zm::Input out;
    out.zoom_out = true;
    for (int i = 0; i < 6; ++i) run(map, 60, out);
    CHECK_EQ(map.level(), 4);
    CHECK_NEAR(map.height(), 2000.0f, 0.01f);
    zm::Input pan;
    pan.pan_x = pan.pan_y = 1;
    run(map, 400, pan);
    CHECK_NEAR(map.pose().eye[0], 600.0f, 0.01f);
    CHECK_NEAR(map.pose().eye[2], -1600.0f, 0.01f);
}

OPENUSM_TEST(ZoomMap, ambient_scripts_keep_the_available_starts_on_both_maps) {
    for (const auto state : {zm::roam_legend(false,"ca01_moving_civs",1,0,true),
                             zm::roam_legend(false,"ca03_vehicles",4,0,false),
                             zm::roam_legend(false,"sh09_foot_chase",1,2,true),
                             zm::roam_legend(false,"pn06_cop_chase",1,0,false)}) {
        zm::ZoomMap map;
        map.start({{10,5,20},{10,4,16},{0,1,0}},{10,2,14},state);
        CHECK_TRUE(map.shows_starts());
        CHECK_TRUE(map.rows().back().icon == zm::Icon::StormStart);
    }
    CHECK_TRUE(zm::roam_legend(false,"pn06_cop_chase",1,0,true).mission);
}

OPENUSM_TEST(ZoomMap, active_races_and_tours_show_their_checkpoints) {
    const auto waypoint = [](bool venom, std::string_view script, int type) {
        zm::ZoomMap map;
        map.start({{10,5,20},{10,4,16},{0,1,0}},{10,2,14},zm::roam_legend(venom,script,type,1,false));
        CHECK_TRUE(!map.shows_starts());
        return map.rows().back().icon;
    };
    CHECK_TRUE(waypoint(false,"lm_storm_races",1) == zm::Icon::StormWaypoint);
    CHECK_TRUE(waypoint(false,"midtown_combat_tour",4) == zm::Icon::CombatWaypoint);
    CHECK_TRUE(waypoint(false,"trick_race",1) == zm::Icon::RaceWaypoint);
    CHECK_TRUE(waypoint(true,"venom_trick_race",1) == zm::Icon::RaceWaypoint);
}

OPENUSM_TEST(ZoomMap, selecting_an_activity_guides_without_starting_it) {
    zm::ZoomMap map;
    const zm::Destination johnny{zm::Icon::StormStart,{10,20,30}};
    CHECK_TRUE(!map.toggle_destination(johnny));
    map = opened();
    run(map,50);
    CHECK_TRUE(!map.toggle_destination({zm::Icon::Enemy,{}}));
    CHECK_TRUE(map.toggle_destination(johnny));
    CHECK_TRUE(map.tracking(johnny));
    CHECK_TRUE(zm::dot_icon(map.destination()->minimap_type()) == zm::Icon::StormWaypoint);
    CHECK_TRUE(map.toggle_destination(johnny) && !map.destination());
    CHECK_TRUE(map.toggle_destination({zm::Icon::RaceStart,{20,0,10}}));
    CHECK_TRUE(map.toggle_destination(johnny));
    zm::Input close;
    close.close = true;
    run(map,60,close);
    CHECK_TRUE(!map.active() && map.tracking(johnny));
    map.update_destination({10,0,30},false);
    CHECK_TRUE(map.tracking(johnny));  // same block, wrong floor
    map.update_destination({10,18.25f,30},false);
    CHECK_TRUE(map.tracking(johnny));  // the offer only begins inside the trigger
    map.update_destination({10,19,30},false);
    CHECK_TRUE(!map.destination());
    map = opened();
    run(map,50);
    CHECK_TRUE(map.toggle_destination({zm::Icon::Combat,{10,20,30}}));
    map.update_destination({},true);
    CHECK_TRUE(!map.destination());
}

OPENUSM_TEST(ZoomMap, legend_rows_follow_the_hero_and_the_mission) {
    const auto texts = [](const zm::LegendState& state) {
        std::vector<unsigned> out;
        for (const auto& row : zm::legend(state)) out.push_back(row.text);
        return out;
    };
    CHECK_TRUE(texts({}) == (std::vector<unsigned>{426, 427, 434, 435, 432, 436}));
    CHECK_TRUE(texts({true, false, -1}) == (std::vector<unsigned>{426, 428, 435}));
    CHECK_TRUE(texts({false, true, 4}) == (std::vector<unsigned>{426, 427, 434, 429, 430, 431}));
    CHECK_TRUE(texts({true, true, 4}) == (std::vector<unsigned>{426, 428, 434, 430, 431}));
    CHECK_TRUE(texts({false, true, 7}) == (std::vector<unsigned>{426, 427, 429, 430, 436}));
}

OPENUSM_TEST(ZoomMap, legend_scrolls_and_filters_icons) {
    auto map = opened();
    run(map, 90);
    zm::Input legend;
    legend.legend = true;
    run(map, 1, legend);
    CHECK_TRUE(map.legend_visible());
    zm::Input down;
    down.pan_y = -1;
    const auto x = map.pose().eye;
    run(map, 1, down);
    CHECK_EQ(map.selected(), std::size_t{1});
    run(map, 1, {});
    run(map, 1, down);
    CHECK_EQ(map.selected(), std::size_t{2});
    CHECK_TRUE(map.pose().eye == x);  // the stick scrolls instead of panning
    zm::Input press;
    press.zoom_in = true;
    run(map, 1, press);
    CHECK_FALSE(map.shown(zm::Filter::Mission));
    CHECK_TRUE(map.shown(zm::Filter::Race));
    run(map, 1, {});
    zm::Input up;
    up.pan_y = 1;
    run(map, 1, up);
    run(map, 1, {});
    run(map, 1, up);
    CHECK_EQ(map.selected(), std::size_t{0});
    run(map, 1, press);  // "all icons" sets every row
    CHECK_FALSE(map.shown(zm::Filter::Race));
    CHECK_FALSE(map.shown(zm::Filter::Mission));
}

OPENUSM_TEST(ZoomMap, icons) {
    CHECK_TRUE(zm::icon_quad(zm::Icon::MissionStart, false) == "zm_icon_0500_mission_start");
    CHECK_TRUE(zm::icon_quad(zm::Icon::Hospital, true) == "zm_icon_2000_hospital");
    CHECK_TRUE(zm::dot_icon(14) == zm::Icon::MissionWaypoint);
    CHECK_TRUE(zm::dot_icon(1) == zm::Icon::Boss);
    CHECK_FALSE(zm::dot_icon(15).has_value());  // city events have no icon
    CHECK_FALSE(zm::dot_icon(0).has_value());
    CHECK_TRUE(zm::token_icon(5) == zm::Icon::RaceStart);
    CHECK_FALSE(zm::token_icon(7).has_value());
    CHECK_NEAR(zm::icon_scale(500), 1.0f, 1e-6f);
    CHECK_NEAR(zm::icon_scale(1000), 0.75f, 1e-6f);
    CHECK_NEAR(zm::icon_scale(1500), 0.5f, 1e-6f);
}
