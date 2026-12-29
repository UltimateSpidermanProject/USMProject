#include "test_harness.h"
#include "tools/controller_state.h"

namespace {
using namespace openusm::pad;
constexpr std::uint16_t a = 0x1000, x = 0x4000;

OPENUSM_TEST(Controller, hints_follow_input_not_idle_devices_or_stick_noise) {
    History history;
    Selection devices;
    State state;
    auto layout=PromptLayout::Keyboard;
    const auto poll=[&] {
        devices.begin();
        devices.offer(0,history,state);
        devices.finish();
        layout=devices.prompts(layout);
    };
    poll();
    state.lx=3500;
    poll();
    CHECK_TRUE(layout==PromptLayout::Keyboard);
    state.buttons=a;
    poll();
    CHECK_TRUE(layout==PromptLayout::Xbox);
    layout=PromptLayout::Keyboard;
    poll();
    CHECK_TRUE(layout==PromptLayout::Keyboard);
    state.lx=20000;
    poll();
    CHECK_TRUE(layout==PromptLayout::Xbox);
    devices.begin(); devices.finish();
    CHECK_TRUE(devices.prompts(layout)==PromptLayout::Keyboard);
    DirectSample sample;
    sample.vendor=0x054c;
    CHECK_TRUE(map_direct(sample).layout==PromptLayout::PlayStation);
    sample.vendor=0x057e;
    CHECK_TRUE(map_direct(sample).layout==PromptLayout::Nintendo);
}

OPENUSM_TEST(Controller, direct_input_enumerates_once_then_waits_for_device_changes) {
    DirectInputDiscovery discovery;
    CHECK_TRUE(discovery.take(0));
    discovery.reset_focus();
    for (std::uint64_t ms = 1; ms <= 60000; ++ms) CHECK_FALSE(discovery.take(ms));
    discovery.changed(60100);
    discovery.changed(60300);
    discovery.reset_focus();
    CHECK_FALSE(discovery.take(60350));
    CHECK_TRUE(discovery.take(60550));
    CHECK_FALSE(discovery.take(120000));
}

OPENUSM_TEST(Controller, direct_input_retries_are_bounded_and_hotplug_rearms_them) {
    DirectInputDiscovery discovery;
    CHECK_TRUE(discovery.take(100));
    discovery.failed(100);
    discovery.failed(120);
    CHECK_FALSE(discovery.take(599));
    CHECK_TRUE(discovery.take(600));
    discovery.failed(600);
    CHECK_TRUE(discovery.take(2100));
    discovery.failed(2100);
    CHECK_FALSE(discovery.take(60000));
    discovery.reset_focus();
    CHECK_TRUE(discovery.take(60001));
    discovery.changed(61000);
    CHECK_TRUE(discovery.take(61250));
    discovery.failed(61250);
    CHECK_TRUE(discovery.take(61750));
    CHECK_FALSE(discovery.take(120000));
}

struct TwoPads {
    Selection choice;
    History first{}, last{};
    void frame(State zero, State three) {
        choice.begin();
        choice.offer(0, first, zero);
        choice.offer(3, last, three);
        choice.finish();
    }
};

OPENUSM_TEST(Controller, idle_slot_zero_does_not_swallow_slot_three) {
    TwoPads pads;
    pads.frame({}, {});
    CHECK_TRUE(pads.choice.active == 0u);
    pads.frame({}, {x});
    CHECK_TRUE(pads.choice.active == 3u);
    CHECK_EQ(pads.choice.before.buttons, 0);
    CHECK_EQ(pads.choice.current.buttons, x);
    pads.frame({a}, {x});
    pads.frame({a}, {x}); // A held button on the old slot cannot take over again.
    CHECK_TRUE(pads.choice.active == 0u);
}

OPENUSM_TEST(Controller, stick_and_trigger_edges_select_their_own_device) {
    TwoPads pads;
    pads.frame({}, {});
    State stick{};
    stick.ly = 28000;
    pads.frame({}, stick);
    CHECK_TRUE(pads.choice.active == 3u);
    pads.frame({0, 30, 0}, stick);
    CHECK_TRUE(pads.choice.active == 3u);
    pads.frame({0, 31, 0}, stick);
    CHECK_TRUE(pads.choice.active == 0u);
    CHECK_EQ(pads.choice.before.lt, 30);
    stick.rt = 255;
    pads.frame({0, 31, 0}, stick);
    CHECK_TRUE(pads.choice.active == 3u);
    CHECK_EQ(pads.choice.before.rt, 0);
}

OPENUSM_TEST(Controller, connection_and_focus_recovery_require_release) {
    Selection choice;
    History history{};
    const auto read = [&](State state) {
        choice.begin();
        choice.offer(4, history, state);
        choice.finish();
    };
    const State held{a, 255, 255};
    for (int attempt = 0; attempt < 2; ++attempt) {
        history = {};
        read(held);
        read(held);
        CHECK_TRUE(choice.active == 4u);
        CHECK_EQ(choice.current.buttons, 0);
        CHECK_EQ(choice.current.lt, 0);
        CHECK_EQ(choice.current.rt, 0);
        read({});
        read(held);
        CHECK_EQ(choice.before.buttons, 0);
        CHECK_EQ(choice.current.buttons, a);
        CHECK_EQ(choice.current.lt, 255);
        CHECK_EQ(choice.current.rt, 255);
    }
    choice.begin();
    choice.finish();
    CHECK_TRUE(!choice.active);
    CHECK_EQ(choice.current.buttons, 0);
    CHECK_EQ(choice.current.rt, 0);
}

OPENUSM_TEST(Controller, directinput_missing_axes_and_hat_are_neutral) {
    DirectSample raw{};
    const auto neutral = map_direct(raw);
    CHECK_EQ(neutral.buttons, 0);
    CHECK_TRUE(!neutral.lx && !neutral.ly && !neutral.rx && !neutral.ry && !neutral.lt && !neutral.rt);
    constexpr std::array<int,8> hat{1,9,8,10,2,6,4,5};
    for (unsigned i = 0; i < hat.size(); ++i) {
        raw.pov = i * 4500;
        CHECK_EQ(map_direct(raw).buttons, hat[i]);
    }
    raw.pov = 0xffff;
    CHECK_EQ(map_direct(raw).buttons, 0);
}

OPENUSM_TEST(Controller, sony_z_rz_stick_and_independent_triggers) {
    DirectSample raw{};
    raw.vendor = 0x054c;
    raw.present = 0x3f;
    raw.axes = {0, 65535, 65535, 32768, 65535, 0};
    raw.buttons = 1u << 1; // Cross
    const auto state = map_direct(raw);
    CHECK_EQ(state.buttons, a);
    CHECK_EQ(state.lx, -32768);
    CHECK_EQ(state.ly, -32767);
    CHECK_EQ(state.rx, 32767);
    CHECK_EQ(state.ry, 32767);
    CHECK_EQ(state.lt, 128);
    CHECK_EQ(state.rt, 255);
}

OPENUSM_TEST(Controller, nintendo_four_axes_and_digital_triggers) {
    DirectSample raw{};
    raw.vendor = 0x057e;
    raw.present = 0x0f;
    raw.axes = {32768, 32768, 0, 65535, 0, 0};
    raw.buttons = (1u << 6) | (1u << 7);
    const auto state = map_direct(raw);
    CHECK_EQ(state.rx, -32768);
    CHECK_EQ(state.ry, -32767);
    CHECK_EQ(state.lt, 255);
    CHECK_EQ(state.rt, 255);
}

OPENUSM_TEST(Controller, xbox_shared_z_axis_and_view_menu_buttons) {
    DirectSample raw{};
    raw.vendor = 0x045e;
    raw.present = 0x1f;
    raw.axes.fill(32768);
    raw.buttons = (1u << 6) | (1u << 7);
    CHECK_EQ(map_direct(raw).buttons, 0x30);
    CHECK_TRUE(!map_direct(raw).lt && !map_direct(raw).rt);
    raw.axes[2] = 65535;
    CHECK_TRUE(map_direct(raw).lt == 255 && !map_direct(raw).rt);
    raw.axes[2] = 0;
    CHECK_TRUE(map_direct(raw).rt == 255 && !map_direct(raw).lt);
}

OPENUSM_TEST(Controller, menu_hysteresis_and_direction_only_repeat) {
    Navigation nav;
    State stick{a};
    stick.lx = 16000;
    CHECK_EQ(nav.step(stick, 0), 0);
    stick.ly = 24000;
    CHECK_EQ(nav.step(stick, 10), 1);
    stick.lx = 0;
    stick.ly = 12000;
    CHECK_EQ(nav.step(stick, 389), 0);
    CHECK_EQ(nav.step(stick, 390), 1);
    CHECK_EQ(nav.step(stick, 499), 0);
    CHECK_EQ(nav.step(stick, 500), 1);
    stick.ly = 9000;
    CHECK_EQ(nav.step(stick, 610), 0);
    stick.ly = 12000;
    CHECK_EQ(nav.step(stick, 800), 0);
    stick.buttons = 4;
    CHECK_EQ(nav.step(stick, 801), 4);
}
}  // namespace
