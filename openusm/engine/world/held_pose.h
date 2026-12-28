#pragma once
// What somebody plays because a script, an errand or fear says so, by the
// rules of his own animation machine: whoever is pinned crawls out before he
// walks, whoever sits down stays seated. The street's people: GMU_MAN and
// GMU_WOMAN of any mission pack (type 3 resources).
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "world/als_machine.h"

namespace openusm::world {

class HeldPose {
public:
    struct Now {
        std::uint32_t anim = 0;
        float time = 0.0f;  // seconds since the clip began; not wrapped
    };
    // `clip_length`: seconds, nullopt for a clip that is not there.
    HeldPose(std::shared_ptr<const als::AlsResource> machine,
             std::function<std::optional<float>(std::uint32_t)> clip_length, std::function<int()> rand = {});
    HeldPose(const HeldPose&) = delete;
    HeldPose& operator=(const HeldPose&) = delete;

    // A parameter his rules ask for from outside: of a car, 3 is the seat and 4
    // its kind (0 for the clips CarA_*, more for CarB_*).
    void set_param(std::uint32_t id, float value) { params_[id] = value; }

    // One frame. `category`: what is asked of him, "" to be free again.
    // nullopt: he stands or walks as anybody.
    std::optional<Now> step(const std::string& category, float seconds);
    // His machine has no way from standing to what is asked.
    [[nodiscard]] bool refused() const noexcept { return refused_; }

private:
    [[nodiscard]] bool stands();
    [[nodiscard]] bool rises();  // his clip ends in him standing

    std::shared_ptr<const als::AlsResource> machine_;
    std::function<std::optional<float>(std::uint32_t)> clip_length_;
    als::AnimationLogicSystem als_;
    std::string asked_;
    std::map<std::uint32_t, float> params_;
    bool ready_ = false, met_ = false, refused_ = false;
};

}  // namespace openusm::world
