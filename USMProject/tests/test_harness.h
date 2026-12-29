// ---------------------------------------------------------------------------
// openusm - test harness
//
// Written from scratch on purpose. USM_src_code-main/third_party/googletest is
// absent, and USMProject/ must never depend on the decompiled tree -- including
// for its test framework. A failure aborts the current test case (by throwing)
// and the remaining cases still run, so one break does not hide the rest.
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "core/result.h"

namespace openusm_test {

struct TestFailure {
    std::string message;
};

/// A test that could not run because a prerequisite is absent -- typically the
/// retail install, which is licensed and cannot be required of a build machine.
/// This is NOT a pass and NOT a fail: it is reported on its own line and
/// counted separately, so "66/66" can never quietly include a test that never
/// executed. Skips also print their reason, because a skipped corpus test whose
/// reason went unread is how a real regression hides.
struct TestSkip {
    std::string reason;
};

using TestFn = void (*)();

struct TestCase {
    const char* suite;
    const char* name;
    TestFn fn;
};

std::vector<TestCase>& registry();

struct Registrar {
    Registrar(const char* suite, const char* name, TestFn fn) {
        registry().push_back(TestCase{suite, name, fn});
    }
};

int run_all();

// ---- byte-level reporting --------------------------------------------------
// FAIL is recorded per test; CHECK_* aborts the current case.
void fail(const char* file, int line, const std::string& what);
/// SKIP abandons the current case without failing it. Use only for a genuinely
/// absent prerequisite, and always give the reason.
void skip(const std::string& reason);
std::string hex_dump(const void* data, std::size_t size,
                     std::size_t max_bytes = 64);

// Formats a byte-range mismatch with a hex dump of both sides, so a layout
// regression is readable without a debugger.
std::string bytes_differ(const std::uint8_t* a, const std::uint8_t* b,
                         std::size_t n, std::size_t first_bad,
                         const char* what);

// ---- comparison helpers ---------------------------------------------------
std::string to_display(int v);
std::string to_display(long v);
std::string to_display(long long v);
std::string to_display(unsigned v);
std::string to_display(unsigned long v);
std::string to_display(unsigned long long v);
std::string to_display(double v);
std::string to_display(const char* v);
std::string to_display(const std::string& v);
std::string to_display(bool v);
std::string to_display(std::uint8_t* v);
std::string to_display(const std::uint8_t* v);
std::string to_display(void* v);
std::string to_display(const void* v);
// openusm::Error has its own to_string(); route it there rather than printing
// an enum's raw integer, so a failing CHECK_EQ names the error.
std::string to_display(const openusm::Error& e);
std::string to_display(std::string_view v);

// to_display for any object that is not a scalar, a pointer or a string.
// Covers enums (including openusm::Error, which has its own overload above),
// structs and class types, and anything else the test suite compares.
template <typename T>
std::string to_display(const T& v) {
    using D = std::decay_t<T>;
    if constexpr (std::is_enum_v<D>) {
        return std::to_string(static_cast<long long>(v));
    } else if constexpr (std::is_pointer_v<D>) {
        // Only reached for pointer types without a dedicated overload. Printing
        // the address is the whole point -- a bare "<value>" for two pointers
        // that printed as identical was exactly what hid the lifetime bug this
        // harness had.
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%p",
                      static_cast<const void*>(v));
        return buf;
    } else {
        return "<value>";
    }
}

template <typename A, typename B>
std::string pair_display(const A& a, const B& b) {
    return to_display(a) + " vs " + to_display(b);
}

namespace detail {

// Equality for CHECK_EQ / CHECK_NE.
//
// Four problems are solved here rather than at every call site:
//
//  1. Unrelated pointer types. `uint32_t* == uint8_t*` is a constraint
//     violation in C++, but in a test that is almost always the intended
//     comparison (a pointer against a pointer into the same buffer). All
//     pointer types are therefore compared as `const void*`.
//  2. Pointer against integer. That is never a meaningful comparison and is
//     always a mistake in the test, so it reports unequal rather than
//     accidentally succeeding when the integer happens to be 0. The failure
//     message then prints both sides, which is where the real bug is visible.
//  3. LIFETIME. `CHECK_EQ(r.u32().value(), 0x12345678u)` is the idiomatic way to
//     write these tests, and `Result<T>::value()` returns a reference into the
//     Result. The macro must therefore *use* the values, not merely bind a
//     reference to them and use it on the next statement -- by which time the
//     temporary Result is gone. Everything below therefore happens inside a
//     function call, so the whole comparison and the whole failure message are
//     covered by one full-expression and every temporary is still alive.
//  4. Strings. A string literal decays to `const char*`, so without an explicit
//     string branch the "one side is a pointer" rule below would report
//     `std::string_view == "abc"` as never-equal -- two pointers to the same
//     text, correctly unequal as addresses, and the wrong answer.

// Anything that can be viewed as text: std::string, std::string_view,
// const char*, and string literals. Compared by CONTENT, not by address --
// `r.cstring().value() == "abc"` must be true even though the two point at
// different memory.
template <typename T>
inline constexpr bool kStringLike = std::is_convertible_v<const T&,
                                                           std::string_view>;

// Sign-tolerant equality for two non-pointer operands. The mixed-signedness
// cases are spelled out rather than delegated to a != b so that -Wsign-compare
// stays meaningful everywhere else in the tree; here it is deliberate, because
// "a length against an int literal" is ordinary in a test and never changes the
// answer, and suppressing it project-wide would hide real sign bugs.
template <typename A, typename B>
bool DoCompare(const A& a, const B& b) {
    if constexpr (std::is_signed_v<A> == std::is_signed_v<B>) {
        return a == b;
    } else if constexpr (std::is_signed_v<A>) {
        if (a < 0) return false;  // cannot equal an unsigned value
        return static_cast<std::uintmax_t>(a) ==
               static_cast<std::uintmax_t>(b);
    } else {
        if (b < 0) return false;
        return static_cast<std::uintmax_t>(a) ==
               static_cast<std::uintmax_t>(b);
    }
}

template <typename A, typename B>
bool equal(const A& a, const B& b) {
    // std::decay_t first, because the call sites arrive here as forwarding
    // references: CHECK_EQ(p, storage) deduces A = uint32_t*& and
    // B = uint8_t (&)[0x40]. is_pointer_v<> is false for both (one is a
    // reference, one is an array), so the un-decayed form silently skipped the
    // pointer branch and fell through to `a == b` on mismatched pointer types.
    using PA = std::decay_t<A>;
    using PB = std::decay_t<B>;
    if constexpr (kStringLike<A> && kStringLike<B>) {
        // Must come FIRST. A string literal decays to `const char*`, which would
        // otherwise satisfy the "one side is a pointer" branch below and report
        // a std::string_view / const char* comparison as never-equal -- two
        // pointers to the same text, correctly unequal as addresses.
        return std::string_view(a) == std::string_view(b);
    } else if constexpr (std::is_pointer_v<PA> && std::is_pointer_v<PB>) {
        return static_cast<const void*>(a) == static_cast<const void*>(b);
    } else if constexpr (std::is_pointer_v<PA> || std::is_pointer_v<PB>) {
        return false;
    } else {
        // Deliberately unsigned-vs-signed tolerant. Comparing a length against a
        // literal, or a byte count against an int, is normal in tests and the
        // sign never changes the verdict; -Wsign-compare firing on it would only
        // teach everyone to add casts that hide real sign bugs elsewhere.
        return DoCompare(a, b);
    }
}

// `a` and `b` are taken as forwarding references and forwarded on, so an
// argument that is a reference into a temporary (a Result's payload) is read
// while that temporary is still alive. A parameter of type `const A&` would
// also do -- the temporary survives to the end of the call expression -- but
// the forwarding form additionally keeps arrays and non-copyable payloads
// working without a decay or a copy.
template <typename A, typename B>
void check_eq(const char* expr, const char* file, int line, A&& a, B&& b) {
    if (equal(a, b)) return;
    fail(file, line,
         std::string("CHECK_EQ failed: ") + expr + " -- " + pair_display(a, b));
}

template <typename A, typename B>
void check_ne(const char* expr, const char* file, int line, A&& a, B&& b) {
    if (!equal(a, b)) return;
    fail(file, line,
         std::string("CHECK_NE failed: ") + expr + " -- both " + to_display(a));
}

}  // namespace detail

// Concatenates the trailing message arguments of CHECK_OK / CHECK_ERR /
// CHECK_MSG / SKIP_AT. Single-argument overloads so a message containing commas
// still works without extra parentheses.
inline std::string join(const std::string& s) { return s; }
inline std::string join(const char* s) { return s != nullptr ? s : "(null)"; }

}  // namespace openusm_test

// ---- macros ---------------------------------------------------------------
#define OPENUSM_TEST_CAT2(a, b) a##b
#define OPENUSM_TEST_CAT(a, b) OPENUSM_TEST_CAT2(a, b)

#define OPENUSM_TEST(suite_name, test_name)                                    \
    static void OPENUSM_TEST_CAT(suite_name##_##test_name, _run)();            \
    static ::openusm_test::Registrar OPENUSM_TEST_CAT(                        \
        suite_name##_##test_name, _reg)(                                      \
        #suite_name, #test_name,                                              \
        &OPENUSM_TEST_CAT(suite_name##_##test_name, _run));                    \
    static void OPENUSM_TEST_CAT(suite_name##_##test_name, _run)()

#define FAIL_AT(msg) ::openusm_test::fail(__FILE__, __LINE__, (msg))

#define SKIP_AT(reason) ::openusm_test::skip(::openusm_test::join(reason))

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) FAIL_AT("CHECK failed: " #cond);                         \
    } while (0)

#define CHECK_MSG(cond, ...)                                                  \
    do {                                                                      \
        if (!(cond)) FAIL_AT(std::string("CHECK failed: " #cond " -- ") +      \
                             ::openusm_test::join(__VA_ARGS__));              \
    } while (0)

#define CHECK_TRUE(cond) CHECK(cond)
#define CHECK_FALSE(cond) CHECK(!(cond))

// Single-expression form on purpose: see the lifetime note on detail::equal.
#define CHECK_EQ(a, b)                                                        \
    ::openusm_test::detail::check_eq(#a " == " #b, __FILE__, __LINE__, (a), (b))

#define CHECK_NE(a, b)                                                        \
    ::openusm_test::detail::check_ne(#a " != " #b, __FILE__, __LINE__, (a), (b))

// Byte-level, over objects (their address is taken). Prints a hex dump of both
// buffers on mismatch so a layout regression is immediately readable.
#define CHECK_BYTES_EQ(a, b, n)                                               \
    do {                                                                      \
        const std::uint8_t* _ba =                                             \
            reinterpret_cast<const std::uint8_t*>(&(a));                      \
        const std::uint8_t* _bb =                                             \
            reinterpret_cast<const std::uint8_t*>(&(b));                      \
        const std::size_t _n = static_cast<std::size_t>(n);                   \
        for (std::size_t _i = 0; _i < _n; ++_i) {                             \
            if (_ba[_i] != _bb[_i])                                           \
                FAIL_AT(::openusm_test::bytes_differ(                          \
                    _ba, _bb, _n, _i, #a " vs " #b));                         \
        }                                                                      \
    } while (0)

// Byte-level, over already-decayed pointers. Separate from CHECK_BYTES_EQ so
// that pointer arguments are not forced through `&`, which cannot bind to an
// rvalue.
#define CHECK_BYTES_EQ_PTR(pa, pb, n)                                         \
    do {                                                                      \
        const std::uint8_t* _pa = static_cast<const std::uint8_t*>((pa));               \
        const std::uint8_t* _pb = static_cast<const std::uint8_t*>((pb));               \
        const std::size_t _n = static_cast<std::size_t>(n);                   \
        for (std::size_t _i = 0; _i < _n; ++_i) {                             \
            if (_pa[_i] != _pb[_i])                                           \
                FAIL_AT(::openusm_test::bytes_differ(                          \
                    _pa, _pb, _n, _i, #pa " vs " #pb));                       \
        }                                                                      \
    } while (0)

// ---------------------------------------------------------------------------
// CHECK_OK   -- expression must have succeeded
// CHECK_ERR  -- expression must have failed with the given openusm::Error
// Both take a REQUIRED free-form trailing message.
//
// The message is required, not optional, and that is deliberate. ISO C++
// requires at least one argument for "...", so a message-less `CHECK_OK(r)`
// makes -Wpedantic emit "ISO C++11 requires at least one argument for the
// ...". Two ways out were tried: a `, ##__VA_ARGS__` comma-swallow (rejected --
// the tree builds with -std=c++17, where the swallow is not available and the
// swallowed comma became a syntax error), and a zero-argument `msg_tail()`
// overload (rejected -- it does not help, because the warning is raised at the
// CALL SITE during macro expansion, before overload resolution). A required
// message is also better in practice: every assertion in the suite already
// carried one, and it names the thing being asserted.
// ---------------------------------------------------------------------------
#define CHECK_OK(res, ...)                                                    \
    do {                                                                      \
        auto&& _r = (res);                                                    \
        if (!_r.has_value())                                                  \
            FAIL_AT(std::string("expected success from " #res " but got ") +  \
                    ::openusm::to_string(_r.error()) + " -- " +                \
                    ::openusm_test::join(__VA_ARGS__));                        \
    } while (0)

#define CHECK_ERR(res, expected, ...)                                         \
    do {                                                                      \
        auto&& _r = (res);                                                    \
        if (_r.has_value())                                                   \
            FAIL_AT(std::string("expected " #expected " from " #res " but it "  \
                                "succeeded") + " -- " +                        \
                    ::openusm_test::join(__VA_ARGS__));                        \
        if (_r.error() != (expected))                                         \
            FAIL_AT(std::string("expected " #expected " from " #res " but got ") +\
                    ::openusm::to_string(_r.error()) + " -- " +                \
                    ::openusm_test::join(__VA_ARGS__));                        \
    } while (0)
