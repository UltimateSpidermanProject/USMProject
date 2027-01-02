#include "world/enemy_combat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"

namespace openusm::world::combat {

namespace {

constexpr float kRandScale = 3.05185094e-05f;  // 0x87E690, 1/32767
constexpr float kFrame = 0.0333333351f;        // 0x87E6D8, 1/30
constexpr float kDefaultSpeed = 4.0f;          // 0x91F65C

float rand01(RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * kRandScale; }

float as_float(std::uint32_t bits) noexcept {
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}

std::uint32_t load_u32(const std::uint8_t* p) noexcept {
    std::uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

float load_f32(const std::uint8_t* p) noexcept { return as_float(load_u32(p)); }

float dist_sq(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

MoveOrder go(const Vec3& dest, float speed, float arrival) noexcept {
    MoveOrder o;
    o.kind = MoveOrder::Kind::kGoto;
    o.dest = dest;
    o.speed = speed;
    o.arrival = arrival;
    return o;
}

MoveOrder stop() noexcept {
    MoveOrder o;
    o.kind = MoveOrder::Kind::kStop;
    return o;
}

const ComboChain* chain_at(const std::vector<ComboChain>& chains, std::optional<std::size_t> i) noexcept {
    return (i && *i < chains.size()) ? &chains[*i] : nullptr;
}

const combo::ComboMove* chain_move(const ComboChain& c, std::size_t step, const combo::ComboTable& t) noexcept {
    if (step >= c.moves.size() || c.moves[step] >= t.moves.size()) return nullptr;
    return &t.moves[c.moves[step]];
}

}  // namespace

// ---------------------------------------------------------------------------
// Parameters.
// ---------------------------------------------------------------------------

EnemyCombatParams read_enemy_params(const format::BaseAi& ai) noexcept {
    EnemyCombatParams p;
    for (const auto& prm : ai.params) {
        const float f = as_float(prm.value_bits);
        const auto i = static_cast<std::int32_t>(prm.value_bits);
        const auto h = prm.name_hash;
        auto is = [h](const char* name) { return h == retail_hash(name); };
        if (prm.type == 0) {
            if (is("default_attack_recovery_time")) p.default_attack_recovery_time = f;
            else if (is("min_engage_distance")) p.min_engage_distance = f;
            else if (is("max_engage_distance")) p.max_engage_distance = f;
            else if (is("upd_movement_timer")) p.upd_movement_timer = f;
            else if (is("desired_combat_radius")) p.desired_combat_radius = f;
            else if (is("attack_token_release_time")) p.attack_token_release_time = f;
            else if (is("punch_to_block_timer")) p.punch_to_block_timer = f;
            else if (is("punch_to_block_limit")) p.punch_to_block_limit = f;
            else if (is("punch_blocking_timer")) p.punch_blocking_timer = f;
            else if (is("move_to_attack_speed")) p.move_to_attack_speed = f;
            else if (is("time_to_attack")) p.time_to_attack = f;
            else if (is("engage_timer")) p.engage_timer = f;
            else if (is("target_selection_time")) p.target_selection_time = f;
        } else if (prm.type == 1) {
            if (is("manual_attack_selection")) p.manual_attack_selection = i;
            else if (is("hold_position")) p.hold_position = i;
            else if (is("max_acquired_attack_tokens")) p.max_acquired_attack_tokens = i;
            else if (is("max_redeemed_attack_tokens")) p.max_redeemed_attack_tokens = i;
        }
    }
    return p;
}

// ---------------------------------------------------------------------------
// Hit points.
// ---------------------------------------------------------------------------

std::optional<EntityHitPoints> find_entity_hit_points(const std::uint8_t* data, std::size_t size,
                                                       std::size_t* block_offset) noexcept {
    if (!data || size < 0x23C + 16) return std::nullopt;
    auto integral = [](float v) { return v == std::floor(v); };
    for (std::size_t i = 0; i + 0x23C + 16 <= size; i += 4) {
        const float hp = load_f32(data + i + 0x1FC), mn = load_f32(data + i + 0x200),
                    mx = load_f32(data + i + 0x204);
        const float ar = load_f32(data + i + 0x20C), amn = load_f32(data + i + 0x210),
                    amx = load_f32(data + i + 0x214);
        const float mul = load_f32(data + i + 0x1D4);
        if (!(mn == 0.0f && hp == mx && hp >= 1.0f && hp < 1e6f && integral(hp))) continue;
        if (!(amn == 0.0f && amx >= 1.0f && amx < 1e6f && integral(amx) && ar >= 0.0f && ar <= amx)) continue;
        if (mul != 1.0f) continue;
        // The un_mash int stream: MAX_HIT_POINTS, HIT_POINTS, MAX_ARMOR, ARMOR.
        const std::uint32_t want[4] = {static_cast<std::uint32_t>(static_cast<std::int32_t>(mx)),
                                       static_cast<std::uint32_t>(static_cast<std::int32_t>(hp)),
                                       static_cast<std::uint32_t>(static_cast<std::int32_t>(amx)),
                                       static_cast<std::uint32_t>(static_cast<std::int32_t>(ar))};
        for (std::size_t j = i + 0x23C; j + 16 <= size; j += 4) {
            if (load_u32(data + j) == want[0] && load_u32(data + j + 4) == want[1] &&
                load_u32(data + j + 8) == want[2] && load_u32(data + j + 12) == want[3]) {
                if (block_offset) *block_offset = i;
                return EntityHitPoints{hp, mx, ar, amx};
            }
        }
    }
    return std::nullopt;
}

std::optional<std::array<float, 8>> find_entity_script_numbers(const std::uint8_t* data, std::size_t size) noexcept {
    constexpr std::size_t kImage = 0x8C, kNumbers = 0x0C, kCount = 10;
    if (!data || size < kImage) return std::nullopt;
    for (std::size_t i = 0; i + kImage <= size; i += 4) {
        if (load_u32(data + i) != 0x7ACE5BADu || load_u32(data + i + 4) != 0 || (load_u32(data + i + 8) & 0xFFu) != 1) continue;
        const auto* image = data + i + kNumbers;
        bool any = false, plain = true;
        for (std::size_t k = 0; k < kCount; ++k) {
            const float value = load_f32(image + 4 * k);
            any = any || (k < 8 && value != 0.0f);
            plain = plain && std::isfinite(value) && std::abs(value) < 1e6f && (value == 0.0f || std::abs(value) > 1e-6f);
        }
        if (!any || !plain) continue;
        for (std::size_t j = i + kImage; j + 4 * kCount + 4 <= size; j += 4) {
            if (std::memcmp(data + j, image, 4 * kCount) != 0) continue;
            const auto length = load_u32(data + j + 4 * kCount);  // of the first string, with its end
            if (length < 1 || length > 256) continue;
            std::array<float, 8> out{};
            for (std::size_t k = 0; k < out.size(); ++k) out[k] = load_f32(image + 4 * k);
            return out;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Chains.
// ---------------------------------------------------------------------------

std::vector<ComboChain> decode_chains(const std::uint8_t* payload, std::size_t size,
                                      const format::ComboSystem& combo) {
    std::vector<ComboChain> out;
    for (const auto& c : combo.chains) {
        if (!payload || c.image.offset + 0x44 > size || c.image.size < 0x44) continue;
        const auto* b = payload + c.image.offset;
        ComboChain ch;
        ch.name_hash = load_u32(b + 0x14);
        ch.finish_mode = static_cast<std::int32_t>(load_u32(b + 0x18));
        ch.min_attack_distance = load_f32(b + 0x2C);
        ch.max_attack_distance = load_f32(b + 0x30);
        ch.select_min_distance = load_f32(b + 0x34);
        ch.select_max_distance = load_f32(b + 0x38);
        ch.weight = load_f32(b + 0x3C);
        ch.recovery_time = load_f32(b + 0x40);
        if (c.integers.offset + c.integers.size <= size) {
            for (std::size_t o = 0; o + 4 <= c.integers.size; o += 4) {
                ch.moves.push_back(static_cast<std::uint16_t>(load_u32(payload + c.integers.offset + o) & 0xFFFFu));
            }
        }
        if (c.telegraphs.offset + c.telegraphs.size <= size) {
            for (std::size_t o = 0; o + 12 <= c.telegraphs.size; o += 12) {
                const auto* t = payload + c.telegraphs.offset + o;
                ch.telegraphs.push_back({load_u32(t), load_f32(t + 4), load_f32(t + 8)});
            }
        }
        out.push_back(std::move(ch));
    }
    return out;
}

float chain_weight(const ComboChain& chain, const combo::ComboTable& table, const ChainChoiceInput& in) noexcept {
    // 0x471700, per chain.
    const auto* first = chain_move(chain, 0, table);
    if (!first) return 0.0f;
    if (!(chain.select_min_distance <= in.distance && in.distance <= chain.select_max_distance)) return 0.0f;
    if (in.predicted_distance &&
        !(*in.predicted_distance >= chain.min_attack_distance && *in.predicted_distance <= chain.max_attack_distance)) return 0.0f;
    if (!(first->range_horizontal_min <= in.horizontal && in.horizontal <= first->range_horizontal_max)) return 0.0f;
    if (!(first->range_vertical_min <= in.dy && in.dy <= first->range_vertical_max)) return 0.0f;  // signed dy
    if (!first->links.empty()) {
        // 0x4681A0: one link must name the current ALS category.
        bool any = false;
        for (const auto& l : first->links) any = any || l.category_hash == in.current_category;
        if (!any) return 0.0f;
    }
    return chain.weight;
}

std::optional<std::size_t> weighted_pick(const std::vector<float>& weights, RetailRand& rand) {
    // 0x48ACD0.
    float total = 0.0f;
    for (float w : weights) if (w > 0.0f) total += w;
    if (total <= 0.0f) return std::nullopt;
    const float r = rand01(rand) * total;
    float acc = 0.0f;
    std::optional<std::size_t> last;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (!(weights[i] > 0.0f)) continue;
        acc += weights[i];
        last = i;
        if (r <= acc) return i;
    }
    return last;  // float round-off guard: r == total
}

std::optional<std::size_t> choose_chain(const std::vector<ComboChain>& chains, const combo::ComboTable& table,
                                        const ChainChoiceInput& in, RetailRand& rand) {
    if (!in.has_als) return std::nullopt;
    std::vector<float> w;
    w.reserve(chains.size());
    for (const auto& c : chains) w.push_back(chain_weight(c, table, in));
    return weighted_pick(w, rand);
}

// ---------------------------------------------------------------------------
// EnemyCombat.
// ---------------------------------------------------------------------------

void EnemyCombat::init(const EnemyCombatParams& p) noexcept {
    punch_counter = 0.0f;
    blocking_time = 0.0f;
    punch_increment = p.punch_to_block_timer * kFrame;
    punch_limit = p.punch_to_block_limit * kFrame;
    block_duration = p.punch_blocking_timer * kFrame;
}

void EnemyCombat::tick(float dt, bool move_playing_or_pending) noexcept {
    if (!move_playing_or_pending) {
        recovery -= dt;
        if (recovery < 0.0f) recovery = 0.0f;
    }
    punch_counter -= dt;
    blocking_time -= dt;
}

void EnemyCombat::on_incoming_move(std::int32_t incoming_move_class) noexcept {
    if (incoming_move_class != 0 || blocking_time > 0.0f) return;
    if (!(punch_counter > 0.0f)) punch_counter = 0.0f;
    punch_counter += punch_increment;
    if (punch_counter >= punch_limit) {
        blocking_time = block_duration;
        punch_counter = 0.0f;
    }
}

EnemyCombat::Reaction EnemyCombat::on_reaction(std::int32_t reaction_type) noexcept {
    if (reaction_type == 2) {
        blocking_time = 0.0f;
        return Reaction::kDefault;
    }
    if (reaction_type == 0 && blocking_time > 0.0f) return Reaction::kBlock;
    return Reaction::kDefault;
}

void EnemyCombat::set_recovery(const ComboChain* c, const EnemyCombatParams& p) noexcept {
    recovery = (c && c->recovery_time > 0.0f) ? c->recovery_time : p.default_attack_recovery_time;
}

bool ensure_chain(EnemyCombat& c, const EnemyCombatParams& p, const std::vector<ComboChain>& chains,
                  const combo::ComboTable& table, const ChainChoiceInput& in, RetailRand& rand) {
    if (p.manual_attack_selection > 0) return true;
    if (!c.chain) {
        c.chain = choose_chain(chains, table, in, rand);
        c.chain_kind = c.chain.has_value();
        if (!c.chain) c.recovery = 0.5f;
    }
    return c.chain.has_value();
}

// ---------------------------------------------------------------------------
// Tokens.
// ---------------------------------------------------------------------------

bool TokenManager::holds(EnemyId owner) const noexcept {
    for (const auto& t : tokens_) if (t.owner == owner) return true;
    return false;
}

void TokenManager::refresh_key(EnemyId owner, float d) noexcept {
    for (auto& t : tokens_) if (t.owner == owner && !t.redeemed) t.key = d;
}

bool TokenManager::acquire(EnemyId owner, EnemyId target, float own_dist_sq, std::int32_t max_acquired,
                           std::int32_t max_redeemed) {
    if (holds(owner)) return true;
    std::vector<std::size_t> live;
    std::int32_t redeemed = 0;
    for (std::size_t i = 0; i < tokens_.size(); ++i) {
        const auto& t = tokens_[i];
        if (t.target != target || !(t.timer > 0.0f)) continue;
        if (t.redeemed) ++redeemed;
        else live.push_back(i);
    }
    if (redeemed >= max_redeemed) return false;
    const auto acquired = static_cast<std::int32_t>(live.size()) + redeemed;
    if (acquired >= max_acquired) {
        std::stable_sort(live.begin(), live.end(),
                         [this](std::size_t a, std::size_t b) { return tokens_[a].key < tokens_[b].key; });
        const auto cut = static_cast<std::size_t>(std::max(0, max_acquired - 1 - redeemed));
        if (cut >= live.size()) return false;
        const float d = std::sqrt(own_dist_sq) + 3.0f;
        if (!(d * d < tokens_[live[cut]].key)) return false;
        std::vector<EnemyId> drop;
        for (std::size_t k = cut; k < live.size(); ++k) drop.push_back(tokens_[live[k]].owner);
        for (auto o : drop) release(o);
    }
    tokens_.push_back({owner, target, own_dist_sq, 15.0f, false});
    return true;
}

void TokenManager::redeem(EnemyId owner, float release_time) noexcept {
    EnemyId target = 0;
    bool found = false;
    for (auto& t : tokens_) {
        if (t.owner != owner) continue;
        t.redeemed = true;
        t.timer = release_time;
        target = t.target;
        found = true;
    }
    if (!found) return;
    // Every un-redeemed token on the same target is destroyed.
    tokens_.erase(std::remove_if(tokens_.begin(), tokens_.end(),
                                 [&](const AttackToken& t) { return t.target == target && !t.redeemed; }),
                  tokens_.end());
}

void TokenManager::release(EnemyId owner) noexcept {
    tokens_.erase(std::remove_if(tokens_.begin(), tokens_.end(),
                                 [owner](const AttackToken& t) { return t.owner == owner; }),
                  tokens_.end());
}

void TokenManager::tick(float dt) noexcept {
    for (auto& t : tokens_) {
        t.timer -= dt;
        if (t.timer < 0.0f) t.timer = 0.0f;
    }
    tokens_.erase(std::remove_if(tokens_.begin(), tokens_.end(),
                                 [](const AttackToken& t) { return !(t.timer > 0.0f); }),
                  tokens_.end());
}

// ---------------------------------------------------------------------------
// combat_idle.
// ---------------------------------------------------------------------------

Vec3 combat_spacing_pos(int slot, const Vec3& c, float r) noexcept {
    constexpr float s = 0.707106769f;
    static constexpr float dirs[8][2] = {{0, 1}, {s, s}, {1, 0}, {s, -s}, {0, -1}, {-s, -s}, {-1, 0}, {-s, s}};
    const auto& d = dirs[static_cast<unsigned>(slot) & 7u];
    return {c[0] + d[0] * r, c[1], c[2] + d[1] * r};
}

int neighbour_slot(int slot, const Vec3& actor, const Vec3& target, float radius) noexcept {
    const int after = (slot + 2) & 7, before = (slot - 2) & 7;
    return dist_sq(actor, combat_spacing_pos(after, target, radius)) <
                   dist_sq(actor, combat_spacing_pos(before, target, radius)) ? after : before;
}

void SpacingSlots::update(EnemyId owner, int& slot, const Vec3& actor, const Vec3& target, float radius) noexcept {
    float best = 999999.875f;  // 0x497423FE
    for (int i = 0; i < 8; ++i) {
        const float d = dist_sq(actor, combat_spacing_pos(i, target, radius));
        if (d < best) {
            best = d;
            slot = i;
        }
    }
    if (slot < 0) return;
    auto& place = places_[static_cast<std::size_t>(slot)];
    if (place.owner == 0 || best < place.key) place = {owner, best};
}

void SpacingSlots::leave(EnemyId owner, int& slot) noexcept {
    if (slot >= 0 && places_[static_cast<std::size_t>(slot)].owner == owner) places_[static_cast<std::size_t>(slot)] = {};
    slot = -1;
}

void SpacingSlots::forget(EnemyId owner) noexcept {
    for (auto& place : places_) if (place.owner == owner) place = {};
}

bool SpacingSlots::taken_by_other(int slot, EnemyId self) const noexcept {
    if (slot < 0 || slot > 7) return false;
    const auto owner = places_[static_cast<std::size_t>(slot)].owner;
    return owner != 0 && owner != self;
}

void CombatIdle::activate(const EnemyCombatParams& p) noexcept {
    min_engage = p.min_engage_distance;
    max_engage = p.max_engage_distance;
    hold_position = p.hold_position;
    upd_movement_timer = p.upd_movement_timer;
    movement_timer = 0.0f;
    slot = -1;
}

MoveOrder CombatIdle::tick(float dt, const IdleInput& in, float r, RetailRand& rand) noexcept {
    movement_timer -= dt;
    if (movement_timer > 0.0f) return {};
    movement_timer = (rand01(rand) * 0.4f + 0.8f) * upd_movement_timer;
    if (hold_position) return stop();
    if (!in.target_reachable) return go(in.target, kDefaultSpeed, 1.0f);
    const float d2 = dist_sq(in.actor, in.target);
    // 0x72990F, 0x729A97: somebody else stands there, take a place beside it.
    const int place = in.spacing_slot >= 0 && in.slot_taken ? neighbour_slot(in.spacing_slot, in.actor, in.target, r) :
                                                              in.spacing_slot;
    if (d2 > max_engage * max_engage) {
        slot = place;
        if (place == -1) return go(in.target, kDefaultSpeed, (min_engage + max_engage) * 0.5f);
        return go(combat_spacing_pos(place, in.target, r), kDefaultSpeed, 1.0f);
    }
    if (in.locomotion_state == 0x4B) return {};
    MoveOrder o;
    o.kind = MoveOrder::Kind::kStrafe;
    if (place == -1) {
        o.dest = in.target;
        o.range_min = min_engage;
        o.range_max = max_engage;
        o.angle = 1.57079637f;  // 0x3FC90FDB
        o.voice_watk = true;
    } else {
        o.dest = combat_spacing_pos(place, in.target, r);
        o.range_min = r - 1.0f;
        o.range_max = r + 2.0f;
        o.angle = 0.52359879f;  // 0x3F060A92
    }
    slot = place;
    return o;
}

IdleCheck idle_check_transition(EnemyId self, EnemyId target, bool has_target, bool target_invalid,
                                bool target_reachable, float d2, EnemyCombat& combat, const EnemyCombatParams& p,
                                TokenManager& tokens, const std::vector<ComboChain>& chains,
                                const combo::ComboTable& table, const ChainChoiceInput& in, RetailRand& rand) {
    IdleCheck r;
    if (!has_target || target_invalid) {
        r.result = Transition::kFailure;
        return r;
    }
    if (!(target_reachable && combat.recovery <= 0.0f)) return r;  // 0x4488F0
    // should_attack 0x6FEDA0.
    if (tokens.acquire(self, target, d2, p.max_acquired_attack_tokens, p.max_redeemed_attack_tokens)) {
        if (ensure_chain(combat, p, chains, table, in, rand)) {
            r.voice_atkn = true;
            r.result = Transition::kSuccess;
        } else {
            tokens.release(self);
        }
    } else {
        combat.recovery = 2.0f * rand01(rand);
    }
    return r;
}

// ---------------------------------------------------------------------------
// move_to_attack.
// ---------------------------------------------------------------------------

MoveOrder move_to_attack_activate(const ComboChain& chain, const Vec3& target, const EnemyCombatParams& p) noexcept {
    return go(target, p.move_to_attack_speed.value_or(kDefaultSpeed), chain.min_attack_distance);
}

MoveToAttackStep move_to_attack_check(const ComboChain* chain, bool has_target, bool holds_token, const Vec3& actor,
                                      const Vec3& forward, const Vec3& target, float timeout, std::int32_t us_state,
                                      bool flatten, const EnemyCombatParams& p) noexcept {
    MoveToAttackStep s;
    if (!has_target || !chain) {
        s.order = stop();
        s.result = Transition::kFailure;
        return s;
    }
    if (!holds_token) {
        s.result = Transition::kFailure;
        return s;
    }
    const float a = chain->min_attack_distance, b = chain->max_attack_distance;
    const float d2 = dist_sq(actor, target);
    if (a * a <= d2 && d2 <= b * b) {
        s.order = stop();
        s.result = Transition::kSuccess;
        return s;
    }
    if (timeout <= 0.0f && us_state == 2) {
        s.result = Transition::kFailure;
        return s;
    }
    if (d2 < a * a) {
        Vec3 away{actor[0] - target[0], flatten ? 0.0f : actor[1] - target[1], actor[2] - target[2]};
        float len2 = away[0] * away[0] + away[1] * away[1] + away[2] * away[2];
        if (len2 < 1e-8f) {
            away = {-forward[0], -forward[1], -forward[2]};
            len2 = away[0] * away[0] + away[1] * away[1] + away[2] * away[2];
        }
        const float inv = len2 > 0.0f ? 1.0f / std::sqrt(len2) : 0.0f;
        const float step = a * a + 1.5f;  // retail scales by the SQUARED min distance
        s.order = go({actor[0] + away[0] * inv * step, actor[1] + away[1] * inv * step,
                      actor[2] + away[2] * inv * step},
                     kDefaultSpeed, 1.0f);
        return s;
    }
    s.order = go(target, p.move_to_attack_speed.value_or(kDefaultSpeed), a);
    return s;
}

void move_to_attack_abort(EnemyId self, EnemyCombat& combat, const std::vector<ComboChain>& chains,
                          const EnemyCombatParams& p, TokenManager& tokens) noexcept {
    combat.set_recovery(chain_at(chains, combat.chain), p);
    combat.clear_chain();
    tokens.release(self);
}

// ---------------------------------------------------------------------------
// Chain stepper.
// ---------------------------------------------------------------------------

std::uint32_t move_input_word(const combo::ComboMove& m) noexcept {
    return combo::data_buttons_to_input(m.button_mask) | m.direction_mask;
}

bool chain_link_immediate(const combo::ComboMove& cur, const combo::ComboMove& next) noexcept {
    if (next.links.empty()) return true;
    for (const auto& l : next.links) {
        if (l.category_hash == cur.category_hash && l.mode == 0) return true;
    }
    return false;
}

bool ChainStepper::active(const std::vector<ComboChain>& chains) const noexcept {
    const auto* c = chain_at(chains, chain);
    return c && step < c->moves.size();
}

void ChainStepper::press(const std::vector<ComboChain>& chains, const combo::ComboTable& table) noexcept {
    const auto* c = chain_at(chains, chain);
    if (!c) return;
    if (const auto* m = chain_move(*c, step, table)) input_word = move_input_word(*m);
}

void ChainStepper::set_chain(std::size_t index, const std::vector<ComboChain>& chains,
                             const combo::ComboTable& table, float now) noexcept {
    chain = index;
    step = 0;
    latch = false;
    input_word = 0;
    start_time = now;
    press(chains, table);
}

void ChainStepper::finish(const std::vector<ComboChain>& chains) noexcept {
    if (const auto* c = chain_at(chains, chain)) {
        if (c->finish_mode == 0) step = c->moves.size() + 1;
        else if (c->finish_mode == 1) step = 0;
    }
    input_word = 0;
}

std::vector<std::size_t> ChainStepper::frame(const std::vector<ComboChain>& chains, const combo::ComboTable& table,
                                             const ChainFrame& f) noexcept {
    std::vector<std::size_t> telegraphs;
    const auto* c = chain_at(chains, chain);
    if (!c) return telegraphs;
    if (active(chains) && step + 1 < c->moves.size() && !f.combat_has_next) {
        const auto* cur = chain_move(*c, step, table);
        const auto* next = chain_move(*c, step + 1, table);
        if (!f.combat_allows_continue) {
            finish(chains);
        } else if (cur && next && chain_link_immediate(*cur, *next)) {
            ++step;
            press(chains, table);
        } else if (!latch && (f.als_attack_or_action_signal || f.anim_remaining <= f.dt)) {
            ++step;
            press(chains, table);
            latch = true;
        }
    }
    if (latch && f.time_to_signal <= 0.0f) latch = false;
    if (f.combat_has_next || f.combat_has_current) latch = false;
    if (f.hero_targeted) {
        const float elapsed = f.now - start_time;
        for (std::size_t i = 0; i < c->telegraphs.size(); ++i) {
            if (c->telegraphs[i].start <= elapsed && elapsed <= c->telegraphs[i].end) telegraphs.push_back(i);
        }
    }
    return telegraphs;
}

}  // namespace openusm::world::combat
