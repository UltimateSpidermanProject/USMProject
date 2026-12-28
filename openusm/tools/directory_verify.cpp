// Read-only serialized PCPACK directory census. The caller supplies the corpus;
// rows come from owning vectors, and generic/TL type domains stay separate.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "core/file_system.h"
#include "format/pcpack_directory.h"

int main(int argc, char** argv) {
    std::string root;
    if (argc == 3 && std::string(argv[1]) == "--root") {
        root = argv[2];
    } else if (argc == 1) {
        if (const char* env = std::getenv("OPENUSM_CORPUS")) root = env;
    } else {
        std::printf("usage: directory_verify [--root DIR]\n"
                    "DIR defaults to OPENUSM_CORPUS. Reads only.\n");
        return 2;
    }
    if (root.empty()) {
        std::fprintf(stderr, "supply --root DIR or OPENUSM_CORPUS\n");
        return 2;
    }
    // Complete enumeration before opening any pack. The general filesystem
    // helper previously returned a partial list on iterator failure; a census
    // must instead fail explicitly, even when some paths were already found.
    namespace stdfs = std::filesystem;
    std::error_code walk_error;
    const auto root_path = stdfs::absolute(stdfs::u8path(root), walk_error);
    if (walk_error) {
        std::fprintf(stderr, "root path failed for %s: %s\n", root.c_str(),
                     walk_error.message().c_str());
        return 1;
    }
    stdfs::recursive_directory_iterator it(root_path, walk_error);
    if (walk_error) {
        std::fprintf(stderr, "walk failed for %s: %s\n", root.c_str(),
                     walk_error.message().c_str());
        return 1;
    }
    std::vector<std::string> paths;
    const stdfs::recursive_directory_iterator end;
    while (it != end) {
        const bool regular = it->is_regular_file(walk_error);
        if (walk_error) {
            std::fprintf(stderr, "file classification failed for %s: %s\n",
                         it->path().u8string().c_str(), walk_error.message().c_str());
            return 1;
        }
        if (regular) paths.push_back(it->path().u8string());
        it.increment(walk_error);
        if (walk_error) {
            std::fprintf(stderr, "walk failed below %s: %s\n", root.c_str(),
                         walk_error.message().c_str());
            return 1;
        }
    }
    std::sort(paths.begin(), paths.end());
    std::size_t found = 0, parsed = 0, failures = 0;
    std::size_t generic = 0, tl = 0, generic_zero = 0, tl_zero = 0;
    std::uint64_t uninterpreted = 0;
    std::size_t ranges = 0;
    std::map<std::uint32_t, std::size_t> generic_types;
    std::map<unsigned, std::size_t> tl_types;
    for (const auto& path : paths) {
        if (openusm::fs::extension_of(path) != ".PCPACK") continue;
        ++found;
        auto image = openusm::fs::read_file(path);
        if (!image) {
            ++failures;
            std::fprintf(stderr, "%s: %s\n", path.c_str(), openusm::to_string(image.error()));
            continue;
        }
        auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) {
            ++failures;
            std::fprintf(stderr, "%s: %s\n", path.c_str(), openusm::to_string(directory.error()));
            continue;
        }
        ++parsed;
        generic += directory->generic_entries.size();
        tl += directory->tl_entries.size();
        for (const auto& row : directory->generic_entries) {
            ++generic_types[row.key_type];
            generic_zero += static_cast<std::size_t>(row.payload_size == 0);
        }
        for (const auto& row : directory->tl_entries) {
            ++tl_types[row.tl_type];
            tl_zero += static_cast<std::size_t>(row.payload_size == 0);
        }
        for (const auto& interval : directory->unclassified_ranges) {
            ++ranges;
            uninterpreted += static_cast<std::uint64_t>(interval.end - interval.begin);
        }
    }
    std::printf("packs_found=%zu packs_parsed=%zu failures=%zu\n", found, parsed, failures);
    if (found == 0) {
        std::fprintf(stderr, "VACUOUS: no PCPACK files; no directory population measured\n");
        return 3;
    }
    std::printf("generic_records=%zu tl_records=%zu total_records=%zu\n", generic, tl, generic + tl);
    std::printf("generic_zero_size=%zu tl_zero_size=%zu\n", generic_zero, tl_zero);
    std::printf("unclassified_bytes=%llu unclassified_ranges=%zu\n",
                static_cast<unsigned long long>(uninterpreted), ranges);
    for (const auto& [type, count] : generic_types) {
        std::printf("resource_key_type=%u records=%zu\n", static_cast<unsigned>(type), count);
    }
    for (const auto& [type, count] : tl_types) {
        std::printf("tlresource_type=%u records=%zu\n", type, count);
    }
    std::printf("scope=serialized_vectors_only runtime_selection=NOT_RUN\n");
    return failures == 0 ? 0 : 1;
}
