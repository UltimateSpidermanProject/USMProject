#include "format/cut_scene.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "core/retail_string_hash.h"

namespace openusm::format {
namespace {

// Reader caps (not format facts): the corpus maxima are far below them.
constexpr std::uint32_t kMaxCount = 65536;
constexpr std::uint32_t kMaxString = 0x10000;

// mash_info_struct cursor (0x4208F0 take / 0x41F7C0 align). Offsets are
// payload-relative; the retail aligns the absolute pointer, and every resource
// payload starts aligned, so the two agree (the corpus parses to its end).
struct Reader {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;

    [[nodiscard]] std::uint32_t word(std::size_t at) const noexcept {
        std::uint32_t v = 0;
        if (at <= size && size - at >= 4) std::memcpy(&v, data + at, 4);
        return v;
    }
    [[nodiscard]] std::uint8_t byte(std::size_t at) const noexcept { return at < size ? data[at] : 0; }
    // take(n, align): align the cursor up (retail fills the gap with 0xA1 when
    // packing), return the start, advance by n.
    Result<std::size_t> take(std::size_t n, std::size_t align = 4) noexcept {
        const std::size_t aligned = (pos + align - 1) & ~(align - 1);
        if (aligned > size || size - aligned < n) return Error::TruncatedInput;
        pos = aligned + n;
        return aligned;
    }
};

Error count_ok(std::uint32_t count) noexcept {
    return count > kMaxCount ? Error::BadSize : Error::Ok;
}

// mString::unmash 0x4209F0: length at +4; when > 0 the characters and their
// NUL follow (align 1), then the cursor is aligned to 4.
Result<std::string> read_mstring(Reader& r, std::size_t object) {
    const auto length = r.word(object + 4);
    if (length == 0) return std::string();
    if (length > kMaxString) return Error::BadSize;
    const auto at = r.take(static_cast<std::size_t>(length) + 1, 1);
    if (!at) return at.error();
    if (r.data[*at + length] != 0) return Error::ValidationFailed;
    std::string text(reinterpret_cast<const char*>(r.data + *at), length);
    const auto pad = r.take(0, 4);
    if (!pad) return pad.error();
    return text;
}

// mVector<T>::unmash: when the data token (+8) is non-zero, a pointer table of
// count (+4) words, then for each element: take(size, 4) and the element's own
// unmash before the next element.
template <typename Fn>
Error read_vector(Reader& r, std::size_t object, std::size_t element_size, Fn&& element) {
    const auto count = r.word(object + 4);
    if (const auto e = count_ok(count); e != Error::Ok) return e;
    if (r.word(object + 8) == 0) return Error::Ok;  // nothing serialized
    const auto table = r.take(static_cast<std::size_t>(count) * 4);
    if (!table) return table.error();
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto at = r.take(element_size);
        if (!at) return at.error();
        if (const auto e = element(*at, *table + i * 4); e != Error::Ok) return e;
    }
    return Error::Ok;
}

Result<CutEntityEntry> read_entity(Reader& r, std::size_t at) {
    // entity_class_entry::unmash 0x73F0F0: string_hash +0,+4; mString +8;
    // string_hash +18,+1C,+20; mString +44,+54,+64; mVector +74 (8-byte).
    CutEntityEntry e;
    e.offset = at;
    e.name_hash = r.word(at);
    e.class_hash = r.word(at + 4);
    auto name = read_mstring(r, at + 8);
    if (!name) return name.error();
    e.name = std::move(*name);
    e.end_anim_hash = r.word(at + 0x18);
    e.end_anim_set_hash = r.word(at + 0x1C);
    e.variant_hash = r.word(at + 0x20);
    e.keep_after_cut = r.byte(at + 0x24) != 0;
    e.has_end_placement = r.byte(at + 0x25) != 0;
    for (std::size_t i = 0; i < e.end_placement_words.size(); ++i) e.end_placement_words[i] = r.word(at + 0x28 + 4 * i);
    e.spawn_flags = r.word(at + 0x40);
    for (auto [field, out] : {std::pair{0x44u, &e.model_path}, {0x54u, &e.model_part}, {0x64u, &e.model_variant}}) {
        auto s = read_mstring(r, at + field);
        if (!s) return s.error();
        *out = std::move(*s);
    }
    const auto error = read_vector(r, at + 0x74, 8, [&](std::size_t el, std::size_t) {
        e.dialogue.push_back({r.word(el), r.word(el + 4)});
        return Error::Ok;
    });
    if (error != Error::Ok) return error;
    return e;
}

// mAvlTree<entity_class_entry>::unmash 0x748A40: count at +4; per node take
// 0x14; when the node's first word is non-zero an 0x88 entry follows with its
// nested data.
Error read_tree(Reader& r, std::size_t object, std::vector<CutEntityEntry>& out) {
    const auto count = r.word(object + 4);
    if (const auto e = count_ok(count); e != Error::Ok) return e;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto node = r.take(kCutTreeNodeSize);
        if (!node) return node.error();
        if (r.word(*node) == 0) continue;
        const auto at = r.take(kCutEntityEntrySize);
        if (!at) return at.error();
        auto entry = read_entity(r, *at);
        if (!entry) return entry.error();
        out.push_back(std::move(*entry));
    }
    return Error::Ok;
}

Result<CutSegment> read_segment(Reader& r, std::size_t at) {
    // cut_scene_segment::unmash 0x742680, field order as in the retail body.
    CutSegment s;
    s.offset = at;
    s.flag_0 = r.byte(at) != 0;
    s.flag_1 = r.byte(at + 1) != 0;
    s.keep_list_8 = r.byte(at + 2) != 0;
    s.flag_3 = r.byte(at + 3) != 0;
    s.keep_pedestrians = r.byte(at + 4) != 0;
    s.keep_traffic = r.byte(at + 5) != 0;
    s.hero_suspended = r.byte(at + 6) != 0;
    s.lighting_preset = static_cast<std::int32_t>(r.word(at + 8));
    s.replay_token = r.word(at + 0xC);
    s.sound_hash = r.word(at + 0x94);
    s.preload_regions = r.byte(at + 0xA8) != 0;
    s.region_group = static_cast<std::int32_t>(r.word(at + 0xAC));
    // +0x10 mVectorBasic<nalSceneAnim*>: only the table; its words are the
    // scene-anim name hashes, resolved at play time (0x78D1B0).
    {
        const auto count = r.word(at + 0x14);
        if (const auto e = count_ok(count); e != Error::Ok) return e;
        if (r.word(at + 0x18) != 0) {
            const auto table = r.take(static_cast<std::size_t>(count) * 4);
            if (!table) return table.error();
            for (std::uint32_t i = 0; i < count; ++i) s.scene_anims.push_back(r.word(*table + 4 * i));
        }
    }
    Error e = read_vector(r, at + 0x20, 8, [&](std::size_t el, std::size_t) {
        s.streamed_scene_anims.push_back({r.word(el), r.word(el + 4)});
        return Error::Ok;
    });
    if (e != Error::Ok) return e;
    e = read_vector(r, at + 0x34, 0x10, [&](std::size_t el, std::size_t) {
        auto text = read_mstring(r, el);
        if (!text) return text.error();
        s.regions.push_back(std::move(*text));
        return Error::Ok;
    });
    if (e != Error::Ok) return e;
    e = read_vector(r, at + 0x48, 0x14, [&](std::size_t list, std::size_t) {
        std::vector<std::string> names;
        const auto inner = read_vector(r, list, 0x10, [&](std::size_t el, std::size_t) {
            auto text = read_mstring(r, el);
            if (!text) return text.error();
            names.push_back(std::move(*text));
            return Error::Ok;
        });
        s.entity_groups.push_back(std::move(names));
        return inner;
    });
    if (e != Error::Ok) return e;
    e = read_vector(r, at + 0x5C, 0x38, [&](std::size_t el, std::size_t) {
        CutCameraSetup c;
        c.offset = el;
        auto camera = read_mstring(r, el);
        if (!camera) return camera.error();
        auto target = read_mstring(r, el + 0x10);
        if (!target) return target.error();
        c.camera = std::move(*camera);
        c.target = std::move(*target);
        c.hash_20 = r.word(el + 0x20);
        for (std::size_t i = 0; i < c.words_24.size(); ++i) c.words_24[i] = r.word(el + 0x24 + 4 * i);
        s.cameras.push_back(std::move(c));
        return Error::Ok;
    });
    if (e != Error::Ok) return e;
    e = read_vector(r, at + 0x70, 0x7C, [&](std::size_t el, std::size_t) {
        CutTrackingPanel p;
        p.offset = el;
        auto entity = read_mstring(r, el);
        if (!entity) return entity.error();
        p.entity = std::move(*entity);
        p.bone = {r.word(el + 0x10), r.word(el + 0x14)};
        p.panel_hash = r.word(el + 0x18);
        for (std::size_t i = 0; i < p.words_1c.size(); ++i) p.words_1c[i] = r.word(el + 0x1C + 4 * i);
        s.panels.push_back(std::move(p));
        return Error::Ok;
    });
    if (e != Error::Ok) return e;
    e = read_tree(r, at + 0x84, s.entities);
    if (e != Error::Ok) return e;
    auto name = read_mstring(r, at + 0x98);
    if (!name) return name.error();
    s.name_98 = std::move(*name);
    if (s.replay_token != 0) {
        const auto replay = r.take(4);
        if (!replay) return replay.error();
    }
    return s;
}

Result<CutScene> parse(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < kCutSceneObjectSize) return Error::TruncatedInput;
    if (size > 64u * 1024u * 1024u) return Error::BadSize;
    Reader r{data, size};
    if (!r.take(kCutSceneObjectSize)) return Error::TruncatedInput;
    CutScene cut;
    cut.skippable = r.byte(0x24) != 0;
    cut.keep_panel_overlay = r.byte(0x25) != 0;
    cut.disable_physics = r.byte(0x26) != 0;
    cut.hide_hud = r.byte(0x27) != 0;
    cut.raise_events = r.byte(0x28) != 0;
    cut.flag_29 = r.byte(0x29) != 0;
    {
        const auto bits = r.word(0x2C);
        std::memcpy(&cut.speed, &bits, 4);
    }
    cut.capture = r.byte(0x30) != 0;
    cut.streamed = r.byte(0x31) != 0;
    cut.flag_32 = r.byte(0x32) != 0;
    cut.end_camera = {r.word(0x34), r.word(0x38)};
    cut.play_count = static_cast<std::int32_t>(r.word(0x4C));
    // cut_scene::unmash 0x742930: tree +0, vector +0x10, key +0x34 (inline),
    // mString +0x3C.
    if (const auto e = read_tree(r, 0, cut.cast); e != Error::Ok) return e;
    const auto e = read_vector(r, 0x10, kCutSegmentObjectSize, [&](std::size_t at, std::size_t) {
        auto segment = read_segment(r, at);
        if (!segment) return segment.error();
        cut.segments.push_back(std::move(*segment));
        return Error::Ok;
    });
    if (e != Error::Ok) return e;
    auto anchor = read_mstring(r, 0x3C);
    if (!anchor) return anchor.error();
    cut.anchor = std::move(*anchor);
    cut.end = r.pos;
    if (cut.end != size) return Error::BadSize;
    return cut;
}

bool starts_with(std::string_view text, std::string_view prefix) noexcept {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

Result<CutScene> parse_cut_scene(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        return parse(data, size);
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

bool cut_scene_can_play(const CutScene& cut) noexcept {
    return cut.play_count != 0 && !cut.segments.empty();
}

std::int32_t cut_scene_play_count(const CutScene& cut) noexcept {
    return cut.capture ? 1 : cut.play_count;
}

SceneAnimSource scene_anim_source(const CutScene& cut) noexcept {
    return cut.streamed ? SceneAnimSource::StreamedPak : SceneAnimSource::ResidentInPack;
}

std::vector<std::uint32_t> segment_scene_anim_hashes(const CutScene& cut, const CutSegment& segment) {
    std::vector<std::uint32_t> out;
    if (cut.streamed) {
        for (const auto& key : segment.streamed_scene_anims) out.push_back(key.hash);
    } else {
        out = segment.scene_anims;
    }
    return out;
}

float cut_scene_frame_dt(const CutScene& cut, float dt) noexcept {
    return std::min(dt, kCutSceneMaxFrameDt) * cut.speed;
}

bool cut_segment_finished(bool panel_anims_done, std::size_t active_streams, bool skipped) noexcept {
    return skipped || (panel_anims_done && active_streams == 0);
}

CutAdvance cut_scene_after_segment(std::size_t finished_segment, std::size_t segment_count,
                                   std::int32_t plays_left, bool skipped) noexcept {
    CutAdvance a;
    a.plays_left = plays_left;
    const auto next = finished_segment + 1;
    if (next < segment_count && !skipped) {
        a.next_segment = next;
        return a;
    }
    a.plays_left = plays_left - 1;
    if (a.plays_left != 0) {
        a.next_segment = 0;
        return a;
    }
    a.stop = true;
    return a;
}

bool cut_scene_accepts_skip(const CutScene& cut) noexcept { return cut.skippable; }

CutBindingKind classify_cut_instance(std::string_view name) noexcept {
    // 0x73F9A0 compares in this order: "slider", "panel" (then "panel_game"
    // exactly), "pagecam"; everything else is an entity.
    if (starts_with(name, "slider")) return CutBindingKind::Slider;
    if (starts_with(name, "panel")) return name == "panel_game" ? CutBindingKind::PanelGame : CutBindingKind::Panel;
    if (starts_with(name, "pagecam")) return CutBindingKind::PageCamera;
    return CutBindingKind::Entity;
}

const CutEntityEntry* find_cut_entity(const CutScene& cut, std::size_t segment, std::uint32_t name_hash) noexcept {
    if (segment < cut.segments.size())
        for (const auto& e : cut.segments[segment].entities)
            if (e.name_hash == name_hash) return &e;
    for (const auto& e : cut.cast)
        if (e.name_hash == name_hash) return &e;
    return nullptr;
}

std::optional<std::size_t> cut_list_index(std::string_view name) noexcept {
    // 0x73A630: strncmp against "LIST_" then atoi of the remainder.
    if (!starts_with(name, "LIST_")) return std::nullopt;
    std::size_t value = 0, i = 5;
    while (i < name.size() && name[i] >= '0' && name[i] <= '9') value = value * 10 + static_cast<std::size_t>(name[i++] - '0');
    return value;
}

CutActorBinding bind_cut_actor(const CutScene& cut, std::size_t segment, std::string_view instance_name) {
    return bind_cut_actor(cut, segment, retail_hash(instance_name), instance_name);
}

CutActorBinding bind_cut_actor(const CutScene& cut, std::size_t segment, std::uint32_t name_hash,
                               std::string_view instance_name) {
    CutActorBinding b;
    b.entry = find_cut_entity(cut, segment, name_hash);
    b.resolved_name = b.entry != nullptr ? b.entry->name : std::string(instance_name);
    b.list_index = cut_list_index(b.resolved_name);
    if (b.list_index) {
        b.source = CutActorSource::ScriptList;
    } else if (b.entry != nullptr && b.entry->class_hash != 0) {
        b.source = CutActorSource::WorldOrSpawn;
        b.spawn_class = b.entry->class_hash;
    } else {
        b.source = CutActorSource::WorldOnly;
    }
    return b;
}

CutActorEnd cut_actor_end(const CutEntityEntry* entry, bool spawned_by_cut) noexcept {
    if (spawned_by_cut && (entry == nullptr || !entry->keep_after_cut)) return CutActorEnd::DespawnSpawned;
    return CutActorEnd::KeepDetached;
}

}  // namespace openusm::format
