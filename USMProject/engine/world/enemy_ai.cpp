#include "world/enemy_ai.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_payload.h"
#include "world/als_mocomp.h"
#include "world/combat_motion.h"

namespace openusm::world::ai {

namespace {

constexpr std::uint32_t kAlsType = 3, kEntityType = 4, kScriptType = 15, kGraphType = 55, kAiType = 56;
constexpr float kMoveTimeout = 5.0f;  // move_to_attack: timeout_with_failure in every graph
constexpr std::int32_t kTimedClass = 16;  // 0x456987
constexpr std::uint32_t kMoveAndFace = 0x1F0, kMoveAndIgnoreFace = 0x1F1;

float dist(const Vec3& a, const Vec3& b) noexcept {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
float flat(const Vec3& a, const Vec3& b) noexcept { return std::hypot(a[0] - b[0], a[2] - b[2]); }
float rand01(RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.05185094e-05f; }
float as_float(std::uint32_t bits) noexcept {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}
std::uint32_t word_at(const std::vector<std::uint8_t>& bytes, std::size_t i) noexcept {
    std::uint32_t v = 0;
    if (i * 4 + 4 <= bytes.size()) std::memcpy(&v, bytes.data() + i * 4, 4);
    return v;
}
bool names_hash(const format::PcPackPayloadView& view, std::uint32_t hash) noexcept {
    for (std::size_t i = 0; i + 4 <= view.size; i += 4) {
        std::uint32_t v;
        std::memcpy(&v, view.data + i, 4);
        if (v == hash) return true;
    }
    return false;
}
bool has_state(const als::AlsResource& als, std::uint32_t category) {
    return als.base && std::any_of(als.base->states.begin(), als.base->states.end(),
                                   [&](const auto& s) { return s.category == category; });
}

bool default_window(const combat::ComboChain& c) noexcept {
    return c.min_attack_distance == 0.0f && c.max_attack_distance == 2.0f && c.weight == 1.0f;
}
bool harms(const combo::ComboMove& m) noexcept {
    return weapon::fired_weapon(m.results_field_28).has_value() || (m.results_field_28 == 0 && m.results_field_20 > 0.0f);
}

// The graph states set the window of a boss chain; the record keeps the
// constructor's 0..2. INFERENCE: a shot goes from anywhere, a strike from where
// its move can land (0x4479BB).
void widen_boss_window(combat::ComboChain& chain, const combo::ComboTable& table) noexcept {
    bool shoots = false;
    float reach = 0.0f;
    for (const auto m : chain.moves) {
        const auto& move = table.moves[m];
        shoots |= weapon::fired_weapon(move.results_field_28).has_value();
        reach = std::max(reach, move.results_field_30 + move.results_field_78);
    }
    chain.max_attack_distance = shoots ? 1000.0f : std::max(chain.max_attack_distance, reach);
}

}  // namespace

const BossGraph* EnemyProfile::graph(std::uint32_t name) const noexcept {
    for (const auto& g : graphs)
        if (g.name == name) return &g;
    return nullptr;
}
float EnemyProfile::number(const char* param, float fallback) const noexcept {
    const auto it = numbers.find(retail_hash(param));
    return it == numbers.end() ? fallback : it->second;
}

std::optional<AimedClip> aimed_clip(const als::AlsResource& als, std::uint32_t anim) noexcept {
    for (const auto& m : als.meta_anims) {
        if (m.name_hash != anim) continue;
        AimedClip out;
        // Words of {name hash, 0} pairs, then floats: 0x1E6 = up, down, min,
        // max, range; 0x1E5 = up left, up right, down left, down right,
        // vertical min, max, horizontal min, max, ranges.
        if (m.class_id == 0x1E6) {
            out.up.fill(word_at(m.extra, 0));
            out.down.fill(word_at(m.extra, 2));
            out.min = as_float(word_at(m.extra, 4));
            out.max = as_float(word_at(m.extra, 5));
        } else if (m.class_id == 0x1E5) {
            out.up = {word_at(m.extra, 0), word_at(m.extra, 2)};
            out.down = {word_at(m.extra, 4), word_at(m.extra, 6)};
            out.min = as_float(word_at(m.extra, 8));
            out.max = as_float(word_at(m.extra, 9));
        } else {
            return std::nullopt;
        }
        return out;
    }
    return std::nullopt;
}

float aim_weight(const AimedClip& clip, float pitch_sine) noexcept {
    const float range = clip.max - clip.min;
    return range > 0.0f ? std::clamp((pitch_sine - clip.min) / range, 0.0f, 1.0f) : 0.5f;
}

std::optional<EnemyProfile> load_enemy_profile(const std::uint8_t* pack, std::size_t size,
                                               const format::PcPackDirectory& directory, std::uint32_t actor,
                                               std::uint32_t entity_name) {
    const auto view_of = [&](const format::GenericDirectoryEntry& row) {
        const auto v = format::pcpack_payload_view(pack, size, row);
        return v ? *v : format::PcPackPayloadView{};
    };
    struct Candidate {
        std::uint32_t name;
        format::PcPackPayloadView view;
        format::BaseAi ai;
    };
    std::vector<Candidate> found;
    for (const auto& row : directory.generic_entries) {
        if (row.key_type != kAiType || !row.payload_size) continue;
        const auto view = view_of(row);
        if (!view.data) continue;
        auto ai = format::parse_base_ai(view.data, view.size);
        if (!ai || !ai->combo || ai->combo->chains.empty()) continue;
        found.push_back({row.name_hash, view, std::move(*ai)});
    }
    if (found.empty()) return std::nullopt;
    if (!entity_name) entity_name = actor;
    format::PcPackPayloadView entity;
    for (const auto& row : directory.generic_entries)
        if (row.key_type == kEntityType && row.name_hash == entity_name && row.payload_size) entity = view_of(row);
    const Candidate* chosen = nullptr;
    for (const auto name : {entity_name, actor})
        for (const auto& c : found)
            if (!chosen && c.name == name) chosen = &c;
    if (!chosen && entity.data)
        for (const auto& c : found)
            if (!chosen && names_hash(entity, c.name)) chosen = &c;
    if (!chosen) {
        // SHOCKER_S02 / RHINO_PHASE2: the mesh and the machine keep the actor's
        // name (or the machine takes the AI's). Pick the table that the actor's
        // own machine plays best.
        std::size_t best = 0;
        for (const auto& row : directory.generic_entries) {
            if (row.key_type != kAlsType || row.name_hash != actor || !row.payload_size) continue;
            const auto view = view_of(row);
            if (!view.data) continue;
            const auto machine = als::parse_als(view.data, view.size);
            if (!machine) continue;
            for (const auto& c : found) {
                const auto table = combo::decode_combo_table(c.view.data, c.view.size, *c.ai.combo);
                if (!table || table->moves.empty()) continue;
                std::size_t played = 0;
                for (const auto& m : table->moves) played += has_state(*machine, m.category_hash) ? 1u : 0u;
                const auto score = 1 + played * 1000 / table->moves.size();
                if (played && score > best) { best = score; chosen = &c; }
            }
        }
    }
    if (!chosen) chosen = &found.front();

    EnemyProfile p;
    p.ai_name = chosen->name;
    p.params = combat::read_enemy_params(chosen->ai);
    const auto table = combo::decode_combo_table(chosen->view.data, chosen->view.size, *chosen->ai.combo);
    if (!table) return std::nullopt;
    p.table = *table;
    p.chains = combat::decode_chains(chosen->view.data, chosen->view.size, *chosen->ai.combo);
    p.weapon_records = weapon::decode_weapon_records(chosen->view.data, chosen->view.size, *chosen->ai.combo);

    // The machine that plays most of the table's categories; the character's
    // own row wins a tie.
    std::size_t best = 0;
    for (const auto& row : directory.generic_entries) {
        if (row.key_type != kAlsType || !row.payload_size) continue;
        const auto view = view_of(row);
        if (!view.data) continue;
        auto parsed = als::parse_als(view.data, view.size);
        if (!parsed || !parsed->base) continue;
        std::size_t score = 0;
        for (const auto& m : p.table.moves)
            if (has_state(*parsed, m.category_hash)) score += 2;
        if (score && (row.name_hash == p.ai_name || row.name_hash == actor || row.name_hash == entity_name)) ++score;
        if (score <= best) continue;
        best = score;
        p.als_name = row.name_hash;
        p.als = std::make_shared<const als::AlsResource>(std::move(*parsed));
    }
    if (!p.als) return std::nullopt;

    // Where the machine rests: the category the opening moves link from.
    std::vector<std::uint32_t> rests{retail_hash("Idle_Walk_Run")};
    for (const auto& c : p.chains)
        if (!c.moves.empty() && c.moves[0] < p.table.moves.size())
            for (const auto& l : p.table.moves[c.moves[0]].links)
                if (l.mode == 0) rests.push_back(l.category_hash);
    for (const auto category : rests) {
        if (p.idle_state) break;
        const auto k = std::find_if(p.als->base->categories.begin(), p.als->base->categories.end(),
                                    [&](const auto& c) { return c.id == category; });
        if (k == p.als->base->categories.end()) continue;
        for (const auto& s : p.als->base->states)
            if (s.category == category && (s.id == k->default_state || !p.idle_state)) p.idle_state = s.id;
        p.idle_category = category;
    }
    if (!p.idle_state) return std::nullopt;

    if (!entity.data)
        for (const auto& row : directory.generic_entries) {
            if (entity.data || row.key_type != kEntityType || !row.payload_size) continue;
            const auto view = view_of(row);
            if (view.data && names_hash(view, p.ai_name) && combat::find_entity_hit_points(view.data, view.size)) entity = view;
        }
    if (entity.data)
        if (const auto hp = combat::find_entity_hit_points(entity.data, entity.size)) p.hit_points = hp->max_hit_points;

    for (const auto& record : p.weapon_records) {
        std::optional<weapon::WeaponData> data;
        weapon::WeaponEffects effects;
        std::uint32_t script_name = 0;
        format::PcPackPayloadView item{};
        bool own_script = false;
        for (const auto& row : directory.generic_entries) {
            if (row.name_hash != record.entity || row.key_type != kEntityType || !row.payload_size) continue;
            const auto view = view_of(row);
            if (!view.data) continue;
            data = weapon::parse_weapon_entity(view.data, view.size);
            item = view;
            script_name = weapon::weapon_script(view.data, view.size);
        }
        for (const auto& row : directory.generic_entries) {
            if (!script_name || row.name_hash != script_name || row.key_type != kScriptType || !row.payload_size) continue;
            const auto view = view_of(row);
            if (view.data)
                if (const auto script = format::parse_pc_script(view.data, view.size)) {
                    effects = weapon::read_weapon_effects(*script);
                    own_script = true;
                }
        }
        if (data && !own_script)
            for (const auto& row : directory.generic_entries) {
                if (row.key_type != kScriptType || !row.payload_size) continue;
                const auto view = view_of(row);
                const auto script = format::parse_pc_script(view.data, view.size);
                if (!script || !weapon::item_uses_script(item.data, item.size, row.name_hash, *script)) continue;
                effects = weapon::read_weapon_effects(*script);
                break;
            }
        p.weapons.push_back(std::move(data));
        p.weapon_effects.push_back(std::move(effects));
    }

    // A boss leaves every chain record at the constructor's window 0..2 and
    // weight 1: its phase graphs name the chain of each attack state instead.
    for (const auto& prm : chosen->ai.params)
        if (prm.type == 0) p.numbers[prm.name_hash] = as_float(prm.value_bits);
        else if (prm.type == 1) p.numbers[prm.name_hash] = static_cast<float>(static_cast<std::int32_t>(prm.value_bits));
        else if (prm.name_hash == retail_hash("team")) p.team = ai_team::team_by_hash(prm.value_bits);
    std::vector<std::uint32_t> named;
    if (!chosen->ai.base_graphs.empty()) p.first_graph = chosen->ai.base_graphs.front().name_hash;
    // A state launches its layer by resource key (0x6AF080), listed in his AI or
    // not: S13's Venom does not list prop_throw_layer.
    const auto launched = [&](std::uint32_t name) {
        for (const auto& g : p.graphs)
            for (const auto& s : g.states)
                if (s.hash("layer_to_launch") == name) return true;
        return false;
    };
    for (int pass = 0; pass < 2; ++pass)
    for (const auto& row : directory.generic_entries) {
        if (row.key_type != kGraphType || !row.payload_size) continue;
        if (pass) {
            if (p.graph(row.name_hash) || !launched(row.name_hash)) continue;
        } else
        if (std::none_of(chosen->ai.base_graphs.begin(), chosen->ai.base_graphs.end(),
                         [&](const auto& g) { return g.name_hash == row.name_hash; }) &&
            row.name_hash != retail_hash("carnage_webzip_attack") && row.name_hash != retail_hash("carnage_circle_attack") &&
            row.name_hash != retail_hash("carnage_safe_heal") && row.name_hash != retail_hash("ai_std_webzip") &&
            row.name_hash != retail_hash("electro_continuous_bolt") && row.name_hash != retail_hash("electro_goto_point") &&
            row.name_hash != retail_hash("electro_light_pole_attack") && row.name_hash != retail_hash("beetle_hit_and_run") &&
            row.name_hash != retail_hash("beetle_v10_shoot_thrown_entity") && row.name_hash != retail_hash("beetle_bomber_attack") &&  // INFERENCE: what state 0x6B runs
            row.name_hash != retail_hash("beetle_chase_attack") &&
            row.name_hash != retail_hash("beetle_smart_sweep_attack")) continue;
        const auto view = view_of(row);
        if (!view.data) continue;
        const auto graph = format::parse_ai_state_graph(view.data, view.size);
        if (!graph) continue;
        p.graphs.push_back(read_boss_graph(*graph, row.name_hash));
        for (const auto& state : graph->states)
            for (const auto& prm : state.params)
                if (prm.name_hash == retail_hash("combo_to_use")) named.push_back(prm.value_bits);
    }
    // RHINO_PHASE2 sets a few windows, so a majority decides.
    p.boss = std::count_if(p.chains.begin(), p.chains.end(), default_window) * 2 >
             static_cast<std::ptrdiff_t>(p.chains.size());
    const auto is_named = [&](const combat::ComboChain& c) {
        return std::find(named.begin(), named.end(), c.name_hash) != named.end();
    };
    if (p.boss) {
        for (std::size_t i = 0; i < p.chains.size(); ++i)
            if (is_named(p.chains[i])) p.boss_chains.push_back(i);
        if (p.boss_chains.empty())
            for (std::size_t i = 0; i < p.chains.size(); ++i) p.boss_chains.push_back(i);
        for (const auto& prm : chosen->ai.params)
            if (prm.name_hash == retail_hash("ranged_delay") && prm.type == 0) p.boss_recovery = as_float(prm.value_bits);
        // NATIVE: the pause of the viewer's former loop, for the bosses whose
        // graphs time their attacks with states that are not ported.
        if (p.boss_recovery <= 0.0f && p.params.default_attack_recovery_time <= 0.0f) p.boss_recovery = 1.15f;
    } else {
        // turret_shot belongs to the mounted states, never ported.
        p.chains.erase(std::remove_if(p.chains.begin(), p.chains.end(),
                                      [](const auto& c) { return c.name_hash == retail_hash("turret_shot"); }),
                       p.chains.end());
        // venom_s13 ships its combos at weight 0. INFERENCE: its script or
        // graph raises them; here they all count the same, except the ones a
        // graph state asks for by name (Trask_Attack, feed).
        const auto open = std::count_if(p.chains.begin(), p.chains.end(), [](const auto& c) { return c.weight > 0.0f; });
        if (open < 2)
            for (auto& c : p.chains)
                if (c.weight <= 0.0f && !is_named(c)) c.weight = 1.0f;
    }
    return p;
}

void drop_harmless_boss_chains(EnemyProfile& profile) {
    if (!profile.boss) return;
    const auto strikes = [&](std::size_t index) {
        for (const auto m : profile.chains[index].moves) {
            const auto& move = profile.table.moves[m];
            if (!harms(move)) continue;
            for (const auto& s : profile.als->base->states) {
                if (s.category != move.category_hash) continue;
                const auto clip = profile.clips.find(s.anim);
                if (clip == profile.clips.end()) continue;
                for (const auto& signal : clip->second.signals)
                    if (signal.hash == retail_hash("ATTACK") || signal.hash == retail_hash("ANIM_ACTION") ||
                        signal.hash == retail_hash("ATTACK_BEGIN")) return true;
            }
        }
        return false;
    };
    std::vector<std::size_t> kept;
    for (const auto i : profile.boss_chains)
        if (strikes(i)) kept.push_back(i);
    if (!kept.empty()) profile.boss_chains = std::move(kept);
}

std::vector<std::uint32_t> collect_chain_anims(
    EnemyProfile& profile, const std::function<std::optional<float>(std::uint32_t)>& duration) {
    std::vector<std::uint32_t> out;
    std::vector<bool> keep(profile.chains.size(), false);
    for (std::size_t c = 0; c < profile.chains.size(); ++c) {
        const auto& chain = profile.chains[c];
        if (chain.moves.empty()) continue;
        if (profile.boss && std::find(profile.boss_chains.begin(), profile.boss_chains.end(), c) == profile.boss_chains.end())
            continue;
        // A graph that runs also plays the harmless ones (the roar).
        if (profile.boss && std::none_of(profile.graphs.begin(), profile.graphs.end(), graph_supported) &&
            std::none_of(chain.moves.begin(), chain.moves.end(), [&](auto m) {
                return m < profile.table.moves.size() && harms(profile.table.moves[m]); })) continue;
        als::AnimationLogicSystem machine(profile.als.get());
        machine.clip_duration = duration;
        machine.set_active(profile.idle_state);
        machine.frame_advance(1.0f / 30.0f);
        std::vector<std::uint32_t> seen;
        bool complete = true;
        for (const auto index : chain.moves) {
            if (index >= profile.table.moves.size()) { complete = false; break; }
            const auto category = profile.table.moves[index].category_hash;
            const auto* s = machine.base().current_state();
            const auto from = s ? s->category : 0u;
            machine.base().request_category_transition(category);
            machine.frame_advance(1.0f / 30.0f);
            s = machine.base().current_state();
            // No way from the last move into this one (the Fou Tou Bang boss's
            // Punch_Gut -> Punch_Jab): it starts when that one is over, as
            // 0x456920 does once the layer has left the move's category.
            for (int frame = 0; frame < 150 && s && s->category == from && from != category; ++frame) {
                machine.frame_advance(1.0f / 30.0f);
                s = machine.base().current_state();
                if (!s || s->category == from) continue;
                machine.base().request_category_transition(category);
                machine.frame_advance(1.0f / 30.0f);
                s = machine.base().current_state();
            }
            if (!s || s->category != category || !duration(s->anim)) { complete = false; break; }
            seen.push_back(s->anim);
        }
        if (!complete) continue;
        // What a sweep that lands turns its state into (parameter 54, 0x47739F),
        // and what follows: three rules deep at most.
        auto after = std::vector<std::uint32_t>{};
        for (const auto anim : seen)
            for (const auto& s : profile.als->base->states) {
                if (s.anim != anim) continue;
                for (const auto& rule : s.implicit_rules)
                    if (std::any_of(rule.filters.begin(), rule.filters.end(), [](const auto& f) {
                            return f.param_id == 54 && f.min <= 2.0f && f.max >= 2.0f; })) after.push_back(rule.action.dest);
            }
        for (std::size_t i = 0; i < after.size() && i < 6; ++i)
            for (const auto& s : profile.als->base->states) {
                if (s.id != after[i] || s.category == profile.idle_category) continue;
                if (duration(s.anim)) seen.push_back(s.anim);
                for (const auto& rule : s.implicit_rules)
                    if (rule.action.dest && std::find(after.begin(), after.end(), rule.action.dest) == after.end()) after.push_back(rule.action.dest);
            }
        // The tail: what the machine plays until it is back at rest.
        for (int frame = 0; frame < 150; ++frame) {
            machine.frame_advance(1.0f / 30.0f);
            const auto* s = machine.base().current_state();
            if (!s || s->category == profile.idle_category) break;
            if (duration(s->anim)) seen.push_back(s->anim);
        }
        keep[c] = true;
        for (const auto anim : seen)
            if (std::find(out.begin(), out.end(), anim) == out.end()) out.push_back(anim);
    }
    // The poses the graph states ask for by category.
    std::vector<std::uint32_t> poses;
    for (const auto& g : profile.graphs) {
        if (!graph_supported(g)) continue;
        for (const auto* name : {"HitWall1", "HitWall2", "Dodge", "Dodge_Big", "Block"}) poses.push_back(retail_hash(name));
        for (const auto& s : g.states)
            for (const auto* prm : {"idle_als_category", "jump_als_category"})
                if (const auto category = s.hash(prm)) poses.push_back(category);
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return is_jump_state(s.type); }))
            poses.push_back(retail_hash("Jump"));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x142; }))
            for (const auto* name : {"Prep_Throw_Prop", "Throw_Prop"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0xD1; }))
            for (const auto* name : {"BigHit", "BigHitOut", "Back_Body_Slam"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x40; }))
            for (const auto* name : {"dodge_left", "dodge_right", "jump_over"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0xB9; }))
            for (const auto* name : {"Throw_Prop", "Throw_Prop_Impale", "Throw_2_Prop_Standup"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x8E; }))
            for (const auto* name : {"Taunt", "vulnerable"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) {
                return s.type == 0x7C || s.type == 0x76 || s.type == 0x2B || s.type == 0x2C; }))
            poses.push_back(retail_hash("Fly"));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x7E; }))
            for (const auto* name : {"Light_Pole_Teleport_Enter", "Light_Pole_Teleport_Exit"}) poses.push_back(retail_hash(name));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x6E; }))
            poses.push_back(retail_hash("Power_Drain"));
        if (std::any_of(g.states.begin(), g.states.end(), [](const auto& s) { return s.type == 0x51; }))
            poses.push_back(retail_hash("WEB_ZIP"));
    }
    for (const auto& s : profile.als->base->states)
        if (std::find(poses.begin(), poses.end(), s.category) != poses.end() && duration(s.anim) &&
            std::find(out.begin(), out.end(), s.anim) == out.end()) out.push_back(s.anim);
    // Drop the chains that cannot play, keeping the boss list aligned.
    std::vector<combat::ComboChain> chains;
    std::vector<std::size_t> bosses;
    for (std::size_t c = 0; c < keep.size(); ++c) {
        if (!keep[c]) continue;
        if (profile.boss) bosses.push_back(chains.size());
        chains.push_back(std::move(profile.chains[c]));
    }
    profile.chains = std::move(chains);
    profile.boss_chains = std::move(bosses);
    return out;
}

bool perceives(const Perception& p, const Vec3& eye, const Vec3& forward, const Vec3& target, bool sight) noexcept {
    if (!sight) return false;
    const float d = dist(eye, target);
    if (d <= std::max(p.touch_range, p.viable_radius)) return true;
    const float ground = flat(eye, target);
    const float cosine = ground > 1e-4f
        ? ((target[0] - eye[0]) * forward[0] + (target[2] - eye[2]) * forward[2]) / ground : 1.0f;
    constexpr float kRadians = 0.0174532924f;
    if (d <= p.close_vision_range && cosine >= std::cos(p.close_vision_angle * kRadians)) return true;
    return d <= p.vision_range && cosine >= std::cos(p.vision_angle * kRadians);
}

const char* to_string(BrainState s) noexcept {
    switch (s) {
    case BrainState::kNoncombat: return "noncombat_idle";
    case BrainState::kCombatIdle: return "combat_idle";
    case BrainState::kMoveToAttack: return "move_to_attack";
    case BrainState::kAttackTarget: return "attack_target";
    }
    return "?";
}

std::optional<Vec3> strafe_destination(const combat::MoveOrder& order, const Vec3& actor, RetailRand& rand) noexcept {
    const float inner = order.range_min, outer = order.range_max, tenth = (outer - inner) * 0.1f;
    const float radius = inner + tenth + rand01(rand) * (outer - inner - 2.0f * tenth);
    const float angle = (2.0f * rand01(rand) - 1.0f) * order.angle;
    float dx = actor[0] - order.dest[0], dz = actor[2] - order.dest[2];
    const float length = std::hypot(dx, dz);
    if (length < 1e-4f) { dx = 1.0f; dz = 0.0f; } else { dx /= length; dz /= length; }
    const float c = std::cos(angle), s = std::sin(angle);
    const Vec3 dest{order.dest[0] + (dx * c + dz * s) * radius, order.dest[1], order.dest[2] + (dz * c - dx * s) * radius};
    const float gap = flat(dest, actor);
    if (gap * gap <= 16.0f) return std::nullopt;
    return dest;
}

// ---------------------------------------------------------------------------

EnemyBrain::EnemyBrain(std::shared_ptr<const EnemyProfile> profile)
    : profile_(std::move(profile)), als_(profile_->als.get()) {
    const auto* p = profile_.get();
    als_.clip_duration = [p](std::uint32_t anim) -> std::optional<float> {
        const auto it = p->clips.find(anim);
        return it == p->clips.end() ? std::nullopt : std::optional<float>(it->second.duration);
    };
    air_ = std::make_shared<Air>();
    als_.internal_param = [air = air_](std::uint32_t id) -> std::optional<float> {
        switch (id) {
        case 91: return air->clip_time;
        case 92: return air->clip_length > 0.0f ? std::fmod(air->clip_time, air->clip_length) : 0.0f;
        case 93: return air->clip_length > 0.0f ? air->clip_time / air->clip_length : 0.0f;
        case 119: return air->vertical_speed;
        case 121: return air->altitude;
        case 122: return time_to_ground(air->altitude, air->vertical_speed, air->gravity);
        default: return std::nullopt;
        }
    };
    combat_.init(profile_->params);
    rest();
}

void EnemyBrain::rest() {
    als_.set_active(profile_->idle_state);
    als_.frame_advance(0.0f);
    move_.reset();
    queued_.reset();
    lead_out_ = false;
    clip_state_ = 0;
}

const MoveClip* EnemyBrain::clip() const {
    const auto it = profile_->clips.find(attack_anim());
    return it == profile_->clips.end() ? nullptr : &it->second;
}

std::uint32_t EnemyBrain::attack_anim() const noexcept {
    if (!move_ && !lead_out_ && !hover_) return 0;
    const auto* s = const_cast<als::AnimationLogicSystem&>(als_).base().current_state();
    return s ? s->anim : 0;
}

float EnemyBrain::attack_time() const noexcept {
    return const_cast<als::AnimationLogicSystem&>(als_).base().clip().time;
}

combat::ChainChoiceInput EnemyBrain::choice(const BrainInput& in) const {
    combat::ChainChoiceInput c;
    c.dy = in.target[1] - in.position[1];
    c.horizontal = flat(in.target, in.position);
    c.distance = dist(in.target, in.position);
    // The machine rests in the idle category here; the caller's locomotion
    // is not part of it.
    c.current_category = profile_->idle_category;
    return c;
}

void EnemyBrain::enter(BrainState s, BrainOutput& out) {
    state_ = s;
    state_time_ = 0.0f;
    out.entered = s;
}

void EnemyBrain::order(const combat::MoveOrder& o, const BrainInput& in, RetailRand& rand, BrainOutput& out) {
    using Kind = combat::MoveOrder::Kind;
    switch (o.kind) {
    case Kind::kNone: break;
    case Kind::kStop: walk_.reset(); break;
    case Kind::kGoto: walk_ = Walk{o.dest, o.speed, o.arrival}; break;
    case Kind::kStrafe:
        if (const auto dest = strafe_destination(o, in.position, rand)) {
            walk_ = Walk{*dest, 4.0f, 1.0f};
            if (o.voice_watk) out.voice = "THUG_WATK";
        }
        break;
    }
}

void EnemyBrain::start_queued(const BrainInput& in, BrainOutput& out) {
    move_ = *std::exchange(queued_, std::nullopt);
    als_.base().set_desired_param(54, 0.0f);
    move_time_ = 0.0f;
    strike_ = {};
    swept_ = false;
    sweep_.clear();
    homing_speed_ = -1.0f;
    als_.base().request_category_transition(profile_->table.moves[*move_].category_hash);
    out.started = move_;
    (void)in;
}

void EnemyBrain::advance_machine(const BrainInput& in, BrainOutput& out) {
    const auto* before = clip();
    air_->clip_time = als_.base().clip().time;
    air_->clip_length = before ? before->duration : 0.0f;
    // The frame he touches down still carries the speed he fell with:
    // INFERENCE, the landing rules want it below zero.
    if (in.airborne || in.altitude > 0.0f || air_->altitude <= 0.0f) air_->vertical_speed = in.vertical_speed;
    air_->altitude = in.altitude;
    als_.frame_advance(in.dt);
    const auto* s = als_.base().current_state();
    if (!s) return;
    if (als_.base().clip().started || s->id != clip_state_) {
        clip_state_ = s->id;
        clip_before_ = -1.0f;
    }
    if (lead_out_ && (s->category == profile_->idle_category)) lead_out_ = false;
    const auto* c = clip();
    const float now = als_.base().clip().time;
    // A looping state (ShootAuto) keeps its clock running past the clip; one
    // that leaves when its clip is over (parameter 104, the time left) never
    // starts it again.
    const bool ends = std::any_of(s->implicit_rules.begin(), s->implicit_rules.end(), [](const auto& rule) {
        return std::any_of(rule.filters.begin(), rule.filters.end(), [](const auto& f) { return f.param_id == 104; });
    });
    if (c)
        for (const auto& signal : c->signals) {
            const float d = std::max(c->duration, 1e-3f);
            const float laps = ends ? 0.0f : std::floor(std::max(clip_before_, 0.0f) / d);
            for (float at = signal.seconds + laps * d; at <= now; at += d) {
                if (at > clip_before_) out.signals.push_back(signal);
                if (ends) break;
            }
        }
    clip_before_ = now;
}

void EnemyBrain::play(const BrainInput& in, BrainOutput& out) {
    const auto& move = profile_->table.moves[*move_];
    const auto* c = clip();
    const auto hit = [&](const char* name) {
        const auto h = retail_hash(name);
        return std::any_of(out.signals.begin(), out.signals.end(), [&](const auto& s) { return s.hash == h; });
    };
    const auto time_of = [&](const char* name) {
        const auto h = retail_hash(name);
        if (c)
            for (const auto& s : c->signals)
                if (s.hash == h) return s.seconds;
        return -1.0f;
    };
    const bool attack = hit("ATTACK") || hit("ANIM_ACTION");
    signalled_ = attack;
    const bool fx = hit("FX_SMALL") || hit("FX_BIG");
    auto aim = combat::target_input_for(move);
    aim.has_target = in.target_alive;
    aim.actor_position = in.position;
    aim.target_position = in.target;
    const auto shooter = weapon::fired_weapon(move.results_field_28);
    // INFERENCE: seven metres from the middle of the helicopter only the sweep
    // of his hand (0x477290) can land; it does, on the signal.
    const bool blocked = attack && !shooter && !at_copter_ && !combat::target_reachable(aim);
    const auto deliver = [&] {
        if (shooter) {
            out.strikes.push_back({*move_, shooter});
            if (weapon::fires_both(move.results_field_28) && profile_->weapons.size() > 1) out.strikes.push_back({*move_, 1u});
        } else if (move.results_field_28 != 14 && move.results_field_28 != 15) {  // draw / holster poses
            out.strikes.push_back({*move_, std::nullopt});
        }
    };
    // Target type 4: the signal's hit skips the victim (0x468A1B); the move
    // only lands through its node sweep.
    const bool sweeps = !shooter && move.target_type == 4;
    if (strike_.advance(in.target_alive, blocked, time_of("FX_SMALL") >= 0.0f, attack, fx) && !sweeps) deliver();
    // A clip with only the ATTACK_BEGIN..ATTACK_END window sweeps its node
    // (0x477290). NATIVE, for a host that gives no bones: the sweep reaches as
    // far as the chain may be started from (a Venom tentacle 10 m, a claw 5 m),
    // and at least the move's radius, plus the stand-off a homing move (kinds
    // 4..6) travels to, plus the victim's 0.72 m body.
    const float begin = time_of("ATTACK_BEGIN"), end = time_of("ATTACK_END");
    if (!shooter && begin >= 0.0f && (sweeps || (time_of("ATTACK") < 0.0f && time_of("ANIM_ACTION") < 0.0f)) && !swept_) {
        const float now = als_.base().clip().time;
        const auto touches = [&] {
            const auto* playing = als_.base().current_state();
            if (!playing) return false;
            for (const auto& s : out.signals) {
                if (s.hash == retail_hash("ATTACK_BEGIN")) {  // 0x472160: a bone he has not is ignored
                    if (const auto at = in.bone(playing->anim, now, s.node)) sweep_.attack_begin(s.node, *at);
                } else if (s.hash == retail_hash("ATTACK_END")) {
                    sweep_.attack_end(s.node);  // 0x468330
                }
            }
            if (!sweep_.open() || !in.target_alive) return false;
            std::vector<Vec3> bones;
            for (const auto& open : sweep_.nodes()) bones.push_back(in.bone(playing->anim, now, open.node).value_or(open.previous));
            combat::HitSet none;  // one hit per move: swept_
            return !combat::check_for_hits(sweep_, bones, in.self, in.position, combat::hit_radius(move), {*in.target_body}, none).empty();
        };
        if (in.bone && in.target_body ? touches() : now >= begin && (end < begin || now <= end) && in.target_alive &&
            flat(in.position, in.target) <= std::max(chain_reach_, move.results_field_3c + 0.72f +
                (move.results_field_2c >= 4 && move.results_field_2c <= 6 ? std::min(move.results_field_30, chain_reach_) : 0.0f)) &&
            std::abs(in.position[1] - in.target[1]) <= 2.0f) {
            deliver();
            swept_ = true;  // one hit per move
            // 0x47739F: a sweep that finds its target sets parameter 54 to 2, on
            // which some states go on to another (Silver Sable kicks herself off,
            // Carnage closes his leaps). INFERENCE: a blocked one counts too.
            als_.base().set_desired_param(54, 2.0f);
        }
    }
    // INFERENCE: the actor keeps turning to its target until the strike is out.
    const float signal = std::max(time_of("ATTACK"), std::max(time_of("ANIM_ACTION"), begin));
    const float now = als_.base().clip().time;
    out.face_target = !strike_.frozen && !swept_ && (shooter || signal < 0.0f || now <= signal);
    const auto* s = als_.base().current_state();
    if (s && (s->base_layer_field_54 == kMoveAndFace || s->base_layer_field_54 == kMoveAndIgnoreFace) && in.target_alive &&
        move.results_field_2c >= 4 && move.results_field_2c <= 6 && signal > now) {
        const auto dest = combat::homing_destination(in.position, in.target, in.forward, move.results_field_30, 0.0f);
        const float eta = std::max(signal - now, 1e-4f);
        const Vec3 level{dest[0], in.position[1], dest[2]};
        const auto next = combat::move_toward_target(in.position, level, in.dt, std::min(1.0f, in.dt / eta), homing_speed_);
        out.displacement = Vec3{next[0] - in.position[0], 0.0f, next[2] - in.position[2]};
    }
}

void EnemyBrain::finish_attack(const BrainInput& in, combat::TokenManager& tokens, BrainOutput& out) {
    combat::move_to_attack_abort(in.self, combat_, profile_->chains, profile_->params, tokens);
    if (profile_->boss && combat_.recovery <= 0.0f) combat_.recovery = profile_->boss_recovery;
    stepper_.finish(profile_->chains);
    stepper_ = {};
    move_.reset();
    queued_.reset();
    lead_out_ = true;
    idle_.activate(profile_->params);
    enter(BrainState::kCombatIdle, out);
}

bool EnemyBrain::holds_trigger() const noexcept {
    const auto move = move_ ? move_ : queued_;
    if (!move) return stepper_.active(profile_->chains);  // between two moves of a chain
    return weapon::fired_weapon(profile_->table.moves[*move].results_field_28).has_value();
}

void EnemyBrain::interrupt(combat::EnemyId self, combat::TokenManager& tokens) {
    if (state_ == BrainState::kMoveToAttack || state_ == BrainState::kAttackTarget) {
        combat::move_to_attack_abort(self, combat_, profile_->chains, profile_->params, tokens);
        if (profile_->boss && combat_.recovery <= 0.0f) combat_.recovery = profile_->boss_recovery;
        stepper_ = {};
        idle_.activate(profile_->params);
        state_ = BrainState::kCombatIdle;
        state_time_ = 0.0f;
    }
    walk_.reset();
    hover_.reset();
    flight_class_ = 0;
    there_.reset();
    pose_ = 0;
    jump_.stop();
    if (lift_.running()) static_cast<void>(drop_prop());
    if (move_ || lead_out_) rest();
    // In S01 a hit can interrupt the idle on every link of the player's
    // combo. Keep the existing attack deadline. Only an actual entry into
    // the state (0x71C7F0) starts a new wait. S08 uses the same state.
    if (!stack_.empty() && stack_.back().state->type == 0x1B2 && venom_.s08) graph_fresh_ = true;
    returned_ = true;
    if (sweeping()) {  // 0x6F6590: a reaction ends the whole laser_sweep
        auto& layer = stack_.back();
        layer = Layer{layer.graph, layer.graph->find(layer.graph->initial), layer.graph->initial, 0.0f};
        sweep_beam_ = false;
    }
}

BrainOutput EnemyBrain::step(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand) {
    BrainOutput out;
    now_ += in.dt;
    state_time_ += in.dt;
    wolverine_.recover(in.dt);
    combat_.tick(in.dt, move_.has_value() || queued_.has_value());
    if (in.slots) {
        // 0x6B423F: his place round the target, drawn again every 0.2..0.5 s.
        // The first wait is rand * 0.5 (0x6B3BF6).
        constexpr float kRand = 3.05185094e-05f;
        if (!slot_timer_) slot_timer_ = static_cast<float>(rand.next()) * kRand * 0.5f;
        *slot_timer_ -= in.dt;
        if (*slot_timer_ < 0.0f) {
            slot_timer_ = static_cast<float>(rand.next()) * kRand * 0.3f + 0.2f;
            if (in.target_alive && state_ != BrainState::kNoncombat)
                in.slots->update(in.self, slot_, in.position, in.target, profile_->params.desired_combat_radius);
            else
                in.slots->leave(in.self, slot_);
        }
    }
    if (!in.can_act) {
        // The graph cannot attack during a reaction. Its cooldowns still
        // run on the actor clock, so rolling away from a punch does not
        // add the entire roll to Shocker's ranged/knockback delays.
        if (in.recovering && in.target_alive && !stack_.empty()) {
            if (venom_.s01 && !venom_.s08 && stack_.back().state->type == 0x1B2)
                venom_.attack_time -= in.dt;
            if (graph() == retail_hash("shocker")) {
                BossSenses senses;
                senses.dt = in.dt;
                senses.target_reacting = in.target_reacting;
                since_attack_ += in.dt;
                shocker_.tick(senses);
            }
        }
        interrupt(in.self, tokens);
        return out;
    }
    if (!stack_.empty()) {
        out.at_copter = at_copter_ && in.roof;
        if (out.at_copter) {  // 0x71CE19: COMBAT_TARGET is the helicopter
            auto at = in;
            at.target = in.roof->copter;
            at.target_velocity = {};
            at.target_reacting = at.target_attacks = at.target_running = false;
            step_graph(at, tokens, rand, out);
        } else {
            step_graph(in, tokens, rand, out);
        }
        // Who hangs on his back listens to his ANIM_ACTION, and his clips raise
        // it too: Back_Body_Slam's at frame 76 throws the hero off.
        const auto action = [](const auto& s) { return s.hash == retail_hash("ANIM_ACTION"); };
        if (in.ridden && (std::any_of(pose_signals_.begin(), pose_signals_.end(), action) || std::any_of(out.signals.begin(), out.signals.end(), action)))
            out.shakes_off = true;
        return out;
    }
    const auto& p = *profile_;
    if (!in.target_alive && state_ != BrainState::kNoncombat) {
        // combat_idle fails to search, search fails to noncombat_idle. The
        // search state's own walk is not ported.
        interrupt(in.self, tokens);
        enter(BrainState::kNoncombat, out);
    }

    // Outside a move the machine only finishes an attack's tail.
    if (state_ != BrainState::kAttackTarget && lead_out_) {
        advance_machine(in, out);
        out.signals.clear();
        // NATIVE guard: a boss chain can end in a category only its phase graph
        // leaves (Tentacle_Slam_Charge, Fly idle holds).
        const auto* c = clip();
        if (lead_out_ && (!c || attack_time() >= c->duration + 0.5f)) rest();
    }

    switch (state_) {
    case BrainState::kNoncombat:
        walk_.reset();
        if (in.target_alive && (in.alerted || perceives({}, in.position, in.forward, in.target, in.line_of_sight))) {
            idle_.activate(p.params);
            enter(BrainState::kCombatIdle, out);
        }
        break;
    case BrainState::kCombatIdle: {
        out.face_target = true;
        combat::IdleInput idle;
        idle.actor = in.position;
        idle.target = in.target;
        idle.spacing_slot = slot_;
        idle.slot_taken = in.slots && in.slots->taken_by_other(slot_, in.self);
        order(idle_.tick(in.dt, idle, p.params.desired_combat_radius, rand), in, rand, out);
        if (move_ || p.chains.empty()) break;
        if (p.boss && !combat_.chain && combat_.recovery <= 0.0f) {
            // INFERENCE: any chain the phase graphs name whose first strike can
            // reach from here, else any that shoots or closes the distance.
            const auto in_reach = [&](std::size_t i) {
                const auto& first = p.table.moves[p.chains[i].moves[0]];
                return combo::range_allows(first, {in.target[0] - in.position[0], in.target[1] - in.position[1],
                                                   in.target[2] - in.position[2]});
            };
            std::vector<std::size_t> open;
            for (const auto i : p.boss_chains)
                if (in_reach(i)) open.push_back(i);
            const auto& pool = open.empty() ? p.boss_chains : open;
            combat_.chain = pool[static_cast<std::size_t>(rand.next()) % pool.size()];
            combat_.chain_kind = true;
        }
        const float d = dist(in.position, in.target);
        const auto check = combat::idle_check_transition(in.self, in.target_id, true, false, true, d * d, combat_, p.params,
                                                         tokens, p.chains, p.table, choice(in), rand);
        if (check.result != combat::Transition::kSuccess || !combat_.chain) break;
        if (check.voice_atkn) out.voice = "THUG_ATKN";
        enter(BrainState::kMoveToAttack, out);
        order(combat::move_to_attack_activate(p.chains[*combat_.chain], in.target, p.params), in, rand, out);
        break;
    }
    case BrainState::kMoveToAttack: {
        out.face_target = true;
        auto chain = combat_.chain ? std::optional<combat::ComboChain>(p.chains[*combat_.chain]) : std::nullopt;
        if (chain && p.boss && default_window(*chain)) widen_boss_window(*chain, p.table);
        const auto check = combat::move_to_attack_check(chain ? &*chain : nullptr, in.target_alive, tokens.holds(in.self),
                                                        in.position, in.forward, in.target, kMoveTimeout - state_time_, 2,
                                                        true, p.params);
        const bool blocked = check.result == combat::Transition::kSuccess && !in.line_of_sight;
        if (!blocked) {
            order(check.order, in, rand, out);
        } else if (!detouring_ || !walk_) {
            // NATIVE: something solid stands between the two. Retail soldiers
            // route round it on the pack's navigation regions, which are not
            // ported; go to a point beside the target, the other side each time.
            const float dx = in.position[0] - in.target[0], dz = in.position[2] - in.target[2];
            const float gap = std::hypot(dx, dz), out_to = std::max(gap, 2.5f) / std::max(gap, 1e-3f);
            detour_ = -detour_;
            const float c = std::cos(1.2f), k = std::sin(1.2f) * detour_;
            walk_ = Walk{{in.target[0] + (dx * c + dz * k) * out_to, in.target[1], in.target[2] + (dz * c - dx * k) * out_to},
                         4.0f, 0.5f};
        }
        detouring_ = blocked;
        if (check.result == combat::Transition::kFailure) {
            combat::move_to_attack_abort(in.self, combat_, p.chains, p.params, tokens);
            walk_.reset();
            idle_.activate(p.params);
            enter(BrainState::kCombatIdle, out);
        } else if (check.result == combat::Transition::kSuccess && in.line_of_sight) {
            walk_.reset();
            if (lead_out_) rest();
            tokens.redeem(in.self, p.params.attack_token_release_time);
            start_chain(*combat_.chain);
            enter(BrainState::kAttackTarget, out);
        }
        break;
    }
    case BrainState::kAttackTarget: break;
    }

    if (state_ == BrainState::kAttackTarget) {
        if (run_attack(in, out)) finish_attack(in, tokens, out);
        return out;
    }

    walk_to_goal(in, out);
    return out;
}

void EnemyBrain::start_chain(std::size_t chain) {
    combat_.chain = chain;
    auto reach = profile_->chains[chain];
    if (!stack_.empty() && default_window(reach)) widen_boss_window(reach, profile_->table);
    chain_reach_ = std::min(reach.max_attack_distance, 1000.0f);
    stepper_.set_chain(chain, profile_->chains, profile_->table, now_);
}

bool EnemyBrain::run_attack(const BrainInput& in, BrainOutput& out) {
    const auto& p = *profile_;
    combat::ChainFrame frame;
    frame.combat_has_next = queued_.has_value();
    frame.combat_has_current = move_.has_value();
    frame.now = now_;
    frame.dt = in.dt;
    const auto* c = clip();
    const float left = c ? c->duration - attack_time() : 0.0f;
    frame.anim_remaining = left;
    frame.als_attack_or_action_signal = signalled_;
    if (move_) (void)stepper_.frame(p.chains, p.table, frame);
    if (stepper_.take_input()) {
        const auto& chain = p.chains[*combat_.chain];
        // INFERENCE: the loops of a feed (+0x28 = 2) need the victim Fd_Feed
        // caught; the caller takes over when it does, so here the chain is done.
        if (stepper_.step < chain.moves.size()) {
            if (p.table.moves[chain.moves[stepper_.step]].results_field_28 == 2 && !venom_.at_food) uncaught_ = true;
            else queued_ = chain.moves[stepper_.step];
        }
    }
    if (!move_) {
        if (!queued_) {
            return true;
        }
        start_queued(in, out);
    }
    advance_machine(in, out);
    move_time_ += in.dt;
    play(in, out);
    // 0x456920
    const auto& move = p.table.moves[*move_];
    const auto* s = als_.base().current_state();
    const bool left_category = !s || s->category != move.category_hash;
    const bool chained = queued_ && std::any_of(out.signals.begin(), out.signals.end(),
                                                [](const auto& x) { return x.hash == retail_hash("CMBT_CHAIN"); });
    const bool timed = move.move_class == kTimedClass && move_time_ > move.results_field_20;
    const auto* playing = clip();
    // INFERENCE: his loops carry no CMBT_CHAIN; Feed_Loop_Hack only follows from
    // feed_loop_state, which leaves when the clip is over, so just before that.
    const bool loops = venom_.at_food && queued_ && playing && attack_time() + in.dt >= playing->duration;
    const bool stuck = move.move_class != kTimedClass && (!playing || loops || attack_time() > playing->duration + 0.25f);
    if (left_category || (move.move_class == kTimedClass ? timed : chained) || stuck) {
        move_.reset();
        if (std::exchange(uncaught_, false)) return true;
        if (!queued_ && !stepper_.active(p.chains)) return true;
        if (!queued_ && stepper_.step + 1 >= p.chains[*combat_.chain].moves.size()) return true;
    }
    return false;
}

void EnemyBrain::walk_to_goal(const BrainInput& in, BrainOutput& out) {
    if (!walk_) return;
    const float gap = flat(walk_->dest, in.position);
    if (gap <= std::max(walk_->arrival, 0.05f)) {
        walk_.reset();
        return;
    }
    const float speed = std::min(walk_->speed, gap / std::max(in.dt, 1e-3f));
    out.velocity = {(walk_->dest[0] - in.position[0]) / gap * speed, 0.0f, (walk_->dest[2] - in.position[2]) / gap * speed};
}

// ---- boss graphs ----------------------------------------------------------

namespace {
Vec3 root_of(const BrainInput& in) noexcept { return {in.position[0], in.position[1] + in.root, in.position[2]}; }
Vec3 target_root_of(const BrainInput& in) noexcept { return {in.target[0], in.target[1] + in.target_root, in.target[2]}; }
}  // namespace

bool EnemyBrain::set_graph(std::uint32_t name) {
    if (!stack_.empty() && stack_.front().graph->name == name) return true;
    const auto* g = profile_->graph(name);
    if (!g || !graph_supported(*g)) return false;
    stack_.assign(1, Layer{g, g->find(g->initial), g->initial, 0.0f});
    shocker_.init(profile_->number("knockback_delay", 0.0f), profile_->number("ranged_delay", 0.0f),
                  profile_->number("knockback_distance", 0.0f), profile_->number("ranged_distance", 0.0f));
    shocker_.rejects = profile_->number("reject_all_attack", 0.0f) != 0.0f;  // 0x6FE94F: named at all
    shocker_.self_shock = profile_->number("self_shocked_damage", 0.0f);
    shocker_.exposed = false;
    rhino_ = {};
    carnage_ = {};
    venom_ = {};
    goblin_ = {};
    sable_ = {};
    plaza_ = {};
    if (g->name == retail_hash("silver_sable_v09")) {
        sable_.count_max = static_cast<int>(profile_->number("attacked_count_max", 8.0f));       // 0x710BE0
        sable_.count_stop = static_cast<int>(profile_->number("attacked_count_counter", 8.0f));  // 0x710E40
        sable_.count_block = static_cast<int>(profile_->number("attacked_count_block", 6.0f));   // 0x710D10
        sable_.first_blows = 2;
        sable_.rolls = true;
        plaza_.close = profile_->number("range_close_extent", plaza_.close);
        plaza_.flee = profile_->number("range_flee_extent", plaza_.flee);
        plaza_.medium = profile_->number("range_medium_extent", plaza_.medium);
        plaza_.ideal = profile_->number("range_ideal_extent", plaza_.ideal);
    }
    electro_ = {};
    beetle_ = {};
    hover_.reset();
    electro_.suited = profile_->number("is_suited", 0.0f) != 0.0f;  // 0x707E18
    electro_.shock = profile_->number("attacker_damage", 0.0f);
    electro_.stun_time = profile_->number("stun_state_timer_max", electro_.stun_time);  // 0x707EF3..0x707F4A
    electro_.stun_extra = profile_->number("stun_state_timer_extra", electro_.stun_extra);
    electro_.stun_loss = std::abs(profile_->number("stun_state_hit_point_lost_max", electro_.stun_loss));
    is_beetle_ = false;
    for (const auto& graph : profile_->graphs)  // the states whose inode list names 0x15 (0x6F5A40, 0x6F5C10, 0x6F5250..0x6F5FC0)
        for (const auto& state : graph.states)
            is_beetle_ = is_beetle_ || state.type == 0x11 || state.type == 0x13 || state.type == 0x17 || state.type == 0x18 ||
                         state.type == 0x27 || (state.type >= 0x2A && state.type <= 0x2C);
    is_electro_ = profile_->ai_name == retail_hash("electro") || profile_->ai_name == retail_hash("ELECTRO_NOSUIT");
    electro_.stream_time = profile_->number("timer_continuous_bolt", electro_.stream_time);
    electro_.think = profile_->number("timer_think", electro_.think);  // 0x721D5E..0x721F40
    electro_.wait_min = profile_->number("timer_attack_0", electro_.wait_min);
    electro_.wait_max = profile_->number("timer_attack_1", electro_.wait_max);
    electro_.attack_wait = electro_.wait_min;
    electro_.to_ally = profile_->number("dist_electro_to_spidey_to_chg_tgt_spidey", 0.0f);  // 0x707E46..0x707EA6
    electro_.to_hero = profile_->number("dist_electro_to_spidey_to_chg_tgt_electro", 0.0f);
    electro_.calm = profile_->number("timer_non_aggression_to_chg_tgt_spidey", 0.0f);
    electro_.unhurt = profile_->number("timer_non_damage_to_chg_tgt_spidey", 0.0f);
    electro_.teleport_min = profile_->number("dist_teleport_attack_min", 1000.0f);  // 0x721ED9
    electro_.teleport_max = profile_->number("dist_teleport_attack_max", 0.0f);
    electro_.drain_trigger = profile_->number("drain_trigger", 0.0f);               // 0x707F66
    electro_.post_distance = profile_->number("desire_dist_tgt_to_post", 0.0f);     // 0x72DE78
    electro_.fly_min = profile_->number("min_fly_above", electro_.fly_min);
    electro_.fly_max = profile_->number("max_fly_above", electro_.fly_max);
    electro_.near_distance = profile_->number("dist_target_desire_min", electro_.near_distance);
    electro_.far_distance = profile_->number("dist_target_desire_max", electro_.far_distance);
    electro_.bolt_min = profile_->number("dist_regular_bolt_min", electro_.bolt_min);
    electro_.bolt_max = profile_->number("dist_regular_bolt_max", electro_.bolt_max);
    electro_.stream_min = profile_->number("dist_continuous_bolt_min", electro_.stream_min);
    electro_.stream_max = profile_->number("dist_continuous_bolt_max", electro_.stream_max);
    venom_.prediction = profile_->number("prediction_time", venom_.prediction);  // 0x71B7BB
    venom_.approach = profile_->number("approach_distance", venom_.approach);
    venom_.attack_delay = venom_.attack_time = profile_->number("time_to_attack", venom_.attack_delay);
    venom_.engage_delay = venom_.engage_time = profile_->number("engage_timer", 0.0f);
    venom_.s01 = profile_->number("venom_s01", 0.0f) != 0.0f;
    venom_.s08 = profile_->number("venom_s08", 0.0f) != 0.0f;
    venom_.feed_below = profile_->number("feed_below_percent", 0.0f);
    venom_.phase = static_cast<int>(profile_->number("phase", 0.0f));
    venom_.s11 = profile_->number("venom_s11", 0.0f) != 0.0f;
    venom_.engage_distance = profile_->number("engage_distance", 0.0f);
    venom_.prop_delay = venom_.prop_wait = profile_->number("prop_throw_timeout", 15.0f);
    venom_.at_sable = false;
    auto& roof = venom_.roof;
    roof.dealt = profile_->number("damage_dealt_counter", roof.dealt);
    roof.received = profile_->number("damage_received_counter", roof.received);
    roof.engage_delay = venom_.engage_delay;
    roof.copter_delay = profile_->number("attack_trask_timeout", roof.copter_delay);
    roof.prop_delay = profile_->number("prop_throw_timeout", roof.prop_delay);
    roof.reset();
    at_copter_ = false;
    jump_.stop();
    graph_fresh_ = true;
    node_state_ = 0;
    combat_.chain.reset();
    stepper_ = {};
    walk_.reset();
    pose_ = 0;
    rest();
    state_ = BrainState::kCombatIdle;
    return true;
}

// 0x6AE610 on the flight_layer (state fly_goto): straight through the air, and
// the machine's category Fly turns with him by its parameters 0 (speed) and 125
// (the side he flies to, degrees from his front).
void EnemyBrain::fly_to_goal(const BrainInput& in, BrainOutput& out) {
    if (!hover_) return;
    out.flies = true;
    const Vec3 to{hover_->dest[0] - in.position[0], hover_->dest[1] - in.position[1], hover_->dest[2] - in.position[2]};
    const float gap = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    const auto weight = flight::state_params(als_.base());
    // Once there (0x4B) he stays so, however he drifts, until the point itself
    // has moved by more than the radius (0x6AE782).
    if (there_ && dist(*there_, hover_->dest) > hover_->arrival) there_.reset();
    if (!there_ && gap < hover_->arrival) there_ = hover_->dest;
    float speed = there_ ? 0.0f : hover_->speed;
    if (weight) {
        const auto playing = als_.base().current_state()->base_layer_field_54;
        if (std::exchange(flight_class_, playing) != playing) flight_.start(in.forward);
        std::optional<Vec3> way, look = out.heading;
        if (speed > 0.0f) way = Vec3{to[0] / gap, to[1] / gap, to[2] / gap};
        if (!look && out.face_target) look = Vec3{in.target[0] - in.position[0], 0.0f, in.target[2] - in.position[2]};
        if (look) {
            const float length = std::hypot((*look)[0], (*look)[2]);
            if (length > 1e-3f) look = Vec3{(*look)[0] / length, 0.0f, (*look)[2] / length};
            else look.reset();
        }
        flight_.step(*weight, way, speed, look, in.dt);
        out.velocity = flight_.velocity();
        // 0x4A57F0: down to the floor, unless he is on it.
        if (in.altitude > 0.0f) out.velocity[1] -= std::min(weight->falling_speed, in.altitude / std::max(in.dt, 1e-3f));
        // 0x4A13B0: he turns to it, about his own up.
        als::Pose pose;
        pose.y = {0.0f, 1.0f, 0.0f};
        pose.z = in.forward;
        pose.x = {in.forward[2], 0.0f, -in.forward[0]};
        const float rate = als_.base().get_optional_pb_float(retail_hash("turn_rate")).value_or(10.0f);  // 0x91FA3C
        out.heading = als::face_toward(pose, flight_.facing(), pose.y, in.dt, 0.99f, rate).z;
        out.face_target = false;
    } else {
        // Carnage's zip (0x1FF, 0x210) goes straight there.
        flight_class_ = 0;
        speed = std::min(speed, gap / std::max(in.dt, 1e-3f));
        if (speed > 0.0f) out.velocity = {to[0] / gap * speed, to[1] / gap * speed, to[2] / gap * speed};
        if (const auto* pose = als_.base().current_state(); pose && pose->base_layer_field_54 == 0x210) {
            if (std::exchange(zip_state_, static_cast<const void*>(pose)) != pose) zip_time_ = 0.0f;
            out.velocity[1] += zip_arc_.gain(zip_time_, zip_time_ + in.dt) / std::max(in.dt, 1e-3f);
            zip_time_ += in.dt;
        }
    }
    if (state_ == BrainState::kAttackTarget || lead_out_) return;
    const float ahead = to[0] * in.forward[0] + to[2] * in.forward[2], side = to[0] * in.forward[2] - to[2] * in.forward[0];
    als_.base().set_desired_param(0, speed);
    als_.base().set_desired_param(125, speed > 0.0f ? std::atan2(side, ahead) * 57.2957795f : 0.0f);
    advance_machine(in, out);
    out.signals.clear();
}

void EnemyBrain::obey(const BossOrder& o, BrainOutput& out) {
    if (o.fly && o.go) {
        hover_ = Walk{*o.go, o.speed, o.arrival};
        out.face_target = o.face_target;
        out.heading = o.heading;
        // A flight that watches nobody looks where it goes.
        if (!o.face_target && !o.heading && o.speed > 0.0f)
            if (const Vec3 way{(*o.go)[0] - position_[0], 0.0f, (*o.go)[2] - position_[2]}; std::hypot(way[0], way[2]) > 1.0f) out.heading = way;
        return;
    }
    if (o.go) walk_ = Walk{*o.go, o.speed, o.arrival};
    else walk_.reset();
    out.face_target = o.face_target;
    out.heading = o.heading;
}

bool EnemyBrain::play_pose(std::uint32_t category) {
    if (!category) return false;
    const bool playable = std::any_of(profile_->als->base->states.begin(), profile_->als->base->states.end(), [&](const auto& s) {
        return s.category == category && profile_->clips.count(s.anim) != 0;
    });
    if (!playable) return false;
    rest();
    als_.base().request_category_transition(category);
    pose_ = category;
    lead_out_ = true;
    return true;
}

void EnemyBrain::begin_jump(const GraphState& state, const BossSenses& senses, const BrainInput& in) {
    JumpPlan plan;
    const Vec3 ground{in.target[0], in.target_ground, in.target[2]};
    switch (state.type) {
    case 0x49: plan = carnage_jump(in.position, CarnageInode::ahead(senses)); break;
    case 0x4A: plan = carnage_jump(in.position, arena_to_); break;
    case 0x1B9: plan = venom_jump(in.position, ground); break;
    case 0x1C6: plan = venom_high_jump(in.position, in.target); break;
    case 0x1BA: plan = venom_copter_jump(in.position, in.roof ? VenomRoof::return_place(*in.roof) : VenomRoof::kReturn); break;
    case 0x1C2: {  // 0x72948D: no leap out of the arena; the state ends at once
        if (!in.roof) return;
        const auto landing = venom_.roof.leap_point(*in.roof, in.position, in.target_ground);
        if (!landing) return;
        plan = venom_roof_jump(in.position, *landing);
        break;
    }
    case 0x84: plan = goblin_jump(in.position, in.target, in.target_velocity); break;
    case 0x8B: plan = goblin_street_jump(in.position, in.target, in.line_of_sight); break;
    case 0x8D: plan = goblin_hall_jump(in.position); break;
    case 0x81: {
        GoblinFireJump p;
        p.near_distance = state.number("fire_jump_dist_0", p.near_distance);
        p.far_distance = state.number("fire_jump_dist_1", p.far_distance);
        p.height_near = state.number("fire_jump_height_0", p.height_near);
        p.height_far = state.number("fire_jump_height_1", p.height_far);
        p.time_near = state.number("fire_jump_time_0", p.time_near);
        p.time_far = state.number("fire_jump_time_1", p.time_far);
        p.super = state.number("fire_jump_is_super", 0.0f) != 0.0f;
        plan = goblin_fire_jump(in.position, in.target, in.target_velocity, p);
        break;
    }
    case 0xE5:
        plan = sable_kick(in.position, in.target, in.target_velocity, state.number("speed", 25.0f), state.number("gravity", 9.0f));
        plan.hit.damage = state.number("damage_pts", 5.0f);
        plan.hit.radius = state.number("damage_to_dist", 0.7f);
        plan.hit.reaction = state.hash("react_cat");
        break;
    case 0xE1: case 0xE2: case 0xEC: {  // 0x712570
        WolverineJumpParams p;
        p.height_min = state.number("height_min", p.height_min);
        p.height_max = state.number("height_max", p.height_max);
        p.range_min = state.number("height_range_dist_min", p.range_min);
        p.range_max = state.number("height_range_dist_max", p.range_max);
        p.gravity = state.number("gravity", p.gravity);
        Vec3 dest = stack_.front().graph->name == retail_hash("silver_sable_v09") ? plaza_.destination : sable_.destination;
        if (state.type == 0xEC && in.target_alive)  // 0x712970
            dest = {in.target[0] + 0.1f * in.target_velocity[0], std::min(in.target[1], in.position[1]), in.target[2] + 0.1f * in.target_velocity[2]};
        plan = wolverine_jump(in.position, dest, p);
        plan.hit = {state.number("in_combat", 0.0f) != 0.0f, state.number("damage_to_dist", 1.0f), state.number("damage_pts", 1.0f),
                    state.hash("react_cat")};
        break;
    }
    default: {
        WolverineJumpParams p;
        p.height_min = state.number("height_min", p.height_min);
        p.height_max = state.number("height_max", p.height_max);
        p.range_min = state.number("height_range_dist_min", p.range_min);
        p.range_max = state.number("height_range_dist_max", p.range_max);
        p.gravity = state.number("gravity", p.gravity);
        Vec3 dest = in.position;
        if (state.type == 0x1D1) {
            dest = dodge_jump_point(in.position, in.target, state.number("target_offset", 3.0f), state.number("dist_start_min", 3.5f));
        } else if (state.type == 0x1D0 || state.type == 0x1D3) {
            dest = flip_over_point(in.position, in.target, in.forward, state.number("dest_target_offset", 5.0f));
        } else if (state.type == 0x1D9 && wolverine_.table >= 0) {  // 0x6F9BE0
            dest = wolverine_.table_landing;
            dest[1] = wolverine_.tables[static_cast<std::size_t>(wolverine_.table)].top;
        } else if (state.type == 0x1D4 && (wolverine_.on_table >= 0 || (wolverine_.in_bar && !wolverine_.tables.empty()))) {  // +0x54
            dest = wolverine_.off_table(root_of(in), target_root_of(in));
            dest[1] = std::min(in.position[1], in.target[1]);
        } else if (in.target_alive) {
            // 0x71B002: ten metres towards where the target will be in 0.3 s.
            // INFERENCE for goto_jump outside the rage graph, whose own points
            // belong to the room's tables.
            const Vec3 to{in.target[0] + 0.3f * in.target_velocity[0], in.target[1], in.target[2] + 0.3f * in.target_velocity[2]};
            const float d = std::max(flat(to, in.position), 1e-3f), step = std::min(10.0f, d);
            dest = {in.position[0] + (to[0] - in.position[0]) / d * step, in.position[1],
                    in.position[2] + (to[2] - in.position[2]) / d * step};
        }
        plan = wolverine_jump(in.position, dest, p);
        break;
    }
    }
    auto category = state.hash("jump_als_category");
    if (!category) category = retail_hash("Jump");  // 0x6B1D48
    if (!play_pose(category)) return;               // no clip: the state ends at once
    als_.base().set_desired_param(52, plan.hit.attack ? 1.0f : 0.0f);  // 0x6B2174
    jump_floor_ = in.position[1];
    jump_.start(plan);
}

std::optional<int> EnemyBrain::jump_frame(const BrainInput& in, const GraphState& state, BrainOutput& out) {
    if (!jump_.active()) return code::kSuccess;
    if (!pose_) {  // 0x6A90A5: the machine has left the jump's category
        jump_.stop();
        return code::kSuccess;
    }
    if (state_age_ > kJumpTimeLimit && state.type != 0x81) {  // 0x6A910B
        jump_.stop();
        pose_ = 0;
        rest();
        return code::kFailure;
    }
    jump_.tick(in.dt);
    if (state.type == 0x81 || state.type == 0x84 || state.type == 0x8B || state.type == 0x8D) {
        out.warns_target = in.target_alive && state_age_ < kJumpSenseTime;  // 0x6EAE41
        goblin_.since_jump = 0.0f;                                          // 0x6EAD1F, when it ends
    }
    // 0x6EB080: coming down close to the floor, or after six seconds.
    if (state.type == 0x81 && ((in.airborne && in.vertical_speed < 0.0f && state_age_ > 0.4f &&
                                in.altitude < (state.number("fire_jump_is_super", 0.0f) != 0.0f ? 2.0f : 0.5f)) || state_age_ > 6.0f)) {
        jump_.stop();
        pose_ = 0;
        return code::kMelee1;
    }
    const auto* s = als_.base().current_state();
    const bool flying = s && (s->id == retail_hash("jump_fly_up_state") || s->id == retail_hash("jump_fly_down_state"));
    for (const auto& signal : pose_signals_) {
        if (signal.hash == retail_hash("ATTACK_BEGIN")) jump_.attack_window(true);
        if (signal.hash == retail_hash("ATTACK_END")) jump_.attack_window(false);
        if (signal.hash != retail_hash("ANIM_ACTION")) continue;
        if (const auto arc = jump_.action(flying)) {
            out.launch = arc;
            air_->gravity = arc->gravity;
            if (state.type == 0x49 || state.type == 0x4A)  // 0x7061B0
                jump_.plan().hit = {true, 2.0f, 2.0f, retail_hash("Wounded_Step_Back_Oriented")};
        }
    }
    const float gap = std::sqrt((in.position[0] - in.target[0]) * (in.position[0] - in.target[0]) +
                                (in.position[1] - in.target[1]) * (in.position[1] - in.target[1]) +
                                (in.position[2] - in.target[2]) * (in.position[2] - in.target[2]));
    if (state.type == 0xE5 && jump_.phase() == JumpRun::Phase::kFlight && in.target_alive) {
        jump_.plan().landing = sable_kick_aim(in.position, jump_floor_, in.target, in.target_velocity, state.number("speed", 25.0f));
        // 0x6F15D0: close enough to where she will be in a tenth of a second,
        // she kicks. INFERENCE: her own flight is not in this input, so the
        // distance is measured from where she is.
        if (gap - 0.72f < state.number("attack_test_dist", 0.5f)) {
            jump_.stop();
            pose_ = 0;
            return code::kMelee;
        }
    }
    // INFERENCE: retail measures from the bone the signal names; 0.72 m stands
    // for its distance to the actor's middle.
    if (in.target_alive) out.jump_hit = jump_.contact(gap - 0.72f);
    if (jump_.phase() == JumpRun::Phase::kFlight) {
        auto& landing = jump_.plan().landing;
        if (state.type == 0x49 && in.target_alive && jump_.phase_time() > 0.05f && jump_.phase_time() < 0.75f) {  // 0x706290
            BossSenses now;
            now.self = in.position;
            now.target = in.target;
            now.target_velocity = in.target_velocity;
            const auto ahead = CarnageInode::ahead(now);
            for (std::size_t i = 0; i < 3; ++i) landing[i] += (ahead[i] - landing[i]) * std::min(1.0f, 5.0f * in.dt);
        }
        // 0x6E4FA0: coming down, less than 8 m over the floor, he slashes.
        if (state.type == 0x49 && in.airborne && in.vertical_speed < 0.0f && in.altitude < 8.0f) {
            jump_.stop();
            pose_ = 0;
            return code::kMelee;
        }
        // 0x6FDDD2: near enough to the target in the air, his Air_Attack.
        if (state.type == 0x1C6 && venom_.air_attack && gap < 3.0f) {
            jump_.stop();
            pose_ = 0;
            return code::kSuccess;
        }
    }
    if (jump_.phase() != JumpRun::Phase::kLanded) {  // 0x6A93A0
        const auto& landing = jump_.plan().landing;
        if (flat(landing, in.position) > 0.1f)
            out.heading = Vec3{landing[0] - in.position[0], 0.0f, landing[2] - in.position[2]};
    }
    return std::nullopt;
}

bool EnemyBrain::zipping() const noexcept {
    if (stack_.empty()) return false;
    const auto type = stack_.back().state->type;
    return type == 0x1A2 || type == 0x1A3 || type == 0x51 || type == 0x19C || type == 0x19D || type == 0x19F;
}

// The states of his web zip: a pull (0x6BFA10), another (0x6C5FE0), the flight
// at 30 m/s (0x6E4DD0 over 0x6C90E0) that ends in a kick when he is about to be
// within 2 m of the hero, and the landing (0x6C0270, 0x6C0460).
std::optional<int> EnemyBrain::zip_frame(const BrainInput& in, const GraphState& state, const BossSenses& senses, BrainOutput& out) {
    if (stack_.back().graph->name == retail_hash("ai_std_webzip")) zip_to_ = arena_to_;  // 0x6BF4F0, set by who sent him
    else if (state.type == 0x1A2 || state.type == 0x1A3 || state.type == 0x51) zip_to_ = CarnageInode::zip_aim(zip_from_, senses);
    const float time = senses.state_time;
    const bool action = std::any_of(pose_signals_.begin(), pose_signals_.end(),
                                    [](const auto& s) { return s.hash == retail_hash("ANIM_ACTION"); });
    out.heading = Vec3{zip_to_[0] - in.position[0], 0.0f, zip_to_[2] - in.position[2]};
    als_.base().set_desired_param(0, state.type == 0x51 || state.type == 0x19C ? 30.0f : 0.0f);
    switch (state.type) {
    case 0x1A2: case 0x1A3:
        if (!pose_) return code::kFailure;
        return action || time > 0.5f ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0x51: case 0x19C: {
        hover_ = Walk{zip_to_, 30.0f, 0.1f};
        const Vec3 soon{in.position[0] + 0.2f * senses.velocity[0], 0.0f, in.position[2] + 0.2f * senses.velocity[2]};
        std::optional<int> answer;
        zip_stuck_ = std::hypot(senses.velocity[0], senses.velocity[1], senses.velocity[2]) < 7.5f ? zip_stuck_ + in.dt : 0.0f;
        if (state.type == 0x51 && in.target_alive && flat(soon, in.target) < 2.0f) answer = code::kMelee;
        else if (time > 0.1f && (dist(in.position, zip_to_) < 2.5f || dist(in.position, zip_from_) > 30.0f)) answer = code::kSuccess;
        else if (zip_stuck_ > 0.15f || !pose_) answer = code::kFailure;
        if (answer) hover_.reset();
        return answer;
    }
    case 0x19D: return action || !pose_ ? std::optional<int>(code::kSuccess) : std::nullopt;
    default: return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);
    }
}

void EnemyBrain::enter_graph_state(const GraphState& state, const BossSenses& senses, const BrainInput& in, RetailRand& rand,
                                   BrainOutput& out) {
    out.graph_states.push_back(state.name);
    if (std::exchange(heals_, false)) out.raises.push_back("entity::HEAL_DONE");  // 0x701511
    walk_.reset();
    if (!zipping() || state.type == 0x1A2) pose_ = 0;  // one category carries the whole zip
    jump_.stop();
    if (carnage_.since_dodge < 0.0f) carnage_.since_dodge = 0.0f;  // 0x6E4ADA, the dodge's exit
    if (state.find(retail_hash("can_dodge_timer")) || state.type == 0x47) carnage_.dodge_parameters(state);
    if (is_jump_state(state.type)) begin_jump(state, senses, in);
    wolverine_.state_starts(state.type, state);
    const bool zip_flight = state.type == 0x51 || state.type == 0x19C;
    if (is_zip_flight_ && !zip_flight) hover_.reset();
    is_zip_flight_ = zip_flight;
    if (!zipping() && state.type != 0x19B) zip_state_ = nullptr;
    if (kick_way_.has_value()) hover_.reset();
    kick_way_.reset();
    switch (state.type) {
    case 0x1A2:  // 0x6CF420
        zip_from_ = in.position;
        zip_stuck_ = 0.0f;
        zip_arc_ = stack_.back().graph->name == retail_hash("ai_std_webzip") ? CarnageInode::zip_arc(dist(arena_to_, in.position))
                                                                             : CarnageInode::ZipArc{};
        static_cast<void>(play_pose(retail_hash("WEB_ZIP")));
        break;
    case 0x51: case 0x19C: zip_stuck_ = 0.0f; break;
    case 0x19B: kick_way_ = CarnageInode::kick_way(zip_from_, zip_to_, in.position); break;
    case 0x43: arena_.leg_start({in.position[0], in.position[1] + in.root, in.position[2]}); break;
    case 0x4E:  // 0x706EB0
        if (++arena_.heals <= arena_.heals_most && in.health_ratio < 1.0f)
            arena_.goal = in.target_alive ? CarnageArena::safe_point({in.target[0], in.target[1] + in.target_root, in.target[2]})
                                          : Vec3{in.position[0], in.position[1] + in.root, in.position[2]};
        break;
    case 0xD4: rhino_.fight_time = 0.0f; break;  // 0x6E276C
    case 0xC4: rhino_.charge_start(senses); break;
    case 0xCE: rhino_.dashes = 0; break;  // 0x6E295F
    case 0xD1:  // 0x6E25B0
        rhino_.ride = {};
        rhino_.ride_health = in.health_ratio;
        rest();
        break;
    case 0x12C: out.starts_interaction = true; break;  // 0x479430
    case 0x142:  // 0x450F00
        if (prop_ && play_pose(retail_hash("Prep_Throw_Prop"))) lift_.start();
        break;
    case 0xC2:  // 0x7025AB..0x7027C9: every third slam opens the window
        if (senses.target_climbing && senses.target_alive)
            // 0x7026C6 keeps the first value it computes for the whole run.
            out.wall_shock = 15.0f - 5.0f * std::clamp(flat(senses.self, senses.target) / 10.0f, 0.0f, 1.0f);
        if (++wall_hits_ > 2) {
            wall_hits_ = 0;
            rhino_.window = true;
            out.window = true;
            static_cast<void>(play_pose(retail_hash("HitWall2")));
        } else {
            static_cast<void>(play_pose(retail_hash("HitWall1")));
        }
        break;
    case 0x1D2:  // 0x6FA525: the avoid category of the blow he saw
        wolverine_.since_attack_seen = 1000.0f;  // 0x6FA453
        wolverine_.dodged = wolverine_.avoid_seen != retail_hash("Block");
        static_cast<void>(play_pose(wolverine_.avoid_seen));
        break;
    case 0x1E2: static_cast<void>(play_pose(state.hash("idle_als_category"))); break;
    case 0x1CB: wolverine_.too_close = 0.0f; break;  // 0x719EA2
    case 0x1CD:  // 0x71AE56: the second phase counts as the grapple done
        wolverine_.big_jump_wait = 0.0f;
        out.interaction_started = !wolverine_.interaction_started;
        wolverine_.grapple();
        break;
    case 0x1BD: case 0x1C1:  // 0x71E2D6, 0x71D506
        venom_.attack_time = venom_.attack_delay;
        venom_.engage_time = venom_.engage_delay;  // 0x71E332
        if (state.type == 0x1C1 && in.roof) venom_.roof.idle_enter(*in.roof);
        break;
    case 0x160: at_copter_ = venom_.at_sable = false; break;
    case 0x1C0: venom_.at_sable = in.sable.has_value(); break;  // 0x71E50E
    case 0x1B5: at_copter_ = in.roof != nullptr; break;  // 0x71CDC9
    case 0x1C4:                                          // 0x71DA24
        venom_.attack_time = venom_.attack_delay;
        venom_.roof.platform_enter();
        break;
    case 0xDE: sable_.answering = false; break;  // 0x711F2D
    case 0xEF: plaza_.idle_enter(rand); break;
    case 0xDA: plaza_.leave_enter(); break;
    case 0xF1: plaza_.strafe(senses, state.number("strafe_min_dist", 6.0f), state.number("strafe_max_dist", 8.0f), rand); break;  // 0x713440
    case 0x2A: case 0x2B: case 0x2C:  // 0x715110
    case 0x30: case 0x21: case 0x47: case 0x3B: case 0x3C: case 0x3D: carnage_.parameters(state, senses.health_ratio); break;
    case 0x4D:  // 0x457590 -> 0x6FFB10: from here on the next one is counted
        if (state.number("RETALIATION", 0.0f) != 0.0f) carnage_.mark = {senses.health_ratio, senses.health_ratio};
        break;
    case 0x34: case 0x45: case 0x1D5: {  // 0x7011D0
        heals_ = true;
        out.raises.push_back("entity::HEAL_START");  // 0x701214
        const float amount = state.number("amount", 100.0f);
        float start = state.number("rate_start", 0.0f);
        if (start < 0.0001f) start = amount / state.number("duration", 10.0f);
        const bool close = senses.target_alive && state.number("initial_bailout_targ_close", 0.0f) != 0.0f &&
                           senses.target_distance() < state.number("heal_start_dist_min", 6.0f);
        heal_ = close ? GradualHeal{} : GradualHeal{amount, amount, start, state.number("rate_end", start)};
        if (!close) static_cast<void>(play_pose(retail_hash("Healing")));
        break;
    }
    case 0x40: {  // 0x7209D0: to one side, the other, or over the blow
        static constexpr const char* kWays[]{"dodge_left", "dodge_right", "jump_over"};
        static_cast<void>(play_pose(retail_hash(kWays[static_cast<int>(rand.next()) * 3 / 32768])));
        carnage_.since_dodge = -1.0f;
        break;
    }
    case 0x87: goblin_.wait = 0.05f + 0.05f * static_cast<float>(rand.next()) * 3.05185094e-05f; break;  // 0x6E95A1
    case 0x88: goblin_.wait = 1.0f + 2.0f * static_cast<float>(rand.next()) * 3.05185094e-05f; break;    // 0x6E9420
    case 0x8A: goblin_.enter_phase(state, 2, rand); break;
    case 0x8C: goblin_.enter_phase(state, 3, rand); break;
    case 0x7C: electro_.unseen = 0.0f; break;                                    // 0x708E90
    case 0x79: if (electro_.ally) electro_.way.to_ally(*electro_.ally); break;
    case 0x7A: electro_.way.to_target(in.target); break;
    case 0x71: electro_.way.leg_start(electro_.posts, in.position, electro_.suited); break;
    case 0x6F:
        electro_.sign = electro_.nearest_sign(in.position);
        if (electro_.sign >= 0) electro_.way.to_sign(electro_.signs[static_cast<std::size_t>(electro_.sign)].at);
        break;
    case 0x6E:
        electro_.drained = false;
        static_cast<void>(play_pose(retail_hash("Power_Drain")));  // 0x70AB74
        break;
    case 0x74:  // 0x7223B0
        electro_.teleports = 0;
        electro_.way.in_post = ElectroPosts::nearest(electro_.posts, in.position);
        electro_.way.out_post = -1;
        break;
    case 0x70: electro_.near_post = 0.0f; break;
    case 0x7E: {  // 0x722670
        auto& way = electro_.way;
        way.phase = 0;
        if (way.in_post < 0 || static_cast<std::size_t>(way.in_post) >= electro_.posts.size()) break;
        if (way.out_post < 0)
            way.out_post = ElectroPosts::pick_exit(electro_.posts, in.position, in.target, way.in_post, electro_.post_distance, rand);
        if (way.out_post >= 0 && play_pose(retail_hash("Light_Pole_Teleport_Enter"))) way.phase = 2;
        break;
    }
    case 0x18: beetle_.behind_start(senses); break;                              // 0x6F5B10
    case 0x11: beetle_.bombs_start(state, rand); break;                          // 0x715690
    case 0x13: beetle_.path_start(senses); break;                                // 0x7274C0
    case 0x32: {  // 0x71F890
        auto category = state.hash("als_cat");
        if (!category) category = retail_hash("dodge_car");
        static_cast<void>(play_pose(category));
        als_.base().set_desired_param(32, beetle_.dodge_side(in.position) + (rand.next() < 16384 ? -0.005f : 0.005f));  // within 0.01
        break;
    }
    case 0x1B: beetle_.corner_start(); beetle_.bombs_start(state, rand); break;  // 0x7175D0
    case 0x20: beetle_.turn_start(rand); break;                                  // 0x6F6B90
    case 0x1C: beetle_.struck = false; break;                                    // 0x6F6DA0
    case 0x115: case 0x2D:  // 0x457590, 0x6FFC30 -> 0x6FFB10: this retaliation and the next count from here
        if (const auto which = state.integer("RETALIATION", 0); which >= 1)
            for (auto i = static_cast<std::size_t>(which - 1); i < carnage_.mark.size(); ++i) carnage_.mark[i] = senses.health_ratio;
        break;
    case 0x1F:
        if (const auto* layer = profile_->graph(state.hash("layer_to_launch")); layer && layer->find(layer->initial)) {  // 0x718120
            beetle_.charges = 0;
            beetle_.charge_max = state.integer("charge_count_max", 1000000);
            beetle_.caged = state.integer("inside", 0) != 0;
            beetle_.run_time = 0.0f;
            beetle_.run_limit = state.number("timeout_with_success", 0.0f);
            stack_.push_back(Layer{layer, layer->find(layer->initial), layer->initial, 0.0f});
        }
        break;
    case 0xB9: {  // 0x6AA5E0
        const auto plan = in.path_action ? read_throw_plan(*in.path_action) : std::nullopt;
        throw_plan_ = plan.value_or(ThrowPlan{});
        thrown_ = 0;
        if (plan) static_cast<void>(play_pose(plan->category));
        break;
    }
    case 0x6D: static_cast<void>(play_pose(retail_hash("Dodge"))); break;        // 0x71F890
    case 0x6B:  // 0x722FA0: its own graph, for timer_continuous_bolt seconds
        if (const auto* layer = profile_->graph(retail_hash("electro_continuous_bolt")); layer && layer->find(layer->initial)) {
            stack_.push_back(Layer{layer, layer->find(layer->initial), layer->initial, 0.0f});
            stream_left_ = electro_.stream_time;
            stream_charged_ = false;
        }
        break;
    case 0x8E: goblin_.since_taunt = 0.0f; static_cast<void>(play_pose(retail_hash("Taunt"))); break;    // 0x6EA2D0
    case 0x8F: static_cast<void>(play_pose(retail_hash("vulnerable"))); break;                           // 0x6E9E80
    case 0x1D0: wolverine_.since_attack_seen = 1000.0f; wolverine_.dodged = true; break;  // 0x6F9B73, 0x6F9BB8
    case 0x1D1: wolverine_.since_attack_seen = 1000.0f; break;                            // 0x71A923
    case 0xF6: shocker_.exposed = false; break;                                           // 0x6DD803
    case 0x1B2: venom_.s01_enter(); break;                                                // 0x71C7F0
    case 0x1E0:
        wolverine_.grapple();
        out.interaction_started = true;
        break;
    default: break;
    }
}

std::optional<int> EnemyBrain::graph_frame(const BrainInput& in, BossSenses& senses, combat::TokenManager& tokens,
                                           RetailRand& rand, BrainOutput& out) {
    const auto& p = *profile_;
    const auto& state = *stack_.back().state;
    if (is_jump_state(state.type)) return jump_frame(in, state, out);
    switch (state.type) {
    case 0x160: case 0xD4: return in.target_alive ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0xF6: obey(shocker_.order(senses), out); return shocker_.check(senses, since_attack_);
    case 0xC8: obey(rhino_.idle_order(senses), out); return rhino_.idle_check(senses, rand);
    case 0xC3: obey(rhino_.charge_idle_order(senses), out); return rhino_.charge_idle_check(senses);
    case 0xD3: obey(rhino_.retaliate_order(senses), out); return rhino_.retaliate_check(senses);
    case 0xC1: out.face_target = true; return rhino_.charge_face_check(senses);
    case 0xC4: obey(rhino_.charge_order(senses), out); return rhino_.charge_check(senses);
    case 0xC5: return in.wall_ahead ? code::kLand : code::kSuccess;  // 0x6E1F10
    case 0xCA: obey(RhinoInode::tank_order(senses), out); return RhinoInode::tank_check(senses);
    case 0xD2: obey(RhinoInode::punch_order(senses), out); return rhino_.punch_check(senses);
    case 0x12C:  // the host runs it (world/interaction)
        return senses.interaction_over && !out.starts_interaction ? std::optional<int>(*senses.interaction_over ? code::kSuccess : code::kFailure)
                                                                  : std::nullopt;
    case 0xD1: {  // 0x702E90, 0x703200
        if (rhino_.window) rhino_.window_left = 0.1f;  // it does not close under him
        const auto* playing = als_.base().current_state();
        const auto category = playing ? playing->category : 0u;
        const bool hit = in.health_ratio < rhino_.ride_health, rested = !pose_;  // Idle_Walk_Run, before he asks for more
        rhino_.ride_health = in.health_ratio;
        if (const auto ask = rhino_.ride.step(hit, category, senses.state_time, in.dt)) static_cast<void>(play_pose(ask));
        if (in.ridden && !rhino_.window && !in.gas_tank) out.shakes_off = true;
        if (in.ridden && category == retail_hash("Back_Body_Slam") &&
            std::any_of(pose_signals_.begin(), pose_signals_.end(), [](const auto& e) { return e.hash == retail_hash("ATTACK"); }))
            out.back_slam = RhinoInode::kSlamDamage;
        if (in.ridden) return std::nullopt;
        if (std::exchange(rhino_.window, false)) {
            rhino_.window_left = rhino_.window_delay = 0.0f;
            out.window = false;
        }
        if (!rested) return std::nullopt;
        pose_ = 0;
        return rhino_.ride_over(in.health_ratio, in.gas_tank);
    }
    case 0xC2: return pose_ ? std::nullopt : rhino_.hit_wall_check(senses);
    case 0xD5: return senses.state_time > state.number("wait_time", 0.0f) ? std::optional<int>(code::kFailure) : std::nullopt;
    case 0x1CB: {
        obey(wolverine_.idle_order(senses), out);
        auto at = senses;  // his table's landing and distances are from root to root
        at.self = root_of(in);
        at.target = target_root_of(in);
        return wolverine_.idle_check(at);
    }
    case 0x1CC: {  // 0x6F8E60, 0x72E7F0: on a table or behind the bar he only stands
        BossOrder o;
        o.stop = o.face_target = true;
        obey(o, out);
        return wolverine_.leaves_table(root_of(in), target_root_of(in), in.target_alive, in.line_of_sight);
    }
    case 0x1CD: obey(wolverine_.rage_order(senses), out); return wolverine_.rage_check(senses);
    case 0x2A:
        out.face_target = true;
        for (std::size_t i = 0; i < carnage_.mark.size(); ++i)  // 0x71F110, shared by every boss with RETALIATION
            if (carnage_.mark[i] - in.health_ratio >= carnage_.trigger[i]) return 0x2B + static_cast<int>(i);
        return beetle_idle_check(senses, state, rand);
    case 0x2B: case 0x2C: {  // 0x727660, 0x727270; the frame 0x6F4DD0 stops, 0x716340 drifts to the pit's middle
        BossOrder o = BeetleInode::idle(senses);
        if (state.type == 0x2B) o.go = in.position;
        obey(o, out);
        if (state.type == 0x2B) {
            if (beetle_.dodges_thrown(in.position)) return code::kDodge;
            if (beetle_.thrown_kind == 1) return code::kDodge2;
        }
        if (!in.target_alive) return code::kFailure;
        for (std::size_t i = 0; i < carnage_.mark.size(); ++i)
            if (carnage_.mark[i] - in.health_ratio >= carnage_.trigger[i]) return 0x2B + static_cast<int>(i);
        if (const auto band = beetle_idle_check(senses, state, rand)) return band;
        const float limit = state.number("timeout_with_success", 0.0f);
        return limit > 0.0f && senses.state_time > limit ? std::optional<int>(code::kSuccess) : std::nullopt;
    }
    case 0x37: return beetle_.thrown_kind == 1 || beetle_.thrown_kind == 2 ? code::kSuccess : code::kFailure;  // 0x700C80
    case 0x32: return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);                              // 0x6DE8A0
    case 0x18:  // 0x72C2C0, 0x727840: two seconds, and the way over him is clear
        if (!in.target_alive) return code::kFailure;
        obey(beetle_.behind(senses), out);
        return (senses.state_time > 2.0f && in.line_of_sight) || senses.state_time > state.number("timeout_with_success", 1000.0f)
            ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0x17:
        if (senses.state_time < 0.5f && in.target_alive) obey(beetle_.overhead(senses), out);
        if (senses.state_time > state.number("timeout_with_failure", 1000.0f)) return code::kFailure;
        return beetle_.overhead_check(senses);
    case 0x19: {
        const float height = state.number("height", 8.0f), radius = state.number("radius", 8.0f);
        const auto o = BeetleInode::to_center(senses, height, state.number("speed", 20.0f), radius);
        obey(o, out);
        const Vec3 to = *o.go;
        return dist(to, in.position) <= radius + 0.05f || senses.state_time > state.number("timeout_with_success", 1000.0f)
            ? std::optional<int>(code::kSuccess) : std::nullopt;
    }
    case 0x2D: case 0x21: case 0x11: return code::kSuccess;  // 0x6DE620, 0x6F4DA0; 0x11 launches the bombs
    case 0x13:  // 0x72C290: round the pit, dropping bombs, until the layer's time is up
        static_cast<void>(drop_bombs(in, tokens, rand, out));
        if (passes_done() || !in.target_alive) {
            if (state_ == BrainState::kAttackTarget) finish_attack(in, tokens, out);
            beetle_.bombs = false;
            stack_.pop_back();
            return code::kSuccess;
        }
        obey(beetle_.path(senses, rand), out);
        return beetle_.path_done(senses) ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0x1B: {  // 0x717680, 0x6F6190
        if (!in.target_alive) return code::kFailure;
        const bool drops = drop_bombs(in, tokens, rand, out);
        const auto o = beetle_.to_corner(senses);
        obey(o, out);
        if (dist(*o.go, in.position) > o.arrival) return std::nullopt;  // 0x6F6199: until his flight has arrived
        if (drops) finish_attack(in, tokens, out);
        beetle_.bombs = false;  // 0x6F5230
        return code::kSuccess;
    }
    case 0x26: obey(beetle_.keep_corner(senses), out); return beetle_.corner_check(senses);
    case 0x1D: case 0x20: case 0x1C: {
        if (passes_done() || !in.target_alive) {
            stack_.pop_back();
            return code::kSuccess;  // 0x6F6920
        }
        const bool late = senses.state_time > state.number("timeout_with_success", 1000.0f);
        if (state.type == 0x1D) {
            if (senses.state_time < 1.0f) obey(beetle_.escape(senses), out);
            return late || (senses.state_time > 0.2f && flat(in.position, in.target) > 30.0f) ? std::optional<int>(code::kSuccess)
                                                                                            : std::nullopt;  // 0x6F69F0
        }
        if (state.type == 0x20) {
            obey(beetle_.turn_back(senses), out);
            return late || (senses.state_time > beetle_.turn_wait && dist(in.position, in.target) > 15.0f)
                ? std::optional<int>(code::kSuccess) : std::nullopt;  // 0x6F6C10
        }
        obey(beetle_.charge(senses), out);
        if (!beetle_.struck && dist(in.position, in.target) < 2.5f) {  // 0x6F7110
            beetle_.struck = true;
            out.jump_hit = JumpHit{true, 2.5f, 10.0f, retail_hash("Knockback")};
        }
        const auto answer = late ? std::optional<int>(code::kSuccess) : beetle_.charge_check(senses);
        if (answer) ++beetle_.charges;  // 0x6F6E68
        return answer;
    }
    case 0x27:  // 0x6F5F20: until he has come to rest. INFERENCE: a brain that stops has no speed left
        out.face_target = true;
        if (hover_) hover_ = Walk{in.position, 0.0f, 0.1f};
        return senses.state_time > 0.1f ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0x217:
        if (drop_bombs(in, tokens, rand, out)) return std::nullopt;
        out.face_target = true;
        return senses.state_time > state.number("timeout_with_success", 0.0f) ? std::optional<int>(code::kSuccess) : std::nullopt;
    case 0x1C1: {
        if (!in.target_alive) return std::nullopt;
        obey(venom_.roof_order(senses), out);
        if (in.roof) {
            auto& roof = venom_.roof;
            const int phase = VenomInode::roof_phase(in.health_ratio);
            if (roof.wants_copter(*in.roof, in.position, phase)) {
                roof.leave_for_copter(*in.roof);
                venom_.attacks = 0;
                return code::kChangedTarget;
            }
            if (roof.wants_prop(*in.roof, in.position, phase)) return code::kRanged;
            const float next = in.target[1] + in.target_velocity[1] * venom_.prediction - in.position[1];
            if (roof.wants_leap(*in.roof, in.position, next, phase, venom_.attacks)) {
                roof.leap();
                venom_.attacks = 0;
                return code::kJump;
            }
        }
        if (venom_.attack_time > 0.0f) return std::nullopt;
        if (venom_.roof_grab(senses)) {  // 0x71D80D
            if (in.roof) venom_.roof.grab(*in.roof);
            return code::kMelee;
        }
        for (std::size_t i = 0; i < p.chains.size(); ++i)
            if (p.chains[i].name_hash == retail_hash("T3_Combo")) {  // 0x71D853
                combat_.chain = i;
                ++venom_.attacks;
                return code::kSuccess;
            }
        return std::nullopt;
    }
    case 0x1C5:  // 0x71DF70, after a leap
        if (!venom_.roof_grab(senses)) return code::kSuccess;
        if (in.roof) venom_.roof.grab(*in.roof);
        return code::kMelee;
    case 0x1B5: {  // 0x71CE80, 0x71CF80
        if (!in.roof) return code::kFailure;
        if (venom_.roof.driven_off(*in.roof, VenomInode::roof_phase(in.health_ratio))) {
            venom_.roof.copter_exit();
            return code::kFailure;
        }
        auto o = venom_.idle_order(senses);  // the same ramp of speed
        o.go = VenomRoof::copter_place(*in.roof, in.position);
        o.arrival = 1.5f;
        obey(o, out);
        if (dist(*o.go, in.position) > 1.5f) return std::nullopt;
        venom_.roof.copter_exit();
        return code::kSuccess;
    }
    case 0x1C4: {  // 0x6FD180, 0x71DB10
        if (!in.roof) return code::kFailure;
        const int phase = VenomInode::roof_phase(in.health_ratio);
        BossOrder o;
        o.face_target = true;
        if (venom_.roof.platform_walks(*in.roof, in.position, in.dt)) {
            o.go = in.roof->hero;
            o.speed = 16.0f;
            o.arrival = 1.5f;
        }
        obey(o, out);
        switch (venom_.roof.platform_check(*in.roof, in.position, phase, venom_.attack_time <= 0.0f)) {
        case VenomRoof::Platform::kStay: return std::nullopt;
        case VenomRoof::Platform::kBack: return code::kChase;
        case VenomRoof::Platform::kCopter: return code::kChangedTarget;
        case VenomRoof::Platform::kIdle: return code::kFailure;
        case VenomRoof::Platform::kAttack: break;
        }
        const auto name = retail_hash(venom_.roof.platform_chain(phase));
        for (std::size_t i = 0; i < p.chains.size(); ++i)
            if (p.chains[i].name_hash == name) {
                combat_.chain = i;
                return code::kSuccess;
            }
        return std::nullopt;
    }
    case 0x1C3: {  // 0x6FD3A0, 0x6FD440; the speed -1 of 0x6AE610 is his own, 4 m/s (0x937D44)
        if (!in.roof) return code::kFailure;
        BossOrder o;
        o.go = VenomRoof::return_place(*in.roof);
        o.speed = profile_->number("default_goto_speed", 4.0f);
        o.arrival = 0.2f;  // retail 1 m, as the check; INFERENCE: the walk here measures on the level, so he goes on to it
        obey(o, out);
        const int answer = in.roof->hero_on_platform ? code::kMelee
                         : !in.roof->hero_in_arena   ? code::kFailure
                         : dist(*o.go, in.position) <= 1.0f ? code::kJump : 0;
        if (!answer) return std::nullopt;
        venom_.roof.safety_exit(*in.roof);
        venom_.attacks = 0;
        return answer;
    }
    case 0x87: out.face_target = true; return senses.state_time > goblin_.wait ? std::optional<int>(code::kRanged) : std::nullopt;  // 0x6E9600
    case 0x88:  // 0x70BD50
        if (!in.target_alive) return code::kFailure;
        out.face_target = true;
        if (senses.target_distance() <= 4.0f) return code::kMelee1;
        return senses.state_time > goblin_.wait ? std::optional<int>(code::kRanged) : std::nullopt;
    case 0x89: return senses.target_distance() <= 4.0f ? code::kMelee1 : code::kTaunt;  // 0x6E94B0
    case 0x8A: obey(goblin_.idle_order(senses), out); return goblin_.phase2_check(senses, rand);
    case 0x8C: obey(goblin_.idle_order(senses), out); return goblin_.phase3_check(senses, rand);
    case 0x82: return goblin_.pick_fireball();
    case 0x8E: out.face_target = true; return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);  // 0x6EA3D0
    case 0x8F: return goblin_.invulnerable ? std::optional<int>(code::kRecharge) : std::nullopt;          // 0x6EA050
    case 0x7C: obey(electro_.order(senses), out); return electro_.suited_check(senses, rand);
    case 0x76: obey(electro_.order(senses), out); return electro_.unsuited_check(senses, rand);
    case 0x71: {  // 0x709B10, 0x709C20
        auto& way = electro_.way;
        BossOrder o;
        o.fly = o.face_target = true;
        o.go = way.leg_goal(electro_.posts);
        const float gap = dist(*o.go, in.position);
        o.speed = way.leg_speed(gap);
        o.arrival = 0.2f;
        obey(o, out);
        if (!way.leg_blocked(gap, in.dt) && gap >= way.arrival) return std::nullopt;
        const int answer = way.leg == ElectroPosts::Leg::kToPost ? code::kTeleport : code::kSuccess;
        way.leg_end();
        return answer;
    }
    case 0x70: {  // 0x709F50, 0x709E70: beside his post for a moment
        const auto at = electro_.way.in_post;
        if (at < 0 || static_cast<std::size_t>(at) >= electro_.posts.size()) return code::kFailure;
        BossOrder o;
        o.fly = o.face_target = true;
        o.go = electro_.posts[static_cast<std::size_t>(at)].at;
        const float gap = dist(*o.go, in.position);
        o.speed = 25.0f + 25.0f * std::clamp((gap - 2.5f) / 2.5f, 0.0f, 1.0f);
        o.arrival = 0.2f;
        obey(o, out);
        electro_.near_post = std::max(0.0f, electro_.near_post + (gap < 2.0f ? in.dt : -0.75f * in.dt));
        if (electro_.near_post > 0.05f) return code::kSuccess;
        return senses.state_time > state.number("timeout_with_failure", 1.0e9f) ? std::optional<int>(code::kFailure) : std::nullopt;
    }
    case 0x6E: {  // 0x6E8200, 0x6E8380; what he gains is his script's start_drain_sign_power
        if (electro_.sign < 0) return code::kFailure;
        const auto& sign = electro_.signs[static_cast<std::size_t>(electro_.sign)];
        out.heading = Vec3{-sign.facing[0], 0.0f, -sign.facing[2]};
        hover_ = Walk{sign.at, 0.0f, 0.1f};
        if (dist(sign.at, in.position) > 0.05f) {
            out.place = sign.at;  // 0x6E82AF sets him there, and 0x6E82D3 stops him
            flight_class_ = 0;
        }
        if (electro_.drained) return !pose_ || pose_ != retail_hash("Power_Drain") ? std::optional<int>(code::kSuccess) : std::nullopt;
        if (senses.state_time > 5.0f) return code::kFailure;
        if (senses.state_time <= 0.5f) return std::nullopt;
        if (electro_.health < 150.0f) {
            out.heal = std::min(75.0f * in.dt, 150.0f - electro_.health);
            return std::nullopt;
        }
        electro_.drained = true;  // TGT_DRAINED
        out.spent_sign = static_cast<std::size_t>(electro_.sign);
        als_.base().request_category_transition(retail_hash("Fly"));
        pose_ = 0;
        return std::nullopt;
    }
    case 0x7E: {  // 0x7228C0: into one post, out of the other
        auto& way = electro_.way;
        const auto passed = [&](const char* name) {
            return std::any_of(pose_signals_.begin(), pose_signals_.end(), [&](const auto& s) { return s.hash == retail_hash(name); });
        };
        if (way.phase == 2 && (passed("IN_LIGHT_POLE") || senses.state_time > 2.0f)) {
            way.phase = 3;
            pose_ = retail_hash("Light_Pole_Teleport_Exit");
            als_.base().request_category_transition(pose_);
            lead_out_ = true;
        } else if (way.phase == 3 && (passed("OUT_LIGHT_POLE") || senses.state_time > 2.25f)) {
            way.phase = 4;
            ++electro_.teleports;  // 0x6E7AEE
            way.in_post = way.out_post;
            way.out_post = -1;
        }
        if (way.phase == 4 && (!pose_ || senses.state_time > 2.5f)) way.phase = 5;
        const int at = way.phase == 3 ? way.out_post : way.in_post;
        if (way.phase >= 2 && at >= 0 && static_cast<std::size_t>(at) < electro_.posts.size()) {
            const auto& post = electro_.posts[static_cast<std::size_t>(at)].at;
            if (dist(post, in.position) > 0.05f) out.place = post;
            hover_ = Walk{post, 0.0f, 0.2f};
        }
        out.face_target = true;
        return way.phase == 0 ? std::optional<int>(code::kFailure) : way.phase == 5 ? std::optional<int>(code::kSuccess) : std::nullopt;
    }
    case 0x6D: out.face_target = true; return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);  // 0x6DE8A0
    case 0x6A: {  // 0x6E84F0: charges once, then streams. INFERENCE: until the time is up
        obey(electro_.order(senses), out);
        if (!in.target_alive || (stream_charged_ && stream_left_ <= 0.0f)) {
            stack_.pop_back();
            return code::kSuccess;
        }
        return std::exchange(stream_charged_, true) ? code::kRanged2 : code::kRanged1;
    }
    case 0xDE: out.face_target = true; return sable_.idle_check(senses, rand);
    case 0xE8: return sable_.chase_check(senses);
    case 0xEF: out.face_target = true; return plaza_.idle_check(senses, sable_.blows, rand);
    case 0xDA: return plaza_.leave_check(senses, state.number("too_close_dist", 20.0f), state.number("too_far_dist", 40.0f), rand);
    case 0xDD: return plaza_.chase_check(senses);
    case 0xF1: return code::kSuccess;  // 0x726540
    case 0xED: {  // 0x6F1D10, 0x6F1F10: a moment of the run, turned towards the leap or away from it
        if (!combat_.chain) return code::kSuccess;
        if (state_ != BrainState::kAttackTarget) {
            if (lead_out_) rest();
            state_ = BrainState::kAttackTarget;
            out.entered = state_;
            start_chain(*combat_.chain);
        }
        const bool over = run_attack(in, out);
        const float way = state.integer("reverse_facing", 0) != 0 ? -1.0f : 1.0f;
        const auto& to = state.integer("face_target", 1) != 0 && in.target_alive ? in.target : plaza_.destination;
        out.heading = Vec3{way * (to[0] - in.position[0]), 0.0f, way * (to[2] - in.position[2])};
        if (!over && senses.state_time < state.number("duration", 1.0f)) return std::nullopt;
        finish_attack(in, tokens, out);
        combat_.recovery = 0.0f;
        return code::kSuccess;
    }
    case 0xF4: out.face_target = true; return sable_.return_check(senses);
    case 0x1B6: return venom_.wants_feed(in.health_ratio) ? code::kSuccess : code::kFailure;             // 0x71D350
    case 0x1BC: return venom_.can_feed && venom_.s01 && venom_.phase == 2 ? code::kSuccess : code::kFailure;  // 0x6FCDD0
    case 0x40: out.face_target = true; return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);  // 0x6E4B00, 0x6E4BD0
    case 0x1B2: {  // 0x6FC000
        const bool retaliates = std::exchange(venom_.retaliates, false);
        if (!in.target_alive) return std::nullopt;
        obey(venom_.s01_order(senses), out);
        if (retaliates && std::abs(in.target[1] - in.position[1]) <= 3.0f) {  // 0x6FC096
            const float d = dist(in.position, {in.target[0] + in.target_velocity[0] * venom_.prediction,
                                               in.target[1] + in.target_velocity[1] * venom_.prediction,
                                               in.target[2] + in.target_velocity[2] * venom_.prediction});
            for (std::size_t i = 0; i < p.chains.size(); ++i)
                if (p.chains[i].name_hash == retail_hash("Right_Claw") && d >= p.chains[i].min_attack_distance &&
                    d <= p.chains[i].max_attack_distance) {
                    combat_.chain = i;
                    return code::kSuccess;
                }
        }
        if (const auto leap = venom_.s01_check(senses)) return leap;
        if (venom_.attack_time > 0.0f || std::abs(in.target[1] - in.position[1]) > 3.0f) return std::nullopt;
        const auto pick = combat::choose_chain(p.chains, p.table, choice(in), rand);  // 0x471700
        if (!pick) return std::nullopt;
        const auto& chain = p.chains[*pick];
        const Vec3 ahead{in.target[0] + in.target_velocity[0] * venom_.prediction, in.target[1] + in.target_velocity[1] * venom_.prediction,
                         in.target[2] + in.target_velocity[2] * venom_.prediction};
        const float d = dist(in.position, ahead);  // +0x48
        if (d < chain.min_attack_distance || d > chain.max_attack_distance) return std::nullopt;
        combat_.chain = *pick;
        return code::kSuccess;
    }
    case 0x1BD: {
        if (!in.target_alive) return std::nullopt;
        if (venom_.wants_sable(senses)) return code::kChangedTarget;
        obey(venom_.idle_order(senses), out);
        const bool prop = venom_.wants_prop(senses);  // 0x6FD98D: a blow within reach goes first
        const auto name = venom_.idle_chain(senses);
        for (std::size_t i = 0; name && i < p.chains.size(); ++i)
            if (p.chains[i].name_hash == name) {
                combat_.chain = i;
                return code::kSuccess;
            }
        return prop ? std::optional<int>(code::kRanged) : std::nullopt;
    }
    case 0x1C0: {  // 0x72E980
        if (!venom_.at_sable || !in.sable || !in.target_alive || dist(in.position, in.hero) < 10.0f) return code::kFailure;
        if (in.health_ratio < 1.0f && in.food) return code::kFeed;  // 0x72E920
        obey(venom_.idle_order(senses), out);
        if (venom_.attack_time > 0.0f || dist(in.position, in.target) >= 5.0f) return std::nullopt;
        for (std::size_t i = 0; i < p.chains.size(); ++i)
            if (p.chains[i].name_hash == retail_hash("Attack_Sable")) {
                combat_.chain = i;
                return code::kSuccess;
            }
        return code::kFailure;
    }
    case 0x1BE: {  // 0x71D0F0
        if (!in.food) return code::kFailure;
        out.face_target = true;
        if (dist(*in.food, in.position) < 3.0f) return code::kSuccess;
        BossOrder o;
        o.go = *in.food;
        o.face_target = true;
        o.speed = profile_->number("default_goto_speed", 4.0f);
        o.arrival = 1.0f;
        obey(o, out);
        return std::nullopt;
    }
    case 0x3B: obey(carnage_.idle_order(senses, false), out); return carnage_.idle_check(senses, state, rand);
    case 0x3C: case 0x3D: obey(carnage_.idle_order(senses, true), out); return carnage_.idle_check(senses, state, rand);
    case 0x34: case 0x45: case 0x1D5: {  // 0x701560: until the amount is spent or he is whole
        if (!heal_.active()) return code::kFailure;
        if (state.type == 0x1D5 && wolverine_.since_attack_seen < 0.1f) return code::kDodge;  // 0x71B710
        const float before = state.number("heal_dist_min", 0.0f);
        if (before > 0.0f && in.target_alive && senses.target_distance() < before) return code::kFailure;
        if (in.health_ratio >= 1.0f) return code::kSuccess;
        out.heal = heal_.step(in.dt);
        return heal_.active() ? std::nullopt : std::optional<int>(code::kSuccess);
    }
    case 0x1DD: case 0x1DC: return wolverine_.pick_slash(senses);
    case 0x1CA: return wolverine_.clearing(senses, in.wall_behind);
    case 0x1DE: return wolverine_.post_dodge(senses);
    case 0x1D2: out.face_target = true; return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);
    case 0x1E2:
        out.face_target = true;
        if (wolverine_.since_attack_seen < 0.1f && state.number("reject_time", -1.0f) >= 0.0f) return code::kDodge;
        return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);
    case 0x1E0: return std::nullopt;  // the mission script takes over
    case 0x18F: return std::nullopt;  // follow_path: world/script_actors flies him
    case 0xD0:  // 0x701740. Nothing in the program answers `threat`: 1_hit_combo is out of reach
        if (!in.on_path) return code::kSuccess;
        if (bowls_over(senses, p.number("rhino_collide_radius", 2.0f)))
            out.bowled = bowl_over(senses, p.number("collide_knockback_force", 30.0f), p.number("collide_knockback_damage", 10.0f));
        return std::nullopt;
    case 0x86: {  // 0x7231F0 -> 0x70C860: every 4 s, at a hero from 10 to 40 m ahead of him
        if (!in.on_path || in.path_leaps) stack_.back().time = 0.0f;  // the leap (0x85) is another state
        if (senses.state_time <= 4.0f || !in.target_alive || !in.line_of_sight || !in.on_path || in.path_leaps) return std::nullopt;
        Vec3 way{};
        for (std::size_t i = 0; i < 3; ++i) way[i] = in.target[i] - (in.position[i] + 10.0f * in.forward[i]);
        const float ahead = way[0] * in.forward[0] + way[1] * in.forward[1] + way[2] * in.forward[2];
        const float gap = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
        return ahead > 0.0f && gap <= 30.0f ? std::optional<int>(code::kRanged) : std::nullopt;
    }
    case 0xB9: {  // 0x6B2890, 0x6AA790. NATIVE: a pose that ends early lets the rest go
        const bool lets_go = std::any_of(pose_signals_.begin(), pose_signals_.end(), [](const auto& s) {
            return s.hash == retail_hash("ATTACK") || s.hash == retail_hash("ANIM_ACTION"); });
        if (throw_plan_.throws.empty()) return code::kSuccess;
        if (lets_go || (!pose_ && thrown_ < throw_plan_.count))
            do {
                for (const auto& data : throw_plan_.throws) out.throws.push_back({data, thrown_++, state.integer("snap_prop_to_actor", 1) != 0});
            } while (!pose_ && thrown_ < throw_plan_.count);
        return pose_ ? std::nullopt : std::optional<int>(code::kSuccess);
    }
    case 0x18E: {
        const int value = signal_code(state, in.raised);
        return value ? std::optional<int>(value) : std::nullopt;
    }
    // laser_sweep (activate 0x717940): beetle_smart_sweep_attack runs as a
    // layer until sweep_max sweeps are done (0x6F6590).
    case 0x28: case 0x29: {
        const auto* layer = p.graph(retail_hash("beetle_smart_sweep_attack"));
        if (!layer || !layer->find(layer->initial) || stack_.size() >= 4) return code::kSuccess;
        beetle_.sweeps = 0;
        beetle_.sweep_max = state.integer("sweep_max", 0);
        if (beetle_.sweep_max <= 0) beetle_.sweep_max = 4;  // 0x9389F8
        stack_.push_back(Layer{layer, layer->find(layer->initial), layer->initial, 0.0f});
        enter_graph_state(*stack_.back().state, senses, in, rand, out);
        return std::nullopt;
    }
    case 0x25: return returned_ ? std::optional<int>(code::kFailure) : beetle_.sweep_check(senses);
    case 0x115: case 0x1DF: case 0x4D: case 0xEA: {  // 0x4726F0 -> 0x471610: the chain by name
        const auto name = state.hash("combo_to_use");
        for (std::size_t i = 0; i < p.chains.size(); ++i)
            if (p.chains[i].name_hash == name) {
                combat_.chain = i;
                return code::kSuccess;
            }
        return code::kFailure;
    }
    case 0x111: case 0x1DA: case 0x1DB: {
        if (!combat_.chain || !in.target_alive) return code::kFailure;
        auto chain = p.chains[*combat_.chain];
        if (default_window(chain)) widen_boss_window(chain, p.table);
        out.face_target = true;
        const float d = flat(in.position, in.target);
        if (d <= chain.max_attack_distance && in.line_of_sight) return code::kSuccess;
        if (senses.state_time > state.number("timeout_with_failure", kMoveTimeout)) return code::kFailure;
        // 0x71A050 runs at the inode's +0x50, 8 m/s after an attack was chosen.
        walk_ = Walk{in.target, state.type == 0x111 ? p.params.move_to_attack_speed.value_or(4.0f) : 8.0f, chain.min_attack_distance};
        return std::nullopt;
    }
    case 0x23:  // 0x7169E0: the blade's three blows, flying at him
        if (hover_ && in.target_alive) {
            const Vec3 to{in.target[0], std::max(in.target[1], BeetleInode::kCenter[1] - 19.0f), in.target[2]};
            const float gap = dist(to, in.position);
            hover_ = Walk{to, gap > 0.25f ? root_ramp(gap, 15.0f, 15.0f, 0.5f, 5.0f) : 0.0f, 0.72f};
        }
        [[fallthrough]];
    // 0x68 (0x70A6F0) also slides him to 0.75 m short of Spider-Man through
    // the clip's own parameters 27 and 30; here he stays where 0x79 left him.
    case 0x68: case 0x10E: case 0x1CF: case 0xD8: case 0xE6: case 0x19B: case 0x181: {
        if (!combat_.chain) return code::kFailure;
        if (state.type == 0x1CF && !in.target_reacting) return code::kFailure;  // 0x6F9297
        if (state_ != BrainState::kAttackTarget) {
            if (lead_out_) rest();
            state_ = BrainState::kAttackTarget;
            out.entered = state_;
            start_chain(*combat_.chain);
        }
        const bool over = run_attack(in, out);
        // 0x6BFFA0: the kick at the end of his zip flies on at the zip's 30 m/s,
        // falling 0.5 m/s, while its class is the flight's (0x210); the kick
        // that lands (webzip_Kick_Succeed_state, 0x20D) stops him.
        if (state.type == 0x19B) {
            const auto* pose = als_.base().current_state();
            if (!over && kick_way_ && move_ && pose && pose->base_layer_field_54 == 0x210) {
                constexpr float kSpeed = 30.0f, kFall = 0.5f;
                const Vec3 way = *kick_way_;
                const Vec3 step{way[0] * kSpeed, way[1] * kSpeed - kFall, way[2] * kSpeed};
                hover_ = Walk{{in.position[0] + step[0], in.position[1] + step[1], in.position[2] + step[2]},
                              std::hypot(step[0], step[1], step[2]), 0.1f};
                out.heading = Vec3{way[0], 0.0f, way[2]};
            } else {
                kick_way_.reset();
                hover_.reset();
            }
        }
        // 0x477420: on his flight he turns to his target only with
        // `allow_facing` (0x68FC00 writes the flight_layer's +0x5A).
        if (in.path_flies) out.face_target = state.integer("allow_facing", 0) != 0;
        if (!over) return std::nullopt;
        finish_attack(in, tokens, out);
        combat_.recovery = 0.0f;  // the graph's idle has its own clocks
        since_attack_ = 0.0f;
        return code::kSuccess;
    }
    case 0xBD: {  // 0x6C9540
        object_throw::SelectInput want;
        want.self = in.position;
        want.target = in.target;
        want.min_distance = state.number("min_dist", 0.0f);
        want.max_distance = state.number("max_dist", 30.0f);
        want.clear = in.prop_clear;
        want.standable = in.prop_standable;
        lift_.stop();
        prop_ = in.target_alive && in.props ? object_throw::select(*in.props, want) : std::nullopt;
        return prop_ ? code::kSuccess : code::kFailure;
    }
    case 0xBA: {  // 0x6C0770
        const float d = prop_ ? flat(prop_->stand, in.position) : 0.0f;
        if (!prop_ || senses.state_time > state.number("time_out", object_throw::kApproachTime)) return drop_prop();
        if (d <= state.number("approach_radius", object_throw::kApproachRadius)) return code::kSuccess;
        walk_ = Walk{prop_->stand, object_throw::approach_speed(d), 0.5f};
        return std::nullopt;
    }
    case 0xBB: return prop_ ? code::kSuccess : code::kFailure;  // 0x6CF9B0
    case 0x142: {  // 0x463130
        if (!lift_.running()) return drop_prop();
        out.face_target = lift_.phase != object_throw::Lift::Phase::kPrepare;  // 0x485BA0
        // 0x485DBF: every frame of the throw, up to its release, tells the target's
        // combat_inode (vt+0x5C, 0x441F10), which keeps the sense on (0x6972E0).
        out.warns_target = in.target_alive && lift_.phase == object_throw::Lift::Phase::kHeld;
        if (!out.face_target)
            out.heading = Vec3{prop_->object[0] - in.position[0], 0.0f, prop_->object[2] - in.position[2]};
        const bool action = std::any_of(pose_signals_.begin(), pose_signals_.end(),
                                        [](const auto& s) { return s.hash == retail_hash("ANIM_ACTION"); });
        if (lift_.step(action, !pose_) && lift_.phase == object_throw::Lift::Phase::kHeld &&
            !play_pose(retail_hash("Throw_Prop"))) return drop_prop();
        if (lift_.phase != object_throw::Lift::Phase::kOver) return std::nullopt;
        prop_.reset();
        lift_.stop();
        return code::kSuccess;
    }
    case 0x1A2: case 0x1A3: case 0x51: case 0x19C: case 0x19D: case 0x19F: return zip_frame(in, state, senses, out);
    case 0x38: {  // 0x6E5AA0, 0x720C40
        out.face_target = true;
        if (!in.target_alive) return code::kFailure;
        if (carnage_.mark[0] - in.health_ratio >= carnage_.trigger[0]) return code::kRetaliate1;
        const auto choice = arena_.choose({in.position[0], in.position[1] + in.root, in.position[2]},
                                          {in.target[0], in.target[1] + in.target_root, in.target[2]});
        return choice ? arena_goes(*choice, in) : std::nullopt;
    }
    case 0x43: {  // 0x6E5370, 0x706AB0. INFERENCE: a walk that has not got away from the spot has given up
        const Vec3 at{in.position[0], in.position[1] + in.root, in.position[2]};
        const bool stuck = std::hypot(senses.velocity[0], senses.velocity[2]) < 0.3f && senses.state_time > 1.0f;
        if (const int answer = arena_.leg_check(at, senses.state_time, stuck)) return arena_goes({answer, arena_.waypoint}, in);
        BossOrder o;
        o.go = arena_.waypoint;
        o.speed = 5.0f;
        o.arrival = 0.15f;
        obey(o, out);
        return std::nullopt;
    }
    case 0x4E: return arena_.heals <= arena_.heals_most && in.health_ratio < 1.0f ? 5 : code::kSuccess;  // 0x706FB0
    case 0x14A: case 0xCD: case 0xCE: case 0x52: case 0x3A: case 0x42: case 0x44: case 0x50: case 0x1A0:
    case 0x7D: case 0x7F: case 0x79: case 0x7A: case 0x6F: case 0x74: {
        if (state.type == 0x6F && electro_.sign < 0) return code::kFailure;  // 0x70AA10
        if ((state.type == 0x7D || state.type == 0x7F || state.type == 0x79) && !electro_.charge) return code::kFailure;  // 0x6E7E90
        const auto* layer = p.graph(state.type == 0x3A ? retail_hash("carnage_circle_attack")
                                  : state.type == 0x50 ? retail_hash("carnage_safe_heal")
                                  : state.type == 0x79 || state.type == 0x7A || state.type == 0x6F ? retail_hash("electro_goto_point")
                                  : state.type == 0x74 ? retail_hash("electro_light_pole_attack")
                                  : state.type == 0x1A0 ? retail_hash("ai_std_webzip") : state.hash("layer_to_launch"));
        if (state.type == 0x3A) arena_.circle_start({in.position[0], in.position[1] + in.root, in.position[2]}, in.health_ratio);
        if (state.type == 0x42 || state.type == 0x44) {  // 0x706570
            arena_.done = false;
            arena_.done_radius = state.number("radius_done", 3.0f);
        }
        if (state.type == 0x50) {  // 0x706D10
            arena_.heals = 0;
            arena_.heals_most = state.integer("max_attempt", 1);
        }
        if (layer && graph_supported(*layer) && stack_.size() < 4) {
            if (layer->name == retail_hash("BEETLE_BOMBER")) {
                beetle_.charges = 0;
                beetle_.charge_max = 1000000;
                beetle_.run_time = 0.0f;
                beetle_.run_limit = state.number("timeout_with_success", 0.0f);
            }
            stack_.push_back(Layer{layer, layer->find(layer->initial), layer->initial, 0.0f});
            enter_graph_state(*stack_.back().state, senses, in, rand, out);
            return std::nullopt;
        }
        return code::kSuccess;
    }
    default:
        // Not ported: the healing. It ends at
        // once, so the graph goes on to its next decision.
        return code::kSuccess;
    }
}

std::optional<int> EnemyBrain::arena_goes(const CarnageArena::Choice& choice, const BrainInput& in) noexcept {
    if (choice.code == 5 && stack_.back().state->type == 0x38) arena_.goal = choice.to;
    // From the origin of a body to its feet, and never under V12's floor.
    if (choice.code == code::kJump || choice.code == 0xC)
        arena_to_ = {choice.to[0], std::max(choice.to[1] - in.root, -100.0f), choice.to[2]};
    return choice.code;
}

std::optional<int> EnemyBrain::arena_frame(const BrainInput& in, const BossSenses& senses) {
    const Vec3 at{in.position[0], in.position[1] + in.root, in.position[2]};
    const Vec3 hero{in.target[0], in.target[1] + in.target_root, in.target[2]};
    for (std::size_t i = 0; i + 1 < stack_.size(); ++i) {
        const auto& state = *stack_[i].state;
        const float time = stack_[i].time;
        int answer = 0;
        if (state.type == 0x3A && stack_.size() == i + 2 && stack_[i + 1].state->type == 0x38) {  // only while he waits
            if (in.target_alive) arena_.follow(hero);
            arena_.circling = time;
            answer = arena_.circle_over(in.health_ratio, state.integer("num_sequence_max", 0), state.number("safe_timeout", -1.0f),
                                        state.number("hp_lost_max", 100000.0f));
        } else if (state.type == 0x44 || state.type == 0x42) {  // 0x6E5290, 0x6E5190
            if (state.type == 0x44 && in.target_alive) arena_.goal = hero;
            const float limit = state.number("safe_timeout", -1.0f);
            arena_.done = arena_.done || (limit >= 0.0f && time > limit) || dist(at, arena_.goal) < arena_.done_radius;
        }
        if ((state.type == 0x7D || state.type == 0x7F) && electro_.returns_to_hero(senses)) answer = code::kSuccess;  // 0x6E7CD0
        if (state.type == 0x74) {  // 0x722450
            if (electro_.wants_sign()) answer = code::kRecharge;
            else if ((electro_.teleports > 5 && pose_ != retail_hash("Light_Pole_Teleport_Exit")) ||
                     time > state.number("timeout_with_success", 1.0e9f)) answer = code::kSuccess;
        }
        if (!answer && (state.type == 0x44 || state.type == 0x1A0) && time > state.number("timeout_with_failure", 1.0e9f))
            answer = code::kFailure;  // 0x6BD600
        if (!answer) continue;
        stack_.resize(i + 1);
        return answer;
    }
    return std::nullopt;
}

bool EnemyBrain::holds_path() const noexcept {
    if (stack_.size() != 1) return false;
    const auto type = stack_.back().state->type;
    return type == 0x110 || type == 0x115 || type == 0x10E || type == 0xB9 || type == 0x14F;
}

bool EnemyBrain::runs_node(const format::PathGraph::Node& node, unsigned visit) {
    if (stack_.size() != 1) return false;
    if (node_visit_ != visit) {
        const auto* state = stack_.front().graph->find(node.state);
        if (!state || state->type != 0xB9) return false;
        node_visit_ = visit;
        node_state_ = node.state;
    }
    return node_state_ != 0 || stack_.back().state->type == 0xB9;
}

int EnemyBrain::drop_prop() noexcept {  // 0x475400
    prop_.reset();
    lift_.stop();
    return code::kFailure;
}

bool EnemyBrain::drop_bombs(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand, BrainOutput& out) {
    if (state_ == BrainState::kAttackTarget) {
        if (!run_attack(in, out)) return true;
        finish_attack(in, tokens, out);
        combat_.recovery = 0.0f;
        lead_out_ = false;  // the flight's own clips go on
        beetle_.bomb_again(rand);
        return false;
    }
    if (!beetle_.bombs || !in.target_alive) return false;
    beetle_.bomb_wait -= in.dt;
    if (beetle_.bomb_wait > 0.0f) return false;
    const auto name = retail_hash(beetle_.drops_mine(rand) ? "drop_Grenade_prox" : "drop_Grenade_smoke");
    beetle_.bomb_again(rand);
    for (std::size_t i = 0; i < profile_->chains.size(); ++i)
        if (profile_->chains[i].name_hash == name) {
            state_ = BrainState::kAttackTarget;
            out.entered = state_;
            start_chain(i);
            return true;
        }
    return false;
}

bool EnemyBrain::sweeping() const noexcept {
    if (stack_.size() < 2) return false;
    const auto type = stack_[stack_.size() - 2].state->type;
    return type == 0x28 || type == 0x29;
}

std::optional<std::uint32_t> EnemyBrain::avoids_blow(const combo::ComboMove& move, RetailRand& rand) {
    if (profile_->ai_name == retail_hash("wolverine") && wolverine_.mode == 4)
        return 0u;  // 0x72CD6F: nothing reaches him while he dodges, and no other pose is asked for
    if (is_beetle_)
        return BeetleInode::dodges(move.category_hash, move.results_field_8, target_distance_) ? std::optional(retail_hash("dodge_car")) : std::nullopt;
    if (is_electro_) return electro_.dodges(move.results_field_8) ? std::optional(retail_hash("dodge_car")) : std::nullopt;
    if (profile_->ai_name == retail_hash("wolverine"))
        return wolverine_.blocks(move.category_hash, move.move_class);
    if (profile_->ai_name == retail_hash("carnage")) return carnage_.dodges(move.category_hash, move.move_class, rand);
    // 0x6E36F0, the combat_inode of S04's first phase (state 0xD2): he shuts out every blow.
    if (!stack_.empty() && stack_.front().graph->name == retail_hash("rhino_phase1")) return move.results_field_c;
    if (stack_.empty() || (stack_.front().graph->name != retail_hash("silver_sable_s10") &&
                           stack_.front().graph->name != retail_hash("silver_sable_v09"))) return std::nullopt;
    const auto way = sable_.blow(move.category_hash, move.results_field_8, rand);
    if (sable_.filled) raises_.push_back("SABLE_BLOCKS");         // 0x711787
    if (sable_.countered) raises_.push_back("SABLE_RETALIATES");  // 0x711834
    return way;
}

std::optional<ShockerInode::Answer> EnemyBrain::answers_blow(const combo::ComboMove& move, bool whole, bool reacts, RetailRand& rand) {
    if (stack_.empty() || stack_.front().graph->name != retail_hash("shocker")) return std::nullopt;
    if (move.move_class >= 4 && move.move_class <= 6) since_attack_ = 0.0f;  // 0x71EA03
    return shocker_.answer(move.move_class, whole, reacts, rand);
}

bool EnemyBrain::shrugs_off(const combo::ComboMove& move) const {
    if (is_beetle_)  // 0x72704E, 0x7271BE
        return move.category_hash == retail_hash("Fd_Feed") ||
               (!BeetleInode::grabbed(move.results_field_8, target_distance_) && carnage_.mark[0] - carnage_.own_health >= carnage_.trigger[0]);
    if (!stack_.empty() && stack_.front().graph->name == retail_hash("silver_sable_s10")) return sable_.answering;
    return profile_->ai_name == retail_hash("carnage") && carnage_.shrugs_off(move.category_hash);
}

std::optional<std::uint32_t> EnemyBrain::falls_to_blow(const combo::ComboMove& move, RetailRand& rand) {
    if (profile_->ai_name == retail_hash("carnage"))
        return carnage_.floored_by(move.category_hash, move.results_field_8) ? std::optional(retail_hash("wounded_physics")) : std::nullopt;
    if (is_electro_) return electro_.falls(move.category_hash, move.results_field_8) ? std::optional(retail_hash("Big_Hit")) : std::nullopt;
    if (is_beetle_)
        return !BeetleInode::grabbed(move.results_field_8, target_distance_) && beetle_.falls(move.category_hash) ? std::optional(retail_hash("Big_Hit")) : std::nullopt;
    if (!stack_.empty() && stack_.front().graph->name == retail_hash("silver_sable_v09") && plaza_.falls(move.category_hash))
        return retail_hash("wounded_physics");  // 0x7119CC
    if (!stack_.empty() && (stack_.front().graph->name == retail_hash("silver_sable_s10") ||
                            stack_.front().graph->name == retail_hash("silver_sable_v09")) && jump_.active()) {  // 0x6F0320
        const float pick = static_cast<float>(rand.next()) * 3.05185094e-05f;
        return retail_hash(pick < 0.334f ? "AirHit1_Category" : pick < 0.667f ? "AirHit2_Category" : "AirHit3_Category");
    }
    if (profile_->ai_name == retail_hash("wolverine")) {
        wolverine_.opens(move.category_hash, move.move_class);
        return wolverine_.thrown_by(move.category_hash, move.move_class) ? std::optional(retail_hash("Wounded_Physics")) : std::nullopt;
    }
    if (stack_.empty() || !venom_.floored_by(move.category_hash)) return std::nullopt;
    venom_.retaliates = true;               // 0x728A12
    return retail_hash("KnockDownSmall");   // 0x728AD5, forced
}

void EnemyBrain::step_graph(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand, BrainOutput& out) {
    BossSenses s;
    s.dt = in.dt;
    s.self = position_ = in.position;
    s.forward = in.forward;
    s.target = in.target;
    s.target_velocity = in.target_velocity;
    s.target_alive = in.target_alive;
    s.target_visible = in.line_of_sight;
    s.target_reacting = in.target_reacting;
    s.target_climbing = in.target_climbing;
    s.target_swinging = in.target_swinging;
    s.target_forward = in.target_forward;
    s.target_ground = in.target_ground;
    s.target_airborne = in.target_airborne;
    s.target_running = in.target_running;
    s.target_attacks = in.target_attacks;
    s.target_avoid = in.target_avoid;
    s.target_attack_class = in.target_attack_class;
    s.target_blow = in.target_blow;
    s.wall_ahead = in.wall_ahead;
    s.tank = in.tank;
    s.tank_in_reach = in.tank_in_reach;
    s.in_cement = in.in_cement;
    s.do_not_punch = in.do_not_punch;
    s.interaction_over = in.interaction_over;
    s.car_distance = in.car_distance;
    s.health_ratio = in.health_ratio;
    s.ridden = in.ridden;
    since_attack_ += in.dt;
    shocker_.tick(s);
    if (rhino_.tick(s)) out.window = rhino_.window;
    wolverine_.healing = !stack_.empty() && stack_.back().state->type == 0x1D5 && heal_.active();
    if (in.tables) wolverine_.tables = *in.tables;
    if (!wolverine_.tables.empty()) {
        wolverine_.table_min = profile_->number("jump_on_table_dist_min", 5.0f);
        wolverine_.table_max = profile_->number("jump_on_table_dist_max", 9.0f);
        wolverine_.look_for_table(root_of(in), target_root_of(in), in.target_forward, in.target_alive);
    }
    wolverine_.tick(s);
    carnage_.tick(s, rand);
    venom_.sable = in.sable;
    venom_.tick(s);
    if (in.roof) venom_.roof.tick(*in.roof, in.position, in.dt);
    goblin_.tick(s);
    sable_.tick(s);
    if (in.target_alive && sable_.telegraphs(in.dt)) out.sense = SableInode::kTelegraphSense;
    s.altitude = in.altitude;
    electro_.charge = in.charge.has_value();
    if (in.charge) electro_.ally = in.charge;
    electro_.hero = in.hero;
    if (in.posts) electro_.posts = *in.posts;
    if (in.signs) electro_.signs = *in.signs;
    electro_.tick(s);
    beetle_.footing = std::min(1.0f, beetle_.footing + in.dt / 12.0f);  // 0x726E90
    target_distance_ = s.target_distance();
    if (stream_charged_) stream_left_ -= in.dt;
    beetle_.run_time += in.dt;
    beetle_.thrown_tick(in.thrown, in.position, in.dt);
    plaza_.tick(s, beetle_.thrown_kind);
    beetle_.at_thrown = stack_.back().graph->name == retail_hash("beetle_v10_shoot_thrown_entity") && beetle_.thrown_kind != 0;
    if (in.dt > 0.0f && speed_known_)
        for (std::size_t i = 0; i < 3; ++i) speed_[i] = (in.position[i] - last_position_[i]) / in.dt;
    last_position_ = in.position;
    speed_known_ = true;
    s.velocity = speed_;
    if (stack_.front().graph->name == retail_hash("beetle_v10_phase_5")) beetle_.corner_tick(s, rand);

    if (state_ != BrainState::kAttackTarget && lead_out_) {
        advance_machine(in, out);
        pose_signals_ = std::exchange(out.signals, {});
        const auto* c = clip();
        const auto* now = als_.base().current_state();
        // A jump's clips hold until the machine's own rules leave them.
        if (pose_ && (!c || (!jump_.active() && !zipping() && attack_time() >= c->duration) || !now || now->category != pose_)) {
            pose_ = 0;
            rest();
        } else if (lead_out_ && !jump_.active() && !zipping() && (!c || attack_time() >= c->duration + 0.5f)) {
            rest();
        }
    }

    if (node_state_ && stack_.back().state->type == 0xD0)  // the action of the node he has reached
        if (const auto* state = stack_.back().graph->find(std::exchange(node_state_, 0u))) {
            stack_.back() = Layer{stack_.back().graph, state, stack_.back().state->name, 0.0f};
            graph_fresh_ = true;
        }
    out.raises.insert(out.raises.end(), raises_.begin(), raises_.end());
    raises_.clear();
    if (std::exchange(graph_fresh_, false)) enter_graph_state(*stack_.back().state, s, in, rand, out);
    for (auto& layer : stack_) layer.time += in.dt;
    const auto cut = arena_frame(in, s);
    if (cut && is_electro_ && state_ == BrainState::kAttackTarget) finish_attack(in, tokens, out);
    if (!in.airborne) air_->gravity = 1.0f;
    // A few transitions can follow each other in one frame (idle, prepare,
    // attack); the bound only stops a graph this port cannot finish.
    for (int hop = 0; hop < 8; ++hop) {
        s.state_time = state_age_ = stack_.back().time;
        const auto depth = stack_.size();
        auto answer = cut && hop == 0 ? cut : graph_frame(in, s, tokens, rand, out);
        // 0x6BD600: a state come back to from an interrupt state (its +4 is 2)
        // takes its transition for that, if it has one.
        const bool back = std::exchange(returned_, false);
        if (!answer && back && stack_.size() == depth && next_state(*stack_.back().state, code::kInterrupt).kind != Next::Kind::kNone)
            answer = code::kInterrupt;
        if (!answer) {
            if (stack_.size() > depth) continue;
            break;
        }
        auto next = next_state(*stack_.back().state, *answer);
        while (next.kind == Next::Kind::kExitLayer && stack_.size() > 1) {
            answer = exit_code(*stack_.back().state, *answer);
            if (stack_.back().graph->name == retail_hash("rhino_retaliate")) rhino_.opening = 10.0f;  // 0x6E29E9
            stack_.pop_back();
            next = next_state(*stack_.back().state, *answer);
        }
        if (next.kind == Next::Kind::kNone || next.kind == Next::Kind::kExitLayer) break;
        auto& layer = stack_.back();
        const auto to = next.kind == Next::Kind::kPrevious ? layer.previous : next.state;
        const auto* state = layer.graph->find(to);
        if (!state) break;
        layer.previous = layer.state->name;
        layer.state = state;
        layer.time = 0.0f;
        s.state_time = 0.0f;
        enter_graph_state(*state, s, in, rand, out);
        if (jump_.active()) break;  // its machine starts with the next frame
        if (in.roof && at_copter_ != out.at_copter) break;  // another target from the next frame on
        // Carnage's idles look first at the blow his combat_inode saw, and that
        // one ticks once more with the idle's can_dodge_timer before they do.
        // The circle's own frame puts its centre on the hero before he chooses.
        if (state->type == 0x38 || (state->type >= 0x3B && state->type <= 0x3D)) break;
    }
    electro_.at_ally = is_electro_ && std::any_of(stack_.begin(), stack_.end(), [](const auto& layer) {
        return layer.state->type == 0x7D || layer.state->type == 0x7F; });
    venom_.at_food = venom_.s11 && stack_.back().graph->name == retail_hash("venom_ped_feed");
    // His script Feed_Loop: 0.4 of a hit point a thirtieth of a second, ten in
    // all, and what is left of them when the move ends (0x456FC0, 0x448065).
    if (venom_.s11) {
        const bool loops = out.started && venom_.at_food &&
            (profile_->table.moves[*out.started].category_hash == retail_hash("Feed_Loop") ||
             profile_->table.moves[*out.started].category_hash == retail_hash("Feed_Loop_Hack"));
        if (out.started || state_ != BrainState::kAttackTarget) out.heal += std::exchange(venom_.feed_left, loops ? 10.0f : 0.0f);
        const float sip = std::min(venom_.feed_left, 12.0f * in.dt);
        venom_.feed_left -= sip;
        out.heal += sip;
    }
    if (sweeping()) {
        // 0x717FC0: he drifts to the pit's middle at his own height, 5 m/s from
        // 5 m on. Callbacks 0x717820 / 0x7178B0: the clip's window lights the beam.
        const float x = BeetleInode::kCenter[0] - in.position[0], z = BeetleInode::kCenter[2] - in.position[2];
        hover_ = Walk{{BeetleInode::kCenter[0], in.position[1], BeetleInode::kCenter[2]}, std::min(5.0f, std::sqrt(x * x + z * z)), 0.2f};
        for (const auto& signal : out.signals) {
            if (signal.hash == retail_hash("ATTACK_BEGIN")) sweep_beam_ = true;
            if (signal.hash == retail_hash("ATTACK_END")) sweep_beam_ = false;
        }
    } else {
        sweep_beam_ = false;
    }
    out.sweep_beam = sweep_beam_;
    if (hover_) {
        out.face_target = !out.heading && (out.face_target || in.target_alive);
        fly_to_goal(in, out);
    } else if (state_ != BrainState::kAttackTarget && !jump_.active()) {
        walk_to_goal(in, out);
    }
}

}  // namespace openusm::world::ai
