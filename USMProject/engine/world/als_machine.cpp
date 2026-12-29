#include "world/als_machine.h"

#include <algorithm>
#include <cstring>

#include "core/retail_string_hash.h"

namespace openusm::world::als {
namespace {

// ---------------------------------------------------------------------------
// Mash cursor. read_from_buffer (PC 0x4208F0): align != 0 rounds the cursor
// up (0x41F7C0); align == 0 skips 0xA1 packer fill and rounds down to 4
// (0x41F780). Every ALS read uses align 4 or align 0.
// ---------------------------------------------------------------------------
constexpr std::uint32_t kMaxElements = 1000000;

struct Cursor {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
    bool failed = false;
    Error error = Error::Ok;

    void fail(Error e) {
        if (!failed) { failed = true; error = e; }
    }
    std::uint32_t u32(std::size_t at) {
        if (at > size || size - at < 4) { fail(Error::OffsetOutOfRange); return 0; }
        std::uint32_t v;
        std::memcpy(&v, data + at, 4);
        return v;
    }
    float f32(std::size_t at) {
        const auto bits = u32(at);
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    std::size_t read(std::size_t bytes, std::size_t align) {
        if (failed) return 0;
        if (align != 0) {
            pos = (pos + align - 1) / align * align;
        } else {
            while (pos < size && data[pos] == 0xA1) ++pos;
            pos -= pos % 4;
        }
        if (pos > size || size - pos < bytes) { fail(Error::TruncatedInput); return 0; }
        const auto at = pos;
        pos += bytes;
        return at;
    }
    // mVector<T>::custom_unmash: {field_0, m_size, m_data token, field_C,
    // flags}. A non-null token reads the 4*n pointer array, then n elements.
    template <class F>
    void vec(std::size_t at, F&& element) {
        const auto n = u32(at + 4);
        const auto token = u32(at + 8);
        if (failed || token == 0) return;
        if (n > kMaxElements) { fail(Error::ValidationFailed); return; }
        read(4u * n, 4);
        for (std::uint32_t i = 0; i < n && !failed; ++i) element();
    }
    // mVectorBasic<int> (inline elements, PC 0x4AC7C1).
    std::vector<std::int32_t> ints(std::size_t at) {
        std::vector<std::int32_t> out;
        const auto n = u32(at + 4);
        if (failed || u32(at + 8) == 0) return out;
        if (n > kMaxElements) { fail(Error::ValidationFailed); return out; }
        const auto base = read(4u * n, 4);
        for (std::uint32_t i = 0; i < n && !failed; ++i)
            out.push_back(static_cast<std::int32_t>(u32(base + 4u * i)));
        return out;
    }
};

std::size_t mash_size(std::uint32_t class_id) {
    switch (class_id) {
    case kLayerStateMachineShared: return 0x48;
    case kStateMachineShared: return 0x40;
    case kBaseLayerScriptedState: return 0x58;
    case kScriptedCategory: return 0x7C;
    case kScriptedState: return 0x54;
    case kScriptedTransGroup: return 0x40;
    // meta anims (vtbl+0x38)
    case 0x95: return 0x30;
    case 0x96: return 0x38;
    case 0x1E5: return 0x60;
    case 0x1E6: return 0x48;
    case 0x1E7: return 0x30;
    case 0x1E8: return 0x70;
    case 0x1E9: return 0x40;
    default: return 0;
    }
}

// unmash_class of a mash_virtual_base: read(sizeof(static T), 0), then
// advance(get_mash_sizeof() - sizeof(T)).
std::size_t virtual_object(Cursor& c, std::size_t static_size, std::uint32_t& class_id) {
    const auto at = c.read(static_size, 0);
    if (c.failed) return 0;
    class_id = c.u32(at);
    const auto full = mash_size(class_id);
    if (full < static_size) { c.fail(Error::UnknownClassId); return 0; }
    c.read(full - static_size, 1);
    return at;
}

// ai::param_block (0xC): +4 token -> param_list 0x18 (PC 0x6D56B0, 0x6DC500).
std::vector<Param> param_block(Cursor& c, std::size_t block) {
    std::vector<Param> out;
    if (c.u32(block + 4) == 0) return out;
    const auto list = c.read(0x18, 4);
    c.vec(list, [&] {
        const auto e = c.read(0xC, 4);
        Param p;
        p.value_bits = c.u32(e);
        p.type = c.u32(e + 4);
        p.name = c.u32(e + 8);
        const std::size_t tail = p.type == 3 ? 0x20 : p.type == 4 ? 0xC : p.type == 5 ? 8 : 0;
        if (tail) {
            const auto t = c.read(tail, 4);
            if (!c.failed) p.tail.assign(c.data + t, c.data + t + tail);
        }
        out.push_back(std::move(p));
    });
    return out;
}

std::vector<AlterCondition> alter_conditions(Cursor& c, std::size_t vec) {
    std::vector<AlterCondition> out;
    c.vec(vec, [&] {
        const auto e = c.read(0xC, 4);
        out.push_back({c.u32(e), c.u32(e + 4), c.u32(e + 8)});
    });
    return out;
}

RuleAction rule_action(Cursor& c, std::size_t at) {
    RuleAction a;
    a.action = c.u32(at);
    a.dest = c.u32(at + 8);
    if (c.u32(at + 4) != 0) {  // destination_states token (PC 0x4AC2C6)
        a.has_destinations = true;
        const auto v = c.read(0x14, 4);
        c.vec(v, [&] {
            const auto e = c.read(8, 4);
            a.destinations.push_back({c.u32(e), c.f32(e + 4)});
        });
    }
    return a;
}

// basic_rule_data::unmash (PC 0x4AC2A0).
Rule basic_rule(Cursor& c, std::size_t at) {
    Rule r;
    c.vec(at, [&] {
        const auto e = c.read(0xC, 4);
        r.filters.push_back({c.u32(e), c.f32(e + 4), c.f32(e + 8)});
    });
    r.action = rule_action(c, at + 0x14);
    if (c.u32(at + 0x20) != 0) {
        PostActionRuleSet set;
        const auto s = c.read(0x28, 4);
        c.vec(s, [&] {
            const auto e = c.read(8, 4);
            set.kills.push_back({c.u32(e), c.u32(e + 4)});
        });
        c.vec(s + 0x14, [&] {
            const auto e = c.read(0x1C, 4);
            PostLayerAlter alter;
            alter.word0 = c.u32(e);
            alter.conditions = alter_conditions(c, e + 4);
            alter.hash = c.u32(e + 0x18);
            set.alters.push_back(std::move(alter));
        });
        r.post = std::move(set);
    }
    return r;
}

std::vector<Rule> implicit_rules(Cursor& c, std::size_t vec) {  // 0x4B1E40
    std::vector<Rule> out;
    c.vec(vec, [&] { out.push_back(basic_rule(c, c.read(0x24, 4))); });
    return out;
}

std::vector<Rule> explicit_rules(Cursor& c, std::size_t vec) {  // 0x4B1EB0
    std::vector<Rule> out;
    c.vec(vec, [&] {
        const auto e = c.read(0x28, 4);
        auto r = basic_rule(c, e);
        r.signal = c.u32(e + 0x24);
        out.push_back(std::move(r));
    });
    return out;
}

std::vector<Rule> incoming_rules(Cursor& c, std::size_t vec) {  // 0x4B1F30
    std::vector<Rule> out;
    c.vec(vec, [&] {
        const auto e = c.read(0x2C, 4);
        auto r = basic_rule(c, e);
        r.source = c.u32(e + 0x24);
        r.source_is_category = static_cast<std::uint8_t>(c.u32(e + 0x28) & 0xFF);
        out.push_back(std::move(r));
    });
    return out;
}

std::optional<std::vector<LayerRule>> layer_rules(Cursor& c, std::size_t token) {
    if (c.u32(token) == 0) return std::nullopt;  // PC 0x4AC810
    std::vector<LayerRule> out;
    const auto v = c.read(0x14, 4);
    c.vec(v, [&] {  // 0x4B1D30
        const auto e = c.read(0x18, 4);
        LayerRule r;
        r.word0 = c.u32(e);
        r.word4 = c.u32(e + 4);
        r.action = rule_action(c, e + 8);
        r.word14 = c.u32(e + 0x14);
        out.push_back(std::move(r));
    });
    return out;
}

State state(Cursor& c) {  // mVector<state> 0x4B0C00; scripted_state 0x4AC770
    State s;
    const auto at = virtual_object(c, 0x14, s.class_id);
    if (c.failed) return s;
    if (s.class_id != kScriptedState && s.class_id != kBaseLayerScriptedState) {
        c.fail(Error::UnknownClassId);
        return s;
    }
    s.offset = at;
    s.id = c.u32(at + 4);
    s.category = c.u32(at + 8);
    s.flags = static_cast<std::uint16_t>(c.u32(at + 0xC) & 0xFFFF);
    if (c.u32(at + 0x10) != 0) s.params = param_block(c, c.read(0xC, 4));
    s.anim = c.u32(at + 0x14);
    s.trans_groups = c.ints(at + 0x18);
    s.implicit_rules = implicit_rules(c, at + 0x28);
    s.explicit_rules = explicit_rules(c, at + 0x3C);
    s.layer_rules = layer_rules(c, at + 0x50);
    if (s.class_id == kBaseLayerScriptedState) s.base_layer_field_54 = c.u32(at + 0x54);
    return s;
}

Category category(Cursor& c) {  // 0x4B0C90; scripted_category 0x4AC850
    Category k;
    std::uint32_t id = 0;
    const auto at = virtual_object(c, 0x10, id);
    if (c.failed) return k;
    if (id != kScriptedCategory) { c.fail(Error::UnknownClassId); return k; }
    k.offset = at;
    k.id = c.u32(at + 4);
    k.flags = static_cast<std::uint16_t>(c.u32(at + 8) & 0xFFFF);
    if (c.u32(at + 0xC) != 0) k.params = param_block(c, c.read(0xC, 4));
    k.default_state = c.u32(at + 0x10);
    k.force_default = c.u32(at + 0x14);
    k.force_conditions = alter_conditions(c, at + 0x18);
    k.trans_groups = c.ints(at + 0x2C);
    k.implicit_rules = implicit_rules(c, at + 0x3C);
    k.explicit_rules = explicit_rules(c, at + 0x50);
    k.incoming_rules = incoming_rules(c, at + 0x64);
    k.layer_rules = layer_rules(c, at + 0x78);
    return k;
}

TransGroup trans_group(Cursor& c) {  // 0x4B0D20; scripted_trans_group 0x4AC6D0
    TransGroup g;
    std::uint32_t id = 0;
    const auto at = virtual_object(c, 4, id);
    if (c.failed) return g;
    if (id != kScriptedTransGroup) { c.fail(Error::UnknownClassId); return g; }
    g.offset = at;
    g.trans_groups = c.ints(at + 4);
    g.implicit_rules = implicit_rules(c, at + 0x14);
    g.explicit_rules = explicit_rules(c, at + 0x28);
    g.layer_rules = layer_rules(c, at + 0x3C);
    return g;
}

// state_machine_shared::unmash (PC 0x4AB640 / layer 0x4AB690).
void machine(Cursor& c, std::size_t at, StateMachineData& m) {
    m.offset = at;
    c.vec(at + 4, [&] { m.states.push_back(state(c)); });
    c.vec(at + 0x18, [&] { m.categories.push_back(category(c)); });
    c.vec(at + 0x2C, [&] { m.trans_groups.push_back(trans_group(c)); });
}

MetaAnim meta_anim(Cursor& c) {  // mVector<als_meta_anim_base> 0x4B0DB0
    MetaAnim a;
    const auto at = virtual_object(c, 0x28, a.class_id);
    if (c.failed) return a;
    a.offset = at;
    a.name_hash = c.u32(at + 8);
    const char* text = reinterpret_cast<const char*>(c.data + at + 0xC);
    a.name.assign(text, strnlen(text, 0x1C));
    const auto full = mash_size(a.class_id);
    a.extra.assign(c.data + at + 0x28, c.data + at + full);
    if (a.class_id == 0x1E8 || a.class_id == 0x1E9) {  // 0x4ABFA0 / 0x4ABFD0
        c.vec(at + 0x28, [&] {
            const auto e = c.read(0x10, 4);
            a.items.push_back({c.u32(e), c.u32(e + 4), c.u32(e + 8), c.u32(e + 12)});
        });
    }
    return a;
}

}  // namespace

Result<AlsResource> parse_als(const std::uint8_t* data, std::size_t size) noexcept {
    if (data == nullptr) return Error::ReadFailed;
    try {
        Cursor c{data, size};
        AlsResource r;
        r.payload_size = size;
        c.read(0x1C, 4);  // animation_logic_system_shared, 0x1C (PC 0x4ABAF0)
        c.vec(0, [&] {  // mVector<layer_state_machine_shared> 0x4B0E40
            StateMachineData m;
            std::uint32_t id = 0;
            const auto at = virtual_object(c, 0x48, id);
            if (c.failed) return;
            if (id != kLayerStateMachineShared) { c.fail(Error::UnknownClassId); return; }
            m.layer_field_40 = static_cast<std::int32_t>(c.u32(at + 0x40));
            m.layer_id = static_cast<std::int32_t>(c.u32(at + 0x44));
            machine(c, at, m);
            r.layers.push_back(std::move(m));
        });
        if (c.u32(0x14) != 0) {
            std::uint32_t id = 0;
            const auto at = virtual_object(c, 0x40, id);
            if (!c.failed && id != kStateMachineShared) c.fail(Error::UnknownClassId);
            if (!c.failed) {
                StateMachineData m;
                machine(c, at, m);
                r.base = std::move(m);
            }
        }
        if (c.u32(0x18) != 0) {  // als_meta_anim_table_shared, 0x18
            r.has_meta_table = true;
            const auto table = c.read(0x18, 4);
            c.vec(table, [&] { r.meta_anims.push_back(meta_anim(c)); });
        }
        if (c.failed) return c.error;
        if (c.pos != size) return Error::BadSize;
        return r;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

// ---------------------------------------------------------------------------
// Runtime
// ---------------------------------------------------------------------------
namespace {

// INFERENCE (SOURCE_CODE): the global at 0x959850 is to_hash("anim_start_frame").
constexpr std::uint32_t kAnimStartFrame = retail_hash_bytes("anim_start_frame", 16);

// rule_action::process_action (PC 0x4997D0), VERIFIED jump table.
void process_action(AnimationLogicSystem& als, const RuleAction& a, RequestData& req) {
    switch (a.action) {
    case 0:
        req.occurred = true;
        req.stop = true;
        req.to_category = false;
        req.dest = als.get_dest(a);
        break;
    case 1:
        req.occurred = true;
        req.stop = true;
        req.to_category = true;
        req.dest = als.get_dest(a);
        break;
    case 2:
        req.occurred = false;
        req.stop = true;
        break;
    case 3:
        req.occurred = false;
        req.stop = false;
        req.fall_through = true;
        break;
    case 4:
        req.occurred = false;
        req.stop = false;
        req.fall_through = false;
        break;
    default:
        break;
    }
}

bool occurred_or_stop(const RequestData& r) { return r.occurred || r.stop; }

enum class Kind { Implicit, Explicit };

// scripted_trans_group::check_transition (PC 0x4A0090), VERIFIED: a hit in
// this group's own rules processes its action and still returns false, so
// test_all_trans_groups (PC 0x4A6EA0) visits every group and the last hit
// wins. LAYER rules are not ported.
bool test_all_trans_groups(AnimationLogicSystem& als, StateMachine& m, RequestData& req,
                           const std::vector<std::int32_t>& groups, Kind kind,
                           std::uint32_t signal, int depth);

bool check_group(AnimationLogicSystem& als, StateMachine& m, RequestData& req,
                 const TransGroup& g, Kind kind, std::uint32_t signal, int depth) {
    if (test_all_trans_groups(als, m, req, g.trans_groups, kind, signal, depth + 1)) return true;
    const auto& rules = kind == Kind::Implicit ? g.implicit_rules : g.explicit_rules;
    for (const auto& r : rules) {
        if (kind == Kind::Explicit && r.signal != signal) continue;  // 0x4A0159
        if (!can_transition(r, als, m)) continue;
        process_action(als, r.action, req);
        break;
    }
    return false;
}

bool test_all_trans_groups(AnimationLogicSystem& als, StateMachine& m, RequestData& req,
                           const std::vector<std::int32_t>& groups, Kind kind,
                           std::uint32_t signal, int depth) {
    if (depth > 64) return false;  // reader guard; retail recursion is unbounded
    const auto& list = m.data()->trans_groups;
    for (const auto index : groups) {
        const auto i = static_cast<std::uint16_t>(index);  // movzx (PC 0x4A6EC6)
        if (i >= list.size()) continue;
        if (check_group(als, m, req, list[i], kind, signal, depth)) return true;
    }
    return false;
}

// first passing rule of a list processes its action (PC 0x4A6F91 loop).
void first_rule(AnimationLogicSystem& als, StateMachine& m, RequestData& req,
                const std::vector<Rule>& rules, Kind kind, std::uint32_t signal) {
    for (const auto& r : rules) {
        if (kind == Kind::Explicit && r.signal != signal) continue;
        if (!can_transition(r, als, m)) continue;
        process_action(als, r.action, req);
        break;
    }
}

// scripted_state::do_implicit_trans (0x4A6F10, VERIFIED) and
// do_explicit_trans (0x4A7040, same shape, SOURCE_CODE).
RequestData state_trans(AnimationLogicSystem& als, StateMachine& m, const State& s, Kind kind,
                        std::uint32_t signal) {
    RequestData req;
    if (!test_all_trans_groups(als, m, req, s.trans_groups, kind, signal, 0))
        first_rule(als, m, req, kind == Kind::Implicit ? s.implicit_rules : s.explicit_rules,
                   kind, signal);
    if (!occurred_or_stop(req)) req.fall_through = (s.flags & 8u) == 0;
    return req;
}

// scripted_category::do_implicit_trans (0x4A7300, VERIFIED: groups, then the
// first passing rule, no fall-through step) / do_explicit_trans (0x4A7420,
// same shape filtered by signal; INFERENCE, not disassembled to the end).
RequestData category_trans(AnimationLogicSystem& als, StateMachine& m, const Category& k,
                           Kind kind, std::uint32_t signal) {
    RequestData req;
    if (!test_all_trans_groups(als, m, req, k.trans_groups, kind, signal, 0))
        first_rule(als, m, req, kind == Kind::Implicit ? k.implicit_rules : k.explicit_rules,
                   kind, signal);
    return req;
}

// scripted_category::do_incoming_trans (PC 0x4A0230), VERIFIED; incoming
// can_transition (0x4A0000) filters on the machine's current state.
RequestData incoming_trans(AnimationLogicSystem& als, StateMachine& m, const Category& k) {
    RequestData req;
    for (const auto& r : k.incoming_rules) {
        if (r.source != 0) {
            const auto* curr = m.current_state();
            if (curr == nullptr) continue;
            const auto have = r.source_is_category ? curr->category : curr->id;
            if (have != r.source) continue;
        }
        if (!can_transition(r, als, m)) continue;
        process_action(als, r.action, req);
        break;
    }
    return req;
}

// force_transitions table (PC 0x499880), VERIFIED: the result always
// transitions to a state.
RequestData category_force(const Category& k, const State* curr) {
    RequestData req;
    for (const auto& cond : k.force_conditions) {
        if (curr == nullptr) break;
        const auto have = (cond.word0 & 0xFFu) != 0 ? curr->id : curr->category;
        if (have == cond.match) {
            req.occurred = true;
            req.dest = cond.dest;
            return req;
        }
    }
    req.occurred = true;
    req.dest = k.force_default;
    return req;
}

}  // namespace

bool can_transition(const Rule& rule, AnimationLogicSystem& als, StateMachine& m) {
    for (const auto& f : rule.filters) {
        const float p = m.get_param(als, f.param_id);
        if (p < f.min) return false;
        if (!(p <= f.max)) return false;  // test ah,0x41 / jp (unordered fails)
    }
    return true;
}

StateMachine::StateMachine(const StateMachineData* data, int index) noexcept
    : data_(data), index_(index) {}

void StateMachine::set_desired_param(std::uint32_t id, float value) {
    // 0x4A6A60: append (0x49FE70), then 0x49E1D0 drops every earlier entry of
    // the same id, so the last write of the frame is the one a rule reads.
    desired_.erase(std::remove_if(desired_.begin(), desired_.end(),
                                  [&](const auto& p) { return p.first == id; }),
                   desired_.end());
    desired_.emplace_back(id, value);
}

void StateMachine::request_category_transition(std::uint32_t category) {
    if (req_force_state_) return;  // 0x4934B0: a forced state wins
    req_pending_ = true;
    req_hash_ = category;
}

void StateMachine::force_als_state(std::uint32_t state) {
    req_pending_ = true;
    req_force_state_ = true;
    req_hash_ = state;
}

void StateMachine::request_deactivate() { req_deactivate_ = true; }

bool StateMachine::is_interruptable() const { return curr_interruptable_ || !active_; }

const State* StateMachine::find_state(std::uint32_t id) const {
    if (data_ == nullptr) return nullptr;
    for (const auto& s : data_->states)
        if (s.id == id) return &s;
    return nullptr;
}

const Category* StateMachine::find_category(std::uint32_t id) const {
    if (data_ == nullptr) return nullptr;
    const auto& v = data_->categories;
    const auto it = std::lower_bound(v.begin(), v.end(), id,
                                     [](const Category& k, std::uint32_t x) { return k.id < x; });
    return it != v.end() && it->id == id ? &*it : nullptr;
}

void StateMachine::change_state(const State* s) {
    if (!trans_succeed_) prev_state_ = curr_state_;
    curr_state_ = s;
    trans_succeed_ = true;
    active_ = curr_state_ != nullptr;
    prev_category_ = prev_state_ != nullptr ? prev_state_->category : 0;
}

void StateMachine::clear_pending() { pending_.clear(); }

void StateMachine::set_active(AnimationLogicSystem&, std::uint32_t state) {
    active_ = true;
    change_state(find_state(state));
    trans_succeed_ = true;
    clear_pending();
}

bool StateMachine::find_external_param(std::uint32_t id, float& out) const {
    if (is_interruptable()) {
        for (const auto& p : desired_)
            if (p.first == id) { out = p.second; return true; }
    }
    for (const auto& p : pending_)
        if (p.first == id) { out = p.second; return true; }
    return false;
}

float StateMachine::get_param(AnimationLogicSystem& als, std::uint32_t id) {
    const int n = std::min(cache_count_, 15);
    for (int i = 0; i < n; ++i)
        if (cache_[static_cast<std::size_t>(i)].first == id)
            return cache_[static_cast<std::size_t>(i)].second;
    float value = 0.0f;
    if (id < kFirstInternalParam) {
        if (!find_external_param(id, value)) return 0.0f;  // 0x49FBA2: not cached
    } else {
        value = als.internal(*this, id);
    }
    cache_[static_cast<std::size_t>(cache_count_ % 15)] = {id, value};
    ++cache_count_;
    return value;
}

std::int32_t StateMachine::get_optional_pb_int(std::uint32_t name, std::int32_t fallback,
                                               bool* found) const {
    const auto lookup = [&](const std::optional<std::vector<Param>>& block) -> const Param* {
        if (!block) return nullptr;
        for (const auto& p : *block)
            if (p.name == name && p.type == 1) return &p;
        return nullptr;
    };
    const Param* hit = nullptr;
    if (active_ && curr_state_ != nullptr) {
        hit = lookup(curr_state_->params);
        if (hit == nullptr)
            if (const auto* k = find_category(curr_state_->category)) hit = lookup(k->params);
    }
    if (found != nullptr) *found = hit != nullptr;
    return hit != nullptr ? static_cast<std::int32_t>(hit->value_bits) : fallback;
}

std::optional<float> StateMachine::get_optional_pb_float(std::uint32_t name) const {
    const auto lookup = [&](const std::optional<std::vector<Param>>& block) -> const Param* {
        if (!block) return nullptr;
        for (const auto& p : *block)
            if (p.name == name && p.type == 0) return &p;
        return nullptr;
    };
    if (!active_ || curr_state_ == nullptr) return std::nullopt;
    const Param* hit = lookup(curr_state_->params);
    if (hit == nullptr)
        if (const auto* k = find_category(curr_state_->category)) hit = lookup(k->params);
    if (hit == nullptr) return std::nullopt;
    float value = 0.0f;
    std::memcpy(&value, &hit->value_bits, sizeof value);
    return value;
}

// PC 0x4A6BA0, VERIFIED.
void StateMachine::process_requests(AnimationLogicSystem& als) {
    req_ = RequestData{};
    cache_count_ = 0;
    if (req_deactivate_) {
        // sub_4A6630 (VERIFIED for the machine itself): inactive, pending
        // cleared, change_state(nullptr). The controller fade is not ported.
        if (active_) {
            active_ = false;
            clear_pending();
            change_state(nullptr);
            clip_.valid = false;
        }
        clear_pending();
        return;
    }
    if (req_pending_) {
        if (req_force_state_) { do_force_state_trans(); return; }
        const auto* k = find_category(req_hash_);
        if (k != nullptr) {
            if ((k->flags & 2u) != 0) do_cat_force_trans();
            else do_explicit_trans(als);
        } else {
            do_implicit_trans(als);
        }
        return;
    }
    if (active_) do_implicit_trans(als);
}

// PC 0x49CD30, VERIFIED. The category fallback also changes state when its
// request is a plain state transition (the SOURCE_CODE body omitted that).
void StateMachine::do_implicit_trans(AnimationLogicSystem& als) {
    if (curr_state_ == nullptr) { trans_succeed_ = false; return; }
    req_ = state_trans(als, *this, *curr_state_, Kind::Implicit, 0);
    if (!occurred_or_stop(req_)) {
        if (!req_.fall_through) { trans_succeed_ = false; return; }
        const auto* k = find_category(curr_state_->category);
        if (k == nullptr) { trans_succeed_ = false; return; }
        req_ = category_trans(als, *this, *k, Kind::Implicit, 0);
        if (!occurred_or_stop(req_)) { trans_succeed_ = false; return; }
    }
    if (req_.to_category) {
        const auto* k = find_category(req_.dest);
        if (k == nullptr) return;
        req_ = incoming_trans(als, *this, *k);
        if (!occurred_or_stop(req_)) return;  // 0x49CEAA: assert path, no change
    }
    change_state(find_state(req_.dest));
}

// PC 0x49F5A0, VERIFIED.
void StateMachine::do_explicit_trans(AnimationLogicSystem& als) {
    const auto requested = req_hash_;
    if (!active_) {
        // 0x49F5D1: the category's default state (vtbl+0x30 = +0x10).
        const auto* k = find_category(requested);
        const auto target = k != nullptr ? k->default_state : 0u;
        change_state(find_state(target));
        req_ = RequestData{};
        req_.occurred = true;
        req_.dest = target;
        return;
    }
    if (is_interruptable()) {
        if ((curr_state_->flags & 0x400u) == 0 && curr_state_->category == requested) {
            req_ = RequestData{};  // already in the category: nothing to do
            return;
        }
        req_ = state_trans(als, *this, *curr_state_, Kind::Explicit, requested);
        if (!occurred_or_stop(req_) && req_.fall_through) {
            if (const auto* k = find_category(curr_state_->category))
                req_ = category_trans(als, *this, *k, Kind::Explicit, requested);
        }
        if (occurred_or_stop(req_)) {
            if (req_.to_category) {
                const auto* k = find_category(req_.dest);
                if (k != nullptr) {
                    req_ = incoming_trans(als, *this, *k);
                    if (occurred_or_stop(req_)) change_state(find_state(req_.dest));
                }
            } else {
                change_state(find_state(req_.dest));
            }
        } else {
            trans_succeed_ = false;
        }
    }
    if (!trans_succeed_) {
        // 0x49F7A4: the requested category's incoming rules, else implicit.
        const auto* k = find_category(requested);
        req_ = k != nullptr ? incoming_trans(als, *this, *k) : RequestData{};
        if (occurred_or_stop(req_)) {
            change_state(find_state(req_.dest));
        } else {
            trans_succeed_ = false;
            do_implicit_trans(als);
            return;
        }
    }
    clear_pending();
}

// PC 0x49F910, VERIFIED.
void StateMachine::do_force_state_trans() {
    req_ = RequestData{};
    req_.occurred = true;
    req_.dest = req_hash_;
    change_state(find_state(req_hash_));
    clear_pending();
}

// PC 0x49F850, VERIFIED.
void StateMachine::do_cat_force_trans() {
    const auto* k = find_category(req_hash_);
    if (k == nullptr) return;
    req_ = category_force(*k, curr_state_);
    change_state(find_state(req_.dest));
    if (prev_state_ == nullptr) active_ = true;  // 0x49F8E3 writes bl = 1
    clear_pending();
}

// PC 0x49FA70, VERIFIED. determine_if_request_satisfied (vtbl+0x80) is
// supplied by the derived machine and is not ported: request_not_satisfied
// stays false.
void StateMachine::update_pending_params(AnimationLogicSystem& als) {
    const bool was = curr_interruptable_;
    if (active_ && curr_state_ != nullptr)
        curr_interruptable_ = als.no_state_locks() && (curr_state_->flags & 1u) == 0;
    if (was || curr_interruptable_) {
        // set_pending_params (0x493C30): merge by id, later values win.
        for (const auto& d : desired_) {
            const auto it = std::find_if(pending_.begin(), pending_.end(),
                                         [&](const auto& p) { return p.first == d.first; });
            if (it != pending_.end()) it->second = d.second;
            else pending_.push_back(d);
        }
    }
    req_deactivate_ = req_pending_ = req_force_state_ = false;
    req_hash_ = 0;
    desired_.clear();
    cache_count_ = 0;
}

AnimationLogicSystem::AnimationLogicSystem(const AlsResource* resource)
    : resource_(resource),
      base_(resource != nullptr && resource->base ? &*resource->base : nullptr, -1) {
    if (resource == nullptr) return;
    for (std::size_t i = 0; i < resource->layers.size(); ++i)
        layers_.emplace_back(&resource->layers[i], static_cast<int>(i));
}

StateMachine* AnimationLogicSystem::layer_by_id(std::int32_t layer_id) {
    for (auto& m : layers_)
        if (m.data() != nullptr && m.data()->layer_id == layer_id) return &m;
    return nullptr;
}

bool AnimationLogicSystem::no_state_locks() const {  // PC 0x49F2A0
    const auto locked = [](const StateMachine& m) {
        return m.is_active() && m.current_state() != nullptr &&
               (m.current_state()->flags & 2u) != 0;
    };
    if (locked(base_)) return false;
    for (const auto& m : layers_)
        if (locked(m)) return false;
    return true;
}

std::uint32_t AnimationLogicSystem::get_dest(const RuleAction& a) {  // PC 0x499730
    if (!a.has_destinations) return a.dest;
    const int draw = rand ? rand() : 0;
    const float r = static_cast<float>(draw) * 3.0518509447574615e-05f;  // 0x87E690
    float sum = 0.0f;
    for (const auto& d : a.destinations) {
        sum += d.weight;
        if (r <= sum) return d.state;
    }
    return a.destinations.empty() ? 0u : a.destinations.back().state;
}

float AnimationLogicSystem::internal(StateMachine& m, std::uint32_t id) {
    if (id == kParamClipFramesLeft) {
        // PC 0x49DDF5: invalid handle -> 0. (1 - progress) * duration * 30.
        // INFERENCE: progress = clip time / duration (controller vfunc+0x40).
        if (!m.clip_.valid) return 0.0f;
        const auto duration = clip_duration ? clip_duration(m.clip_.anim) : std::nullopt;
        if (duration && *duration > 0.0f)
            return (1.0f - m.clip_.time / *duration) * *duration * 30.0f;
    }
    if (internal_param)
        if (const auto v = internal_param(id)) return *v;
    return 0.0f;  // the switch's default (0x49DCDE)
}

void AnimationLogicSystem::main_als_advance() {  // PC 0x4A90B0
    any_transition_ = false;
    base_.process_requests(*this);
    if (base_.trans_succeed_) any_transition_ = true;
    for (auto& m : layers_) {
        m.process_requests(*this);
        if (m.trans_succeed_) any_transition_ = true;
    }
}

void AnimationLogicSystem::play_new_animations() {  // PC 0x4A6400
    const auto play = [&](StateMachine& m, bool is_base) {
        m.clip_.started = false;
        if (!m.active_ || m.curr_state_ == nullptr) return;
        bool start = m.trans_succeed_;
        if (!start && is_base && !m.clip_.valid) start = true;  // invalid handle
        if (!start && replay_) start = true;                     // +0x7D
        if (!start) return;
        m.clip_.valid = true;
        m.clip_.started = true;
        m.clip_.anim = m.curr_state_->anim;
        m.clip_.flags = m.curr_state_->flags;
        m.clip_.start_time = is_base
            ? static_cast<float>(m.get_optional_pb_int(kAnimStartFrame, 0)) * 0.033333335f
            : 0.0f;
        m.clip_.time = m.clip_.start_time;
    };
    play(base_, true);
    for (auto& m : layers_) play(m, false);
    replay_ = false;
}

void AnimationLogicSystem::update_pending_params() {  // PC 0x4A65C0
    base_.update_pending_params(*this);
    for (auto& m : layers_) m.update_pending_params(*this);
}

void AnimationLogicSystem::frame_advance(float dt) {
    main_als_advance();
    play_new_animations();
    update_pending_params();
    const auto tick = [&](StateMachine& m) {
        if (m.clip_.valid) m.clip_.time += dt * m.clip_.playback_speed;
    };
    tick(base_);
    for (auto& m : layers_) tick(m);
}

}  // namespace openusm::world::als
