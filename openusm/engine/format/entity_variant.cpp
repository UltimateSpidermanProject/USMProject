#include "format/entity_variant.h"

#include <algorithm>
#include <cstring>

namespace openusm::format {
namespace {

// src/entity_mash.h vocabulary, VERIFIED on the corpus: every mashed object
// starts with this vtable placeholder.
constexpr std::uint32_t kMashVtable = 0x7ACE5BADu;

std::uint32_t u32(const std::uint8_t* p) noexcept {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
std::uint16_t u16(const std::uint8_t* p) noexcept {
    std::uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

// The un_mash cursor rounds up to 4 before every array (PC 0x4C848A..0x4C84B3,
// 0x4C84D0..0x4C850F, 0x4C8532..0x4C8547).
std::size_t align4(std::size_t v) noexcept { return (v + 3u) & ~std::size_t(3); }

// The object fields the un_mash relies on. owner is reset by un_mash
// (PC 0x4CF8C8) and the vector descriptors must say "serialized, not shared"
// for the cursor path 0x4C848A / 0x4C868B to be the one taken.
bool object_shape(const std::uint8_t* o) noexcept {
    return u32(o) == kMashVtable && u32(o + 0x4) == 0 && o[0x8] == 1 &&
           u32(o + 0xC) == 0 && u16(o + 0x10) != 0 && o[0x12] == 0 && o[0x13] == 1 &&
           u32(o + 0x14) == 0 && o[0x1A] == 0 && o[0x1B] == 1;
}

}  // namespace

Result<EntityVariantTable> parse_entity_variant_table(
    const std::uint8_t* data, std::size_t size, std::size_t object_offset) noexcept {
    if (!data || object_offset > size || size - object_offset < kVariantInterfaceSize)
        return Error::TruncatedInput;
    const auto* o = data + object_offset;
    if (!object_shape(o)) return Error::ValidationFailed;
    try {
        EntityVariantTable table;
        table.object_offset = object_offset;
        const std::size_t variant_count = u16(o + 0x10);
        const std::size_t voice_count = u16(o + 0x18);
        // The cursor starts at the end of the object (INFERENCE: matches every
        // corpus hit, whose arrays begin at object+0x58 exactly).
        std::size_t c = align4(object_offset + kVariantInterfaceSize);
        const auto need = [&](std::size_t at, std::size_t bytes) { return at <= size && bytes <= size - at; };
        if (!need(c, variant_count * 16)) return Error::TruncatedInput;
        table.variants.resize(variant_count);
        for (std::size_t i = 0; i < variant_count; ++i) {
            const auto* r = data + c + i * 16;
            // Mashed pointers are zero; the un_mash rebases them to the cursor.
            if (u32(r + 0x8) != 0 || u32(r + 0xC) != 0) return Error::ValidationFailed;
            table.variants[i].name_hash = u32(r);
            table.variants[i].parts.resize(u16(r + 0x4));
            table.variants[i].weight = u16(r + 0x6);
        }
        c += variant_count * 16;
        for (auto& variant : table.variants) {
            const auto count = variant.parts.size();
            c = align4(c);
            if (!need(c, count)) return Error::TruncatedInput;
            std::memcpy(variant.parts.data(), data + c, count);
            c = align4(c + count);
            if (!need(c, count)) return Error::TruncatedInput;
            variant.frames.assign(data + c, data + c + count);
            c += count;
            // A slot must begin at index 0 (PC 0x4DB1A0 starts a slot there).
            if (count && !(variant.parts[0] & kVariantSlotStart)) return Error::ValidationFailed;
        }
        c = align4(c);
        if (!need(c, voice_count * 12)) return Error::TruncatedInput;
        table.voices.resize(voice_count);
        std::vector<std::size_t> id_counts(voice_count);
        for (std::size_t i = 0; i < voice_count; ++i) {
            const auto* r = data + c + i * 12;
            if (u32(r + 0x8) != 0) return Error::ValidationFailed;
            table.voices[i].part = u16(r);
            id_counts[i] = u16(r + 0x2);
            std::int16_t lo, hi;
            std::memcpy(&lo, r + 0x4, 2);
            std::memcpy(&hi, r + 0x6, 2);
            table.voices[i].frame_lo = lo;
            table.voices[i].frame_hi = hi;
        }
        c += voice_count * 12;
        for (std::size_t i = 0; i < voice_count; ++i) {
            c = align4(c);
            if (!need(c, id_counts[i] * 4)) return Error::TruncatedInput;
            for (std::size_t k = 0; k < id_counts[i]; ++k) {
                const auto* s = reinterpret_cast<const char*>(data + c + k * 4);
                table.voices[i].ids.emplace_back(s, strnlen(s, 4));
            }
            c += id_counts[i] * 4;
        }
        table.end_offset = align4(c) <= size ? align4(c) : c;
        return table;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::optional<EntityVariantTable>> find_entity_variant_table(
    const std::uint8_t* data, std::size_t size) noexcept {
    std::optional<EntityVariantTable> found;
    if (!data || size < kVariantInterfaceSize) return found;
    for (std::size_t at = 0; at + kVariantInterfaceSize <= size; at += 4) {
        if (!object_shape(data + at)) continue;
        auto table = parse_entity_variant_table(data, size, at);
        if (!table) {
            if (table.error() == Error::OutOfMemory) return Error::OutOfMemory;
            continue;
        }
        if (found) return Error::ValidationFailed;
        found = std::move(*table);
    }
    return found;
}

std::vector<EntityVariantSlot> entity_variant_slots(const EntityVariant& variant) {
    std::vector<EntityVariantSlot> slots;
    const auto n = variant.parts.size();
    // PC 0x4DB1A9..0x4DB1C2: a slot runs from its start to the next byte with
    // bit 7 set, or to the end.
    for (std::size_t first = 0; first < n;) {
        std::size_t next = first + 1;
        while (next < n && !(variant.parts[next] & kVariantSlotStart)) ++next;
        slots.push_back({first, next - first});
        first = next;
    }
    return slots;
}

namespace {
// fild rand; fimul n; fmul 2^-15 (PC 0x87E694 = 3.0517578125e-05); _ftol
// 0x822160 truncates. Every step is exact for 15-bit draws, so this is the
// integer quotient.
std::uint32_t scaled(std::uint32_t draw, std::uint32_t n) noexcept {
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(draw & 0x7FFFu) * n) >> 15);
}
}  // namespace

std::size_t pick_entity_variant(const EntityVariantTable& table, const RandDraw& rand) {
    // PC 0x4CAD08..0x4CAD30: total of the u16 weights at +0x6.
    std::uint32_t total = 0;
    for (const auto& v : table.variants) total += v.weight;
    // PC 0x4CAD32..0x4CAD5C: r = rand()*(total-1)/32768 when total-1 > 0.
    std::uint32_t r = 0;
    if (total > 1) r = scaled(rand(), total - 1);
    // PC 0x4CAD5E..0x4CAD9B: the first variant whose band [acc, acc+w) holds r.
    std::uint32_t acc = 0;
    for (std::size_t i = 0; i < table.variants.size(); ++i) {
        const auto w = table.variants[i].weight;
        if (r >= acc && r < acc + w) return i;
        acc += w;
    }
    return 0;  // PC 0x4CAD9D: falls back to data[0].
}

AppliedEntityVariant apply_entity_variant(const EntityVariant& variant, const RandDraw& rand) {
    AppliedEntityVariant out;
    // PC 0x4DB1A0..0x4DB236: one rand() per slot, even a one-entry slot
    // (the draw is skipped only for an empty slot, which cannot occur).
    for (const auto& slot : entity_variant_slots(variant)) {
        const auto pick = slot.count > 0 ? scaled(rand(), static_cast<std::uint32_t>(slot.count)) : 0u;
        out.meshes.push_back(variant.parts[slot.first + pick] & kVariantMeshMask);
        // 0x4BF7C0 indexes frames[] by slot ordinal (its loop counter at
        // [esp+0x10] runs over the chosen meshes, not over parts[]).
        out.section_frames.push_back(0);
    }
    // PC 0x4DB241..0x4DB25C: one more draw, scaled by 127/32768 (0x8839DC).
    out.random_frame = static_cast<std::uint8_t>(scaled(rand(), 127));
    for (std::size_t i = 0; i < out.section_frames.size(); ++i) {
        const auto frame = i < variant.frames.size() ? variant.frames[i] : kVariantRandomFrame;
        out.section_frames[i] = frame == kVariantRandomFrame ? out.random_frame : frame;
    }
    return out;
}

std::string pick_variant_speaker(const EntityVariantTable& table, const EntityVariant& variant,
                                 std::uint8_t random_frame, const RandDraw& rand) {
    for (std::size_t i = 0; i < variant.parts.size() && i < variant.frames.size(); ++i) {
        const auto part = static_cast<std::uint16_t>(variant.parts[i] & kVariantMeshMask);
        int highest = -1;                                         // 0x4DB333..0x4DB36C
        for (const auto& set : table.voices)
            if (set.part == part) highest = std::max(highest, static_cast<int>(set.frame_hi));
        int frame = static_cast<std::int8_t>(variant.frames[i]);  // 0x4DB3AA: movsx
        if (variant.frames[i] == kVariantRandomFrame)             // 0x4DB37B..0x4DB386
            frame = highest < 0 ? -1 : static_cast<int>(random_frame) % (highest + 1);
        for (const auto& set : table.voices) {
            if (set.part != part) continue;
            const bool any = set.frame_lo == -1 && set.frame_hi == -1;  // 0x4DB3DE..0x4DB3E8
            if (!any && (frame < 0 || set.frame_lo > frame || set.frame_hi < frame)) continue;
            if (set.ids.empty()) return {};
            // 0x4DB443..0x4DB46E: ids[rand * count / 32768], no draw for none.
            return set.ids[scaled(rand(), static_cast<std::uint32_t>(set.ids.size()))];
        }
    }
    return {};
}

}  // namespace openusm::format
