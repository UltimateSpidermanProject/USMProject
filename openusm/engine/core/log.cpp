#include "log.h"

#include <cstdarg>
#include <cstdio>

namespace openusm {
namespace {

void default_sink(LogLevel level, const char *message) {
    const char* tag = "?";
    switch (level) {
        case LogLevel::Trace:   tag = "trace"; break;
        case LogLevel::Debug:   tag = "debug"; break;
        case LogLevel::Info:    tag = "info "; break;
        case LogLevel::Warning: tag = "warn "; break;
        case LogLevel::Error:   tag = "ERROR"; break;
    }
    std::fprintf(stderr, "[%s] %s\n", tag, message);
}

LogSink g_sink = &default_sink;
LogLevel g_level = LogLevel::Info;

}  // namespace

void set_log_sink(LogSink fn) noexcept {
    g_sink = fn ? fn : &default_sink;
}

LogSink log_sink() noexcept { return g_sink; }

void set_log_level(LogLevel level) noexcept { g_level = level; }
LogLevel log_level() noexcept { return g_level; }

namespace detail {

char* i64(char* out, std::size_t capacity, long long value) noexcept {
    if (out == nullptr || capacity == 0) return const_cast<char*>("<numerr>");

    // Written by hand rather than by snprintf, because the whole point of this
    // helper is that the platform's snprintf cannot be trusted with a 64-bit
    // conversion on the MinGW target.
    char digits[24];
    std::size_t n = 0;

    const bool negative = value < 0;
    // Negating LLONG_MIN overflows, so accumulate on the unsigned value and
    // apply the sign at the end.
    unsigned long long magnitude =
        negative ? (~static_cast<unsigned long long>(value) + 1ull)
                 : static_cast<unsigned long long>(value);

    do {
        digits[n++] = static_cast<char>('0' + (magnitude % 10ull));
        magnitude /= 10ull;
    } while (magnitude != 0 && n < sizeof(digits));

    const std::size_t total = n + (negative ? 1u : 0u);
    if (total + 1 > capacity) return const_cast<char*>("<numerr>");

    std::size_t w = 0;
    if (negative) out[w++] = '-';
    for (std::size_t i = n; i-- > 0;) out[w++] = digits[i];
    out[w] = '\0';
    return out;
}

void log_write(LogLevel level, const char* fmt, ...) noexcept {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    // vsnprintf cannot fail destructively: on truncation it returns the length
    // that *would* have been written and leaves the buffer NUL-terminated.
    const int written = std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (written < 0) {
        return;
    }
    g_sink(level, buffer);
}

}  // namespace detail

}  // namespace openusm