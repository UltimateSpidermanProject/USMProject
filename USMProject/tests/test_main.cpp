#include "test_harness.h"

#include "core/log.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

namespace openusm_test {

std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

void fail(const char* file, int line, const std::string& what) {
    std::string msg = std::string(file) + ":" + std::to_string(line) + ": " + what;
    throw TestFailure{std::move(msg)};
}

void skip(const std::string& reason) { throw TestSkip{reason}; }

std::string hex_dump(const void* data, std::size_t size,
                     std::size_t max_bytes) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    const std::size_t n = std::min(size, max_bytes);
    std::string out;
    char buf[8];
    for (std::size_t i = 0; i < n; ++i) {
        std::snprintf(buf, sizeof(buf), "%02X", p[i]);
        if (i != 0) out += ' ';
        out += buf;
    }
    if (n < size) out += " ...";
    return out;
}

std::string bytes_differ(const std::uint8_t* a, const std::uint8_t* b,
                         std::size_t n, std::size_t first_bad,
                         const char* what) {
    return "bytes differ at index " + std::to_string(first_bad) + " of " +
           std::to_string(n) + " (" + (what != nullptr ? what : "?") +
           ")\n  got : " + hex_dump(a, n) + "\n  want: " + hex_dump(b, n);
}

std::string to_display(int v) { return std::to_string(v); }
std::string to_display(long v) { return std::to_string(v); }
std::string to_display(long long v) { return std::to_string(v); }
std::string to_display(unsigned v) { return std::to_string(v); }
std::string to_display(unsigned long v) { return std::to_string(v); }
std::string to_display(unsigned long long v) { return std::to_string(v); }
std::string to_display(double v) { return std::to_string(v); }
std::string to_display(bool v) { return v ? "true" : "false"; }
std::string to_display(const char* v) {
    return v == nullptr ? std::string("(null)") : std::string("\"") + v + "\"";
}
std::string to_display(const std::string& v) { return "\"" + v + "\""; }
std::string to_display(std::uint8_t* v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%p", static_cast<const void*>(v));
    return buf;
}
std::string to_display(const std::uint8_t* v) {
    return to_display(static_cast<const void*>(v));
}
std::string to_display(void* v) { return to_display(static_cast<const void*>(v)); }
std::string to_display(const void* v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%p", v);
    return buf;
}
std::string to_display(const openusm::Error& e) { return openusm::to_string(e); }
std::string to_display(std::string_view v) { return "\"" + std::string(v) + "\""; }

namespace {

// `filter` is a comma-separated list of substrings of "Suite.Name"; empty
// selects everything.
bool selected(const TestCase& tc, std::string_view filter) {
    if (filter.empty()) return true;
    const std::string full = std::string(tc.suite) + "." + tc.name;
    while (!filter.empty()) {
        const auto comma = filter.find(',');
        const auto part = filter.substr(0, comma);
        if (!part.empty() && full.find(part) != std::string::npos) return true;
        if (comma == std::string_view::npos) break;
        filter.remove_prefix(comma + 1);
    }
    return false;
}

}  // namespace

// Runs shard `shard` of `shards` (0-based) of the selected cases.
int run_all(std::string_view filter, unsigned shard, unsigned shards) {
    auto& cases = registry();
    std::stable_sort(cases.begin(), cases.end(),
                     [](const TestCase& a, const TestCase& b) {
                         const int s = std::strcmp(a.suite, b.suite);
                         return s != 0 ? s < 0
                                       : std::strcmp(a.name, b.name) < 0;
                     });

    std::vector<TestCase> chosen;
    for (const auto& tc : cases)
        if (selected(tc, filter)) chosen.push_back(tc);
    if (chosen.empty()) {
        // A filter that matches nothing is a mistake, not a pass.
        std::printf("no test case matches the filter (of %zu)\n", cases.size());
        return 2;
    }
    const auto matched = chosen.size();
    if (shards > 1) {
        std::vector<TestCase> mine;
        for (std::size_t i = shard; i < chosen.size(); i += shards) mine.push_back(chosen[i]);
        chosen = std::move(mine);
    }

    int passed = 0;
    int failed = 0;
    int skipped = 0;

    std::printf("running %zu test case(s) [shard %u/%u, matched %zu, registered %zu]\n\n",
                chosen.size(), shard + 1, shards, matched, cases.size());

    for (const auto& tc : chosen) {
        try {
            tc.fn();
            ++passed;
            std::printf("  [ PASS ] %s.%s\n", tc.suite, tc.name);
        } catch (const TestSkip& s) {
            ++skipped;
            std::printf("  [ SKIP ] %s.%s\n           %s\n", tc.suite, tc.name,
                        s.reason.c_str());
        } catch (const TestFailure& f) {
            ++failed;
            std::printf("  [ FAIL ] %s.%s\n           %s\n", tc.suite, tc.name,
                        f.message.c_str());
        } catch (const std::exception& e) {
            ++failed;
            std::printf("  [ FAIL ] %s.%s\n           unexpected exception: %s\n",
                        tc.suite, tc.name, e.what());
        } catch (...) {
            ++failed;
            std::printf("  [ FAIL ] %s.%s\n           unexpected unknown exception\n",
                        tc.suite, tc.name);
        }
    }

    // The pass count deliberately EXCLUDES skips, so "N passed" can never be
    // read as "everything ran". A skip is its own visible outcome.
    std::printf("\n%d passed, %d failed, %d skipped (of %zu)\n", passed, failed,
                skipped, chosen.size());
    return failed == 0 ? 0 : 1;
}

}  // namespace openusm_test

// Usage: USMProject_tests [filter] [--shard i/n]   (i is 1-based)
int main(int argc, char** argv) {
    set_log_level(openusm::LogLevel::Warning);
    std::string_view filter;
    unsigned shard = 1, shards = 1;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--shard" && i + 1 < argc) {
            char tail = 0;
            if (std::sscanf(argv[++i], "%u/%u%c", &shard, &shards, &tail) != 2 || shard < 1 || shard > shards) {
                std::fprintf(stderr, "bad --shard value, expected i/n\n");
                return 2;
            }
        } else if (!arg.empty() && arg.front() != '-' && filter.empty()) {
            filter = arg;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return 2;
        }
    }
    return openusm_test::run_all(filter, shard - 1, shards);
}
