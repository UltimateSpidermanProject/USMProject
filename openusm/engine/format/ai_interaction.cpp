#include "format/ai_interaction.h"

#include <cstring>
#include <memory>

#include "format/mash_info_struct.h"

namespace openusm::format {
namespace {

std::uint32_t rd32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// One pass of the retail unmash over a private copy. MashInfoStruct aligns
// against the copy's real addresses (as retail aligns against the loaded
// pack), so the copy keeps the payload's 16-byte phase.
class Walker {
public:
    Walker(std::uint8_t* image, std::size_t size) : mash_(image, static_cast<std::int32_t>(size)) {}

    Result<const std::uint8_t*> read(std::int32_t bytes, std::int32_t align) {
        auto r = mash_.read_from_buffer(bytes, align);
        if (!r) return r.error();
        return static_cast<const std::uint8_t*>(r.value());
    }
    Result<void> advance(std::int32_t bytes) {
        if (bytes < 0) return Error::NegativeSize;
        if (static_cast<std::int64_t>(mash_.buffer_size_used()) + bytes > mash_.m_size())
            return Error::TruncatedInput;
        mash_.advance_buffer(bytes);
        return Ok{};
    }
    Result<void> align(std::int32_t to) {
        auto r = mash_.align_buffer(to);
        if (!r) return r.error();
        return Ok{};
    }
    [[nodiscard]] std::size_t used() const noexcept {
        return static_cast<std::size_t>(mash_.buffer_size_used());
    }

    // 0x6B8050 / 0x69D510 element shape: read(head, 0), the type word,
    // advance(get_mash_sizeof - head).
    Result<const std::uint8_t*> virtual_object(std::int32_t head, std::uint32_t& type) {
        auto obj = read(head, 0);
        if (!obj) return obj.error();
        type = rd32(obj.value());
        const auto size = ai_interaction_virtual_size(type);
        if (size == 0 || static_cast<std::int32_t>(size) < head) return Error::UnknownClassId;
        if (auto r = advance(static_cast<std::int32_t>(size) - head); !r) return r.error();
        return obj.value();
    }

private:
    mash::MashInfoStruct mash_;
};

}  // namespace

float AiStrengthTest::as_float(std::size_t i) const noexcept {
    float f = 0;
    if (i < words.size()) std::memcpy(&f, &words[i], sizeof f);
    return f;
}

std::uint32_t AiInteractionData::u32(std::size_t offset) const noexcept {
    return offset + 4 <= header.size() ? rd32(header.data() + offset) : 0u;
}

float AiInteractionData::f32(std::size_t offset) const noexcept {
    const auto v = u32(offset);
    float f = 0;
    std::memcpy(&f, &v, sizeof f);
    return f;
}

const AiAnimRecord* AiInteractionData::anim_for_key(std::uint32_t value) const noexcept {
    for (const auto& a : anims)
        if (a.has_key && a.key.type == 0x93 && a.key.value == value) return &a;
    return nullptr;
}

std::uint32_t ai_interaction_virtual_size(std::uint32_t type) noexcept {
    switch (type) {  // get_mash_sizeof, vtable slot 7 (see header)
        case 0x91: return 0xC;   // 0x509EE0
        case 0x92: return 0x10;  // 0x50A610
        case 0x0C: return 0x1C;  // 0x439130
        case 0x93: return 0x8;   // 0x437E20
        case 0x0D: return 0xC;   // 0x509EE0
        case 0x0E: return 0xC;   // 0x509EE0
        default: return 0;
    }
}

Result<AiInteractionData> parse_ai_interaction(const std::uint8_t* data, std::size_t size,
                                               std::size_t address_phase) {
    if (data == nullptr || size < kAiInteractionHeaderSize) return Error::TruncatedInput;
    if (size > 0x7FFFFFFF) return Error::FileTooLarge;
    // Private copy placed at the payload's address phase.
    const auto phase = static_cast<std::uintptr_t>(address_phase) & 15u;
    auto storage = std::make_unique<std::uint8_t[]>(size + 32);
    auto* base = storage.get();
    base += (phase - (reinterpret_cast<std::uintptr_t>(base) & 15u)) & 15u;
    std::memcpy(base, data, size);

    Walker w(base, size);
    AiInteractionData out;
    // 0x568DE0: read_from_buffer(0xA8, 4) is the object itself.
    auto hdr_r = w.read(static_cast<std::int32_t>(kAiInteractionHeaderSize), 4);
    if (!hdr_r) return hdr_r.error();
    const std::uint8_t* hdr = hdr_r.value();
    std::memcpy(out.header.data(), hdr, kAiInteractionHeaderSize);
    const auto count_at = [&](std::size_t vec) { return static_cast<std::int32_t>(rd32(hdr + vec + 4)); };
    const auto data_at = [&](std::size_t vec) { return rd32(hdr + vec + 8); };

    // +0x1C mVector<anim_record>, 0x6B8050.
    if (data_at(0x1C) != 0) {
        const auto n = count_at(0x1C);
        if (n < 0) return Error::NegativeSize;
        if (auto r = w.read(4 * n, 4); !r) return r.error();
        for (std::int32_t i = 0; i < n; ++i) {
            AiAnimRecord rec;
            auto obj = w.virtual_object(0xC, rec.type);
            if (!obj) return obj.error();
            const std::uint8_t* o = obj.value();
            rec.anim_hash = rd32(o + 8);
            const auto rsize = ai_interaction_virtual_size(rec.type);
            for (std::size_t k = 0; k < 4 && 0xC + 4 * k + 4 <= rsize; ++k) rec.extra[k] = rd32(o + 0xC + 4 * k);
            // 0x69D510: field_8 in place; my_key (+4) read when non-null.
            if (rd32(o + 4) != 0) {
                rec.has_key = true;
                auto key = w.virtual_object(4, rec.key.type);
                if (!key) return key.error();
                // The key's own bytes follow its type word (advance consumed them).
                const auto ksize = ai_interaction_virtual_size(rec.key.type);
                const std::uint8_t* k = key.value();
                if (ksize >= 8) rec.key.value = rd32(k + 4);
                if (ksize >= 12) rec.key.extra = rd32(k + 8);
            }
            out.anims.push_back(rec);
        }
    }
    // +0x44..+0x50 string_hash: no stream bytes (0x50DB70).
    // +0x54 mVector<interact_sound_entry>, 0x6B84A0.
    if (data_at(0x54) != 0) {
        const auto n = count_at(0x54);
        if (n < 0) return Error::NegativeSize;
        if (auto r = w.read(4 * n, 4); !r) return r.error();
        for (std::int32_t i = 0; i < n; ++i) {
            auto e = w.read(0x14, 4);
            if (!e) return e.error();
            AiSoundEntry s;
            for (std::size_t k = 0; k < s.words.size(); ++k) s.words[k] = rd32(e.value() + 4 * k);
            out.sounds.push_back(s);
        }
    }
    // +0x6C string_hash: nothing. +0x80 mVectorBasic, inline in 0x6B2E50.
    if (data_at(0x80) != 0) {
        const auto n = count_at(0x80);
        if (n < 0) return Error::NegativeSize;
        auto r = w.read(4 * n, 4);
        if (!r) return r.error();
        for (std::int32_t i = 0; i < n; ++i) out.interactors.push_back(rd32(r.value() + 4 * i));
    }
    // +0x94 mVector<ai_adv_strength_test_data>, 0x64B0B0.
    if (data_at(0x94) != 0) {
        const auto n = count_at(0x94);
        if (n < 0) return Error::NegativeSize;
        if (auto r = w.read(4 * n, 4); !r) return r.error();
        for (std::int32_t i = 0; i < n; ++i) {
            auto e = w.read(0x1C, 4);
            if (!e) return e.error();
            AiStrengthTest t;
            for (std::size_t k = 0; k < t.words.size(); ++k) t.words[k] = rd32(e.value() + 4 * k);
            out.strength_tests.push_back(t);
        }
    }
    // +0x68 attach_interact_data*, 0x6B2F01..0x6B2F25 then 0x6B8590.
    if (rd32(hdr + 0x68) != 0) {
        out.has_attach = true;
        auto a = w.read(0x14, 4);
        if (!a) return a.error();
        const std::uint8_t* attach = a.value();
        if (rd32(attach + 8) != 0) {
            const auto n = static_cast<std::int32_t>(rd32(attach + 4));
            if (n < 0) return Error::NegativeSize;
            if (auto r = w.read(4 * n, 4); !r) return r.error();
            for (std::int32_t i = 0; i < n; ++i) {
                auto node_r = w.read(0x28, 4);
                if (!node_r) return node_r.error();
                const std::uint8_t* node = node_r.value();
                AiAttachNode an;
                for (std::size_t k = 0; k < an.words.size(); ++k) an.words[k] = rd32(node + 4 * k);
                if (rd32(node + 8) != 0) {  // +0 mVectorBasic
                    const auto m = static_cast<std::int32_t>(rd32(node + 4));
                    if (m < 0) return Error::NegativeSize;
                    auto b = w.read(4 * m, 4);
                    if (!b) return b.error();
                    for (std::int32_t j = 0; j < m; ++j) an.basic.push_back(rd32(b.value() + 4 * j));
                }
                // +0x10 mString, 0x4209F0: length at +0x14.
                const auto len = static_cast<std::int32_t>(rd32(node + 0x14));
                if (len > 0) {
                    if (auto r = w.align(1); !r) return r.error();
                    auto s = w.read(len + 1, 1);  // align 1 is a no-op round-up
                    if (!s) return s.error();
                    an.bone.assign(reinterpret_cast<const char*>(s.value()), static_cast<std::size_t>(len));
                    if (auto r2 = w.align(4); !r2) return r2.error();
                }
                out.attach_nodes.push_back(std::move(an));
            }
        }
    }
    out.consumed = w.used();
    return out;
}

}  // namespace openusm::format
