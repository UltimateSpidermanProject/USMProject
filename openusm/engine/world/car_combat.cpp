#include "world/car_combat.h"

#include <algorithm>
#include <cstring>

namespace openusm::world::car_combat {
namespace {

constexpr std::uint32_t kBodyRecord = 0x91, kActRecord = 0x0C;  // record types
constexpr std::uint32_t kLand = 8, kWait = 9;                   // keys of the 0x91 records
constexpr std::uint32_t kDestroyed = 9, kDamaged = 10;

}  // namespace

void Gun::set(int at, const std::array<float, 7>& v, const Rand01& rand01) {
    node = at;
    hit_points = v[0];
    interval = v[1];
    shots = static_cast<int>(v[2]);
    delay = v[3];
    damage = v[4];
    window = v[5];
    extra = v[6] * 2;  // 0x466954 adds it to itself
    reset(rand01);
}

void Gun::reset(const Rand01& rand01) {
    reload = 0;
    left = shots;
    next = (rand01() * 2 - 1) * 0.5f + 0.5f + delay;
    sense = next - window;
    from_left = rand01() < 0.45f;
    dodged = warned = false;
}

Gun::Result Gun::step(float seconds, float stick_x, const Rand01& rand01) {
    Result out;
    if (shots <= 0 || !(hit_points > 0)) return out;
    sense -= seconds;
    next -= seconds;
    if (next <= 0) reload -= seconds;
    if (!warned && next <= kWarning) out.warned = warned = true;
    if (sense <= 0) {
        out.sensing = true;
        if (from_left ? stick_x > kStick : stick_x < -kStick) dodged = true;
    }
    if (next > 0 || reload > 0) return out;

    reload = (rand01() * 2 - 1) * interval * 0.25f + interval * 0.5f + interval;
    sense = reload - window;
    bool miss = dodged;
    if (!miss && node != 0 && static_cast<float>(shots) * 0.5f < static_cast<float>(left))
        miss = rand01() > 2.0f / static_cast<float>(shots);
    warned = false;
    (miss ? out.missed : out.hit) = true;
    if (--left <= 0) reset(rand01);
    return out;
}

Attach::Attach(const format::AiInteractionData& data, std::uint16_t node) : data_(&data), node_(node) {}

const format::AiAnimRecord* Attach::find(std::uint32_t type, std::uint32_t key) const noexcept {
    for (const auto& record : data_->anims)
        if (record.type == type && record.has_key && record.key.value == key && record.key.extra == node_) return &record;
    return nullptr;
}

bool Attach::start(std::uint32_t key) {  // 0x6B3A30
    return run(find(kActRecord, key));
}

bool Attach::run(const format::AiAnimRecord* record) {
    if (!record) return false;
    record_ = record;
    phase_ = Phase::Act;
    enter_ = true;
    return true;
}

bool Attach::read_controls(const Input& in) {  // 0x6B54D0
    if (in.slammed) slammed_ = true;
    if (in.raised)
        for (const auto& record : data_->anims)
            if (record.type == kActRecord && record.has_key && record.key.extra == node_ && record.extra[1] == in.raised) return run(&record);
    if (destroyed_) return start(kDestroyed);
    if (damaged_) {
        damaged_ = false;
        return start(kDamaged);
    }
    if (in.jump) return start(4);
    if (in.attack && !slammed_) return start(0);
    if (in.attack_secondary && !slammed_) return start(1);
    if (in.grab) return start(3);
    if (in.web) return start(2);
    if (in.stick_y > kStick) return start(6);
    if (in.stick_y < -kStick) return start(5);
    if (in.stick_x > kStick) return start(8);
    if (in.stick_x < -kStick) return start(7);
    return false;
}

Output Attach::step(const Input& in) {
    Output out;
    if (in.chain_signal) chain_ = true;  // CMBT_CHAIN, 0x68E1F0
    const auto wait = [this] {
        phase_ = Phase::Wait;
        enter_ = true;
    };
    const auto body = [&](std::uint32_t key, bool loop, const char* signal) {
        const auto* record = find(kBodyRecord, key);
        out.clip = record ? record->anim_hash : 0;
        out.loop = loop;
        out.signal = signal;
        enter_ = chain_ = false;
    };
    switch (phase_) {
        case Phase::Land:
            if (enter_) body(kLand, false, "entity::ATTACH_PRE_INTERACT_PHASE");
            else if (!(chain_ && read_controls(in)) && in.clip_over) wait();
            break;
        case Phase::Wait:
            if (enter_) body(kWait, true, "entity::ATTACH_INTERACT_PHASE");
            else read_controls(in);
            break;
        case Phase::Act: {
            const auto act = static_cast<Act>(record_->extra[0]);
            if (enter_) {
                enter_ = chain_ = false;
                out.clip = record_->anim_hash;
                out.physical_hit = act == Act::Thrown;
                if (act == Act::Leave || act == Act::Thrown) attached_ = false;
                out.jumped_off = act == Act::Leave;
                break;
            }
            if (act == Act::Attack && in.attack_signal) std::memcpy(&out.car_damage, &record_->extra[3], sizeof out.car_damage);
            if ((act == Act::Attack || act == Act::Dodge) && chain_ && read_controls(in)) break;
            if (!in.clip_over) break;
            if (act == Act::Leave || act == Act::Thrown) {
                phase_ = Phase::Done;
                out.signal = "entity::ATTACH_POST_INTERACT_PHASE";
                break;
            }
            if (act == Act::ChangeNode) node_ = static_cast<std::uint16_t>(record_->extra[2]);
            wait();
            break;
        }
        case Phase::Done:
            break;
    }
    return out;
}

std::optional<Strike> strike(const std::array<float, 3>& to_victim, const std::array<float, 3>& facing, float speed,
                             int car_type) noexcept {
    float reach = car_type == 1 ? 3.5f : 4.5f;  // 0x6CB495
    if (speed > 5.0f) reach += speed / 15.0f;
    float ahead = 0, squared = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const float d = to_victim[i] - facing[i] * kStrikeAhead;
        ahead += d * facing[i];
        squared += d * d;
    }
    // 0x6CB67E: metres ahead of that point, not a cosine.
    if (ahead <= 0.8f || squared > reach * reach) return std::nullopt;
    const float damage = std::min(speed * speed * 0.06f, 25.0f);
    if (damage < 1.0f) return std::nullopt;
    return Strike{damage, damage >= 2.5f};
}

}  // namespace openusm::world::car_combat
