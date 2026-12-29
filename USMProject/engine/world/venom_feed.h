#pragma once

namespace openusm::world::combat {

// PCPACK_DIRECTORY: VENOM type 15, Feed_Loop. BASE_AI moves 18 and 19
// both name this script. The S01 actor has a different script and budget.
// These are the values passed to set_ifc_num, before host-side HP limits.
class VenomFeed {
public:
    // 0x456FC0..0x4571AE: construct the move script, then call activate().
    // @0922 caches MAX_HIT_POINTS, @093B..0947 stores HP and the budget.
    VenomFeed(float hp, float maximum) : last_hp_(hp), maximum_(maximum) {}

    // 0x456C39..8B invokes frame_advance(dt, status). @0984..09C5 reads
    // current HP before the write. The amount is not limited to the remainder.
    float advance(float hp, float seconds) noexcept {
        last_hp_ = hp;
        if (hp >= maximum_ || remaining_ <= 0) return hp;
        const float amount = 0.7f * seconds * 30.0f;
        remaining_ -= amount;
        return hp + amount;
    }

    // 0x448065: deactivate(), @094D..0976. The script uses its last
    // pre-write HP sample here, not a second get_ifc_num.
    [[nodiscard]] float finish(float hp) const noexcept {
        return last_hp_ < maximum_ && remaining_ > 0 ? last_hp_ + remaining_ : hp;
    }

private:
    float last_hp_, maximum_;
    float remaining_ = 7.0f;
};

}  // namespace openusm::world::combat
