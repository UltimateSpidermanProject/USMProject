// ---------------------------------------------------------------------------
// Byte-level tests for MashInfoStruct.
//
// Historical behavior reference for alignment and the 0xA1 packer fill byte:
//   USM_src_code-main/src/mash/pc/src/mash_info_struct.cpp
// The two alignment paths run in OPPOSITE directions -- up and down -- which the
// tests below establish by exhaustive enumeration rather than by sampling.
// ---------------------------------------------------------------------------
#include <cstring>
#include <vector>

#include "format/mash_info_struct.h"
#include "test_harness.h"

using namespace openusm;
using openusm::mash::MashInfoStruct;

OPENUSM_TEST(MashInfoStruct, typed_view_obeys_extent_and_leaves_output_on_failure) {
    std::uint32_t word = 42;
    MashInfoStruct reader(reinterpret_cast<std::uint8_t*>(&word), sizeof(word));
    std::uint32_t* view = nullptr;
    auto first = reader.unmash_class(&view, nullptr);
    CHECK_OK(first, "borrow an existing object");
    CHECK_TRUE(view == &word && *first == &word);
    view = nullptr;
    CHECK_ERR(reader.unmash_class(&view, nullptr), Error::TruncatedInput, "no second word");
    CHECK_TRUE(view == nullptr);
    CHECK_EQ(reader.buffer_size_used(), 4);
}

namespace {

// A 64-byte image whose every byte is its own index, so an unexpected byte
// position is immediately readable from a failure message.
std::vector<std::uint8_t> ramp_image(std::size_t size) {
    std::vector<std::uint8_t> v(size);
    for (std::size_t i = 0; i < size; ++i) {
        v[i] = static_cast<std::uint8_t>(i);
    }
    return v;
}

// align_buffer expectations are exact arithmetic on the base ADDRESS, so the
// base has to sit on a known boundary -- a std::vector only promises whatever
// malloc gave it. Over-allocate by 3 pages and hand back a 0x1000-aligned
// address, which leaves at least 2 pages of headroom for the offsets the
// tests poke at.
struct AlignedBlock {
    AlignedBlock() : raw(0x3000) {}

    std::vector<std::uint8_t> raw;

    std::uint8_t* base() const {
        const auto addr = reinterpret_cast<std::uintptr_t>(raw.data());
        return reinterpret_cast<std::uint8_t*>(
            (addr + 0xFFFu) & ~static_cast<std::uintptr_t>(0xFFFu));
    }
};

}  // namespace

// Retail PC is 32-bit, where the struct is four 4-byte fields. On a 64-bit host
// the pointer widens and sizeof becomes 0x14; both are correct, and both are
// asserted so a reordering cannot slip through on either.
OPENUSM_TEST(MashInfoStruct, layout_is_four_contiguous_32bit_fields) {
    // Three int32 after a pointer needs no tail padding on 32-bit (4 + 12 ==
    // 16). On 64-bit the pointer's 8-byte alignment rounds 20 up to 24.
    const std::size_t fields = sizeof(void*) + 3 * sizeof(std::uint32_t);
    const std::size_t expect =
        (fields + alignof(void*) - 1) / alignof(void*) * alignof(void*);
    const auto lo = MashInfoStruct::layout();
    CHECK_EQ(lo.total, expect);
    CHECK_EQ(lo.image_ptr, std::size_t{0});
    CHECK_EQ(lo.buffer_size_used, sizeof(void*));
    CHECK_EQ(lo.m_size, sizeof(void*) + sizeof(std::uint32_t));
    CHECK_EQ(lo.field_C, sizeof(void*) + 2 * sizeof(std::uint32_t));
    if (sizeof(void*) == 4) {
        CHECK_EQ(sizeof(MashInfoStruct), std::size_t{0x10});
    }
}

OPENUSM_TEST(MashInfoStruct, constructor_state) {
    auto image = ramp_image(0x40);
    MashInfoStruct s(image.data(), static_cast<std::int32_t>(image.size()));

    CHECK_EQ(s.mash_image_ptr(), image.data());
    CHECK_EQ(s.buffer_size_used(), 0);
    CHECK_EQ(s.m_size(), 0x40);
    CHECK_EQ(s.field_C(), 0);
    CHECK_EQ(s.bytes_remaining(), 0x40);
}

// 0x0041F770
OPENUSM_TEST(MashInfoStruct, advance_buffer) {
    auto image = ramp_image(0x40);
    MashInfoStruct s(image.data(), 0x40);

    s.advance_buffer(0x10);
    CHECK_EQ(s.buffer_size_used(), 0x10);
    s.advance_buffer(4);
    CHECK_EQ(s.buffer_size_used(), 0x14);
    s.advance_buffer(0);
    CHECK_EQ(s.buffer_size_used(), 0x14);

    // Retail asserts >= 0; openusm ignores a negative advance rather than
    // letting the cursor walk backwards off the image.
    s.advance_buffer(-8);
    CHECK_EQ(s.buffer_size_used(), 0x14);
}

// 0x004208F0 with align == 0 -> deductive_align_buffer. On a ramp image there is
// no 0xA1 filler and offset 0 is already a multiple of 4, so this is the
// no-op fast path.
OPENUSM_TEST(MashInfoStruct, read_from_buffer_deductive_align_noop_when_aligned) {
    auto image = ramp_image(0x40);
    MashInfoStruct s(image.data(), 0x40);

    auto p = s.read_from_buffer(4, 0);
    CHECK_OK(p, "read 4 bytes with implicit alignment");
    CHECK_EQ(p.value(), image.data());
    CHECK_EQ(s.buffer_size_used(), 4);
    CHECK_EQ(int(p.value()[0]), 0);
    CHECK_EQ(int(p.value()[3]), 3);

    auto q = s.read_from_buffer(8, 0);
    CHECK_OK(q, "read 8 bytes");
    CHECK_EQ(q.value(), image.data() + 4);
    CHECK_EQ(s.buffer_size_used(), 12);
}

// 0x004208F0 with an explicit alignment.
//
// THE FIXTURE MUST BE EXPLICITLY 16-BYTE ALIGNED, and the first draft was not.
//
// This test asserts that alignment does not move offset 0 -- which is only true
// if the base address is already a multiple of the largest `align` tried (16).
// The first draft used `std::vector<std::uint8_t>::data()`, which happens to be
// 16-byte aligned on x86-64 but is NOT guaranteed to be on a 32-bit build:
// operator new only has to satisfy __STDCPP_DEFAULT_NEW_ALIGNMENT__, and on
// i686 MinGW that is 8. So for align == 16 the base was 8-aligned, align_buffer
// legitimately advanced the cursor by 8, and the pointer came back 8 bytes
// higher. The CODE was right and the FIXTURE was wrong.
//
// It stayed hidden through P2.1 because the heap layout happened to hand out a
// 16-aligned block. P2.2 added a translation unit, shifted the allocation
// pattern, and the latent assumption surfaced. A test that depends on an
// unstated platform guarantee is a test that will fail on someone else's
// machine for no reason connected to the code.
//
// So the image is now allocated in a std::vector<std::uint32_t> and offset to a
// 16-byte boundary, and the alignment is ASSERTED before the behaviour under
// test is checked -- otherwise this can regress silently again.
OPENUSM_TEST(MashInfoStruct, read_from_buffer_explicit_align_at_offset_zero) {
    std::vector<std::uint32_t> storage(32, 0u);
    auto* const raw = reinterpret_cast<std::uint8_t*>(storage.data());
    // Round UP to the next 16-byte boundary.
    const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(raw);
    const std::size_t skip = (16u - (addr % 16u)) % 16u;
    auto* const image = raw + skip;

    // Control: if this fails, the fixture is broken and the assertions below
    // would be testing nothing.
    CHECK_MSG(reinterpret_cast<std::uintptr_t>(image) % 16u == 0u,
              "fixture base is 16-byte aligned");

    for (int align : {1, 2, 4, 8, 16}) {
        MashInfoStruct t(image, 0x40);
        auto p = t.read_from_buffer(4, align);
        CHECK_OK(p, "explicit align at offset 0");
        CHECK_EQ(p.value(), image);
        CHECK_EQ(t.buffer_size_used(), 4);
    }
}

OPENUSM_TEST(MashInfoStruct, read_from_buffer_rejects_out_of_bounds) {
    auto image = ramp_image(0x20);
    MashInfoStruct s(image.data(), 0x20);

    CHECK_ERR(s.read_from_buffer(0x21, 0), Error::TruncatedInput,
              "read past the end");
    CHECK_ERR(s.read_from_buffer(-1, 0), Error::NegativeSize, "negative size");
    // The failed reads must not have advanced the cursor.
    CHECK_EQ(s.buffer_size_used(), 0);

    auto ok = s.read_from_buffer(0x20, 0);
    CHECK_OK(ok, "read exactly the whole image");
    CHECK_EQ(s.buffer_size_used(), 0x20);
    CHECK_ERR(s.read_from_buffer(1, 0), Error::TruncatedInput,
              "read after the image is exhausted");
}

// 0x0041F780 - deductive_align_buffer skips the 0xA1 filler run, then rounds
// DOWN to a multiple of 4.
//
// Both halves matter, and the second one is counter-intuitive: after the scan
// stops on the first non-filler byte, the offset is truncated DOWN to a 4
// multiple, not rounded up to one. For a well-formed packed stream the two
// coincide, because the packer only inserts filler in order to land the payload
// on a 4-boundary in the first place. For a stream where they do not coincide,
// the cursor lands back inside the filler.
//
// An earlier version of this test asserted that reading after the filler lands
// on the payload. It does not. The tests below assert what the retail code
// actually computes.
OPENUSM_TEST(MashInfoStruct, deductive_align_absorbs_a_full_filler_run) {
    // Well-formed: 1 real byte, 7 filler bytes, data at a 4-boundary.
    std::vector<std::uint8_t> image(0x20, 0x00);
    image[0] = 0x11;
    for (std::size_t i = 1; i < 8; ++i) image[i] = 0xA1;
    image[8] = 0x22;

    MashInfoStruct s(image.data(), static_cast<std::int32_t>(image.size()));
    s.advance_buffer(1);

    // The scan runs 1 -> 8, and 8 is already a multiple of 4, so the round-down
    // is a no-op. Every filler byte is absorbed.
    CHECK_OK(s.deductive_align_buffer(), "absorb a full filler run");
    CHECK_EQ(s.buffer_size_used(), 8);

    // A second call is stable: the scan starts at 8, stops immediately on the
    // non-filler byte there, and 8 % 4 == 0.
    CHECK_OK(s.deductive_align_buffer(), "idempotent once absorbed");
    CHECK_EQ(s.buffer_size_used(), 8);
}

OPENUSM_TEST(MashInfoStruct, deductive_align_rounds_down_not_up) {
    // 4 real bytes, 6 filler bytes, first non-filler byte at offset 10.
    // The scan lands on 10; 10 is NOT a multiple of 4, so the offset is
    // truncated DOWN to 8. Retail computes 4 * (10 / 4) = 8, not 12.
    std::vector<std::uint8_t> image(0x20, 0x00);
    image[0] = 0xDE;
    image[1] = 0xAD;
    image[2] = 0xBE;
    image[3] = 0xEF;
    for (std::size_t i = 4; i < 10; ++i) image[i] = 0xA1;
    image[10] = 0x11;
    image[11] = 0x22;

    MashInfoStruct s(image.data(), static_cast<std::int32_t>(image.size()));
    s.advance_buffer(4);
    CHECK_OK(s.deductive_align_buffer(), "scan 4 -> 10");
    CHECK_EQ(s.buffer_size_used(), 8);

    // Reading goes through deductive_align_buffer again (align == 0), which
    // rescans from 8, stops at 10, and truncates back to 8 -- so the pointer
    // handed back points at the last two filler bytes, not at the payload.
    // This is faithful to retail and is precisely why a packed stream keeps
    // payloads on 4-boundaries.
    auto p = s.read_from_buffer(2, 0);
    CHECK_OK(p, "read after a partial filler run");
    CHECK_EQ(p.value(), image.data() + 8);
    CHECK_EQ(int(p.value()[0]), 0xA1);
    CHECK_EQ(int(p.value()[1]), 0xA1);
    CHECK_EQ(s.buffer_size_used(), 10);

    // A second read from 10 has nowhere to go: the rescan truncates 10 back to
    // 8, which is behind the cursor. Retail asserts new_used >= buffer_size_used
    // and would abort here; openusm reports it instead of aborting.
    CHECK_ERR(s.read_from_buffer(2, 0), Error::MisalignedOffset,
              "deductive align refuses to rewind the cursor");
    CHECK_EQ(s.buffer_size_used(), 10);
}

OPENUSM_TEST(MashInfoStruct, deductive_align_partial_filler_absorbs_only_one_byte) {
    // 3 real bytes then filler: the scan runs 3 -> 6, and 6 truncates DOWN to 4.
    // So only ONE of the three filler bytes is absorbed and the cursor lands
    // back on filler. An earlier version of this test expected 0, having
    // assumed the round-down reached the cursor itself; 6 - (6 % 4) == 2 and
    // 3 + 1 == 4, which is where the cursor actually lands.
    std::vector<std::uint8_t> image(0x10, 0x00);
    image[0] = 0x01;
    image[1] = 0x02;
    image[2] = 0x03;
    image[3] = 0xA1;
    image[4] = 0xA1;
    image[5] = 0xA1;
    image[6] = 0x99;

    MashInfoStruct s(image.data(), static_cast<std::int32_t>(image.size()));
    s.advance_buffer(3);
    CHECK_OK(s.deductive_align_buffer(), "scan 3 -> 6, truncate to 4");
    CHECK_EQ(s.buffer_size_used(), 4);
    CHECK_EQ(int(image[static_cast<std::size_t>(s.buffer_size_used())]), 0xA1);
    // still filler, as above
}

// ---------------------------------------------------------------------------
// align_buffer rounds the cursor UP.
//
// The mask is `~(a2-1) & (v2 + (a2-1))`, which is the round-UP idiom, not the
// round-down one. An earlier reading of this function had it backwards and
// predicted a negative-length memset; these tests are the falsification, and
// they are exhaustive over every residue class rather than sampled, because a
// direction error is exactly the kind of bug a sampled test misses.
// ---------------------------------------------------------------------------


// Exhaustive: for every power-of-two alignment and every residue class, the
// delta is either 0 (aligned) or positive. Never negative, never backward.
OPENUSM_TEST(MashInfoStruct, align_buffer_rounds_up_never_backward) {
    for (int align : {1, 2, 4, 8, 16, 32, 64, 128}) {
        AlignedBlock block;
        for (int residue = 0; residue < align; ++residue) {
            std::uint8_t* const base = block.base() + residue;
            MashInfoStruct s(base, 0x400);
            auto d = s.align_buffer(align);
            CHECK_OK(d, "align_buffer on a deliberately offset base");

            if (residue == 0) {
                CHECK_EQ(d.value(), 0);
                CHECK_EQ(s.buffer_size_used(), 0);
            } else {
                // Forward by exactly the amount needed to reach the next
                // multiple, and land on one.
                const int expected = align - residue;
                CHECK_EQ(d.value(), expected);
                CHECK_EQ(s.buffer_size_used(), expected);
                CHECK_EQ(reinterpret_cast<std::uintptr_t>(base + expected) &
                             static_cast<std::uintptr_t>(align - 1),
                         std::uintptr_t{0});
            }
        }
    }
}

// A non-power-of-two `align` is rejected rather than silently producing a
// meaningless mask. Retail has no such guard; openusm does. align == 0 is the
// dangerous case, since ~(-1) == 0 would set the cursor to nullptr.
OPENUSM_TEST(MashInfoStruct, align_buffer_rejects_non_power_of_two) {
    AlignedBlock block;
    MashInfoStruct s(block.base(), 0x400);
    for (int align : {0, 3, 5, 6, 7, 9, 12, 100}) {
        CHECK_ERR(s.align_buffer(align), Error::MisalignedOffset,
                  "non-power-of-two align");
    }
    CHECK_EQ(s.buffer_size_used(), 0);
}
// The 0xA1 fill is the packer side of the same scheme deductive_align_buffer
// reads. VERIFIED literal from src/mash/pc/src/mash_info_struct.cpp line 70:
//
//     if (g_is_the_packer()) std::memset(v2, 0xA1u, v3 - v2);
//
// Since align_buffer rounds UP, v3 - v2 is a forward gap of 0..align-1 bytes and
// the memset length is always sane. Two runs from the same base, differing only
// in the flag, so the byte difference IS the flag.
OPENUSM_TEST(MashInfoStruct, packer_fills_the_upward_gap_with_0xA1) {
    CHECK_EQ(int(openusm::mash::kPackerFillByte), 0xA1);

    auto run = [](bool packer) {
        AlignedBlock block;
        auto* const base = block.base() + 1;   // 1 past a 0x1000 boundary
        std::memset(base, 0xCC, 0x100);
        const std::vector<std::uint8_t> before(base, base + 0x100);

        MashInfoStruct::set_is_packer(packer);
        MashInfoStruct s(base, 0x100);
        auto d = s.align_buffer(16);

        struct Result {
            std::vector<std::uint8_t> bytes;
            std::vector<std::uint8_t> after;
            int delta = -1;
            int used = -1;
        };
        Result out;
        if (d) {
            out.delta = d.value();
            out.used = s.buffer_size_used();
            out.after.assign(base, base + 0x100);
        }
        out.bytes = before;
        return out;
    };

    const auto off = run(false);
    const auto on = run(true);
    MashInfoStruct::set_is_packer(false);  // restore for the rest of the suite

    // Both runs move the cursor by the same amount: align 1 -> 16 is +15.
    CHECK_EQ(off.delta, 15);
    CHECK_EQ(on.delta, 15);
    CHECK_EQ(off.used, 15);
    CHECK_EQ(on.used, 15);

    // Packer off: byte-for-byte unchanged.
    CHECK_BYTES_EQ_PTR(off.after.data(), off.bytes.data(), 0x100);

    // Packer on: exactly the first 15 bytes became 0xA1.
    for (std::size_t i = 0; i < 15; ++i) CHECK_EQ(int(on.after[i]), 0xA1);
    for (std::size_t i = 15; i < 0x100; ++i) CHECK_EQ(int(on.after[i]), 0xCC);
    CHECK_BYTES_EQ_PTR(on.after.data() + 15, on.bytes.data() + 15, 0x100 - 15);

    // And the two runs differ from each other only inside the gap.
    CHECK_EQ(int(on.after[14]), 0xA1);
    CHECK_EQ(int(off.after[14]), 0xCC);
    CHECK_EQ(int(on.after[15]), int(off.after[15]));
}

// The packer flag is the only global mutable state in this class, so its
// contract is worth pinning: it is process-wide, it round-trips, and it is
// OFF by default. VERIFIED literal 0xA1 from
// src/mash/pc/src/mash_info_struct.cpp line 70.
//
// The byte-level consequence of the flag -- filling the upward alignment gap
// with 0xA1 -- is covered by packer_fills_the_upward_gap_with_0xA1 above.
OPENUSM_TEST(MashInfoStruct, packer_flag_round_trips_and_is_restored) {
    CHECK_EQ(int(openusm::mash::kPackerFillByte), 0xA1);

    // Deterministic base, so align_buffer(16) is a provable no-op.
    AlignedBlock block;
    std::memset(block.base(), 0xCC, 0x40);
    const std::vector<std::uint8_t> pristine(block.base(), block.base() + 0x40);

    MashInfoStruct s(block.base(), 0x40);

    // Flag off: the cursor does not move and no byte is written.
    MashInfoStruct::set_is_packer(false);
    CHECK_FALSE(MashInfoStruct::is_packer());
    auto d = s.align_buffer(16);
    CHECK_OK(d, "align with packer off");
    CHECK_EQ(d.value(), 0);
    CHECK_EQ(s.buffer_size_used(), 0);
    CHECK_BYTES_EQ_PTR(block.base(), pristine.data(), 0x40);

    // Flag on: still round-trips. The no-op above means no fill happens either
    // way, so the bytes are unchanged here too.
    MashInfoStruct::set_is_packer(true);
    CHECK_TRUE(MashInfoStruct::is_packer());
    CHECK_EQ(s.buffer_size_used(), 0);
    CHECK_BYTES_EQ_PTR(block.base(), pristine.data(), 0x40);

    // Flag off again: the cursor still has not moved.
    MashInfoStruct::set_is_packer(false);
    CHECK_FALSE(MashInfoStruct::is_packer());
    CHECK_EQ(s.buffer_size_used(), 0);
}

OPENUSM_TEST(MashInfoStruct, null_image_is_rejected) {
    MashInfoStruct s(nullptr, 0x40);
    CHECK_ERR(s.read_from_buffer(4, 0), Error::ReadFailed, "null image");
    CHECK_ERR(s.align_buffer(4), Error::ReadFailed, "null image align");
    CHECK_ERR(s.deductive_align_buffer(), Error::ReadFailed, "null image deductive");
}

OPENUSM_TEST(MashInfoStruct, cursor_survives_a_full_sweep) {
    // Walk the whole image in 4-byte steps and confirm the cursor lands exactly
    // on the end, having read every byte exactly once.
    auto image = ramp_image(0x40);
    MashInfoStruct s(image.data(), 0x40);

    std::size_t seen = 0;
    while (s.bytes_remaining() > 0) {
        auto p = s.read_from_buffer(4, 4);
        CHECK_OK(p, "sweep step");
        CHECK_EQ(p.value(), image.data() + seen);
        for (int i = 0; i < 4; ++i) {
            CHECK_EQ(int(p.value()[i]), int(seen) + i);
        }
        seen += 4;
    }
    CHECK_EQ(seen, std::size_t{0x40});
    CHECK_EQ(s.buffer_size_used(), 0x40);
    CHECK_EQ(s.bytes_remaining(), 0);
}
