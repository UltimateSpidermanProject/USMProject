#include "world/held_pose.h"

#include <cmath>
#include <utility>

#include "core/retail_string_hash.h"

namespace openusm::world {
namespace {
const std::uint32_t kStanding = retail_hash("Idle_Walk_Run");
}

HeldPose::HeldPose(std::shared_ptr<const als::AlsResource> machine,
                   std::function<std::optional<float>(std::uint32_t)> clip_length, std::function<int()> rand)
    : machine_(std::move(machine)), clip_length_(std::move(clip_length)), als_(machine_.get()) {
    // A clip still to be read counts as one second, so that "it ended" (104)
    // does not hold at once.
    als_.clip_duration = [this](std::uint32_t anim) -> std::optional<float> {
        return clip_length_ ? clip_length_(anim).value_or(1.0f) : 1.0f;
    };
    als_.internal_param = [this](std::uint32_t id) -> std::optional<float> {
        const auto& clip = als_.base().clip();
        const float length = als_.clip_duration(clip.anim).value_or(1.0f);
        switch (id) {
        case 91: return clip.time;
        case 92: return length > 0.0f ? std::fmod(clip.time, length) : 0.0f;
        case 93: return length > 0.0f ? clip.time / length : 0.0f;
        default: return std::nullopt;
        }
    };
    als_.rand = std::move(rand);
    if (!machine_ || !machine_->base) return;
    std::uint32_t idle = 0;
    if (const auto* standing = als_.base().find_category(kStanding))
        for (const auto& rule : standing->incoming_rules)
            if (!idle && !rule.source && rule.filters.empty()) idle = rule.action.dest;
    if (!idle || !als_.base().find_state(idle)) {
        idle = 0;
        for (const auto& state : machine_->base->states)
            if (!idle && state.category == kStanding) idle = state.id;
    }
    if (!idle) return;
    als_.set_active(idle);
    als_.frame_advance(0.0f);
    ready_ = true;
}

bool HeldPose::stands() {
    const auto* state = als_.base().current_state();
    return !state || state->category == kStanding;
}

bool HeldPose::rises() {
    const auto* state = als_.base().current_state();
    if (!state) return false;
    for (const auto& rule : state->implicit_rules) {
        const auto* then = als_.base().find_state(rule.action.dest);
        if (rule.filters.size() == 1 && rule.filters[0].param_id == als::kParamClipFramesLeft && then && then->category == kStanding) return true;
    }
    return false;
}

std::optional<HeldPose::Now> HeldPose::step(const std::string& category, float seconds) {
    if (category != asked_) {
        asked_ = category;
        met_ = refused_ = false;
    }
    if (!ready_) {
        refused_ = !category.empty();
        return std::nullopt;
    }
    als_.base().set_desired_param(0, 0.0f);
    for (const auto& [id, value] : params_) als_.base().set_desired_param(id, value);
    // 0x689D80 asks only for what he is not in, and an AI state once (0x6A8050).
    // INFERENCE: a clip that ends standing (crawling out) is not cut short, as
    // walking waits for the standing category (0x6A773D).
    if (category.empty() ? !stands() && !rises() : !met_)
        als_.base().request_category_transition(category.empty() ? kStanding : retail_hash(category));
    als_.frame_advance(seconds);
    if (stands()) {
        refused_ = !category.empty() && !met_;
        return std::nullopt;
    }
    if (!category.empty() && als_.base().current_state()->category == retail_hash(category)) met_ = true;
    return Now{als_.base().clip().anim, als_.base().clip().time};
}

}  // namespace openusm::world
