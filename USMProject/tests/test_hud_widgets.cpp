// HUD widgets (world/hud_widgets): thug_health, POI icons, entity trackers,
// US_ARROW and the MakeBox word wrap. Synthetic tests of the ported rules.

#include <cmath>
#include <optional>
#include <string>
#include <string_view>

#include "test_harness.h"
#include "world/hud_widgets.h"
#include "world/walk_controller.h"

using namespace openusm::world::hud;

namespace {
#define CHECK_NEAR(a, b, eps) CHECK_TRUE(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= static_cast<double>(eps))
bool lit(const ThugHealthDraw& d, ThugIcon icon) { return d.on[static_cast<std::size_t>(icon)]; }
int lit_count(const ThugHealthDraw& d) {
    int n = 0;
    for (const bool b : d.on) n += b ? 1 : 0;
    return n;
}
}  // namespace

OPENUSM_TEST(ThugHealth, hides_the_marker_when_a_wall_covers_the_icon_or_the_enemy) {
    namespace world = openusm::world;
    const Vec3 eye{0, 1.5f, 0}, head{0, 1.5f, 4};
    const auto anchor = thug_health_anchor({}, head, std::nullopt);
    const auto visible = [&](float bottom, float top) {
        const std::vector<world::Triangle> wall{
            world::Triangle{{{-2, bottom, 2}, {2, bottom, 2}, {2, top, 2}}},
            world::Triangle{{{-2, bottom, 2}, {2, top, 2}, {-2, top, 2}}},
        };
        return thug_health_visible(eye, anchor, head, [&](const Vec3& from, const Vec3& to) {
            return world::line_clear(world::CollisionSurface(wall), from, to);
        });
    };
    CHECK_FALSE(visible(0, 3));
    CHECK_FALSE(visible(0, 1.75f));  // the head is behind a low wall
    CHECK_FALSE(visible(1.8f, 3));  // the icon would be behind an overhang
    CHECK_TRUE(visible(2.5f, 3));
}

OPENUSM_TEST(ThugHealth, colour_by_hit_point_ratio) {
    ThugHealthInput in;
    in.max_hit_points = 100;
    in.hit_points = 100;
    auto d = thug_health_draw(in, 0);
    CHECK_TRUE(lit(d, ThugIcon::Green) && lit_count(d) == 1);
    in.hit_points = 66;  // 0.66 is not below 0.66 -> green
    CHECK_TRUE(lit(thug_health_draw(in, 0), ThugIcon::Green));
    in.hit_points = 65;
    CHECK_TRUE(lit(thug_health_draw(in, 0), ThugIcon::Yellow));
    in.hit_points = 33;  // 0.33f widened is just below 0.33 double? check both sides
    const bool red33 = static_cast<double>(33.0f / 100.0f) < 0.33;
    CHECK_EQ(lit(thug_health_draw(in, 0), ThugIcon::Red), red33);
    in.hit_points = 32;
    CHECK_TRUE(lit(thug_health_draw(in, 0), ThugIcon::Red));
    in.hit_points = 0.5f;  // positive -> still the colour path
    d = thug_health_draw(in, 0);
    CHECK_TRUE(lit(d, ThugIcon::Red) && !d.blink_period);
}

OPENUSM_TEST(ThugHealth, knocked_out_skull_or_blinking_web) {
    ThugHealthInput in;
    in.max_hit_points = 100;
    in.hit_points = 0;
    in.subdual = 0.1f;
    auto d = thug_health_draw(in, 0);
    CHECK_TRUE(lit(d, ThugIcon::Skull) && lit_count(d) == 1 && !d.blink_period);
    in.subdual = 0;
    d = thug_health_draw(in, 0);
    CHECK_EQ(*d.blink_period, 20);
    CHECK_TRUE(lit(d, ThugIcon::Web) && lit_count(d) == 1);
    CHECK_TRUE(lit(thug_health_draw(in, 9), ThugIcon::Web));
    CHECK_EQ(lit_count(thug_health_draw(in, 10)), 0);  // 10 < 20/2 is false
    // Unconscious: ftol((1 - t/T) * 20), at least 4.
    in.unconscious = true;
    in.unconscious_duration = 10;
    in.unconscious_time = 5;
    CHECK_EQ(*thug_health_draw(in, 0).blink_period, 10);
    in.unconscious_time = 9.9f;
    CHECK_EQ(*thug_health_draw(in, 0).blink_period, 4);
}

OPENUSM_TEST(ThugHealth, slots_allocate_blink_and_release) {
    ThugHealthSlots slots;
    const int a = slots.allocate();
    CHECK_EQ(a, 0);
    CHECK_EQ(slots.slot(a)->blink_period, 20);
    CHECK_TRUE(slots.slot(a)->visible);
    // Counter 0..period then back to 0: period + 1 updates per cycle.
    for (int i = 0; i < 20; ++i) slots.update();
    CHECK_EQ(slots.slot(a)->blink_counter, 20);
    slots.update();
    CHECK_EQ(slots.slot(a)->blink_counter, 0);
    slots.set_visible(a, false);
    slots.update();
    CHECK_EQ(slots.slot(a)->blink_counter, 0);
    for (int i = 1; i < kThugHealthSlotCount; ++i) CHECK_EQ(slots.allocate(), i);
    CHECK_EQ(slots.allocate(), -1);
    slots.release(5);
    CHECK_TRUE(slots.slot(5) == nullptr);
    CHECK_EQ(slots.allocate(), 5);
}

OPENUSM_TEST(ThugHealth, distance_scale_and_anchor) {
    CHECK_NEAR(thug_health_scale(0.0f), 1.0f, 1e-6f);
    CHECK_NEAR(thug_health_scale(1.0f), 1.0f, 1e-6f);
    // (11 - 1) / 11 of the way: 0.25 + 0.75 * (1 - 10/11).
    CHECK_NEAR(thug_health_scale(11.0f), 0.25f + 0.75f / 11.0f, 1e-6f);
    CHECK_NEAR(thug_health_scale(500.0f), thug_health_scale(11.0f), 1e-6f);
    // Invalid options fall back to 1 / 11 / 0.5.
    CHECK_NEAR(thug_health_scale(11.0f, {0, 11, 25}), 0.5f + 0.5f / 11.0f, 1e-6f);
    CHECK_NEAR(thug_health_scale(11.0f, {3, 3, 25}), 0.5f + 0.5f / 11.0f, 1e-6f);
    CHECK_NEAR(thug_health_scale(11.0f, {1, 11, 101}), 0.5f + 0.5f / 11.0f, 1e-6f);
    const Vec3 origin{1, 2, 3};
    CHECK_NEAR(thug_health_anchor(origin, std::nullopt, std::nullopt)[1], 3.2f, 1e-6f);
    CHECK_NEAR(thug_health_anchor(origin, std::nullopt, 2.0f)[1], 3.0f, 1e-6f);
    const auto head = thug_health_anchor(origin, Vec3{5, 6, 7}, 2.0f);
    CHECK_NEAR(head[0], 5.0f, 1e-6f);
    CHECK_NEAR(head[1], 6.9f, 1e-6f);
}

OPENUSM_TEST(PoiIcon, colours_icons_and_health_rule) {
    CHECK_EQ(poi_icon_color(0).b, 0xB7);  // the hero is blue
    CHECK_EQ(poi_icon_color(2).r, 0x96);  // enemies are red
    CHECK_EQ(poi_icon_color(2).b, 0x26);
    CHECK_EQ(poi_icon_color(4).g, poi_icon_color(3).g);
    CHECK_EQ(poi_icon_color(13).g, 0xDD);
    CHECK_EQ(poi_icon_color(20).r, 0xC8);
    CHECK_EQ(poi_icon_color(-1).r, 0xC8);  // unsigned compare in the switch
    CHECK_TRUE(poi_icon_quad(0) == "map_icon_spidey");
    CHECK_TRUE(poi_icon_quad(7) == "map_icon_others");
    CHECK_TRUE(poi_icon_has_ring(15) && poi_icon_has_ring(16) && !poi_icon_has_ring(14));
    CHECK_TRUE(poi_icon_grants_health_widget(2) && !poi_icon_grants_health_widget(14));
}

OPENUSM_TEST(EntityTrackers, health_widget_and_arrow_target) {
    ThugHealthSlots slots;
    EntityTrackers trackers(slots);
    const auto a = trackers.create(101);
    const auto b = trackers.create(202);
    trackers.set_poi_icon(a, 14);
    CHECK_EQ(slots.active_count(), 0);  // only type 2 holds a slot
    trackers.set_poi_icon(b, 2);
    CHECK_EQ(slots.active_count(), 1);
    CHECK_EQ(slots.slot(trackers.find(b)->health_slot)->entity, 202u);
    trackers.set_health_widget_active(b, false);
    CHECK_EQ(slots.active_count(), 0);
    trackers.set_health_widget_active(b, true);
    CHECK_EQ(slots.active_count(), 1);
    // The arrow follows the first tracker with an active poi and a live entity.
    const auto alive = [](std::uint32_t e) { return e != 0; };
    CHECK_TRUE(!trackers.arrow_target(alive));
    trackers.set_poi_active(b, true);
    trackers.set_poi_active(a, true);
    CHECK_EQ(*trackers.arrow_target(alive), 101u);
    CHECK_EQ(*trackers.arrow_target([](std::uint32_t e) { return e == 202; }), 202u);
    trackers.destroy(b);
    CHECK_EQ(slots.active_count(), 0);
}

OPENUSM_TEST(UsArrow, position_spin_and_transform) {
    const auto p = us_arrow_position({10, 0, 5}, {0, 1, 0}, {0, 0, 1});
    CHECK_NEAR(p[1], 0.7f, 1e-6f);
    CHECK_NEAR(p[2], 7.0f, 1e-6f);
    CHECK_NEAR(us_arrow_spin(1.0f, 0.5f, false), 2.5f, 1e-6f);
    CHECK_NEAR(us_arrow_spin(1.0f, 0.5f, true), 1.0f, 1e-6f);
    CHECK_NEAR(us_arrow_spin(6.0f, 0.1f, false), 0.0f, 1e-6f);  // 6.3 > 2pi -> stored as 0
    CHECK_NEAR(us_arrow_spin(6.0f, 0.05f, false), 6.15f, 1e-5f);
    const auto m = us_arrow_transform({0, 0, 0}, {0, 0, 5}, 0.0f);
    CHECK_NEAR(m[10], 1.0f, 1e-6f);
    CHECK_NEAR(m[5], 1.0f, 1e-6f);
    const auto behind = us_arrow_transform({0, 0, 0}, {0, 0, -5}, 0.0f);
    CHECK_NEAR(behind[0], -1.0f, 1e-6f);
    CHECK_NEAR(behind[10], -1.0f, 1e-6f);
    const auto above = us_arrow_transform({2, 2, 2}, {2.01f, 6, 2}, 0.0f);
    CHECK_NEAR(above[0], 1.0f, 1e-6f);
    CHECK_NEAR(above[6], -1.0f, 1e-6f);
    CHECK_NEAR(above[9], 1.0f, 1e-6f);
    CHECK_NEAR(above[12], 2.0f, 1e-6f);
    const auto below = us_arrow_transform({0, 0, 0}, {0, -6, 0}, 0.0f);
    CHECK_NEAR(below[0], 1.0f, 1e-6f);
    CHECK_NEAR(below[6], 1.0f, 1e-6f);
    CHECK_NEAR(below[9], -1.0f, 1e-6f);
    const auto turn = us_arrow_transform({0, 0, 0}, {0, 1, 5}, 1.5707963f);
    CHECK_TRUE(turn[1] < -0.98f && turn[4] > 0.99f);
    CHECK_TRUE(turn[10] > 0.98f);
}

OPENUSM_TEST(MakeBox, greedy_wrap_dash_newline_and_font) {
    const auto measure = [](std::string_view word, int) { return static_cast<float>(word.size()); };
    auto r = make_box_lines("aaa bbb ccc", 8.0f, 0, measure);
    CHECK_EQ(r.lines.size(), 2u);
    CHECK_TRUE(r.lines[0] == "aaa bbb");
    CHECK_TRUE(r.lines[1] == "ccc");
    r = make_box_lines("well-known", 5.0f, 0, measure);
    CHECK_EQ(r.lines.size(), 2u);
    CHECK_TRUE(r.lines[0] == "well-");
    r = make_box_lines("a\nb", 50.0f, 0, measure);
    CHECK_EQ(r.lines.size(), 2u);
    CHECK_TRUE(r.lines[1] == "b");
    r = make_box_lines("\f[3]big words", 50.0f, 0, measure);
    CHECK_EQ(r.final_font, 3);
    CHECK_TRUE(r.lines[0] == "big words");
    CHECK_EQ(make_box_lines("anything", 50.0f, 6, measure).lines.size(), 0u);
}

OPENUSM_TEST(MakeBox, kept_lines_layout_and_dialog_box_choice) {
    CHECK_EQ(make_box_kept_lines(7, 4), 4u);
    CHECK_EQ(make_box_kept_lines(3, 4), 3u);
    // Left/top: line 1 sits one spacing below y0.
    auto o = text_line_origin(1, 3, 50, 100, 200, 20, 16, 0x10u | 0x40u);
    CHECK_NEAR(o.x, 100.0f, 1e-3f);
    CHECK_NEAR(o.y, 220.0f, 1e-3f);
    // Right/bottom: the last line's top is y0 - glyph height.
    o = text_line_origin(2, 3, 50, 100, 200, 20, 16, 0x20u | 0x80u);
    CHECK_NEAR(o.x, 50.0f, 1e-3f);
    CHECK_NEAR(o.y, 184.0f, 1e-3f);
    // Centred: three lines around y0.
    o = text_line_origin(1, 3, 50, 100, 200, 20, 16, 0);
    CHECK_NEAR(o.x, 75.0f, 1e-3f);
    CHECK_NEAR(o.y, 192.0f, 1e-3f);
    CHECK_FALSE(dialog_uses_scroll_text(4, 4));
    CHECK_TRUE(dialog_uses_scroll_text(5, 4));
}

OPENUSM_TEST(HudWidgets, dialog_scroll_window) {
    CHECK_FALSE(dialog_has_scroll_bar(5));
    CHECK_TRUE(dialog_has_scroll_bar(6));
    // 120 units (177 to 297 in GAME.PCPACK's panel) at 4 a frame: 30 frames.
    float at = 0;
    for (int i = 0; i < 29; ++i) at = dialog_scroll_move(at, 1, 1, 120);
    CHECK_NEAR(at, 116.0f, 1e-3f);
    at = dialog_scroll_move(at, 1, 5, 120);
    CHECK_NEAR(at, 120.0f, 1e-3f);
    CHECK_NEAR(dialog_scroll_offset(at, 120, 236, 101), -135.0f, 1e-3f);
    CHECK_NEAR(dialog_scroll_offset(60, 120, 236, 101), -67.5f, 1e-3f);
    CHECK_NEAR(dialog_scroll_move(2, -1, 1, 120), 0.0f, 1e-6f);
    CHECK_NEAR(dialog_scroll_offset(1, 0, 236, 101), 0.0f, 1e-6f);
}

OPENUSM_TEST(HudWidgets, threat_meter) {
    CHECK_NEAR(threat_meter_scale(0), 1.0f, 1e-6f);
    CHECK_NEAR(threat_meter_scale(100), 1 - 5.0f / 11, 1e-5f);  // the distance is divided by the maximum, not the range
    CHECK_EQ(threat_meter_tick(1.0f), 0);
    CHECK_EQ(threat_meter_tick(0.5f), 24);
    CHECK_EQ(threat_meter_tick(0.0f), 48);
    using Shape = ThreatGauge::Shape;
    CHECK_TRUE(threat_meter_gauge(1, 0).shape == Shape::Full && threat_meter_gauge(1, 3).shape == Shape::Full);
    CHECK_TRUE(threat_meter_gauge(0.9f, 0).shape == Shape::Outer && threat_meter_gauge(0.8f, 0).shape == Shape::Trailing);
    CHECK_NEAR(threat_meter_gauge(0.875f + 1e-5f, 0).edge, 1.0f, 1e-3f);
    CHECK_NEAR(threat_meter_gauge(0.875f, 0).edge, 0.0f, 1e-3f);
    CHECK_TRUE(threat_meter_gauge(0.7f, 0).shape == Shape::Hidden && threat_meter_gauge(0.7f, 1).shape == Shape::Outer);
    CHECK_TRUE(threat_meter_gauge(0, 3).shape == Shape::Hidden);
    auto at = threat_meter_place(0, 0, 10, 1, 0.75f);
    CHECK_NEAR(at.x, 320.0f, 1e-3f);
    CHECK_NEAR(at.y, 240.0f, 1e-3f);
    CHECK_FALSE(at.arrow.has_value());
    at = threat_meter_place(-10, 0, 1, 1, 0.75f);  // to the left: the arrow points there
    CHECK_TRUE(at.arrow && *at.arrow == 0.0f && at.x > 64 && at.x < 100);
    at = threat_meter_place(1, 0, -10, 1, 0.75f);  // behind him
    CHECK_TRUE(at.arrow && *at.arrow > 3 && at.x > 540 && at.x < 576);
    at = threat_meter_place(0, 20, 10, 1, 0.75f);
    CHECK_NEAR(at.y, 55.0f, 1e-3f);
    CHECK_TRUE(at.arrow && *at.arrow > 1.5f && *at.arrow < 1.6f);
}
