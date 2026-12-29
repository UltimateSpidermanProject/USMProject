// Interaction phase machine and strength test (world/interaction.h). The
// numbers in the Wolverine fixture are WolverineGVenom's (PK_V02_WOLVERINE).
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/retail_string_hash.h"
#include "core/rigid_fit.h"
#include "test_harness.h"
#include "world/interaction.h"

using namespace openusm::world::interaction;
using openusm::format::AiAnimRecord;
using openusm::format::AiInteractionData;
using openusm::format::AiStrengthTest;
using openusm::retail_hash;

namespace {

void put_f(AiInteractionData& d, std::size_t at, float v) { std::memcpy(d.header.data() + at, &v, 4); }

std::uint32_t bits(float v) {
    std::uint32_t b;
    std::memcpy(&b, &v, 4);
    return b;
}

// header +0x30 = 1 (strength test), +0x34 3.5, +0x38 0.25, +0x3C 0.25;
// anim records keyed 1..5 (0x92: field_8 = interactor, +0xC = target).
std::shared_ptr<AiInteractionData> wolverine(bool adv) {
    auto d = std::make_shared<AiInteractionData>();
    d->header[0x30] = 1;
    put_f(*d, 0x34, 3.5f);
    put_f(*d, 0x38, 0.25f);
    put_f(*d, 0x3C, 0.25f);
    for (std::uint32_t key = 1; key <= 5; ++key) {
        AiAnimRecord r;
        r.type = 0x92;
        r.anim_hash = 0x100 + key;
        r.extra[0] = 0x200 + key;
        r.has_key = true;
        r.key.type = 0x93;
        r.key.value = key;
        d->anims.push_back(r);
    }
    if (adv) {
        AiStrengthTest t;
        const float w[7] = {1.0615f, 0.7307f, 0.5f, 4.0f, 4.0f, 0.5f, -1.0f};
        for (std::size_t i = 0; i < 7; ++i) t.words[i] = bits(w[i]);
        d->strength_tests.push_back(t);
    }
    return d;
}

std::vector<std::string> names(const Events& e) {
    std::vector<std::string> out;
    for (const auto* s : e.target_signals) out.emplace_back(s);
    return out;
}

}  // namespace

OPENUSM_TEST(Interaction, npc_can_finish_pulltank_unless_the_player_interrupts) {
    for (int hz : {30,60,120}) for (bool interrupt : {false,true}) {
        Interface ifc;
        auto data = wolverine(false);
        // PullTank has ordinary strength, no advanced test rows.
        put_f(*data,0x34,0.5f);
        auto& tank = ifc.create(retail_hash("PullTank"),0,data);
        Session run(tank,291);
        float clock = 0;
        Events events;
        for (int i=0; i<10*hz && !events.finished; ++i) {
            const auto cancel = interrupt && clock>0.3f ? std::optional<bool>(false) : std::nullopt;
            events = run.step(1.0f/static_cast<float>(hz),true,cancel,0,&clock);
        }
        CHECK_TRUE(events.finished && events.success == !interrupt);
        CHECK_TRUE(interrupt ? clock<0.4f : clock>4 && clock<6);
    }
}

OPENUSM_TEST(Interaction, wolverine_brain_creates_the_grapple_interaction) {
    Interface ifc;
    add_wolverine_grapple(ifc, wolverine(true));
    auto* i = ifc.find(openusm::retail_hash("wolverine_grapple"));
    CHECK_TRUE(i != nullptr);
    CHECK_EQ(i->button, 4u);
    CHECK_TRUE(i->one_shot);
    CHECK_TRUE(i->nondirectional);
    CHECK_EQ(i->approach, 3u);
    add_wolverine_grapple(ifc, wolverine(true));  // 0x6F81BD: created once
    CHECK_EQ(ifc.interactions.size(), std::size_t{1});
}

OPENUSM_TEST(Interaction, forced_success_runs_every_phase_signal_in_order) {
    Interface ifc;
    add_wolverine_grapple(ifc, wolverine(true));
    Session s(ifc.interactions[0], 7);
    auto e = s.step(1.0f / 30, false, std::nullopt, 0);
    // approach 3: phase 0 hands over at once and phase 1 waits for its anim.
    CHECK_EQ(names(e).size(), std::size_t{2});
    CHECK_EQ(names(e)[0], std::string("entity::INTERACTION_PRE_ANIMS_PHASE"));
    CHECK_EQ(names(e)[1], std::string("entity::INTERACTION_PRE_INTERACT_PHASE"));
    CHECK_EQ(static_cast<int>(s.phase()), 1);
    CHECK_EQ(e.anims.size(), std::size_t{2});
    CHECK_EQ(e.anims[0].first, 0x101u);  // interactor field_8
    CHECK_EQ(e.anims[1].first, 0x201u);  // target +0xC
    e = s.step(1.0f / 30, true, std::nullopt, 0);
    CHECK_EQ(static_cast<int>(s.phase()), 2);
    CHECK_EQ(names(e)[0], std::string("entity::INTERACTION_INTERACT_PHASE"));
    e = s.step(1.0f / 30, false, true, 0);
    CHECK_EQ(static_cast<int>(s.phase()), 3);
    CHECK_EQ(names(e)[0], std::string("entity::INTERACTION_POST_INTERACT_PHASE"));
    e = s.step(1.0f / 30, true, std::nullopt, 0);
    CHECK_TRUE(s.finished());
    CHECK_TRUE(e.success);
    CHECK_EQ(names(e).back(), std::string("entity::INTERACTION_SUCCESS"));
    CHECK_TRUE(!ifc.interactions[0].enabled);  // one_shot
}

OPENUSM_TEST(Interaction, simple_strength_test_needs_alternating_buttons) {
    auto data = wolverine(false);
    StrengthTest t;
    t.setup(*data);
    CHECK_TRUE(t.active);
    CHECK_TRUE(!t.adv);
    t.start();
    const float dt = 1.0f / 30;
    for (int i = 0; i < 8; ++i) t.step(*data, dt, 0);  // 0.25 s ramp to 0.25
    CHECK_EQ(t.state, 2);
    CHECK_TRUE(t.hero > 0.24f && t.hero <= 0.25f);
    // The same button twice takes the second press back off.
    const float before = t.hero;
    t.step(*data, dt, 1);
    t.step(*data, dt, 1);
    CHECK_TRUE(t.hero < before);
    // Alternating reaches 1.0 and finishes.
    bool done = false;
    for (int i = 0; i < 200 && !done; ++i) done = t.step(*data, dt, (i % 2) ? 1 : 2);
    CHECK_TRUE(done);
    CHECK_EQ(t.state, 4);
    CHECK_EQ(t.hero, 1.0f);
    CHECK_TRUE(t.outcome() >= 0.1f);
}

OPENUSM_TEST(Interaction, idle_strength_test_decays_to_failure) {
    auto data = wolverine(false);
    StrengthTest t;
    t.setup(*data);
    t.start();
    bool done = false;
    int frames = 0;
    for (; frames < 600 && !done; ++frames) done = t.step(*data, 1.0f / 30, 0);
    CHECK_TRUE(done);
    CHECK_EQ(t.hero, 0.0f);
    // 8-frame ramp (8/30 >= 0.25 s), then 0.25 at 0.35/s = 21.4 frames:
    // the 22nd decrement, step 30, clamps to 0.
    CHECK_EQ(frames, 30);
}

OPENUSM_TEST(Interaction, adv_strength_test_follows_the_window) {
    auto data = wolverine(true);
    StrengthTest t;
    t.setup(*data);
    CHECK_TRUE(t.adv);
    t.start();
    const float dt = 1.0f / 30;
    for (int i = 0; i < 8; ++i) t.step(*data, dt, 0);
    CHECK_EQ(t.state, 3);
    CHECK_TRUE(t.ai > 0.49f && t.ai <= 0.5f);  // ramps to w5
    // Keep the hero meter at the top: inside |hero - w0| <= w1*0.5, so the ai
    // meter climbs at 1/w3 = 0.25 per second, from 0.5 to 1.0 in ~2 s.
    bool done = false;
    int frames = 0;
    for (; frames < 200 && !done; ++frames) done = t.step(*data, dt, 3);
    CHECK_TRUE(done);
    CHECK_EQ(t.ai, 1.0f);
    CHECK_TRUE(frames > 55 && frames < 75);
}

OPENUSM_TEST(Interaction, strength_outcome_picks_post_or_post_fail) {
    Interface ifc;
    add_wolverine_grapple(ifc, wolverine(true));
    Session win(ifc.interactions[0], 7);
    win.step(1.0f / 30, false, std::nullopt, 0);
    win.step(1.0f / 30, true, std::nullopt, 0);  // into phase 2, test running
    Events e;
    for (int i = 0; i < 400 && static_cast<int>(win.phase()) == 2; ++i) e = win.step(1.0f / 30, false, std::nullopt, 3);
    CHECK_EQ(static_cast<int>(win.phase()), 3);
    Interface ifc2;
    add_wolverine_grapple(ifc2, wolverine(true));
    Session lose(ifc2.interactions[0], 7);
    lose.step(1.0f / 30, false, std::nullopt, 0);
    lose.step(1.0f / 30, true, std::nullopt, 0);
    for (int i = 0; i < 600 && static_cast<int>(lose.phase()) == 2; ++i) e = lose.step(1.0f / 30, false, std::nullopt, 0);
    CHECK_EQ(static_cast<int>(lose.phase()), 4);
    e = lose.step(1.0f / 30, true, std::nullopt, 0);
    CHECK_TRUE(lose.finished());
    CHECK_TRUE(!e.success);
    CHECK_EQ(names(e).back(), std::string("entity::INTERACTION_FAILURE"));
}

// fe_track_and_field (0x4642B0 / 0x60E2C0 / 0x630150): the meter's zones, its
// show delay, its arrow and its hide on leaving the strength phase.
OPENUSM_TEST(Interaction, track_field_meter_follows_the_strength_test) {
    Interface ifc;
    add_wolverine_grapple(ifc, wolverine(true));
    Session s(ifc.interactions[0], 7);
    static_cast<void>(s.step(1.0f / 30, false, std::nullopt, 0));
    CHECK_TRUE(!s.meter().shown);
    static_cast<void>(s.step(1.0f / 30, true, std::nullopt, 0));  // enters phase 2
    const auto& m = s.meter();
    CHECK_TRUE(m.shown);
    CHECK_TRUE(!m.visible());  // 0.5333 s delay, counted from the next frame
    CHECK_TRUE(m.center == 1.0615f);
    CHECK_TRUE(m.inner == 0.7307f * 0.5f);
    CHECK_TRUE(m.outer == (0.5f + 0.7307f) * 0.5f);
    // Bars 9..12 inner, 6..8 middle, 0..5 outer (|x - 1.0615| vs 0.36535 / 0.61535).
    for (std::size_t i = 0; i < TrackFieldMeter::kBars; ++i)
        CHECK_EQ(m.zone(i), i >= 9 ? 0 : i >= 6 ? 1 : 2);
    int frames = 0;
    while (!s.meter().visible() && frames < 100) {
        static_cast<void>(s.step(1.0f / 30, false, std::nullopt, frames % 2 ? 1 : 2));
        ++frames;
    }
    CHECK_EQ(frames, 17);  // float steps of 1/30: 16 leave 1.5e-8 of the 0.53333 s delay
    CHECK_TRUE(s.meter().value == s.strength().hero);
    CHECK_TRUE(s.meter().arrow_angle() == s.strength().hero * 1.5707964f);
    static_cast<void>(s.step(1.0f / 30, false, true, 0));  // forced: phase 3
    CHECK_TRUE(!s.meter().shown);
}

OPENUSM_TEST(Interaction, track_field_meter_defaults_without_a_test_record) {
    TrackFieldMeter m;
    StrengthTest t;  // not advanced
    AiInteractionData d;
    m.show(t, d);
    CHECK_TRUE(m.center == 1.0f && m.inner == 0.3f && m.outer == 0.6f);
    for (std::size_t i = 0; i < TrackFieldMeter::kBars; ++i)
        CHECK_EQ(m.zone(i), i >= 9 ? 0 : i >= 5 ? 1 : 2);
    m.set_value(1.7f);
    CHECK_TRUE(m.value == 1.0f);
    m.set_value(-0.2f);
    CHECK_TRUE(m.value == 0.0f);
}

// Activation (0x479900 / 0x475CF0 / 0x4DFEE0 / 0x4CAB30 / 0x4E0120).
OPENUSM_TEST(Interaction, point_trigger_follows_its_owner_when_relative) {
    PointTrigger t;
    t.radius_sq = 3.0f * 3.0f;
    t.offset = {0, 2, -1.5f};  // S04 PullTank: (0,2,-1.5), radius 3, relative
    t.relative = true;
    Pose owner;
    owner.position = {100, 0, 50};
    owner.forward = {1, 0, 0};
    owner.right = {0, 0, -1};
    CHECK_TRUE(t.contains(owner, {98.5f, 2, 50}));     // the offset, turned with the owner
    CHECK_FALSE(t.contains(owner, {102, 2, 50}));       // the mirrored offset: 3.5 m off
    t.relative = false;
    CHECK_TRUE(t.contains(owner, {0, 2, -1.5f}));       // world point
}

OPENUSM_TEST(Interaction, activation_needs_mode_button_trigger_rest_and_facing) {
    Interface ifc;
    auto& i = ifc.create(retail_hash("inter_tam4woman"), 1, std::make_shared<AiInteractionData>());
    PointTrigger t;
    t.radius_sq = 9.0f;
    t.relative = true;
    i.triggers.push_back(t);
    std::vector<Owner> owners{{77, {}, &ifc}};
    owners[0].pose.position = {0, 0, 2};
    Pose hero;  // at the origin, facing +Z: the owner is ahead
    // Button 0 (default) needs slot 1 pressed; button 5 would not match.
    CHECK_FALSE(find_activation(owners, {}, hero).has_value());
    ActivationInput in;
    in.slot1_pressed = true;
    auto a = find_activation(owners, in, hero);
    CHECK_TRUE(a.has_value() && a->button == 0u && a->found.entity == 77u && a->found.interaction == &i);
    in.slot1_blocked = true;
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
    in.slot1_blocked = false;
    // Behind the hero: refused, unless nondirectional.
    hero.forward = {0, 0, -1};
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
    i.nondirectional = true;
    CHECK_TRUE(find_activation(owners, in, hero).has_value());
    // The mode mask: mode 1 is bit 2.
    CHECK_FALSE(find_activation(owners, in, hero, 0xF & ~2u).has_value());
    // Outside the trigger.
    owners[0].pose.position = {0, 0, 3.5f};
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
    owners[0].pose.position = {0, 0, 2};
    // At rest after an end (0x4BF480(1.0)), open again after 1 s.
    i.close_for(1.0f);
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
    ifc.tick(0.5f);
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
    ifc.tick(0.5f);
    CHECK_TRUE(find_activation(owners, in, hero).has_value());
    i.enabled = false;
    CHECK_FALSE(find_activation(owners, in, hero).has_value());
}

OPENUSM_TEST(Interaction, activation_takes_the_nearest_owner_and_button_5_needs_no_key) {
    Interface near_ifc, far_ifc;
    for (auto* ifc : {&near_ifc, &far_ifc}) {
        auto& i = ifc->create(retail_hash("auto"), 0, std::make_shared<AiInteractionData>());
        i.button = 5;
        PointTrigger t;
        t.radius_sq = 100.0f;
        i.triggers.push_back(t);  // absolute, at the origin
    }
    std::vector<Owner> owners{{1, {}, &far_ifc}, {2, {}, &near_ifc}};
    owners[0].pose.position = {0, 0, 6};
    owners[1].pose.position = {0, 0, 3};
    const auto a = find_activation(owners, {}, Pose{});
    CHECK_TRUE(a.has_value() && a->button == 5u && a->found.entity == 2u);
    CHECK_TRUE(a->found.distance_sq == 9.0f);
}

// N11: the turn that hangs the carry's arms on the chest is found again from
// the points alone, half turns included.
OPENUSM_TEST(Interaction, rigid_fit_finds_the_turn_and_the_shift) {
    using Vec = openusm::RigidFit::Vec;
    const std::vector<Vec> a{{0.1f, 0.2f, 0.0f}, {-0.2f, 0.1f, 0.05f}, {0.0f, -0.1f, 0.2f}, {0.15f, 0.0f, -0.1f}, {-0.05f, 0.25f, 0.1f}};
    for (const float angle : {0.0f, 0.4f, 1.9f, 3.14159f, -2.5f}) {
        std::vector<Vec> b;
        const float c = std::cos(angle), s = std::sin(angle);
        for (const auto& p : a) b.push_back({c * p[0] + s * p[2] + 3, p[1] - 1, -s * p[0] + c * p[2] + 7});
        const auto fit = openusm::fit_rigid(a, b);
        float worst = 0;
        for (std::size_t i = 0; i < a.size(); ++i)
            for (std::size_t k = 0; k < 3; ++k) worst = std::max(worst, std::abs(fit.place(a[i])[k] - b[i][k]));
        CHECK_TRUE(worst < 1e-3f);
        const auto x = fit.turn({1, 0, 0});  // a rotation, never a mirror
        CHECK_TRUE(std::abs(x[0] - c) < 1e-3f && std::abs(x[2] + s) < 1e-3f);
    }
    const auto shift = openusm::fit_rigid({{1, 1, 1}}, {{2, 3, 4}});
    CHECK_TRUE(shift.place({1, 1, 1}) == (Vec{2, 3, 4}));
}

// add_exclusive_interactor: S04's gas tank is for Rhino alone.
OPENUSM_TEST(Interaction, an_exclusive_one_is_open_to_its_interactor_only) {
    Interface ifc;
    auto& tank = ifc.create(retail_hash("PullTank"), 0, wolverine(false));
    tank.triggers.push_back({49.0f, {0, 0, 0}, true});
    tank.exclusive = 7;
    const Pose owner;
    CHECK_TRUE(ifc.find_for(0, tank.button, owner, {1, 0, 1}, 7) != nullptr);
    CHECK_TRUE(ifc.find_for(0, tank.button, owner, {1, 0, 1}, 8) == nullptr);
    CHECK_TRUE(ifc.find_for(0, tank.button, owner, {1, 0, 1}) == nullptr);
    CHECK_TRUE(ifc.find_for(0, tank.button, owner, {9, 0, 1}, 7) == nullptr);
}

// The track_field inode: alternating the two buttons fills it, the same one
// again takes back, and it drains by itself (0x695C00).
OPENUSM_TEST(Interaction, breaking_free_needs_the_two_buttons_in_turn) {
    TrackField hold;
    hold.start(1.5f);
    int presses = 0;
    while (!hold.free() && presses < 40) {
        hold.step(0.1f, presses % 2 ? 2 : 1);
        ++presses;
    }
    CHECK_TRUE(presses == 11);  // +0.1 - 0.015 each time, over 0.9
    hold.stop();
    hold.start(1.5f);
    CHECK_TRUE(hold.value == 0.0f);
    for (int i = 0; i < 40; ++i) hold.step(0.1f, 1);
    CHECK_TRUE(!hold.free() && hold.value == 0.0f);
    hold.step(0.0f, 3);
    CHECK_TRUE(hold.value > 0.09f && hold.last_button == 1);
    hold.step(10.0f, 0);
    CHECK_TRUE(hold.value == 0.0f);
    TrackFieldMeter meter;
    meter.show_track_field();
    CHECK_TRUE(!meter.visible());
    meter.update(0.6f);
    CHECK_TRUE(meter.visible() && meter.zone(12) == 0 && meter.zone(0) == 2);
}

// 0x47E7F0: whoever pulls S04's tank from its left faces it, and the crooked
// owner carries the point with it.
OPENUSM_TEST(Interaction, the_data_places_the_hero_on_its_target) {
    AiInteractionData data;
    const auto put = [&](const std::array<float, 7>& v) { std::memcpy(data.header.data(), v.data(), sizeof v); };
    const auto near = [](const Vec3& a, const Vec3& b) {
        return std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]) < 0.01f;
    };
    Pose target;
    target.position = {100, 5, 50};
    put({-3.94f, 0.84f, 0.25f, 0, -0.7071f, 0, 0.7071f});  // C4223D9A
    auto place = interact_place(data, target);
    CHECK_TRUE(near(place.position, {96.06f, 5.84f, 50.25f}) && near(place.forward, {1, 0, 0}));
    put({3.88f, 0.84f, 0.25f, 0, 0.7071f, 0, 0.7071f});  // C4223F26, from the other side
    place = interact_place(data, target);
    CHECK_TRUE(near(place.forward, {-1, 0, 0}) && near(place.up, {0, 1, 0}));
    target.up = {0, 0, 1};  // on its nose
    target.forward = {0, -1, 0};
    put({0, 1, 2, 0, -1, 0, 0});
    place = interact_place(data, target);
    CHECK_TRUE(near(place.position, {100, 3, 51}) && near(place.forward, {0, 1, 0}));
    // From the other side he keeps the distance and still faces it.
    target = {};
    put({0, 1, 2, 0, -1, 0, 0});
    place = place_from_his_side(interact_place(data, target), target, {-5, 0, 0});
    CHECK_TRUE(near(place.position, {-2, 1, 0}) && near(place.forward, {1, 0, 0}));
    put({0, 0, 0, -431602080.0f, 0, 0, 0});
    CHECK_FALSE(has_place(data));
}
