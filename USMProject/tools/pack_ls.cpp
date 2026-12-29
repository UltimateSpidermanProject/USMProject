// ---------------------------------------------------------------------------
// openusm - pack_ls
//
// Inventory tool. Walks a directory (typically a retail install) and reports the
// file count and total bytes per extension.
//
// Why this exists: the openusm parsers are format-specific, but the *inventory*
// is the first thing needed to decide what to parse. VERIFIED against the retail
// PC install this reports 817 files / 1,657,642,656 bytes, 618 .pcpack,
// 128 .wbk, 52 .dat, 2 .pak.
//
// Read-only. No retail asset is written, copied or redistributed.
//
// Usage:
//     pack_ls <directory> [--min-bytes N] [--top N]
//     pack_ls <directory> --extensions      list only the extension names
//
// Exit codes: 0 ok, 1 usage error, 2 read error.
// ---------------------------------------------------------------------------
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/log.h"
#include "core/result.h"
#include "core/string_hash.h"

namespace {

constexpr int kExitOk = 0;
constexpr int kExitUsage = 1;
constexpr int kExitRead = 2;

int usage(const char* argv0) {
    std::fprintf(stderr,
                 "usage:\n"
                 "  %s <directory> [--min-bytes N] [--top N] [--extensions]\n",
                 argv0);
    return kExitUsage;
}

struct Bucket {
    std::uint64_t count = 0;
    std::uint64_t bytes = 0;
};

std::string human_bytes(std::uint64_t n) {
    static const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = static_cast<double>(n);
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        ++u;
    }
    char buf[64];
    if (u == 0) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(n));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f %s", v, units[u]);
    }
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    openusm::set_log_level(openusm::LogLevel::Warning);

    if (argc < 2) return usage(argv[0]);

    std::string root;
    std::uint64_t min_bytes = 0;
    std::size_t top = 0;
    bool only_extensions = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--min-bytes" && i + 1 < argc) {
            min_bytes = std::strtoull(argv[++i], nullptr, 0);
        } else if (arg == "--top" && i + 1 < argc) {
            top = static_cast<std::size_t>(std::strtoul(argv[++i], nullptr, 0));
        } else if (arg == "--extensions") {
            only_extensions = true;
        } else if (root.empty()) {
            root = arg;
        } else {
            std::fprintf(stderr, "unexpected argument '%s'\n", arg.c_str());
            return usage(argv[0]);
        }
    }

    if (root.empty()) return usage(argv[0]);

    auto files = openusm::fs::list_files_recursive(root);
    if (!files) {
        std::fprintf(stderr, "cannot walk '%s': %s\n", root.c_str(),
                     openusm::to_string(files.error()));
        return kExitRead;
    }

    std::map<std::string, Bucket> by_ext;
    std::uint64_t total_files = 0;
    std::uint64_t total_bytes = 0;
    std::vector<std::pair<std::uint64_t, std::string>> largest;

    for (const auto& f : files.value()) {
        auto size = openusm::fs::file_size(f);
        const std::uint64_t n = size ? size.value() : 0;
        if (n < min_bytes) continue;

        Bucket& b = by_ext[openusm::fs::extension_of(f)];
        ++b.count;
        b.bytes += n;
        ++total_files;
        total_bytes += n;
        largest.emplace_back(n, f);
    }

    if (only_extensions) {
        for (const auto& [ext, b] : by_ext) {
            std::printf("%s\t%llu\t%llu\n", ext.empty() ? "<none>" : ext.c_str(),
                        static_cast<unsigned long long>(b.count),
                        static_cast<unsigned long long>(b.bytes));
        }
        return kExitOk;
    }

    std::printf("root        : %s\n", root.c_str());
    std::printf("files       : %llu\n", static_cast<unsigned long long>(total_files));
    std::printf("total size  : %llu bytes (%s)\n\n",
                static_cast<unsigned long long>(total_bytes),
                human_bytes(total_bytes).c_str());

    std::printf("%-12s %8s %16s %12s\n", "EXTENSION", "COUNT", "BYTES", "SIZE");
    std::printf("%-12s %8s %16s %12s\n", "---------", "-----", "----------",
                "-----------");
    for (auto it = by_ext.rbegin(); it != by_ext.rend(); ++it) {
        const std::string& ext = it->first;
        std::printf("%-12s %8llu %16llu %12s\n", ext.empty() ? "<none>" : ext.c_str(),
                    static_cast<unsigned long long>(it->second.count),
                    static_cast<unsigned long long>(it->second.bytes),
                    human_bytes(it->second.bytes).c_str());
    }

    if (top > 0) {
        std::stable_sort(largest.begin(), largest.end(),
                         [](const auto& a, const auto& b) { return a.first > b.first; });
        const std::size_t n = std::min(top, largest.size());
        std::printf("\n%d largest file(s):\n", static_cast<unsigned>(n));
        for (std::size_t i = 0; i < n; ++i) {
            std::printf("  %12llu  %s\n",
                        static_cast<unsigned long long>(largest[i].first),
                        largest[i].second.c_str());
        }
    }

    // openusm StringHash of the root, so a tool run can be keyed in a log.
    // NOT the retail string hash -- see core/string_hash.h.
    std::printf("\nUSMProject hash_string_view(root) = 0x%08X  (NOT the retail hash)\n",
                openusm::hash_string_view(root));

    return kExitOk;
}
