#include "world/als_meta_anim.h"

#include <cmath>

namespace openusm::world::als {

namespace {

// x87 "fcom; test ah,1; jne": taken when below OR unordered.
bool below(float a, float b) noexcept { return !(a >= b); }

constexpr float kInv45 = 0x1.6c16c2p-6f;    // 0x881318 = 0x3CB60B61
constexpr float kInv22_5 = 0x1.6c16c2p-5f;  // 0x881328 = 0x3D360B61

}  // namespace

std::optional<float> meta_anim_duration(const MetaAnim& meta, float item0_clip_duration) noexcept {
    if (meta.class_id == kMetaAnimSwing) return kSwingMetaDuration;            // 0x494210
    if (meta.class_id == kMetaAnimLinearBlend) return item0_clip_duration;     // 0x499DD0
    return std::nullopt;
}

const MetaAnim* find_meta_anim(const AlsResource& als, std::uint32_t anim_hash) noexcept {
    for (const auto& m : als.meta_anims)
        if (m.name_hash == anim_hash) return &m;
    return nullptr;
}

SwingMetaBracket swing_meta_bracket(float v) noexcept {
    // 0x4A054B..0x4A0731: the first threshold v is not below selects the
    // upper breakpoint H, the item pair and the scale.
    struct Row { float at; float upper; std::uint32_t lo, hi; float scale; };
    static constexpr Row rows[] = {
        {315.0f, 360.0f, 11, 0, kInv45},    // 0x87EB94 / 0x880A94
        {270.0f, 315.0f, 10, 11, kInv45},   // 0x881330
        {225.0f, 270.0f, 9, 10, kInv45},    // 0x87EB98
        {180.0f, 225.0f, 8, 9, kInv45},     // 0x880A98
        {157.5f, 180.0f, 7, 8, kInv22_5},   // 0x88132C
        {135.0f, 157.5f, 6, 7, kInv22_5},   // 0x87EB8C
        {112.5f, 135.0f, 5, 6, kInv22_5},   // 0x881324
        {90.0f, 112.5f, 4, 5, kInv22_5},    // 0x881190
        {67.5f, 90.0f, 3, 4, kInv22_5},     // 0x881320
        {45.0f, 67.5f, 2, 3, kInv22_5},     // 0x87EB90
        {22.5f, 45.0f, 1, 2, kInv22_5},     // 0x88131C
    };
    float upper = 45.0f;  // tail 0x4A070F: items 0 -> 2 over [0, 45)
    std::uint32_t lo = 0, hi = 2;
    float scale = kInv45;
    bool found = false;
    for (const auto& r : rows) {
        if (!below(v, r.at)) {
            upper = r.upper; lo = r.lo; hi = r.hi; scale = r.scale;
            found = true;
            break;
        }
    }
    if (!found && v < 0.0f) v = 0.0f;  // 0x4A070F: clamp only when ordered and < 0
    // x87 (53-bit precision control) then fsubr 1.0 and stored as float.
    const double t = 1.0 - (static_cast<double>(upper) - static_cast<double>(v)) * static_cast<double>(scale);
    return {lo, hi, static_cast<float>(t)};
}

LinearBlendBracket linear_blend_bracket(std::size_t count, std::optional<float> param) noexcept {
    float x = kLinearBlendMissingParam;
    if (param) {
        x = *param;
        // 0x4A0A33: "fcom 0; test ah,5; jp" keeps x when >= 0 (or unordered).
        if (x < 0.0f) x = 0.0f;
        // 0x4A0A4A: clamp to 1 when not (x <= 1).
        else if (!(x <= 1.0f) && !std::isnan(x)) x = 1.0f;
    }
    const auto n = static_cast<std::int32_t>(count) - 1;  // 0x4A0A65
    const float f = static_cast<float>(static_cast<double>(n) * static_cast<double>(x));  // stored float [esp+0x3C]
    const float fl = static_cast<float>(std::floor(static_cast<double>(f)));  // [esp+0x18] float
    const double ce = std::ceil(static_cast<double>(f));  // stays on the FPU stack
    float t = f - fl;
    if (t < 0.0f) t = 0.0f;
    else if (!(t <= 1.0f) && !std::isnan(t)) t = 1.0f;
    // __ftol truncates (0x822160).
    return {static_cast<std::uint32_t>(static_cast<std::int32_t>(fl)),
            static_cast<std::uint32_t>(static_cast<std::int32_t>(ce)), t, x};
}

MetaAnimBlend evaluate_meta_anim(const MetaAnim& meta, const MetaParamGetter& param,
                                 float normalized_time, float normalized_delta,
                                 MetaAnimState& state) {
    MetaAnimBlend out;
    const auto get = [&](std::uint32_t id) -> std::optional<float> {
        return param ? param(id) : std::nullopt;
    };
    if (meta.class_id == kMetaAnimSwing) {
        if (meta.items.size() < 12) return out;  // the instance indexes 12 slots
        // 0x4A04E6: |n_a - n_b|; 0x4A0521 get_param(10), absent -> 0.
        const float value = get(kSwingMetaParam).value_or(0.0f);
        state.angle_window.push(std::fabs(normalized_delta), value);  // 0x4A0539
        const float angle = state.angle_window.average(kSwingMetaWindow);  // 0x4A0546
        const auto b = swing_meta_bracket(angle);
        out.valid = true;
        out.count = 2;
        out.driver = angle;
        out.clips[0] = {b.lo, meta.items[b.lo][0], 0.0f, 1.0f - b.t};
        out.clips[1] = {b.hi, meta.items[b.hi][0], 0.0f, b.t};
        return out;
    }
    if (meta.class_id == kMetaAnimLinearBlend) {
        if (meta.items.empty()) return out;
        const auto p = get(kLinearBlendMetaParam);
        const auto b = linear_blend_bracket(meta.items.size(), p);
        if (b.lo >= meta.items.size() || b.hi >= meta.items.size()) return out;
        out.valid = true;
        out.driver = b.x;
        if (b.lo == b.hi) {  // 0x49E725: single item, played directly
            out.count = 1;
            out.clips[0] = {b.lo, meta.items[b.lo][0], normalized_time, 1.0f};
            return out;
        }
        out.count = 2;
        out.clips[0] = {b.lo, meta.items[b.lo][0], normalized_time, 1.0f - b.t};
        out.clips[1] = {b.hi, meta.items[b.hi][0], normalized_time, b.t};
        return out;
    }
    return out;
}

}  // namespace openusm::world::als
