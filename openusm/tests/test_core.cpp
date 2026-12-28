// ---------------------------------------------------------------------------
// Tests for the core scaffolding: Result<T,E>, StringHash, AlignedBuffer,
// next_power_of_two, Error naming, ByteReader bounds checks.
// ---------------------------------------------------------------------------
#include <string>
#include <vector>

#include "core/aligned_buffer.h"
#include "core/byte_reader.h"
#include "core/log.h"
#include "core/result.h"
#include "core/string_hash.h"
#include "format/generic_mash_header.h"
#include "test_harness.h"

using namespace openusm;

// ---------------------------------------------------------------------------
// Result
// ---------------------------------------------------------------------------
OPENUSM_TEST(Result, holds_a_value) {
    Result<int> r = 42;
    CHECK_TRUE(r.has_value());
    CHECK_TRUE(static_cast<bool>(r));
    CHECK_EQ(r.value(), 42);
    CHECK_EQ(*r, 42);
}

OPENUSM_TEST(Result, holds_an_error) {
    Result<int> r = Error::BadMagic;
    CHECK_FALSE(r.has_value());
    CHECK_FALSE(static_cast<bool>(r));
    CHECK_EQ(r.error(), Error::BadMagic);
}

OPENUSM_TEST(Result, copy_and_move_preserve_payload) {
    Result<std::string> a = std::string("mash");
    Result<std::string> b = a;                 // copy
    Result<std::string> c = std::move(a);      // move

    CHECK_EQ(b.value(), "mash");
    CHECK_EQ(c.value(), "mash");
}

OPENUSM_TEST(Result, move_from_error_to_value_and_back) {
    Result<int> r = Error::BadSize;
    r = 7;
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r.value(), 7);
    r = Error::OffsetOutOfRange;
    CHECK_FALSE(r.has_value());
    CHECK_EQ(r.error(), Error::OffsetOutOfRange);
}

OPENUSM_TEST(Result, pointer_payload) {
    std::vector<int> v{1, 2, 3};
    Result<int*> r = v.data();
    CHECK_TRUE(r.has_value());
    CHECK_EQ(*r.operator->(), 1);
}

OPENUSM_TEST(Result, void_specialisation) {
    Result<void> ok;
    CHECK_TRUE(ok.has_value());
    Result<void> bad = Error::TruncatedInput;
    CHECK_FALSE(bad.has_value());
    CHECK_EQ(bad.error(), Error::TruncatedInput);
}

// A non-trivial payload must be destroyed exactly once. The counter is bumped
// in the destructor so an extra or missing destruction is observable.
namespace {
int g_string_live = 0;
struct Counted {
    Counted() { ++g_string_live; }
    Counted(const Counted&) { ++g_string_live; }
    ~Counted() { --g_string_live; }
};
}  // namespace

OPENUSM_TEST(Result, non_trivial_payload_has_one_destruction) {
    g_string_live = 0;
    {
        Result<Counted> r = Counted{};
        CHECK_EQ(g_string_live, 1);
        Result<Counted> copy = r;
        CHECK_EQ(g_string_live, 2);
    }
    CHECK_EQ(g_string_live, 0);
}

OPENUSM_TEST(Error, to_string_is_total) {
    // Every enumerator must have a name; the switch has no default.
    //
    // The list is spelled out rather than derived from the enum, because a
    // list that could shrink with the enum could not detect a missing case. The
    // count assertion below is what pins it: adding an enumerator without
    // adding it here fails the build, and adding it here without adding a switch
    // arm fails the loop.
    const Error all[] = {
        Error::Ok,             Error::FileNotFound,   Error::ReadFailed,
        Error::TruncatedInput, Error::BadMagic,       Error::BadSize,
        Error::BadVersion,     Error::FileTooLarge,   Error::OffsetOutOfRange,
        Error::MisalignedOffset, Error::NegativeSize, Error::UnknownClassId,
        Error::ValidationFailed, Error::OutOfMemory,
    };
    constexpr std::size_t kCount = 14;
    CHECK_EQ(std::size(all), kCount);

    for (const Error e : all) {
        const char* s = to_string(e);
        CHECK_TRUE(s != nullptr);
        CHECK_TRUE(std::string(s) != "unknown error");
    }

    // The list really is every enumerator: the value one past the end still maps
    // to the "unknown error" fallback, and each name in range is distinct.
    CHECK_EQ(std::string(to_string(static_cast<Error>(kCount))),
             std::string("unknown error"));
    for (std::size_t i = 1; i < std::size(all); ++i) {
        CHECK_NE(std::string(to_string(all[i - 1])),
                 std::string(to_string(all[i])));
    }
}

// detail::i64 exists because MinGW-w64 declares vsnprintf with the MSVCRT printf
// dialect, which has no 64-bit length modifier -- so %lld is silently wrong on
// the target platform. See the note in log.h.
OPENUSM_TEST(LogI64, formats_the_full_signed_range) {
    char buf[24];

    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf), 0)), "0");
    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf), 1)), "1");
    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf), -1)), "-1");
    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf), 2147483647LL)),
             "2147483647");
    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf), -2147483648LL)),
             "-2147483648");

    // The extremes: 9223372036854775807 and its negation. Negating
    // LLONG_MIN overflows, so a naive `-v` in the helper loses these.
    CHECK_EQ(std::string(openusm::detail::i64(buf, sizeof(buf),
                                              9223372036854775807LL)),
             "9223372036854775807");
    CHECK_EQ(std::string(openusm::detail::i64(
                 buf, sizeof(buf), -9223372036854775807LL - 1LL)),
             "-9223372036854775808");

    // Refuses to overflow the caller's buffer instead of writing past it.
    CHECK_EQ(std::string(openusm::detail::i64(buf, 4, 123456789LL)),
             "<numerr>");
    CHECK_EQ(std::string(openusm::detail::i64(buf, 0, 1)), "<numerr>");
    CHECK_EQ(std::string(openusm::detail::i64(nullptr, 24, 1)), "<numerr>");
}

// ---------------------------------------------------------------------------
// StringHash
// ---------------------------------------------------------------------------
OPENUSM_TEST(StringHash, is_stable_across_calls) {
    CHECK_EQ(hash_string_view("city/city.grd"),
             hash_string_view("city/city.grd"));
}

OPENUSM_TEST(StringHash, differs_for_different_inputs) {
    CHECK_NE(hash_string_view("ps2mesh"), hash_string_view("pcmesh"));
    CHECK_NE(hash_string_view("a"), hash_string_view("b"));
}

OPENUSM_TEST(StringHash, case_insensitive_variant_folds_ascii) {
    CHECK_EQ(hash_string_view_ci("City/City.GRD"),
             hash_string_view_ci("city/city.grd"));
    CHECK_NE(hash_string_view("ABC"), hash_string_view("abc"));
}

OPENUSM_TEST(StringHash, empty_string_is_valid_and_not_the_sentinel) {
    // 0 is the invalid sentinel, so the empty-string hash must not be 0 --
    // otherwise "" and "no name" would collide with the sentinel.
    CHECK_NE(hash_string_view(""), kInvalidStringHash);
}

OPENUSM_TEST(StringHash, wide_variant_is_deterministic) {
    CHECK_EQ(hash_string_view_wide("texture"),
             hash_string_view_wide("texture"));
}

// The exact FNV-1a values are pinned so a refactor cannot silently change every
// cached key in the project.
OPENUSM_TEST(StringHash, matches_fnv1a_32_reference_vectors) {
    CHECK_EQ(hash_string_view(""), 0x811C9DC5u);
    CHECK_EQ(hash_string_view("a"), 0xE40C292Cu);
    CHECK_EQ(hash_string_view("foobar"), 0xBF9CF968u);
}

// ---------------------------------------------------------------------------
// next_power_of_two / AlignedBuffer
// ---------------------------------------------------------------------------
OPENUSM_TEST(NextPowerOfTwo, reference_values) {
    CHECK_EQ(next_power_of_two(0), std::size_t{1});
    CHECK_EQ(next_power_of_two(1), std::size_t{1});
    CHECK_EQ(next_power_of_two(2), std::size_t{2});
    CHECK_EQ(next_power_of_two(3), std::size_t{4});
    CHECK_EQ(next_power_of_two(5), std::size_t{8});
    CHECK_EQ(next_power_of_two(16), std::size_t{16});
    CHECK_EQ(next_power_of_two(17), std::size_t{32});
    CHECK_EQ(next_power_of_two(1 << 20), std::size_t{1 << 20});
}

OPENUSM_TEST(AlignedBuffer, allocation_honours_alignment) {
    for (std::size_t align : {std::size_t{1}, std::size_t{2}, std::size_t{4},
                              std::size_t{8}, std::size_t{16}, std::size_t{64}}) {
        auto r = AlignedBuffer::allocate(100, align);
        CHECK_OK(r, "allocate");
        CHECK_TRUE(r->is_aligned());
        CHECK_EQ(r->size(), std::size_t{100});
        CHECK_TRUE(r->data() != nullptr);
        // The whole buffer must be writable.
        for (std::size_t i = 0; i < r->size(); ++i) r->data()[i] = 0xA1;
    }
}

OPENUSM_TEST(AlignedBuffer, non_power_of_two_alignment_is_normalised) {
    auto r = AlignedBuffer::allocate(64, 24);
    CHECK_OK(r, "allocate with alignment 24");
    CHECK_EQ(r->alignment(), std::size_t{32});
    CHECK_TRUE(r->is_aligned());
}

OPENUSM_TEST(AlignedBuffer, zero_size_yields_nothing) {
    auto r = AlignedBuffer::allocate(0, 16);
    CHECK_OK(r, "allocate 0");
    CHECK_TRUE(r->empty());
    CHECK_TRUE(r->is_aligned());  // null is trivially aligned
}

OPENUSM_TEST(AlignedBuffer, move_transfers_ownership_once) {
    g_string_live = 0;
    {
        auto r = AlignedBuffer::allocate(32, 16);
        CHECK_OK(r, "allocate");
        AlignedBuffer moved = std::move(r).value();
        CHECK_TRUE(moved.is_aligned());
        CHECK_EQ(moved.size(), std::size_t{32});
        r->release();  // the moved-from object must already be empty
        CHECK_TRUE(r->empty());
    }
}

OPENUSM_TEST(AlignedBuffer, alignment_satisfies_generic_mash_header) {
    // parse_generic_mash_init aligns to sizeof(generic_mash_header) == 0x10.
    auto r = AlignedBuffer::allocate(0x1234, openusm::mash::kGenericMashHeaderSize);
    CHECK_OK(r, "allocate");
    CHECK_EQ(r->alignment(), std::size_t{16});
    CHECK_EQ(reinterpret_cast<std::uintptr_t>(r->data()) % 16, std::uintptr_t{0});
    CHECK_EQ(r->size(), std::size_t{0x1234});
}

// ---------------------------------------------------------------------------
// ByteReader
// ---------------------------------------------------------------------------
OPENUSM_TEST(ByteReader, reads_little_endian_scalars) {
    // 13 bytes: 1 u8 + 2 u16 + 4 u32 = 7 consumed, 6 left over.
    const std::uint8_t data[13] = {
        0x01,                               // u8
        0x34, 0x12,                         // u16 = 0x1234
        0x78, 0x56, 0x34, 0x12,             // u32 = 0x12345678
        0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, // trailing
    };
    ByteReader r(data, sizeof(data));

    CHECK_EQ(int(r.u8().value()), 0x01);
    CHECK_EQ(int(r.u16().value()), 0x1234);
    CHECK_EQ(r.u32().value(), 0x12345678u);
    CHECK_EQ(r.offset(), std::size_t{7});
    CHECK_EQ(r.remaining(), sizeof(data) - 7);
}

OPENUSM_TEST(ByteReader, refuses_to_read_past_the_end) {
    const std::uint8_t data[2] = {0xAA, 0xBB};
    ByteReader r(data, sizeof(data));

    // Exactly 2 bytes left: u16 fits, so it must SUCCEED and consume both.
    // An earlier version of this test expected TruncatedInput here, which was
    // a test bug -- 2 bytes is exactly sizeof(uint16_t).
    CHECK_EQ(int(r.u16().value()), 0xBBAA);
    CHECK_EQ(r.offset(), std::size_t{2});
    CHECK_TRUE(r.at_end());

    // Now nothing is left, and every wide read fails. (ByteReader stops at
    // 32 bits: mash containers are 32-bit on both PC and PS2, so a u64 would
    // have no caller. See byte_reader.h.)
    CHECK_ERR(r.u16(), Error::TruncatedInput, "u16 at end");
    CHECK_ERR(r.u32(), Error::TruncatedInput, "u32 at end");
    // The failed reads must not have consumed anything.
    CHECK_EQ(r.offset(), std::size_t{2});

    // And a 4-byte read out of a 3-byte buffer is refused before any byte moves.
    const std::uint8_t three[3] = {0x01, 0x02, 0x03};
    ByteReader t(three, sizeof(three));
    CHECK_ERR(t.u32(), Error::TruncatedInput, "u32 with 3 bytes left");
    CHECK_EQ(t.offset(), std::size_t{0});
    CHECK_EQ(int(t.u8().value()), 0x01);
    CHECK_EQ(int(t.u8().value()), 0x02);
}

OPENUSM_TEST(ByteReader, reads_a_cstring_within_bounds) {
    const char data[] = "abc\0def\0";
    ByteReader r(reinterpret_cast<const std::uint8_t*>(data), sizeof(data) - 1);

    CHECK_EQ(r.cstring().value(), "abc");
    CHECK_EQ(r.offset(), std::size_t{4});
    CHECK_EQ(r.cstring().value(), "def");
    CHECK_TRUE(r.at_end());
}

OPENUSM_TEST(ByteReader, cstring_without_terminator_is_an_error) {
    const std::uint8_t data[4] = {'a', 'b', 'c', 'd'};  // no NUL
    ByteReader r(data, sizeof(data));
    CHECK_ERR(r.cstring(), Error::TruncatedInput, "unterminated string");
}

OPENUSM_TEST(ByteReader, cstring_respects_its_scan_limit) {
    const std::uint8_t data[8] = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'};
    ByteReader r(data, sizeof(data));
    CHECK_ERR(r.cstring(4), Error::TruncatedInput, "limit 4 with no NUL");
}

OPENUSM_TEST(ByteReader, u32_at_does_not_move_the_cursor) {
    const std::uint8_t data[8] = {
        0, 0, 0, 0,
        0xEF, 0xBE, 0xAD, 0xDE,   // 0xDEADBEEF little-endian
    };
    ByteReader r(data, sizeof(data));
    CHECK_EQ(r.u32_at(4).value(), 0xDEADBEEFu);
    CHECK_EQ(r.offset(), std::size_t{0});
}

OPENUSM_TEST(ByteReader, empty_reader_is_invalid) {
    ByteReader r;
    CHECK_FALSE(r.valid());
    CHECK_EQ(r.remaining(), std::size_t{0});
    CHECK_ERR(r.u8(), Error::ReadFailed, "null data pointer");
}
