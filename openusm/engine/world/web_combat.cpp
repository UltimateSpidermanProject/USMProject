// Spider-Man web combat moves and the victim's web states. See web_combat.h
// for the evidence; addresses are PC USM.exe (image base 0x400000).

#include "world/web_combat.h"
#include "core/retail_string_hash.h"

#include <algorithm>

namespace openusm::world::web {

std::optional<PoleTether> pole_tether(const Point& from, const Point& tip, float seconds) noexcept {
    const float dx = tip[0] - from[0], dy = tip[1] - from[1], dz = tip[2] - from[2];
    if (!(dy >= 3.5f && dx*dx + dy*dy + dz*dz <= kStrandReach*kStrandReach)) return std::nullopt;
    return PoleTether{tip, {tip[0], tip[1] - 2.5f, tip[2]}, std::max(seconds, kStrandSeconds)};
}

Point PoleTether::pull(const Point& from, float dt) noexcept {
    if (remaining <= dt) {
        remaining = 0;
        return feet;
    }
    Point next = from;
    for (std::size_t i = 0; i < 3; ++i) next[i] += (feet[i] - from[i]) * (dt / remaining);
    remaining -= dt;
    return next;
}

std::array<std::array<float, 3>, 2> WebStrand::line(const std::array<float, 3>& hand) const noexcept {
    const float t = std::clamp(seconds / kStrandSeconds, 0.0f, 1.0f);
    std::array<float, 3> moving{};
    for (std::size_t i = 0; i < 3; ++i) moving[i] = hand[i] + (end[i] - hand[i]) * t;
    if (released) return {moving, end};
    return {hand, moving};
}

void HandStrands::signal(std::uint32_t event, std::uint32_t node, const std::array<float, 3>& ahead) noexcept {
    const bool start = event == retail_hash("WEB_START");
    if (!start && event != retail_hash("WEB_END")) return;
    auto* strand = node == retail_hash("BIP01 L HAND") ? &left : node == retail_hash("BIP01 R HAND") ? &right : nullptr;
    if (!strand) return;
    if (start) *strand = {true, false, 0.0f, ahead};
    else if (strand->live && !strand->released) strand->released = true, strand->seconds = 0;
}

void HandStrands::step(float dt, bool in_move, const std::array<float, 3>* target) noexcept {
    for (auto* strand : {&left, &right}) {
        if (!strand->live) continue;
        if (target) strand->end = *target;
        strand->seconds += dt;
        if (!in_move && !strand->released) strand->released = true, strand->seconds = 0;
        if (strand->released && strand->seconds >= kStrandSeconds) *strand = {};
    }
}

WebMove web_move_for_category(std::uint32_t category) noexcept {
    switch (category) {
    case kFdWebTie: return WebMove::Tie;
    case kAirWeb: return WebMove::AirWeb;
    case kFdWebPunch: return WebMove::Punch;
    case kFdWebKick: return WebMove::Kick;
    case kFdWebGrab: return WebMove::Grab;
    case kWebToPole: return WebMove::Pole;
    case kFdWebYank: return WebMove::Yank;
    default: return WebMove::None;
    }
}

std::uint32_t victim_category(WebMove move) noexcept {
    // results.field_8 of moves 26..35 (BASE_AI, VERIFIED).
    switch (move) {
    case WebMove::Tie: case WebMove::AirWeb: return kFdWebTieBySpider;
    case WebMove::Punch: return kWebPunchBySpider;
    case WebMove::Kick: return kWebKickBySpider;
    case WebMove::Grab: return kWebGrabBySpider;
    case WebMove::Pole: return kWebPoleBySpider;
    case WebMove::Yank: return kWebYankBySpider;
    case WebMove::None: break;
    }
    return 0;
}

const char* web_move_name(WebMove move) noexcept {
    switch (move) {
    case WebMove::Tie: return "Fd_Web_Tie";
    case WebMove::AirWeb: return "Air_Web";
    case WebMove::Punch: return "Fd_Web_Punch";
    case WebMove::Kick: return "Fd_Web_Kick";
    case WebMove::Grab: return "Fd_Web_Grab";
    case WebMove::Pole: return "Web_To_Pole";
    case WebMove::Yank: return "Fd_Web_Yank";
    case WebMove::None: break;
    }
    return "none";
}

combo::ButtonSample web_button(bool pressed_this_frame, bool down, float hold_time) noexcept {
    combo::ButtonSample b;
    b.triggered = pressed_this_frame;
    b.down = down || pressed_this_frame;
    b.hold_time = hold_time;
    return b;
}

WebVictimClips gang_skin_clips() noexcept {
    // PCANIM bank of CITY_SKINHEAD_THUG (TL type 8), clip durations as stored.
    WebVictimClips c;
    c.tie_start = 0.567f;    // gss_webtrap2
    c.trap_loop = 2.833f;    // gss_webtrap
    c.trap_break = 1.067f;   // gss_webtrapbreak
    c.punch = 1.333f;        // gss_webpchusm
    c.kick = 2.2f;           // gss_webkckusm
    c.grab = 2.3f;           // gss_webgrbusm
    c.yank = 2.267f;         // gss_webpull
    // Fd_Web_Splat_By_Spider (same bank, section 5).
    c.splat_start = 0.5f;    // gss_webblindhit
    c.splat_loop = 0.0f;     // gss_webblindloop: no pose samples, length UNKNOWN
    c.splat_break = 1.667f;  // gss_webblindbreak
    return c;
}

bool WebVictimCategories::has(std::uint32_t category) const noexcept {
    switch (category) {
    case kFdWebTieBySpider: return tie;
    case kWebPunchBySpider: return punch;
    case kWebKickBySpider: return kick;
    case kWebGrabBySpider: return grab;
    case kWebYankBySpider: return yank;
    case kWebPoleBySpider: return pole;
    case kFdWebSplatBySpider: return splat;
    default: return false;
    }
}

WebVictimCategories categories_from(const std::vector<std::uint32_t>& ids) noexcept {
    const auto has = [&](std::uint32_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    WebVictimCategories c;
    c.tie = has(kFdWebTieBySpider);
    c.punch = has(kWebPunchBySpider);
    c.kick = has(kWebKickBySpider);
    c.grab = has(kWebGrabBySpider);
    c.yank = has(kWebYankBySpider);
    c.pole = has(kWebPoleBySpider);
    c.splat = has(kFdWebSplatBySpider);
    return c;
}

float WebbedVictim::state_length() const noexcept {
    switch (state_) {
    case WebVictimState::TieStart: return clips_.tie_start;
    case WebVictimState::Trapped: return clips_.trap_loop;
    case WebVictimState::Breaking: return clips_.trap_break;
    case WebVictimState::Punched: return clips_.punch;
    case WebVictimState::Kicked: return clips_.kick;
    case WebVictimState::Grabbed: return clips_.grab;
    case WebVictimState::Yanked: return clips_.yank;
    case WebVictimState::SplatStart: return clips_.splat_start;
    case WebVictimState::SplatLoop: return clips_.splat_loop;
    case WebVictimState::SplatBreak: return clips_.splat_break;
    default: return 0.0f;
    }
}

bool WebbedVictim::request(std::uint32_t category) noexcept {
    if (!categories_.has(category)) return false;
    // A machine without Fd_Web_Tie_By_Spider (VENOM) plays its strike
    // reactions as ordinary hits (VenHitFd) with no web loop to return to:
    // the category exists, but no web state is entered.
    if (!categories_.tie) return true;
    // Incoming rules (cinc) of each category are unconditional, so a request
    // always enters the category's first state.
    switch (category) {
    case kFdWebTieBySpider: enter(WebVictimState::TieStart); return true;
    case kWebPunchBySpider: enter(WebVictimState::Punched); return true;
    case kWebKickBySpider: enter(WebVictimState::Kicked); return true;
    case kWebGrabBySpider: enter(WebVictimState::Grabbed); return true;
    case kWebYankBySpider: enter(WebVictimState::Yanked); return true;
    // Fd_Web_Splat_By_Spider: the category's incoming rule (and the explicit
    // rule of trans groups 0 and 2) enters FdWebSplatBySpiderStart.
    case kFdWebSplatBySpider: enter(WebVictimState::SplatStart); return true;
    // Web_Pole_By_Spider plays a physics state (class 0x1ED) whose exits are
    // param 54 tests; it is not modelled here (UNKNOWN pole behaviour).
    default: return false;
    }
}

void WebbedVictim::step(float dt, float param54) noexcept {
    if (state_ == WebVictimState::Free || state_ == WebVictimState::Unconscious) return;
    time_ += dt;
    const float length = state_length();
    phase_ = length > 0.0f ? time_ / length : 1.0f;
    // A splat loop of UNKNOWN length (no pose samples) has no phase.
    if (state_ == WebVictimState::SplatLoop && !(length > 0.0f)) phase_ = 0.0f;
    const bool down = param54 >= 1.9f && param54 <= 2.1f;     // filters 54:1.9..2.1
    const bool up = param54 >= -0.1f && param54 <= 0.1f;      // filters 54:-0.1..0.1
    const bool clip_done = time_ >= length;                    // param 104 (frames left) <= 0
    switch (state_) {
    case WebVictimState::TieStart:
        // Category Fd_Web_Tie_By_Spider: cimp -> fall_unconscious on 54 ~ 2;
        // the state's own rule -> loop at clip end.
        if (down) enter(WebVictimState::Unconscious);
        else if (clip_done) enter(WebVictimState::Trapped);
        break;
    case WebVictimState::Trapped:
        if (down) enter(WebVictimState::Unconscious);
        else if (up && phase_ >= 1.0f) enter(WebVictimState::Breaking);  // 93:1..9999
        break;
    case WebVictimState::Breaking:
        if (clip_done) enter(WebVictimState::Free);
        break;
    case WebVictimState::Punched: case WebVictimState::Kicked:
    case WebVictimState::Grabbed: case WebVictimState::Yanked: {
        // Category rules in order: clip end -> loop, then 54 ~ 2 and phase.
        const float knockout_phase = state_ == WebVictimState::Kicked ? 0.9201f : 0.9501f;
        if (clip_done) enter(WebVictimState::Trapped);
        else if (down && phase_ >= knockout_phase) enter(WebVictimState::Unconscious);
        break;
    }
    // Fd_Web_Splat_By_Spider has no param 54 rule (section 5).
    case WebVictimState::SplatStart:
        if (clip_done) enter(WebVictimState::SplatLoop);                     // 104 <= 0
        break;
    case WebVictimState::SplatLoop:
        if (phase_ >= kSplatLoopExitPhase) enter(WebVictimState::SplatBreak);  // 93:0.5..100
        break;
    case WebVictimState::SplatBreak:
        if (clip_done) enter(WebVictimState::Free);                          // 104 <= 0 -> idle
        break;
    default: break;
    }
}

float tie_hold_seconds(const WebVictimClips& clips) noexcept {
    return clips.tie_start + clips.trap_loop + clips.trap_break;
}

std::optional<float> splat_hold_seconds(const WebVictimClips& clips) noexcept {
    if (!(clips.splat_loop > 0.0f)) return std::nullopt;
    return clips.splat_start + kSplatLoopExitPhase * clips.splat_loop + clips.splat_break;
}

std::optional<float> reaction_param54(const ReactionParam54Input& in) noexcept {
    // 0x6AFBDA: nothing is written without the damage interface (vt+0x114).
    if (!in.has_damage_interface) return std::nullopt;
    // 0x6AFC38: fcomp hit points with 0.0 (0x871780); not > 0 -> 2.0.
    if (!(in.hit_points > 0.0f)) return 2.0f;
    const float subdued = in.ragdoll_ready ? 4.0f : 3.0f;  // 0x6AFEFD / 0x6AFF0E
    if (in.subdue_reaction) {
        // 0x6AFC75: subdual (+0x21C) > 0 -> 3/4, else 0.
        return in.subdual > 0.0f ? subdued : 0.0f;
    }
    // 0x6AFED6: fcomp +0x1C with the double 4.5 (0x8A4A88), jp to 0: below
    // 4.5 -> 3/4; at or above it, or unordered -> 0.
    return in.state_1c < 4.5f ? subdued : 0.0f;
}

ReactionEnd reaction_end_state(bool has_damage_interface, float hit_points, float subdual) noexcept {
    if (!has_damage_interface) return ReactionEnd::None;                       // 0x6B010E
    if (subdual > 1e-4f && hit_points < 1e-4f) return ReactionEnd::Subdued;     // 0x4C8B90, 0x8711FC
    if (!(hit_points > 0.0f)) return ReactionEnd::Unconscious;                  // 0x48C960
    return ReactionEnd::None;
}

std::uint32_t reaction_bark(std::uint32_t reaction_category, float& cooldown) noexcept {
    // 0x6AD2E5: fcomp +0x74 with 0.0, jp skips: only a cooldown <= 0 speaks.
    if (!(cooldown <= 0.0f)) return 0;
    cooldown = kBarkCooldownSeconds;  // 0x6AD332
    // 0x6AF75E: the reaction category against Fd_Web_Splat_By_Spider.
    return reaction_category == kFdWebSplatBySpider ? kThugWebbedBark : kThugDamageBark;
}

}  // namespace openusm::world::web
