// ---------------------------------------------------------------------------
// openusm - logging
//
// Minimal severity-tagged logger. Deliberately dependency-free: no retail
// logging, no CRT-assertion behaviour, no global state beyond a sink.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>

namespace openusm {

enum class LogLevel {
    Trace = 0,
    Debug,
    Info,
    Warning,
    Error,
};

// Installs a sink. `fn` receives an already-formatted, NUL-terminated line
// WITHOUT a trailing newline. Passing nullptr restores the default sink
// (stderr). Not thread-safe by design; install it before spawning workers.
using LogSink = void (*)(LogLevel level, const char *message);
void set_log_sink(LogSink fn) noexcept;
LogSink log_sink() noexcept;

// Messages below this level are discarded before formatting.
void set_log_level(LogLevel level) noexcept;
LogLevel log_level() noexcept;

// True when `level` would currently be emitted. Use to guard expensive
// argument construction in hot loops.
//
// NOT constexpr: it reads a mutable global, so the result cannot be folded at
// compile time. (It was constexpr in an earlier revision and that was wrong.)
inline bool log_enabled(LogLevel level) noexcept {
    return static_cast<int>(level) >= static_cast<int>(log_level());
}

namespace detail {
void log_write(LogLevel level, const char *fmt, ...) noexcept
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

// Formats `value` as decimal into `out` and returns `out`, so it can be passed
// to a %s conversion.
//
// WHY THIS EXISTS. openusm's target is i686-w64-mingw32, and MinGW-w64 declares
// `vsnprintf` with the MSVCRT printf dialect (`ms_printf`) rather than the GNU
// one. That dialect has NO `ll`, `z`, `t` or `j` length modifier: `%lld`,
// `%llx` and `%zu` are all rejected at RUNTIME, silently, even where the
// compiler accepts them. A log line reporting an image offset as `%lld` would
// therefore print a truncated number on the platform that matters and a correct
// one on a Linux dev box -- the worst possible failure mode for a diagnostic.
//
// Note the asymmetry that made this easy to miss: `std::printf` in the same
// MinGW build is declared with the GNU dialect and DOES accept `%zu`. So tools
// written against `std::printf` are fine, and only the code routed through
// `log_write` is affected. That is why the warnings appeared exclusively in
// engine/.
//
// Portable values need no adapter: `%lu` with `static_cast<unsigned long>` is
// lossless for `std::size_t` on both i686 (long == 32-bit, size_t == 32-bit)
// and x86-64 (both 64-bit). Only genuinely 64-bit integers need this.
//
// `out` must have room for 20 digits plus a sign and a NUL; 24 bytes is
// sufficient. Returns "<numerr>" rather than writing past the cap.
char *i64(char *out, std::size_t capacity, long long value) noexcept;
}  // namespace detail

}  // namespace openusm

#define OPENUSM_LOG(level, ...)                                             \
    do {                                                                    \
        if (::openusm::log_enabled(level)) {                                \
            ::openusm::detail::log_write((level), __VA_ARGS__);             \
        }                                                                   \
    } while (0)

#define OPENUSM_TRACE(...) OPENUSM_LOG(::openusm::LogLevel::Trace, __VA_ARGS__)
#define OPENUSM_DEBUG(...) OPENUSM_LOG(::openusm::LogLevel::Debug, __VA_ARGS__)
#define OPENUSM_INFO(...)  OPENUSM_LOG(::openusm::LogLevel::Info,  __VA_ARGS__)
#define OPENUSM_WARN(...)  OPENUSM_LOG(::openusm::LogLevel::Warning, __VA_ARGS__)
#define OPENUSM_ERROR(...) OPENUSM_LOG(::openusm::LogLevel::Error, __VA_ARGS__)