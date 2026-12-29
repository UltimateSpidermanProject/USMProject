// Tests for engine/world/als_meta_anim: the swing (0x1E8) and linear blend
// (0x1E9) ALS meta animations.
//
// Synthetic cases pin the arithmetic read from USM.exe; they test the
// software, never the format. Corpus cases (OPENUSM_CORPUS) re-measure the
// meta tables and drive Spider-Man's usmswing_a / usmmeta_wall_run.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/als_meta_anim.h"

using namespace openusm::world::als;
using openusm::retail_hash;

namespace {

bool approx(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

std::uint32_t word_at(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8 |
           static_cast<std::uint32_t>(b[at + 2]) << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

MetaAnim synthetic(std::uint32_t cls, std::uint32_t n) {
    MetaAnim m;
    m.class_id = cls;
    m.name_hash = 0xABCD0000u + cls;
    for (std::uint32_t i = 0; i < n; ++i) m.items.push_back({0x100u + i, 0, 0, 0x3F000000u});
    return m;
}

MetaParamGetter constant(std::uint32_t id, float v) {
    return [id, v](std::uint32_t q) -> std::optional<float> {
        if (q == id) return v;
        return std::nullopt;
    };
}

// Weight of item `i` in a bracket, for the continuity sweep.
float weight_of(const SwingMetaBracket& b, std::uint32_t i) {
    float w = 0.0f;
    if (b.lo == i) w += 1.0f - b.t;
    if (b.hi == i) w += b.t;
    return w;
}

}  // namespace

OPENUSM_TEST(AlsMetaAnim, swing_bracket_reads_the_retail_breakpoints) {
    auto b = swing_meta_bracket(100.0f);  // [90, 112.5): items 4 -> 5, 1/22.5
    CHECK_EQ(b.lo, 4u);
    CHECK_EQ(b.hi, 5u);
    CHECK_TRUE(approx(b.t, 1.0f - 12.5f / 22.5f));
    b = swing_meta_bracket(200.0f);  // [180, 225): 8 -> 9, 1/45
    CHECK_EQ(b.lo, 8u);
    CHECK_EQ(b.hi, 9u);
    CHECK_TRUE(approx(b.t, 1.0f - 25.0f / 45.0f));
    b = swing_meta_bracket(350.0f);  // [315, 360): 11 -> 0 (wrap)
    CHECK_EQ(b.lo, 11u);
    CHECK_EQ(b.hi, 0u);
    CHECK_TRUE(approx(b.t, 1.0f - 10.0f / 45.0f));
    b = swing_meta_bracket(10.0f);  // tail: 0 -> 2 over 45 (0x4A070F)
    CHECK_EQ(b.lo, 0u);
    CHECK_EQ(b.hi, 2u);
    CHECK_TRUE(approx(b.t, 1.0f - 35.0f / 45.0f));
    b = swing_meta_bracket(-30.0f);  // negative clamps to 0
    CHECK_EQ(b.lo, 0u);
    CHECK_EQ(b.hi, 2u);
    CHECK_TRUE(approx(b.t, 0.0f));
    b = swing_meta_bracket(22.5f);  // pure item 1
    CHECK_EQ(b.lo, 1u);
    CHECK_EQ(b.hi, 2u);
    CHECK_TRUE(approx(b.t, 0.0f));
    // Every breakpoint lands on t = 0 of its own item.
    const float at[] = {22.5f, 45, 67.5f, 90, 112.5f, 135, 157.5f, 180, 225, 270, 315};
    for (std::uint32_t k = 0; k < 11; ++k) {
        b = swing_meta_bracket(at[k]);
        CHECK_EQ(b.lo, k + 1);
        CHECK_TRUE(approx(b.t, 0.0f));
    }
}

OPENUSM_TEST(AlsMetaAnim, swing_bracket_is_continuous_except_at_22_5) {
    // t weighs `hi`: with that reading every breakpoint but 22.5 is
    // continuous (the argument the header uses for the blend order).
    const float at[] = {22.5f, 45, 67.5f, 90, 112.5f, 135, 157.5f, 180, 225, 270, 315};
    for (std::uint32_t k = 0; k < 11; ++k) {
        const auto left = swing_meta_bracket(at[k] - 1e-3f);
        const auto right = swing_meta_bracket(at[k]);
        float worst = 0.0f;
        for (std::uint32_t i = 0; i < 12; ++i)
            worst = std::fmax(worst, std::fabs(weight_of(left, i) - weight_of(right, i)));
        if (k == 0) {
            CHECK_TRUE(worst > 0.4f);  // 0.5/0.5 of items 0/2 -> item 1
        } else {
            CHECK_MSG(worst < 1e-3f, "discontinuity at breakpoint " + std::to_string(at[k]));
        }
    }
    // 360 wraps onto item 0.
    const auto top = swing_meta_bracket(360.0f - 1e-3f);
    CHECK_TRUE(weight_of(top, 0) > 0.999f);
}

OPENUSM_TEST(AlsMetaAnim, linear_blend_bracket_floor_ceil_and_defaults) {
    auto b = linear_blend_bracket(3, std::nullopt);  // absent -> 0.5 -> f = 1
    CHECK_EQ(b.lo, 1u);
    CHECK_EQ(b.hi, 1u);
    CHECK_TRUE(approx(b.x, 0.5f));
    b = linear_blend_bracket(3, 0.75f);  // f = 1.5
    CHECK_EQ(b.lo, 1u);
    CHECK_EQ(b.hi, 2u);
    CHECK_TRUE(approx(b.t, 0.5f));
    b = linear_blend_bracket(3, -2.0f);  // clamps to 0
    CHECK_EQ(b.lo, 0u);
    CHECK_EQ(b.hi, 0u);
    b = linear_blend_bracket(3, 7.0f);  // clamps to 1
    CHECK_EQ(b.lo, 2u);
    CHECK_EQ(b.hi, 2u);
    b = linear_blend_bracket(3, 0.1f);  // f = 0.2
    CHECK_EQ(b.lo, 0u);
    CHECK_EQ(b.hi, 1u);
    CHECK_TRUE(approx(b.t, 0.2f));
    b = linear_blend_bracket(1, 0.9f);
    CHECK_EQ(b.lo, 0u);
    CHECK_EQ(b.hi, 0u);
}

OPENUSM_TEST(AlsMetaAnim, swing_smooths_the_angle_over_one_normalized_unit) {
    const auto meta = synthetic(kMetaAnimSwing, 12);
    MetaAnimState st;
    const float step = (1.0f / 30.0f) / kSwingMetaDuration;  // 1/150 per 30 Hz frame
    // First update fills the window with the current value, even at dt 0.
    auto r = evaluate_meta_anim(meta, constant(kSwingMetaParam, 100.0f), 0.0f, 0.0f, st);
    CHECK_TRUE(r.valid);
    CHECK_EQ(r.count, std::size_t{2});
    CHECK_TRUE(approx(r.driver, 100.0f, 1e-3f));
    CHECK_EQ(r.clips[0].anim, 0x104u);
    CHECK_EQ(r.clips[1].anim, 0x105u);
    CHECK_TRUE(approx(r.clips[1].weight, 1.0f - 12.5f / 22.5f));
    CHECK_TRUE(approx(r.clips[0].weight + r.clips[1].weight, 1.0f));
    CHECK_TRUE(approx(r.clips[0].normalized_time, 0.0f));  // static poses
    CHECK_TRUE(approx(r.clips[1].normalized_time, 0.0f));
    // Half a window at 200 -> average 150.
    for (int i = 0; i < 75; ++i)
        r = evaluate_meta_anim(meta, constant(kSwingMetaParam, 200.0f), 0.3f, step, st);
    CHECK_MSG(approx(r.driver, 150.0f, 0.05f), "half window " + std::to_string(r.driver));
    CHECK_EQ(r.clips[0].item, 6u);
    CHECK_EQ(r.clips[1].item, 7u);
    CHECK_TRUE(approx(r.clips[0].normalized_time, 0.0f));
    // A full window later only 200 remains.
    for (int i = 0; i < 75; ++i)
        r = evaluate_meta_anim(meta, constant(kSwingMetaParam, 200.0f), 0.6f, step, st);
    CHECK_MSG(approx(r.driver, 200.0f, 0.05f), "full window " + std::to_string(r.driver));
    CHECK_EQ(r.clips[0].item, 8u);
    CHECK_EQ(r.clips[1].item, 9u);
    // dt below 0.0005 (0x888ED4) leaves the window as it is.
    r = evaluate_meta_anim(meta, constant(kSwingMetaParam, 0.0f), 0.6f, 0.0004f, st);
    CHECK_TRUE(approx(r.driver, 200.0f, 0.05f));
    // reset() restarts with the current value.
    st.reset();
    r = evaluate_meta_anim(meta, constant(kSwingMetaParam, 300.0f), 0.0f, step, st);
    CHECK_TRUE(approx(r.driver, 300.0f, 1e-3f));
    CHECK_EQ(r.clips[0].item, 10u);
    CHECK_EQ(r.clips[1].item, 11u);
}

OPENUSM_TEST(AlsMetaAnim, swing_absent_param_reads_zero) {
    const auto meta = synthetic(kMetaAnimSwing, 12);
    MetaAnimState st;
    const auto r = evaluate_meta_anim(meta, {}, 0.0f, 0.0f, st);
    CHECK_TRUE(r.valid);
    CHECK_EQ(r.clips[0].item, 0u);
    CHECK_EQ(r.clips[1].item, 2u);
    CHECK_TRUE(approx(r.clips[0].weight, 1.0f));
}

OPENUSM_TEST(AlsMetaAnim, linear_blend_drives_items_with_the_meta_time) {
    const auto meta = synthetic(kMetaAnimLinearBlend, 3);
    MetaAnimState st;
    auto r = evaluate_meta_anim(meta, constant(kLinearBlendMetaParam, 0.75f), 0.4f, 0.01f, st);
    CHECK_TRUE(r.valid);
    CHECK_EQ(r.count, std::size_t{2});
    CHECK_EQ(r.clips[0].anim, 0x101u);
    CHECK_EQ(r.clips[1].anim, 0x102u);
    CHECK_TRUE(approx(r.clips[1].weight, 0.5f));
    CHECK_TRUE(approx(r.clips[0].normalized_time, 0.4f));  // synchronised phase
    CHECK_TRUE(approx(r.clips[1].normalized_time, 0.4f));
    r = evaluate_meta_anim(meta, {}, 0.7f, 0.01f, st);  // absent -> 0.5 -> item 1 alone
    CHECK_EQ(r.count, std::size_t{1});
    CHECK_EQ(r.clips[0].anim, 0x101u);
    CHECK_TRUE(approx(r.clips[0].weight, 1.0f));
    CHECK_TRUE(approx(r.clips[0].normalized_time, 0.7f));
}

OPENUSM_TEST(AlsMetaAnim, durations_and_unknown_classes) {
    CHECK_TRUE(approx(*meta_anim_duration(synthetic(kMetaAnimSwing, 12), 0.8f), 5.0f));
    CHECK_TRUE(approx(*meta_anim_duration(synthetic(kMetaAnimLinearBlend, 3), 0.8f), 0.8f));
    CHECK_FALSE(meta_anim_duration(synthetic(0x95, 0), 0.8f).has_value());
    MetaAnimState st;
    CHECK_FALSE(evaluate_meta_anim(synthetic(0x95, 0), {}, 0.0f, 0.0f, st).valid);
    CHECK_FALSE(evaluate_meta_anim(synthetic(kMetaAnimSwing, 11), {}, 0.0f, 0.0f, st).valid);
    CHECK_FALSE(evaluate_meta_anim(synthetic(kMetaAnimLinearBlend, 0), {}, 0.0f, 0.0f, st).valid);
}

namespace {

constexpr std::uint32_t kAlsKeyType = 3;

std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> als_rows(const std::string& path) {
    std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> out;
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return out;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return out;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        out.emplace_back(row.name_hash, std::vector<std::uint8_t>(v->data, v->data + v->size));
    }
    return out;
}

}  // namespace

OPENUSM_TEST(AlsMetaAnimCorpus, every_swing_meta_has_twelve_items) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::size_t packs = 0, rows = 0, swing = 0, swing12 = 0, linear = 0, linear_items = 0;
    std::size_t usmswing_a = 0;
    std::set<std::uint32_t> usmswing_a_words;  // +0x30 of each copy
    const auto files = openusm::fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    if (!files) return;
    for (const auto& f : *files) {
        if (f.is_directory || openusm::fs::extension_of(f.path) != ".PCPACK") continue;
        ++packs;
        for (const auto& row : als_rows(f.path)) {
            ++rows;
            const auto r = parse_als(row.second.data(), row.second.size());
            if (!r) continue;
            for (const auto& m : r->meta_anims) {
                if (m.class_id == kMetaAnimSwing) {
                    ++swing;
                    if (m.items.size() == 12) ++swing12;
                    if (m.name_hash == 0x766C0A3Du && m.extra.size() >= 12) {
                        ++usmswing_a;
                        usmswing_a_words.insert(word_at(m.extra, 8));
                    }
                } else if (m.class_id == kMetaAnimLinearBlend) {
                    ++linear;
                    if (!m.items.empty()) ++linear_items;
                }
            }
        }
    }
    std::printf("ALS meta census: packs=%zu rows=%zu swing=%zu (12 items: %zu) linear=%zu "
                "(with items: %zu)\n",
                packs, rows, swing, swing12, linear, linear_items);
    CHECK_EQ(rows, std::size_t{245});  // positive control: test_als_machine's count
    CHECK_TRUE(swing > 0);
    CHECK_EQ(swing12, swing);  // 0x49E310 / 0x4A0793 index 12 fixed slots
    CHECK_TRUE(linear > 0);
    CHECK_EQ(linear_items, linear);
    // The word at +0x30 differs between copies of the same meta: a stale
    // pointer, not a param-name hash.
    std::printf("usmswing_a copies=%zu distinct +0x30 words=%zu\n", usmswing_a,
                usmswing_a_words.size());
    CHECK_TRUE(usmswing_a >= 1);
    if (usmswing_a > 1) CHECK_TRUE(usmswing_a_words.size() > 1);
}

OPENUSM_TEST(AlsMetaAnimCorpus, spiderman_swing_state_plays_usmswing_a) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    const std::vector<std::uint8_t>* bytes = nullptr;
    const auto rows = als_rows(std::string(root) + "/ULTIMATE_SPIDERMAN.PCPACK");
    for (const auto& r : rows)
        if (r.first == 0x1189AB87u) bytes = &r.second;
    CHECK_MSG(bytes != nullptr, "ULTIMATE_SPIDERMAN.PCPACK ALS row 1189AB87");
    if (bytes == nullptr) return;
    const auto r = parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Spider-Man ALS");

    // The swing state's anim hash is the meta's name hash.
    const State* swing_state = nullptr;
    for (const auto& s : r->base->states)
        if (s.id == 0x4923F797u) swing_state = &s;
    CHECK_MSG(swing_state != nullptr, "state 4923F797");
    if (swing_state == nullptr) return;
    CHECK_EQ(swing_state->anim, 0x766C0A3Du);
    const auto* meta = find_meta_anim(*r, swing_state->anim);
    CHECK_MSG(meta != nullptr, "usmswing_a in the meta table");
    if (meta == nullptr) return;
    CHECK_EQ(meta->class_id, kMetaAnimSwing);
    CHECK_EQ(meta->name, std::string("usmswing_a"));
    CHECK_EQ(retail_hash("usmswing_a"), 0x766C0A3Du);
    CHECK_EQ(meta->items.size(), std::size_t{12});
    for (std::uint32_t i = 0; i < 12 && i < meta->items.size(); ++i) {
        const std::string name = "usmswingnorm" + std::to_string(i);
        CHECK_MSG(meta->items[i][0] == retail_hash(name), "item " + std::to_string(i) + " " + name);
        CHECK_EQ(meta->items[i][3], 0x3F000000u);  // the 0.5f, unread by the runtime
    }
    // mVector header: +0x2C count 12, +0x30 data pointer (non-null, stale).
    CHECK_EQ(meta->extra.size(), std::size_t{0x70 - 0x28});
    CHECK_EQ(word_at(meta->extra, 4), 12u);
    CHECK_NE(word_at(meta->extra, 8), 0u);
    CHECK_TRUE(approx(*meta_anim_duration(*meta, 0.0f), 5.0f));

    // Steady 100 degrees: usmswingnorm4 -> usmswingnorm5.
    MetaAnimState st;
    const float step = (1.0f / 30.0f) / kSwingMetaDuration;
    MetaAnimBlend b;
    for (int i = 0; i < 40; ++i)
        b = evaluate_meta_anim(*meta, constant(kSwingMetaParam, 100.0f), step * static_cast<float>(i), step, st);
    CHECK_TRUE(b.valid);
    CHECK_EQ(b.clips[0].anim, retail_hash("usmswingnorm4"));
    CHECK_EQ(b.clips[1].anim, retail_hash("usmswingnorm5"));
    CHECK_TRUE(approx(b.clips[1].weight, 1.0f - 12.5f / 22.5f));

    // usmmeta_wall_run: linear blend over left / centre / right.
    const auto* wall = find_meta_anim(*r, 0x7495991Fu);
    CHECK_MSG(wall != nullptr, "usmmeta_wall_run");
    if (wall == nullptr) return;
    CHECK_EQ(wall->class_id, kMetaAnimLinearBlend);
    CHECK_EQ(wall->items.size(), std::size_t{3});
    CHECK_EQ(wall->items[0][0], retail_hash("usmwallrunl"));
    CHECK_EQ(wall->items[1][0], retail_hash("usmwallrun"));
    CHECK_EQ(wall->items[2][0], retail_hash("usmwallrunr"));
    b = evaluate_meta_anim(*wall, {}, 0.25f, step, st);
    CHECK_EQ(b.count, std::size_t{1});
    CHECK_EQ(b.clips[0].anim, retail_hash("usmwallrun"));
    b = evaluate_meta_anim(*wall, constant(kLinearBlendMetaParam, 0.0f), 0.25f, step, st);
    CHECK_EQ(b.count, std::size_t{1});
    CHECK_EQ(b.clips[0].anim, retail_hash("usmwallrunl"));
}
