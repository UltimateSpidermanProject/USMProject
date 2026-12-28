#include "world/actor_clips.h"

#include <array>
#include <cctype>
#include <string>

namespace openusm::world {

namespace {

bool has(std::string_view name, std::string_view token) { return name.find(token) != std::string_view::npos; }

bool ends(std::string_view name, std::string_view token) {
    return name.size() >= token.size() && name.substr(name.size() - token.size()) == token;
}

// "idlcmbt2cwr", "cwr2idlcmbt", "webgun2idl": a transition between two
// states, not a state of its own. Numbered variants ("hitfd2") end in the digit.
bool transition(std::string_view name) {
    for (std::size_t i = 1; i + 1 < name.size(); ++i)
        if (name[i] == '2' && std::isalpha(static_cast<unsigned char>(name[i - 1])) &&
            std::isalpha(static_cast<unsigned char>(name[i + 1])))
            return true;
    return false;
}

}  // namespace

std::optional<ActorClipMatch> actor_clip_role(std::string_view clip_name) {
    std::string lowered(clip_name);
    for (auto& c : lowered) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string_view name = lowered;
    if (name.empty() || transition(name)) return std::nullopt;
    // Reactions to one hero move ("webpchusm", "backsnapven"), web states,
    // grabs, vehicles, props and scripted ambient behaviour.
    static constexpr std::array<std::string_view, 27> excluded{
        "usm", "web", "grb", "grab", "feed", "bite", "swallow", "yank", "interact", "carb_", "getin", "getout",
        "tied", "cheer", "thank", "arrest", "picklock", "fillbag", "cower", "cwr", "lost", "scold", "boast",
        "heycomehere", "letsfight", "holster", "strafe"};
    for (const auto token : excluded)
        if (has(name, token)) return std::nullopt;
    if (ends(name, "ven")) return std::nullopt;

    using R = ActorClipRole;
    if (has(name, "lieground")) return ActorClipMatch{R::Down, 0};
    if (has(name, "fallground")) return ActorClipMatch{R::Down, 1};
    if (has(name, "knockdwpch")) return ActorClipMatch{R::Knockdown, ends(name, "1") ? 0 : 1};
    if (has(name, "knockdwkck")) return ActorClipMatch{R::Knockdown, 2};
    if (has(name, "knockdw")) return ActorClipMatch{R::Knockdown, 3};
    if (ends(name, "fall")) return ActorClipMatch{R::Knockdown, 4};
    if (has(name, "hitfd")) return ActorClipMatch{R::Hit, ends(name, "1") || ends(name, "hitfd") ? 0 : 1};
    if (has(name, "kicked")) return ActorClipMatch{R::Hit, 2};
    if (has(name, "grdstun")) return ActorClipMatch{R::Hit, 3};
    if (has(name, "getup")) return std::nullopt;
    if (ends(name, "_idl")) return ActorClipMatch{R::Idle, 0};
    if (ends(name, "idl")) return ActorClipMatch{R::Idle, 1};
    if (ends(name, "idlnm")) return ActorClipMatch{R::Idle, 2};
    if (ends(name, "run")) return ActorClipMatch{R::Move, 0};
    if (ends(name, "walk")) return ActorClipMatch{R::Move, 1};
    if (has(name, "draw") || has(name, "dodge") || has(name, "block") || has(name, "tired")) return std::nullopt;
    if (has(name, "aimedgunshoot")) return ActorClipMatch{R::Attack, 3, true};
    if (has(name, "gunfire") || has(name, "shoot")) return ActorClipMatch{R::Attack, 4, true};
    if (has(name, "lftpch") || has(name, "rtpch")) return ActorClipMatch{R::Attack, 0};
    if (has(name, "pch") || has(name, "punch")) return ActorClipMatch{R::Attack, 1};
    if (has(name, "kick") || has(name, "kck")) return ActorClipMatch{R::Attack, 1};
    if (has(name, "knifeattack") || has(name, "attack")) return ActorClipMatch{R::Attack, 2};
    if (has(name, "smash") || has(name, "pound") || has(name, "stomp")) return ActorClipMatch{R::Attack, 2};
    if (has(name, "charge")) return ActorClipMatch{R::Attack, 5};
    return std::nullopt;
}

ActorClipRole actor_pose_role(const ActorPoseInput& input) {
    using R = ActorClipRole;
    if (input.defeated) return input.finished_falling && input.can_lie_down ? R::Down : R::Knockdown;
    if (input.hurt || (input.reacting && !input.attacking)) return R::Hit;
    if (input.attacking) return R::Attack;
    if (input.moving) return R::Move;
    return R::Idle;
}

}  // namespace openusm::world
