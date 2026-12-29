// Retail melee combo selection. See combo_system.h for the pipeline and the
// evidence conventions. Addresses are PC USM.exe (image base 0x400000).
//
// Floating point: retail evaluates on the x87 stack. Whether the process runs
// with the default 53-bit precision or the single precision Direct3D 9 forces
// without D3DCREATE_FPU_PRESERVE is UNKNOWN, so intermediates here use double
// where retail keeps a value on the FPU stack and float where retail stores it
// to a float temporary. Only threshold-boundary cases can differ.

#include "world/combo_system.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace openusm::world::combo {

namespace {

std::uint32_t read_u32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, 4);  // the PC payload is little-endian, as is every supported host
    return v;
}

float read_f32(const std::uint8_t* p) noexcept {
    float v = 0.0f;
    std::memcpy(&v, p, 4);
    return v;
}

// Global attack serial (retail global 0x958024, incremented by 0x444F90 for
// every combat inode in the process).
std::uint32_t g_attack_serial = 0;

// x87 loads widen float operands; spelled out to keep the promotions explicit.
constexpr double D(float x) noexcept { return static_cast<double>(x); }

constexpr float kStrong = 0.8659999966621399f;  // 0x87E62C
constexpr float kMild = 0.707099974155426f;     // 0x87E630

}  // namespace

// ---------------------------------------------------------------------------
// Decoder.
// ---------------------------------------------------------------------------

Result<ComboTable> decode_combo_table(const std::uint8_t* payload, std::size_t size,
                                      const format::ComboSystem& combo) {
    if (payload == nullptr) return Error::TruncatedInput;
    const auto in_bounds = [size](const format::AsgRange& r) {
        return r.offset <= size && r.size <= size - r.offset;
    };
    ComboTable table;
    table.moves.reserve(combo.moves.size());
    for (const auto& image : combo.moves) {
        if (image.image.size != 0xC8 || !in_bounds(image.image) || !in_bounds(image.string) ||
            !in_bounds(image.links) || image.links.size % 0x14 != 0) {
            return Error::ValidationFailed;
        }
        const std::uint8_t* m = payload + image.image.offset;
        ComboMove move;
        move.category_hash = read_u32(m + 0x08);
        move.results_field_8 = read_u32(m + 0x0C);
        move.results_field_c = read_u32(m + 0x10);
        move.results_string.assign(reinterpret_cast<const char*>(payload + image.string.offset),
                                   image.string.size);
        move.results_field_20 = read_f32(m + 0x24);
        move.move_class = static_cast<std::int32_t>(read_u32(m + 0x28));
        move.results_field_28 = static_cast<std::int32_t>(read_u32(m + 0x2C));
        move.results_field_2c = static_cast<std::int32_t>(read_u32(m + 0x30));
        move.results_field_30 = read_f32(m + 0x34);
        move.results_field_34 = read_f32(m + 0x38);
        move.results_field_3c = read_f32(m + 0x40);
        move.keep_target = m[0x6C] != 0;  // byte test at 0x4671D0
        move.results_field_6c = static_cast<std::int32_t>(read_u32(m + 0x70));
        move.results_field_78 = read_f32(m + 0x7C);
        move.direction_mask = read_u32(m + 0x88);
        move.button_mask = read_u32(m + 0x8C);
        move.target_type = static_cast<std::int32_t>(read_u32(m + 0x94));
        move.target_size = static_cast<std::int32_t>(read_u32(m + 0x98));
        move.range_horizontal_min = read_f32(m + 0xA0);
        move.range_horizontal_max = read_f32(m + 0xA4);
        move.range_vertical_min = read_f32(m + 0xA8);
        move.range_vertical_max = read_f32(m + 0xAC);
        move.min_combat_level = static_cast<std::int32_t>(read_u32(m + 0xC4));
        if (read_u32(m + 0xB4) != image.links.size / 0x14) return Error::ValidationFailed;
        for (std::size_t at = 0; at < image.links.size; at += 0x14) {
            const std::uint8_t* l = payload + image.links.offset + at;
            ComboLink link;
            link.category_hash = read_u32(l + 0x04);
            link.mode = static_cast<std::int32_t>(read_u32(l + 0x08));
            link.window_min = read_f32(l + 0x0C);
            link.window_max = read_f32(l + 0x10);
            move.links.push_back(link);
        }
        table.moves.push_back(std::move(move));
    }
    table.chain_count = combo.chains.size();
    table.weapon_count = combo.weapons.size / 0x24;
    table.hash_count = combo.hashes.size();
    return table;
}

// ---------------------------------------------------------------------------
// Input.
// ---------------------------------------------------------------------------

std::uint32_t data_buttons_to_input(std::uint32_t c) noexcept {
    // 0x446E50, bit by bit in retail order.
    std::uint32_t r = 0;
    if (c & 0x1u) r = 0x4u;
    if (c & 0x2u) r |= 0x8u;
    if (c & 0x4u) r |= 0x10u;
    if (c & 0x8u) r |= 0x20u;
    if (c & 0x10u) r |= 0x2u;
    if (c & 0x20u) r |= 0x1u;
    if (c & 0x40u) r |= 0x40000u;
    if (c & 0x80u) r |= 0x80000u;
    if (c & 0x100u) r |= 0x100000u;
    if (c & 0x200u) r |= 0x200000u;
    if (c & 0x400u) r |= 0x20000u;
    if (c & 0x800u) r |= 0x10000u;
    if (c & 0x1000u) r |= 0x100000u;
    if (c & 0x2000u) r |= 0x80000u;
    if (c & 0x4000u) r |= 0x40004u;
    if (c & 0x8000u) r |= 0x40008u;
    if (c & 0x10000u) r |= 0x20000u;
    if (c & 0x20000u) r |= 0x10000u;
    return r;
}

ButtonWords sample_buttons(const std::array<ButtonSample, 6>& buttons) noexcept {
    // 0x4463F0 clears both words, then 0x456020 per button index.
    ButtonWords words;
    for (std::uint32_t i = 0; i < buttons.size(); ++i) {
        const auto& b = buttons[i];
        if (b.suppressed) continue;
        if (b.down && b.hold_time >= 0.2f) words.held |= 1u << i;  // fcomp 0x871BD4: C0 (or NaN) -> skip
        if (b.triggered) words.triggered |= 1u << i;
    }
    return words;
}

void FacingHistory::push(const Vec3& forward) noexcept {
    for (std::size_t i = entries_.size() - 1; i > 0; --i) entries_[i] = entries_[i - 1];
    entries_[0] = forward;
}

namespace {

Vec3 normalized_if(const Vec3& v, float limit) noexcept {
    // fcom limit; test ah,0x41; jne -> skip when |v|^2 <= limit.
    const double len2 = D(v[0]) * D(v[0]) + D(v[1]) * D(v[1]) + D(v[2]) * D(v[2]);
    if (!(len2 > D(limit))) return v;
    const double inv = 1.0 / std::sqrt(len2);
    return {float(D(v[0]) * inv), float(D(v[1]) * inv), float(D(v[2]) * inv)};
}

}  // namespace

Vec3 FacingHistory::smoothed() const noexcept {
    // 0x446090: weights 0x91F3E8..0x91F40C, starting from ZEROVEC (0x958080).
    static constexpr std::array<float, 10> kWeights = {0.05f, 0.05f, 0.05f, 0.05f, 0.05f,
                                                       0.35f, 0.35f, 0.05f, 0.05f, 0.05f};
    Vec3 sum{0.0f, 0.0f, 0.0f};
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        for (std::size_t k = 0; k < 3; ++k) sum[k] += kWeights[i] * entries_[i][k];
    }
    const double len2 = D(sum[0]) * D(sum[0]) + D(sum[1]) * D(sum[1]) + D(sum[2]) * D(sum[2]);
    Vec3 out = len2 > 0.009999999776482582 ? normalized_if(sum, 9.999999439624929e-11f) : entries_[3];
    return normalized_if(out, 9.999999439624929e-11f);
}

namespace {

std::uint32_t condition_bits(const InputFrame& f, bool web_held_now, bool jump_triggered_now) noexcept {
    std::uint32_t bits = 0;
    if (web_held_now && jump_triggered_now) bits |= 0x10000u;
    if (jump_triggered_now && f.combat_flag_58) bits |= 0x20000u;
    if (f.air_attack_count > 0 && f.air_attack_count < 2 && (f.buttons.triggered & 0xCu)) {
        bits |= 0x40000u;  // vtable+0x88 (field_68 > 0) && +0x84 (field_68 < 2)
    }
    return bits;
}

}  // namespace

std::uint32_t build_input_word(const InputFrame& f) noexcept {
    // 0x445D00. Direction relative to the smoothed facing S; D = stick with y = 0.
    Vec3 d = f.stick;
    d[1] = 0.0f;
    d = normalized_if(d, 9.999999439624929e-11f);
    const Vec3& s = f.smoothed_forward;
    std::uint32_t dir = 0;
    const double d2 = D(d[2]) * D(d[2]) + D(d[0]) * D(d[0]) + D(d[1]) * D(d[1]);
    if (!(d2 > 9.999999747378752e-05)) {
        dir = kDirectionNeutral;
    } else {
        const float along = float((D(s[0]) * D(d[0]) + D(s[2]) * D(d[2])) + D(s[1]) * D(d[1]));
        if (kStrong < along) dir = 0x60000000u;
        else if (kMild < along) dir = 0x20000000u;
        else if (D(kStrong) < -D(along)) dir = 0x18000000u;
        else if (D(kMild) < -D(along)) dir = 0x08000000u;
        const float side = float((D(s[0]) * -D(d[2]) + D(s[2]) * D(d[0])) + D(s[1]) * D(d[1]));
        if (kStrong < side) dir |= 0x06000000u;
        else if (kMild < side) dir |= 0x02000000u;
        else if (D(kStrong) < -D(side)) dir |= 0x01800000u;
        else if (D(kMild) < -D(side)) dir |= 0x00800000u;
    }
    const bool jump_triggered = (f.buttons.triggered >> 0) & 1u;
    const bool web_held = (f.buttons.held >> 4) & 1u;
    dir |= condition_bits(f, web_held, jump_triggered);
    std::uint32_t pressed = f.buttons.triggered;
    std::uint32_t held = f.buttons.held;
    if (!f.permissions.allow_punch) pressed &= ~0xCu;
    if (!f.permissions.allow_web_tie) held &= ~0x10u;
    if (!f.permissions.allow_web_splat) pressed &= ~0x10u;
    if (!f.permissions.allow_grab) pressed &= ~0x2u;
    if (!f.permissions.allow_dodge) pressed &= ~0x1u;
    return (held << 16) | pressed | dir;
}

bool has_combat_input(const InputFrame& f, float axis3_y, float axis4_y) noexcept {
    // 0x446810.
    std::uint32_t word = (f.buttons.held << 16) | f.buttons.triggered;
    if (axis3_y < -9.999999747378752e-05f) word |= 0x80000u;   // 0x87E6EC
    if (axis4_y < -9.999999747378752e-05f) word |= 0x100000u;
    const bool jump_triggered = f.buttons.triggered & 1u;
    const bool web_held = (f.buttons.held >> 4) & 1u;
    word |= condition_bits(f, web_held, jump_triggered);
    return word != 0;
}

// ---------------------------------------------------------------------------
// Scoring.
// ---------------------------------------------------------------------------

int trigger_score(const ComboMove& move, std::uint32_t input) noexcept {
    // 0x446F10 (trigger_info, weight argument 5).
    const std::uint32_t mask = move.direction_mask;
    if (static_cast<std::int32_t>(mask) < 0) return input == mask ? 5 : kRejected;
    int quality = 0;
    if (mask == kDirectionAny) {
        quality = 1;
    } else {
        const std::uint32_t hit = mask & input;
        if (hit & kDirectionNeutral) quality = 3;
        else if (hit == 0) return kRejected;
        else if (mask & 0x55000000u) quality = 3;
        else quality = (mask & 0x2A800000u) ? 2 : 1;
    }
    const std::uint32_t required = data_buttons_to_input(move.button_mask);
    if ((required & input) != required) return kRejected;
    const std::uint32_t extra = ~required & input;
    return (extra & 0x805FFFFFu) ? quality + 1 : quality + 2;
}

int target_score(const ComboMove& move, const TargetInfo& target, bool has_alt) noexcept {
    // 0x446FB0 (target_info, weight argument 10).
    constexpr int weight = 10;
    const int type = move.target_type;
    if (target.present && type != 4 && type != 5) {
        if (!target.has_ai) return 0;
        const int a = 7 - std::abs(target.power_level - type);
        const int b = 4 - std::abs(target.character_size - move.target_size);
        const double fa = double(a) * double(0.1428571492433548f);  // 0x87E6F4
        const double v = double(weight) * (double(b) * 0.25) - (1.0 - fa) * weight * 0.25 + 0.5;
        return static_cast<int>(std::floor(v));
    }
    if (type == 4) return (!target.present && !has_alt) ? weight : 0;
    if (type == 5) return has_alt ? 1 : kRejected;
    return kRejected;
}

bool links_allow(const ComboMove& move, std::uint32_t current_category, float t) noexcept {
    // 0x468110 (requirements). No links: always allowed.
    if (move.links.empty()) return true;
    const float elapsed = -t;
    for (const auto& link : move.links) {
        if (link.category_hash != current_category) continue;
        if (link.mode == 0) return true;
        if (link.mode != 3) continue;
        if (link.window_min <= elapsed && link.window_max >= elapsed) return true;  // NaN fails both
    }
    return false;
}

bool range_allows(const ComboMove& move, const Vec3& delta) noexcept {
    // 0x447100 (range_info).
    const double horizontal = std::sqrt(D(delta[0]) * D(delta[0]) + D(delta[2]) * D(delta[2]));
    const float vertical = float(std::sqrt(D(delta[1]) * D(delta[1])));
    if (!(horizontal <= D(move.range_horizontal_max))) return false;
    if (horizontal < D(move.range_horizontal_min)) return false;
    if (!(vertical <= move.range_vertical_max)) return false;
    if (vertical < move.range_vertical_min) return false;
    return true;
}

float time_to_signal(std::uint32_t current_category, std::uint32_t known_category, float known_time,
                     float level_time) noexcept {
    // 0x467318..0x467345: fsubr level time; else -100.0 (0xC2C80000).
    return known_category == current_category ? float(D(known_time) - D(level_time)) : -100.0f;
}

int score_move(const ComboMove& move, const MoveContext& c) noexcept {
    // 0x471BE0.
    if (!links_allow(move, c.current_category, c.time_to_signal)) {
        // Player input can arrive a couple of animation frames before
        // contact. Only buffer a link valid at contact, never a late press.
        if (!c.buffer_melee || !(c.time_to_signal > 0 && c.time_to_signal <= 3.0f/30.0f) ||
            !links_allow(move, c.current_category, 0)) return kRejected;
    }
    if (!range_allows(move, c.delta)) return kRejected;
    const double level = double(float(c.combat_level)) + double(9.999999747378752e-05f);  // 0x8711FC
    if (level < double(move.min_combat_level)) return kRejected;
    return target_score(move, c.target, c.has_alt_target) + trigger_score(move, c.input_word);
}

int RetailRand::next() noexcept {
    state_ = state_ * 214013u + 2531011u;
    return static_cast<int>((state_ >> 16) & 0x7FFFu);
}

// ---------------------------------------------------------------------------
// combat_inode.
// ---------------------------------------------------------------------------

ChooseResult ComboState::choose(const ComboTable& table, const ChooseContext& context, RetailRand& rand) {
    // 0x476B60.
    ChooseResult result;
    int best = 0;
    for (std::size_t i = 0; i < table.moves.size(); ++i) {
        const auto& move = table.moves[i];
        int score = score_move(move, context.move);
        if (best > score) continue;
        if (move.move_class == 13) {
            result.class13_probe_used = true;  // retail calls vtable+0x8C once, with the alt target
            if (!context.class13_probe_passes) score -= 1000;
        }
        if (best < score) {
            best = score;
            result.candidates.assign(1, i);
        } else if (best == score) {
            result.candidates.push_back(i);
        }
    }
    result.best_score = best;
    if (result.candidates.empty() || next_.has_value() || locked_) return result;
    const double pick = double(rand.next()) * double(result.candidates.size()) * 3.0517578125e-05;
    const auto index = result.candidates[static_cast<std::size_t>(pick)];  // _ftol truncates
    next_ = index;
    next_target_ = table.moves[index].target_type == 5 ? context.alt_target_id : context.target_id;
    result.selected = true;
    result.move_index = index;
    result.target_id = next_target_;
    return result;
}

bool ComboState::current_move_playing(const ComboTable& table, std::uint32_t category) const noexcept {
    return current_ && *current_ < table.moves.size() && table.moves[*current_].category_hash == category;
}

std::optional<ChooseResult> ComboState::frame(const ComboTable& table, const FrameContext& c,
                                              RetailRand& rand) {
    class15_drop_ = false;
    std::optional<ChooseResult> chosen;
    // 0x484091: check_for_new_move only while field_68 < 2.
    if (air_attack_count_ < 2 && c.controller_present && c.als_layer0_ready) {
        InputFrame input = c.input;
        input.air_attack_count = air_attack_count_;
        const bool has_input = c.cpu_controller ? c.cpu_input_word != 0
                                                : has_combat_input(input, c.axis3_y, c.axis4_y);
        if (has_input) {
            // 0x467179..0x467217: target choice.
            bool has_alt = c.alt_target.present;
            std::uint32_t target_id = 0;
            TargetInfo target;
            bool resolved = false;
            if (!c.flag_80) {
                if (current_ && current_move_playing(table, c.current_category) &&
                    table.moves[*current_].keep_target) {
                    target_id = current_target_;
                    target = c.current_move_target;
                    has_alt = false;
                    resolved = true;
                } else if (!c.targeting_flag_6c && !c.actor_is_main_hero) {
                    resolved = true;  // target stays 0
                }
            }
            if (!resolved) {
                target_id = c.targeting_target_id;
                target = c.targeting_target;
            }
            if (target_id == 0) target.present = false;
            ChooseContext choose_context;
            choose_context.move.target = target;
            choose_context.move.has_alt_target = has_alt;
            if (target.present) {
                for (std::size_t k = 0; k < 3; ++k) {
                    choose_context.move.delta[k] = target.position[k] - c.actor_position[k];
                }
            } else {
                choose_context.move.delta = input.stick;
            }
            choose_context.move.input_word = c.cpu_controller ? c.cpu_input_word : build_input_word(input);
            choose_context.move.current_category = c.current_category;
            choose_context.move.time_to_signal = time_to_signal(c.current_category, c.known_signal_category,
                                                                c.known_signal_time, c.level_time);
            choose_context.move.combat_level = c.combat_level;
            choose_context.target_id = target_id;
            choose_context.alt_target_id = c.alt_target_id;
            choose_context.class13_probe_passes = c.class13_probe_passes;
            auto result = choose(table, choose_context, rand);
            if (result.selected) {
                if (c.actor_flag_4c) record_player_selection(table);
                chosen = std::move(result);
            }
        }
    }
    // 0x484134: a pending class-15 move drops the current one (vtable +0xB0, +0xAC).
    if (next_ && *next_ < table.moves.size() && table.moves[*next_].move_class == 15) {
        clear_current_move(c.actor_flag_4c);
        class15_drop_ = true;
    }
    return chosen;
}

void ComboState::record_player_selection(const ComboTable& table) noexcept {
    // 0x467373..0x467427: only a transition between targeted moves counts.
    if (!current_ || !next_ || *current_ >= table.moves.size() || *next_ >= table.moves.size()) return;
    const auto& old = table.moves[*current_];
    const auto& next = table.moves[*next_];
    if (old.target_type == 4 || next.target_type == 4 || next.results_field_28 == 1) return;
    if (current_target_ != next_target_) variety_ += 3.0f;  // 0x91F3E4
    if (old.button_mask != next.button_mask) variety_ += 2.0f;  // 0x91F3E0
}

void ComboState::start_next_move() noexcept {
    // 0x444F90 (its first call, vtable+0xB0 0x467100, has an UNKNOWN side effect
    // through 0x454A90 for results_field_28 in [3,12] or 16; not reproduced).
    attack_serial_ = g_attack_serial++;
    current_ = next_;
    current_target_ = next_target_;
    clear_next_move();
}

void ComboState::clear_next_move() noexcept {
    next_.reset();
    next_target_ = 0;
}

void ComboState::clear_current_move(bool actor_flag_4c) noexcept {
    current_.reset();
    current_target_ = 0;
    locked_ = false;
    // 0x454448: the player's variety resets only when no move is pending.
    if (actor_flag_4c && !next_) variety_ = 0.0f;
}

}  // namespace openusm::world::combo
