// ---------------------------------------------------------------------------
// openusm - tests for the RETAIL string hash (P2.1)
//
// Every expected value here is either a real dictionary pair recovered in P1.2
// or a behaviour that P1.2 measured directly. Nothing is derived from the
// implementation: if the C++ and the values disagreed, the test would be the
// thing that is wrong, and that is the point of writing the numbers out.
//
// Provenance of the dictionary vectors: string_hash_dictionary.bin ships in the
// retail PC install (8,096,228 bytes) and was VERIFIED in P1.2 at 142,235 /
// 142,235 pairs with 0 mismatches. The five names below are a sample of it.
// ---------------------------------------------------------------------------
#include <string>

#include "core/retail_string_hash.h"
#include "test_harness.h"

using openusm::RetailStringHash;
using openusm::retail_ascii_lower;
using openusm::retail_hash;
using openusm::retail_hash_bytes;

namespace {

constexpr RetailStringHash kEmpty = 0x00000000u;

}  // namespace

// --- VERIFIED dictionary pairs ------------------------------------------------

OPENUSM_TEST(RetailStringHash, dictionary_ultimate_spiderman) {
    CHECK_EQ(retail_hash("ultimate_spiderman"), 0x1189AB87u);
}

OPENUSM_TEST(RetailStringHash, dictionary_gmu_mns) {
    CHECK_EQ(retail_hash("gmu_mns"), 0xFF6BE776u);
}

OPENUSM_TEST(RetailStringHash, dictionary_allanims) {
    CHECK_EQ(retail_hash("allanims"), 0x0189D651u);
}

OPENUSM_TEST(RetailStringHash, dictionary_combat_state) {
    CHECK_EQ(retail_hash("combat_state"), 0x5DC44F76u);
}

OPENUSM_TEST(RetailStringHash, dictionary_gss_carb_getin_df) {
    CHECK_EQ(retail_hash("gss_carb_getin_df"), 0xD265EE23u);
}

// --- the fold ----------------------------------------------------------------

OPENUSM_TEST(RetailStringHash, empty_string_is_the_seed) {
    CHECK_EQ(retail_hash(""), kEmpty);
    CHECK_EQ(retail_hash(std::string_view{}), kEmpty);
    CHECK_EQ(retail_hash_bytes(nullptr, 0), kEmpty);
}

OPENUSM_TEST(RetailStringHash, uppercase_folds_to_lowercase) {
    CHECK_EQ(retail_hash("ALLANIMS"), retail_hash("allanims"));
    CHECK_EQ(retail_hash("AbC"), retail_hash("abc"));
    CHECK_EQ(retail_hash("A"), retail_hash("a"));
}

OPENUSM_TEST(RetailStringHash, lowercase_is_a_passthrough) {
    // Measured behaviour: a character already in 'a'..'z' is added unmodified.
    // This is not an identity claim about the function -- it is a claim that
    // the fold leaves those bytes alone.
    for (char c = 'a'; c <= 'z'; ++c) {
        CHECK_EQ(retail_ascii_lower(c), c);
    }
}

OPENUSM_TEST(RetailStringHash, fold_boundaries_are_exclusive) {
    // '@' is 0x40, one below 'A'. '[' is 0x5B, one above 'Z'. Neither is
    // folded, and both are hashed as their own byte value. This pins the
    // 'A'..'Z' range exactly; a stray tolower() would move these.
    CHECK_EQ(retail_ascii_lower('@'), '@');
    CHECK_EQ(retail_ascii_lower('['), '[');
    CHECK_EQ(retail_hash("@"), 0x00000040u);
    CHECK_EQ(retail_hash("["), 0x0000005Bu);
}

OPENUSM_TEST(RetailStringHash, non_alphabet_ascii_is_hashed_verbatim) {
    // Digits, underscore, dot, hyphen, space, slash, backslash and the tilde
    // all pass through untouched. Resource names in the corpus are full of
    // these, so the fold must not disturb them.
    const char* passthrough = "0123456789_.-/ ~!";
    for (const char* p = passthrough; *p != '\0'; ++p) {
        CHECK_EQ(retail_ascii_lower(*p), *p);
    }
    CHECK_EQ(retail_hash("a_b-c.d"), 0x0F72D2C4u);
}

// --- the recurrence ----------------------------------------------------------

OPENUSM_TEST(RetailStringHash, one_and_two_character_values) {
    // res = c + 33*res, res starting at 0, so a single char IS its code point
    // and two chars are 33*a + b. Written out rather than recomputed, so a
    // change to the multiplier or the fold is caught here.
    CHECK_EQ(retail_hash("a"), 0x00000061u);
    CHECK_EQ(retail_hash("ab"), 0x00000CE3u);
    CHECK_EQ(retail_hash("abc"), 0x0001A9A6u);
}

OPENUSM_TEST(RetailStringHash, order_matters) {
    // Not a commutative sum. P1.6 found PCANIM permutations are a real
    // population, so a hash that ignored order would be a plausible-looking
    // but wrong function.
    CHECK_NE(retail_hash("ab"), retail_hash("ba"));
}

OPENUSM_TEST(RetailStringHash, embedded_nul_is_a_real_byte) {
    // The retail function folds over a character COUNT, not a C string, so a
    // NUL inside the range contributes 33*res. This is why the length-explicit
    // overloads exist and why retail_hash(const char*) is a distinct entry
    // point from retail_hash(std::string_view).
    const char with_nul[2] = {'a', '\0'};
    CHECK_EQ(retail_hash_bytes(with_nul, 2), 0x00000C81u);
    CHECK_NE(retail_hash_bytes(with_nul, 2), retail_hash("a"));
    // The const char* overload stops at the NUL, so it must agree with "a".
    CHECK_EQ(retail_hash(with_nul), retail_hash("a"));
}

OPENUSM_TEST(RetailStringHash, nul_only_string_is_zero) {
    const char nul[1] = {'\0'};
    CHECK_EQ(retail_hash_bytes(nul, 1), kEmpty);
    CHECK_EQ(retail_hash(nul), kEmpty);
}

OPENUSM_TEST(RetailStringHash, nullptr_is_treated_as_empty) {
    CHECK_EQ(retail_hash(static_cast<const char*>(nullptr)), kEmpty);
}

OPENUSM_TEST(RetailStringHash, high_bytes_are_not_folded) {
    // Bytes >= 0x80 are hashed as unsigned values. A signed char here would
    // make res - 1 instead of 255, which is exactly the class of bug this
    // case exists to catch.
    const char high[2] = {static_cast<char>(0x80), static_cast<char>(0xFF)};
    const std::uint32_t expect = static_cast<std::uint32_t>(0xFF) +
                                 33u * static_cast<std::uint32_t>(0x80);
    CHECK_EQ(retail_hash_bytes(high, 2), expect);
}

OPENUSM_TEST(RetailStringHash, long_string_does_not_truncate) {
    const std::string long_name(200, 'x');
    CHECK_EQ(retail_hash(long_name), 0xF35761C0u);
}

// --- constexpr / link-time properties ----------------------------------------

OPENUSM_TEST(RetailStringHash, is_usable_in_constant_expressions) {
    // The function is constexpr so a resource key can be a compile-time
    // constant rather than something every caller has to compute.
    static_assert(retail_hash("gmu_mns") == 0xFF6BE776u,
                  "retail hash must be usable in a constant expression");
    constexpr RetailStringHash kAllanims = retail_hash("allanims");
    CHECK_EQ(kAllanims, 0x0189D651u);
}

OPENUSM_TEST(RetailStringHash, std_string_and_string_view_agree) {
    // Overload consistency: the three entry points must not diverge, or a
    // lookup would depend on which container the name arrived in.
    const std::string s = "ultimate_spiderman";
    CHECK_EQ(retail_hash(s), retail_hash(std::string_view(s)));
    CHECK_EQ(retail_hash(s), retail_hash(s.c_str()));
}
