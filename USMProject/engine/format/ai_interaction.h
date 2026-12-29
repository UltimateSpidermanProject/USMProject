// ---------------------------------------------------------------------------
// openusm - ai_interaction_data (resource type 58, ".INTERACT")
//
// The mashed image of one interaction template: the animations each actor
// plays per phase, the sounds, the strength-test (button mash) parameters and
// the optional attach nodes. Scripts reach it through
// interactable_interface::create_interaction(string_hash,num,str) and through
// an entity's own interactable interface.
//
// VERIFIED in the retail PC executable (USM.exe, base 0x400000):
//   type-58 handler 0x568DE0      read_from_buffer(0xA8, 4) -> 0x6B2E50
//   ai_interaction_data unmash    0x6B2E50, field order:
//     +0x1C mVector<anim_record>  0x6B8050  (polymorphic elements)
//     +0x44/+0x48/+0x4C/+0x50     string_hash, in place (0x50DB70)
//     +0x54 mVector<interact_sound_entry>  0x6B84A0 (0x14-byte elements)
//     +0x6C string_hash
//     +0x80 mVectorBasic<vhandle>          inline (4-byte elements)
//     +0x94 mVector<ai_adv_strength_test_data> 0x64B0B0 (0x1C-byte elements)
//     +0x68 attach_interact_data*          read(0x14,4) -> 0x6B8590
//   polymorphic element read (0x6B8050, 0x69D510): read(0xC, 0) [deductive
//   align], the first word is the virtual type id (0x41F820 swaps it for the
//   vtable from the table 0x957040 built by 0x432B60), then
//   advance(get_mash_sizeof - 0xC), then the element's own unmash.
//   anim_record::_unmash 0x69D510: field_8 in place; if my_key != 0 the key
//   is read the same way with read(4, 0) and advance(sizeof - 4).
//   Virtual types seen in the corpus (vtable, get_mash_sizeof = slot 7):
//     0x91 anim_record              0x873928  0xC   unmash 0x69D510
//     0x92 anim_record + hash +0xC  0x873948  0x10  unmash 0x69D5D0
//     0x0C anim_record + hash +0x10 0x8739AC  0x1C  unmash 0x69D830
//     0x93 enum_anim_key            0x873908  0x8   unmash 0x68DD50 (none)
//     0x0D anim_key                 0x87396C  0xC   unmash 0x68DFE0 (none)
//     0x0E anim_key                 0x87398C  0xC   unmash 0x68E010 (none)
//   attach_node (0x6B8590): read(0x28, 4); mVectorBasic at +0 (4-byte
//   elements); mString at +0x10 (0x4209F0: if length > 0, align 1,
//   length+1 bytes, align 4).
//   Every mVector reads its pointer array read(4*n, 4) only when its m_data
//   word is non-zero (the packer leaves the tool pointer there).
// Field names follow USM_src_code-main (vocabulary only); meanings beyond the
// unmash walk are UNKNOWN unless stated.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kAiInteractionResourceType = 58;
inline constexpr std::size_t kAiInteractionHeaderSize = 0xA8;

struct AiAnimKey {
    std::uint32_t type = 0;   // 0x93 / 0x0D / 0x0E
    std::uint32_t value = 0;  // +4 (enum_anim_key::key_enum for 0x93)
    std::uint32_t extra = 0;  // +8 (0x0D / 0x0E only)
};

struct AiAnimRecord {
    std::uint32_t type = 0;       // 0x91 / 0x92 / 0x0C
    std::uint32_t anim_hash = 0;  // +8 field_8 string_hash
    // 0x92: +0xC string_hash. 0x0C: +0xC, +0x10 (string_hash), +0x14, +0x18.
    std::array<std::uint32_t, 4> extra{};
    bool has_key = false;
    AiAnimKey key;
};

struct AiSoundEntry {
    std::array<std::uint32_t, 5> words{};  // +0 string_hash, +4..+0x10
};

struct AiStrengthTest {
    std::array<std::uint32_t, 7> words{};  // ai_adv_strength_test_data
    [[nodiscard]] float as_float(std::size_t i) const noexcept;
};

struct AiAttachNode {
    std::array<std::uint32_t, 10> words{};  // the 0x28-byte node
    std::vector<std::uint32_t> basic;       // the +0 mVectorBasic elements
    std::string bone;                       // the +0x10 mString
};

struct AiInteractionData {
    std::array<std::uint8_t, kAiInteractionHeaderSize> header{};
    std::vector<AiAnimRecord> anims;
    std::vector<AiSoundEntry> sounds;
    std::vector<std::uint32_t> interactors;  // +0x80 elements (vhandles)
    std::vector<AiStrengthTest> strength_tests;
    bool has_attach = false;
    std::vector<AiAttachNode> attach_nodes;
    std::size_t consumed = 0;  // bytes the unmash walk read

    [[nodiscard]] std::uint32_t u32(std::size_t offset) const noexcept;
    [[nodiscard]] float f32(std::size_t offset) const noexcept;
    // The anim record whose key is enum_anim_key `value`, or nullptr.
    [[nodiscard]] const AiAnimRecord* anim_for_key(std::uint32_t value) const noexcept;
};

// The byte size get_mash_sizeof answers for a virtual type id, 0 if the type
// is not one this module has verified.
[[nodiscard]] std::uint32_t ai_interaction_virtual_size(std::uint32_t type) noexcept;

// Walks the unmash exactly as 0x568DE0/0x6B2E50 do. Fails on a truncated
// image or on a virtual type outside the verified table.
// `address_phase` is the payload's address modulo 16 in the loaded pack
// (payload_offset & 15 for a pack loaded on a 16-byte boundary); the walk's
// align(4) steps round against it as retail rounds real addresses.
[[nodiscard]] Result<AiInteractionData> parse_ai_interaction(const std::uint8_t* data,
                                                             std::size_t size,
                                                             std::size_t address_phase = 0);

}  // namespace openusm::format
