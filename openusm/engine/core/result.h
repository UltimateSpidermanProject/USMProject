// ---------------------------------------------------------------------------
// openusm - Result<T, E>
//
// Explicit-failure return type. Used instead of exceptions throughout the
// parsers so that every fallible call site is visible in the signature and so
// the library never depends on the retail process' unwinder.
//
// Header-only, C++17.
// ---------------------------------------------------------------------------
#pragma once

#include <cassert>
#include <new>
#include <type_traits>
#include <utility>

namespace openusm {

// ---------------------------------------------------------------------------
// Errno-style error codes.
//
// These are openusm's own taxonomy, NOT retail codes. The retail build signals
// failures through in-place mutation of its buffers and a console log; there is
// no error enum to mirror. Kept coarse on purpose: adding a code is cheap,
// mis-classifying a failure is not.
// ---------------------------------------------------------------------------
enum class Error {
    Ok = 0,

    // input / container level
    FileNotFound,
    ReadFailed,
    TruncatedInput,
    BadMagic,
    BadSize,
    BadVersion,
    // A file larger than INT_MAX bytes. Distinct from BadSize, which means the
    // file was smaller than the format requires: here it is simply beyond what
    // a single istream::read can request.
    FileTooLarge,

    // offset / layout level
    OffsetOutOfRange,
    MisalignedOffset,
    NegativeSize,

    // semantic level
    UnknownClassId,
    ValidationFailed,

    // allocation
    OutOfMemory,
};

const char* to_string(Error e) noexcept;

// ---------------------------------------------------------------------------
// Ok() sentinel, returned when a function yields no value.
// ---------------------------------------------------------------------------
struct Ok {
    constexpr explicit Ok(int = 0) noexcept {}
};
constexpr bool operator==(Ok, Ok) noexcept { return true; }
constexpr bool operator!=(Ok, Ok) noexcept { return false; }
// ---------------------------------------------------------------------------
// Result<T> -- holds either a T or an Error.
//
// The payload lives in an inline aligned_storage buffer, never on the heap.
// Lifetime management is manual; value() and operator-> hide the mechanics.
// has_value() must be checked before touching the payload.
// ---------------------------------------------------------------------------
template <typename T>
class Result {
public:
    using value_type = T;

    // Evaluates ptr() only after ok_ is set: ptr() itself is trivial, but
    // declaring the order keeps the invariant obvious to a reader.
    Result(T value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : ok_(true) {
        ::new (static_cast<void*>(&storage_)) T(std::move(value));
    }

    Result(Error e) noexcept : ok_(false), err_(e) { assert(e != Error::Ok); }

    Result(Ok) noexcept : ok_(false), err_(Error::Ok) {}

    Result(const Result& other)
        : ok_(other.ok_), err_(other.err_) {
        if (ok_) {
            ::new (static_cast<void*>(&storage_)) T(other.value());
        }
    }

    Result(Result&& other) noexcept(
        std::is_nothrow_move_constructible_v<T>)
        : ok_(other.ok_), err_(other.err_) {
        if (ok_) {
            ::new (static_cast<void*>(&storage_)) T(std::move(other.value()));
        }
    }

    Result& operator=(const Result& other) {
        if (this != &other) {
            reset();
            ok_ = other.ok_;
            err_ = other.err_;
            if (ok_) {
                ::new (static_cast<void*>(&storage_)) T(other.value());
            }
        }
        return *this;
    }

    Result& operator=(Result&& other) noexcept(
        std::is_nothrow_move_constructible_v<T>) {
        if (this != &other) {
            reset();
            ok_ = other.ok_;
            err_ = other.err_;
            if (ok_) {
                ::new (static_cast<void*>(&storage_)) T(std::move(other.value()));
            }
        }
        return *this;
    }

    Result& operator=(Error e) noexcept {
        reset();
        ok_ = false;
        err_ = e;
        return *this;
    }

    ~Result() { reset(); }

    [[nodiscard]] bool has_value() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }

    [[nodiscard]] Error error() const noexcept {
        assert(!ok_);
        return err_;
    }

    // Precondition: has_value(). Callers that cannot afford the check should
    // prefer value_or(default).
    T& value() & {
        assert(ok_);
        return *ptr();
    }
    const T& value() const& {
        assert(ok_);
        return *ptr();
    }
    T&& value() && {
        assert(ok_);
        return std::move(*ptr());
    }

    // `r.operator->()` is meant to reach *through* the result. That has two
    // sensible meanings, and which one applies depends on the payload:
    //
    //   Result<Foo>   -> address of the stored Foo, so `r->field()` works.
    //   Result<Foo*>  -> the stored Foo* itself, so both `r.operator->()->f()`
    //                    and plain `r->f()` work. Returning `Foo**` here would
    //                    hand back the address of a slot inside the Result
    //                    object, which is never what the caller means -- and
    //                    for `Result<int*>` it silently makes `*r.operator->()`
    //                    yield the pointer rather than the pointee.
    //
    // `if constexpr` is what lets the two cases return different types from one
    // function.
    auto operator->() {
        assert(ok_);
        if constexpr (std::is_pointer_v<T>) {
            return *ptr();
        } else {
            return ptr();
        }
    }
    auto operator->() const {
        assert(ok_);
        if constexpr (std::is_pointer_v<T>) {
            return *ptr();
        } else {
            return ptr();
        }
    }

    T& operator*() & { return value(); }
    const T& operator*() const& { return value(); }

    template <typename U>
    T value_or(U&& fallback) const& {
        return ok_ ? *ptr() : static_cast<T>(std::forward<U>(fallback));
    }

private:
    void reset() noexcept {
        if (ok_) {
            ptr()->~T();
            ok_ = false;
        }
    }

    T* ptr() noexcept { return reinterpret_cast<T*>(&storage_); }
    const T* ptr() const noexcept {
        return reinterpret_cast<const T*>(&storage_);
    }

    // Declared ok_, err_, storage_ so that every constructor's member-init list
    // is also in declaration order. The other order is legal but fires
    // -Wreorder once per Result<T> instantiation, which is dozens of warnings
    // about a bug that does not exist.
    bool ok_ = false;
    Error err_ = Error::Ok;
    typename std::aligned_storage<sizeof(T), alignof(T)>::type storage_{};
};

// Result<void> -- success carries no value.
template <>
class Result<void> {
public:
    using value_type = void;

    Result() noexcept : ok_(true), err_(Error::Ok) {}
    Result(Ok) noexcept : ok_(true), err_(Error::Ok) {}

    Result(Error e) noexcept : ok_(false), err_(e) { assert(e != Error::Ok); }

    [[nodiscard]] bool has_value() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }

    [[nodiscard]] Error error() const noexcept {
        assert(!ok_);
        return err_;
    }

private:
    // Same ordering rule as Result<T>: ok_ then err_.
    bool ok_ = false;
    Error err_ = Error::Ok;
};

}  // namespace openusm