// ---------------------------------------------------------------------------
// Byte-level tests for parse_generic_mash_init (retail 0x004C1FA0).
//
// All four control-flow branches are exercised:
//   A  unclassed, payload already in place  (the common retail case)
//   B  unclassed, payload marked in-use    (needs a private copy)
//   C  externally supplied header          (the faithful asymmetry)
//   D  classed, with vtable patching
//   E  classed, but the class id is out of range  (must be rejected)
//
// Plus the two cursor assignments and the vtable sentinel.
//
// SETUP NOTE, applies to every branch test below. The header pointer aliases
// the image: `reinterpret_cast<GenericMashHeader*>(image.data())`. That is how
// every retail caller shapes it -- the loader receives a pointer into the
// loaded mash and the header is simply its first 0x10 bytes -- and the aliasing
// is load-bearing:
//
//   * branch A sets kFlagInUse THROUGH that pointer, so the flag lands on
//     image[4];
//   * ptrs.field_4 is `header + field_8`, so it is `image.data() + field_8`
//     and nothing else.
//
// An earlier version of this file memcpy'd the header into a local first. Every
// assertion above still compiled and several still passed, but the flag write
// went to a stack slot and the field_4 arithmetic was relative to a temporary.
// Both showed up as failures whose messages pointed at heap addresses.
// ---------------------------------------------------------------------------
#include <cstring>
#include <vector>

#include "format/generic_mash.h"
#include "test_harness.h"

using namespace openusm;
using openusm::mash::GenericMashHeader;
using openusm::mash::GenericMashParse;
using openusm::mash::parse_generic_mash_init;

namespace {

// Builds a mash image: a 0x10-byte header followed by a recognisable payload.
// Every payload byte is 0x10 + index so a mis-placed copy is obvious.
std::vector<std::uint8_t> make_mash_image(std::int32_t field_8,
                                          std::uint32_t field_4,
                                          std::uint16_t class_id,
                                          std::uint16_t field_E,
                                          std::size_t total) {
    std::vector<std::uint8_t> image(total, 0);
    for (std::size_t i = 0x10; i < total; ++i) {
        image[i] = static_cast<std::uint8_t>(0x10 + (i - 0x10));
    }
    GenericMashHeader h{};
    h.safety_key = h.generate_safety_key();
    h.field_4 = field_4;
    h.field_8 = field_8;
    h.class_id = class_id;
    h.field_E = field_E;
    std::memcpy(image.data(), &h, sizeof(h));
    return image;
}

}  // namespace

// ---------------------------------------------------------------------------
// Branch A: payload is not flagged in use, so the object is the input buffer
// offset past the header and no allocation happens.
// ---------------------------------------------------------------------------
OPENUSM_TEST(ParseGenericMashInit, branch_a_unclassed_inline) {
    auto image = make_mash_image(/*field_8=*/0x30, /*field_4=*/0u,
                                 /*class_id=*/0, /*field_E=*/0,
                                 /*total=*/0x30);
    // field_4 is a 32-bit LE word at offset 4, and kFlagInUse is 0x80000000 --
    // bit 31, which is the TOP byte. So the in-place write shows up in image[7],
    // not image[4]. An earlier version of this test masked image[4] with 0x80
    // and therefore asserted a bit that retail never sets there.
    auto* const header_in_image =
        reinterpret_cast<GenericMashHeader*>(image.data());
    const std::uint32_t original_field_4 = header_in_image->field_4;
    CHECK_EQ(original_field_4, 0u);

    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    auto r = parse_generic_mash_init(header_ptr, image.data(),
                                     /*struct_size=*/0x10,
                                     /*virtual_table_lookup=*/nullptr,
                                     /*size_table_lookup=*/nullptr,
                                     /*num_table_entries=*/0,
                                     /*base_class_size=*/0);
    CHECK_OK(r, "branch A");
    GenericMashParse p = std::move(r).value();

    // No allocation: the object aliases the caller's buffer.
    CHECK_FALSE(p.allocated_mem);
    CHECK_TRUE(p.owner.empty());
    CHECK_EQ(p.object, image.data() + 0x10);

    // The header must have been marked in use, IN PLACE -- through the caller's
    // pointer, which aliases the image.
    CHECK_EQ(header_in_image->field_4, openusm::mash::kFlagInUse);
    CHECK_TRUE(header_in_image->is_flagged(openusm::mash::kFlagInUse));
    CHECK_FALSE(header_in_image->is_flagged(openusm::mash::kFlagClassed));
    CHECK_NE(header_in_image->field_4, original_field_4);
    // Byte level: kFlagInUse is bit 31, so ONLY the top byte of field_4 changes.
    // field_4 started at zero, so bytes 4..6 stay zero and byte 7 becomes 0x80.
    // (An earlier version of this sweep ran over bytes 0..6, which was wrong
    // twice over: it asserted byte 7 was still zero, contradicting the line
    // above, and it assumed safety_key at bytes 0..3 was padding when it is a
    // real hash.)
    for (std::size_t i = 4; i < 7; ++i) CHECK_EQ(int(image[i]), 0);
    CHECK_EQ(int(image[7]), 0x80);
    CHECK_NE(int(image[0]), 0);  // safety_key is a genuine hash, not padding

    // ptrs.field_0 = cur_ptr + struct_size (unclassed path).
    CHECK_EQ(p.ptrs.field_0, image.data() + 0x10 + 0x10);

    // ptrs.field_4 = header->get_mash_data() = header + field_8.
    CHECK_EQ(p.ptrs.field_4, image.data() + 0x30);
}

// ---------------------------------------------------------------------------
// Branch B: flagged in use -> the loader allocates field_8 - 0x10 bytes, copies
// the payload there, and reports allocated_mem = true.
// ---------------------------------------------------------------------------
OPENUSM_TEST(ParseGenericMashInit, branch_b_unclassed_in_use) {
    auto image = make_mash_image(/*field_8=*/0x30,
                                 /*field_4=*/openusm::mash::kFlagInUse,
                                 /*class_id=*/0, /*field_E=*/0,
                                 /*total=*/0x30);
    const std::vector<std::uint8_t> pristine = image;

    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    auto r = parse_generic_mash_init(header_ptr, image.data(),
                                     /*struct_size=*/0x10,
                                     /*virtual_table_lookup=*/nullptr,
                                     /*size_table_lookup=*/nullptr,
                                     /*num_table_entries=*/0,
                                     /*base_class_size=*/0);
    CHECK_OK(r, "branch B");
    GenericMashParse p = std::move(r).value();

    CHECK_TRUE(p.allocated_mem);
    CHECK_FALSE(p.owner.empty());
    CHECK_EQ(p.owner.size(), std::size_t{0x20});  // 0x30 - 0x10
    CHECK_TRUE(p.owner.is_aligned());

    // The object is the fresh copy, NOT the caller's buffer.
    CHECK_EQ(p.object, p.owner.data());
    CHECK_NE(p.object, image.data() + 0x10);

    // Byte-exact copy of the payload, and nothing else.
    CHECK_BYTES_EQ_PTR(p.owner.data(), image.data() + 0x10, std::size_t{0x20});
    // The caller's image is untouched (retail copies, it does not move).
    CHECK_BYTES_EQ_PTR(image.data(), pristine.data(), image.size());

    // ptrs are relative to the fresh copy, but field_4 is still relative to the
    // HEADER, which the loader did not copy.
    CHECK_EQ(p.ptrs.field_0, p.owner.data() + 0x10);
    CHECK_EQ(p.ptrs.field_4, image.data() + 0x30);
}

// ---------------------------------------------------------------------------
// Branch C: an externally supplied header. Retail sets cur_ptr = image (NOT
// image + 0x10) and reassigns the header out-parameter. That asymmetry is the
// whole point of the a10 argument and must not be "cleaned up".
// ---------------------------------------------------------------------------
OPENUSM_TEST(ParseGenericMashInit, branch_c_external_header_uses_image_directly) {
    auto image = make_mash_image(/*field_8=*/0x30, /*field_4=*/0u,
                                 /*class_id=*/0, /*field_E=*/0,
                                 /*total=*/0x30);

    // A completely separate header, as a caller that already parsed one would hold.
    GenericMashHeader external{};
    external.safety_key = 0x7ABCDEF0u;
    external.field_4 = 0u;
    external.field_8 = 0x30;
    external.class_id = 0;
    external.field_E = 0;

    // The in/out parameter starts out pointing at the image's own header.
    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    auto r = parse_generic_mash_init(header_ptr, image.data(),
                                     /*struct_size=*/0x10,
                                     /*virtual_table_lookup=*/nullptr,
                                     /*size_table_lookup=*/nullptr,
                                     /*num_table_entries=*/0,
                                     /*base_class_size=*/0,
                                     /*header_override=*/&external);
    CHECK_OK(r, "branch C");
    GenericMashParse p = std::move(r).value();

    // Out-parameter reassigned to the override.
    CHECK_EQ(header_ptr, &external);

    // cur_ptr came from the image argument and was NOT advanced past a header.
    CHECK_EQ(p.object, image.data());
    CHECK_NE(p.object, image.data() + 0x10);

    CHECK_FALSE(p.allocated_mem);
    CHECK_EQ(p.ptrs.field_0, image.data() + 0x10);
    // field_4 = external.get_mash_data() = &external + 0x30. Compared as
    // integers: `&external + 0x30` as typed pointer arithmetic would be a
    // 4-element subscript of a 1-element object, which is well defined here
    // (no dereference) but trips -Warray-bounds and is not how the value was
    // actually produced.
    CHECK_EQ(reinterpret_cast<std::uintptr_t>(p.ptrs.field_4),
             reinterpret_cast<std::uintptr_t>(&external) + 0x30u);
}

// ---------------------------------------------------------------------------
// Branch D: classed. The 4 vtable bytes at the object base must be patched from
// the caller's table, and ptrs.field_0 must come from the size table.
// ---------------------------------------------------------------------------
OPENUSM_TEST(ParseGenericMashInit, branch_d_classed_patches_vtable) {
    auto image = make_mash_image(/*field_8=*/0x40,
                                 /*field_4=*/openusm::mash::kFlagClassed,
                                 /*class_id=*/3, /*field_E=*/0,
                                 /*total=*/0x40);

    // Three classes; class 3 is the one under test.
    const std::uint32_t vtable[4] = {0x11111111u, 0x22222222u,
                                     0x33333333u, 0x00000003u};
    const std::uint32_t sizes[4] = {0x00u, 0x08u, 0x10u, 0x20u};

    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    auto r = parse_generic_mash_init(header_ptr, image.data(),
                                     /*struct_size=*/0x10,
                                     vtable, sizes,
                                     /*num_table_entries=*/4,
                                     /*base_class_size=*/4);
    CHECK_OK(r, "branch D");
    GenericMashParse p = std::move(r).value();

    // The vtable sentinel 0x7ACE5BAD that the loader had written must now hold
    // the real pointer for class 3.
    CHECK_EQ(*static_cast<const std::uint32_t*>(p.object), 0x00000003u);
    CHECK_BYTES_EQ_PTR(p.object, image.data() + 0x10, 4);

    // ptrs.field_0 = cur_ptr + size_table_lookup[class_id] = cur + 0x20.
    CHECK_EQ(p.ptrs.field_0,
             static_cast<std::uint8_t*>(p.object) + 0x20);
    CHECK_EQ(p.ptrs.field_4, image.data() + 0x40);
}
// Two INDEPENDENT images carrying the same header must be patched identically.
// The vtable patch is unconditional in retail -- it asserts on a mismatch and
// then rewrites regardless -- so it has to be deterministic, not merely
// idempotent.
OPENUSM_TEST(ParseGenericMashInit, branch_d_vtable_patch_is_deterministic) {
    const std::uint32_t vtable[2] = {0xDEADBEEFu, 0xFEEDFACEu};
    const std::uint32_t sizes[2] = {0x04u, 0x10u};

    auto patch = [&vtable, &sizes](std::vector<std::uint8_t>& image) {
        auto* header_ptr = reinterpret_cast<GenericMashHeader*>(image.data());
        auto r = parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                         vtable, sizes, 2, 4);
        return std::move(r).value();
    };

    auto image1 = make_mash_image(0x40, openusm::mash::kFlagClassed, 1, 0, 0x40);
    auto image2 = make_mash_image(0x40, openusm::mash::kFlagClassed, 1, 0, 0x40);

    GenericMashParse a = patch(image1);
    GenericMashParse b = patch(image2);

    // Both took the inline path, so each object is its own image + 0x10.
    CHECK_FALSE(a.allocated_mem);
    CHECK_FALSE(b.allocated_mem);
    CHECK_EQ(a.object, image1.data() + 0x10);
    CHECK_EQ(b.object, image2.data() + 0x10);

    // And both wrote the same 4 bytes: virtual_table_lookup[class_id].
    // class_id is 1, so that is vtable[1] == 0xFEEDFACE -- NOT vtable[0]. An earlier
    // version of this file asserted vtable[0] here and passed only because the
    // tables it used made the two indistinguishable in the failure message.
    CHECK_EQ(*static_cast<const std::uint32_t*>(a.object), 0xFEEDFACEu);
    CHECK_EQ(*static_cast<const std::uint32_t*>(b.object), 0xFEEDFACEu);

    // ptrs.field_0 = cur_ptr + size_table_lookup[1] = cur_ptr + 0x10.
    CHECK_EQ(a.ptrs.field_0, image1.data() + 0x20);
    CHECK_EQ(b.ptrs.field_0, image2.data() + 0x20);
    // ptrs.field_4 = header + field_8 = image + 0x40.
    CHECK_EQ(a.ptrs.field_4, image1.data() + 0x40);
    CHECK_EQ(b.ptrs.field_4, image2.data() + 0x40);
}

// parse_generic_mash_init is NOT idempotent on the same image, and this is the
// reason the tests above use two images.
//
// Branch A sets kFlagInUse on the header THROUGH the caller pointer. Since the
// header aliases the image, that write lands on image[4]. A second call on the
// same image therefore finds the payload already flagged in use and takes
// branch B, which allocates a private copy of the payload and patches the
// vtable THERE instead. Both calls succeed; they return different objects.
OPENUSM_TEST(ParseGenericMashInit, second_call_on_the_same_image_copies) {
    const std::uint32_t vtable[2] = {0xDEADBEEFu, 0xFEEDFACEu};
    const std::uint32_t sizes[2] = {0x04u, 0x10u};

    auto image = make_mash_image(0x40, openusm::mash::kFlagClassed, 1, 0, 0x40);
    auto* const hdr = reinterpret_cast<GenericMashHeader*>(image.data());
    CHECK_EQ(hdr->field_4, openusm::mash::kFlagClassed);  // in-use NOT set yet

    auto* header_ptr = reinterpret_cast<GenericMashHeader*>(image.data());

    auto first = parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                         vtable, sizes, 2, 4);
    CHECK_OK(first, "first patch");
    GenericMashParse a = std::move(first).value();

    // The in-use flag is now set on the IMAGE, not on a copy of the header.
    // Both flags are now present: classed from the start, in-use from this call.
    CHECK_EQ(hdr->field_4,
             openusm::mash::kFlagClassed | openusm::mash::kFlagInUse);
    // Byte 7 already held 0x40 (kFlagClassed), so setting the in-use bit makes
    // it 0xC0, not 0x80.
    CHECK_EQ(int(image[7]), 0xC0);
    CHECK_FALSE(a.allocated_mem);
    CHECK_EQ(a.object, image.data() + 0x10);

    auto second = parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                          vtable, sizes, 2, 4);
    CHECK_OK(second, "second pass");
    GenericMashParse b = std::move(second).value();

    // Second pass saw the flag and allocated: a different object, in its own
    // buffer, of the same payload size.
    CHECK_TRUE(b.allocated_mem);
    CHECK_EQ(b.owner.size(), std::size_t{0x30});  // field_8 - 0x10
    CHECK_NE(b.object, a.object);
    CHECK_EQ(b.object, b.owner.data());

    // The private copy carries the payload byte for byte, INCLUDING the vtable
    // the first pass wrote, and gets re-patched to the same value.
    CHECK_BYTES_EQ_PTR(b.owner.data(), image.data() + 0x10, std::size_t{0x30});
    CHECK_EQ(*static_cast<const std::uint32_t*>(b.object), 0xFEEDFACEu);  // vtable[1]

    // ptrs.field_4 stays relative to the header, which is still in the image.
    CHECK_EQ(b.ptrs.field_4, image.data() + 0x40);
}

// ---------------------------------------------------------------------------
// Branch E: retail's asserts become typed errors.
// ---------------------------------------------------------------------------
OPENUSM_TEST(ParseGenericMashInit, rejects_class_id_out_of_range) {
    auto image = make_mash_image(0x40, openusm::mash::kFlagClassed, 9, 0, 0x40);
    const std::uint32_t vtable[2] = {1u, 2u};
    const std::uint32_t sizes[2] = {4u, 8u};

    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    CHECK_ERR(parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                      vtable, sizes, 2, 4),
              Error::UnknownClassId, "class_id 9 with 2 entries");
}

OPENUSM_TEST(ParseGenericMashInit, rejects_classed_header_without_tables) {
    auto image = make_mash_image(0x40, openusm::mash::kFlagClassed, 0, 0, 0x40);
    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* header_ptr =
        reinterpret_cast<GenericMashHeader*>(image.data());

    CHECK_ERR(parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                      nullptr, nullptr, 0, 4),
              Error::ValidationFailed, "no tables at all");

    const std::uint32_t v[1] = {0u};
    CHECK_ERR(parse_generic_mash_init(header_ptr, image.data(), 0x10,
                                      v, nullptr, 1, 4),
              Error::ValidationFailed, "null size table");
}

OPENUSM_TEST(ParseGenericMashInit, rejects_bad_classed_preconditions) {
    auto image = make_mash_image(0x40, openusm::mash::kFlagClassed, 0, 0, 0x40);
    const std::uint32_t v[1] = {0u};
    const std::uint32_t s[1] = {0u};

    // base_class_size must be >= 4 for a classed object.
    {
        GenericMashHeader* hp =
            reinterpret_cast<GenericMashHeader*>(image.data());
        CHECK_ERR(parse_generic_mash_init(hp, image.data(), 0x10, v, s, 1, 2),
                  Error::ValidationFailed, "base_class_size 2");
    }
    // A table with no entries cannot be indexed.
    {
        GenericMashHeader* hp =
            reinterpret_cast<GenericMashHeader*>(image.data());
        CHECK_ERR(parse_generic_mash_init(hp, image.data(), 0x10, v, s, 0, 4),
                  Error::ValidationFailed, "num_table_entries 0");
    }
}

OPENUSM_TEST(ParseGenericMashInit, rejects_null_arguments) {
    GenericMashHeader h{};
    GenericMashHeader* hp = &h;
    std::vector<std::uint8_t> image(0x40, 0);

    CHECK_ERR(parse_generic_mash_init(hp, nullptr, 0x10, nullptr, nullptr, 0, 0),
              Error::ReadFailed, "null image");

    GenericMashHeader* null_header = nullptr;
    CHECK_ERR(parse_generic_mash_init(null_header, image.data(), 0x10,
                                      nullptr, nullptr, 0, 0),
              Error::ReadFailed, "null header");
}

OPENUSM_TEST(ParseGenericMashInit, in_use_copy_rejects_undersized_header) {
    // field_8 < 0x10 would make the retail subtraction wrap to a huge size_t.
    auto image = make_mash_image(/*field_8=*/0x08,
                                 /*field_4=*/openusm::mash::kFlagInUse,
                                 0, 0, /*total=*/0x30);
    // See the file banner: the header ALIASES the image, as it does in retail.
    GenericMashHeader* hp = reinterpret_cast<GenericMashHeader*>(image.data());

    CHECK_ERR(parse_generic_mash_init(hp, image.data(), 0x10, nullptr, nullptr,
                                      0, 0),
              Error::NegativeSize, "field_8 == 0x08");
}

// ---------------------------------------------------------------------------
// GenericMashDataPtrs cursor arithmetic, transcribed from the retail template.
// ---------------------------------------------------------------------------
OPENUSM_TEST(GenericMashDataPtrs, get_advances_field_0_by_sizeof_T) {
    std::uint8_t storage[0x40] = {};
    openusm::mash::GenericMashDataPtrs d{};
    d.field_0 = storage;
    d.field_4 = storage + 0x20;

    auto* a = d.get<std::uint32_t>();
    CHECK_EQ(a, storage);
    CHECK_EQ(d.field_0, storage + 4);

    auto* b = d.get<std::uint32_t>(3);
    CHECK_EQ(b, storage + 4);
    CHECK_EQ(d.field_0, storage + 4 + 12);

    auto* c = d.get_from_shared<std::uint8_t>();
    CHECK_EQ(c, storage + 0x20);
    CHECK_EQ(d.field_4, storage + 0x21);

    // field_4 must be untouched by get().
    CHECK_EQ(d.field_4, storage + 0x21);
}
// FAITHFUL: src/parse_generic_mash.h `rebase()`, which is
//
//     uint32_t v9 = i - ((uint32_t)ptr % i);
//     if (v9 < i) ptr += v9;
//
// The guard is the whole behaviour, and it is easy to read the other way round:
//
//   * ptr NOT aligned: ptr % i is in 1..i-1, so v9 is in 1..i-1, v9 < i holds,
//     and the pointer advances to exactly the next multiple of i.
//   * ptr already aligned: ptr % i is 0, so v9 == i, the condition v9 < i
//     FAILS, and the pointer does not move at all. It does NOT take a full
//     stride. An earlier version of this test asserted that it did.
//   * i == 0: retail divides by zero. openusm returns without moving.

// The residue loop below is exhaustive rather than sampled: `i - (ptr % i)` and
// `v9 < i` are the entire function, and an off-by-one in either is invisible to
// a couple of hand-picked cases.
OPENUSM_TEST(GenericMashDataPtrs, rebase_advances_to_the_next_multiple) {
    using openusm::mash::rebase;

    // A controlled, 64-byte-aligned base, so every residue below is exact and
    // nothing runs off the end of the block.
    alignas(64) std::uint8_t block[0x400];

    for (int i : {1, 2, 4, 8, 16, 32, 64}) {
        for (int residue = 1; residue < i; ++residue) {
            std::uint8_t* p = block + residue;
            rebase(p, static_cast<std::uint32_t>(i));
            // Exactly the next multiple: no more, no less.
            CHECK_EQ(int(p - block), i);
            CHECK_EQ(reinterpret_cast<std::uintptr_t>(p) &
                         static_cast<std::uintptr_t>(i - 1),
                     std::uintptr_t{0});
        }

        // Already aligned: a no-op, NOT a full stride.
        std::uint8_t* q = block;
        rebase(q, static_cast<std::uint32_t>(i));
        CHECK_EQ(int(q - block), 0);

    }
}

OPENUSM_TEST(GenericMashDataPtrs, rebase_is_a_noop_for_zero_and_null) {
    using openusm::mash::rebase;
    alignas(64) std::uint8_t block[0x40];

    // Retail computes i - (ptr % i) with i == 0, which traps. openusm returns.
    std::uint8_t* p = block + 3;
    rebase(p, 0);
    CHECK_EQ(int(p - block), 3);

    std::uint8_t* n = nullptr;
    rebase(n, 4);
    CHECK_TRUE(n == nullptr);
}

OPENUSM_TEST(ParseGenericMashInit, short_class_record_preserves_input) {
    const std::uint32_t tags[] = {7};
    const std::uint32_t sizes[] = {8};
    for (const auto extent : {18, 20}) {
        auto bytes = make_mash_image(extent, mash::kFlagClassed, 0, 0, 24);
        const auto before = bytes;
        auto* header = reinterpret_cast<GenericMashHeader*>(bytes.data());
        CHECK_ERR(parse_generic_mash_init(header, bytes.data(), 0, tags, sizes, 1, 4),
                  Error::TruncatedInput, "class record does not fit the declared payload");
        CHECK_TRUE(before == bytes);
    }
}

OPENUSM_TEST(ParseGenericMashInit, release_invalidates_all_views_and_is_repeatable) {
    auto image = make_mash_image(32, mash::kFlagInUse, 0, 0, 36);
    const auto before = image;
    auto* header = reinterpret_cast<GenericMashHeader*>(image.data());
    auto result = parse_generic_mash_init(header, image.data(), 4, nullptr, nullptr, 0, 0);
    CHECK_OK(result, "private payload");
    GenericMashParse parsed = std::move(result).value();
    CHECK_FALSE(parsed.owner.empty());
    parsed.release();
    parsed.release();
    CHECK_TRUE(parsed.owner.empty());
    CHECK_FALSE(parsed.allocated_mem);
    CHECK_TRUE(!parsed.object && !parsed.ptrs.field_0 && !parsed.ptrs.field_4);
    CHECK_TRUE(before == image);
}
