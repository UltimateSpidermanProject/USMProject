// Read-only prerequisite index inspector. It compares serialized identities;
// no retail process or resource selection policy is involved.
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/amalgapak.h"

namespace {
std::string folded(std::string value) {
    for (char& c : value) c = openusm::retail_ascii_lower(c);
    return value;
}
void usage() {
    std::cerr << "usage: amalgapak_verify --file PAK [--packs DIR] [--pack NAME]\n"
                 "Reads the explicit index; optionally joins every PCPACK filename\n"
                 "and prints one pack's direct prerequisites in serialized order.\n";
}
}  // namespace

int main(int argc, char** argv) {
    std::string file, root, selected;
    for (int i = 1; i < argc; i += 2) {
        if (i + 1 >= argc) { usage(); return 2; }
        const std::string option(argv[i]);
        std::string* dest = nullptr;
        if (option == "--file") dest = &file;
        else if (option == "--packs") dest = &root;
        else if (option == "--pack") dest = &selected;
        if (dest == nullptr || !dest->empty() || argv[i + 1][0] == '\0') {
            usage(); return 2;
        }
        *dest = argv[i + 1];
    }
    if (file.empty()) { usage(); return 2; }
    const auto image = openusm::fs::read_file(file);
    if (!image) {
        std::cerr << "read failed: " << openusm::to_string(image.error()) << '\n';
        return 1;
    }
    const auto index = openusm::format::parse_amalgapak(image->data(), image->size());
    if (!index) {
        std::cerr << "index parse failed: " << openusm::to_string(index.error()) << '\n';
        return 1;
    }
    std::size_t edges = 0, roots = 0, hash_mismatches = 0, non_pack_keys = 0;
    std::map<std::string, std::size_t> parent_counts;
    std::set<std::string> index_names;
    for (const auto& row : index->locations) {
        index_names.insert(folded(std::string(row.name())));
        if (row.key_type != 25) ++non_pack_keys;
        if (row.key_hash != openusm::retail_hash(row.name())) ++hash_mismatches;
        if (row.prerequisite_count() == 0) ++roots;
        for (std::size_t j = 0; j < row.prerequisite_count(); ++j) {
            const auto parent = index->prerequisite_indices[row.prerequisite_offset() + j];
            ++edges;
            ++parent_counts[std::string(index->locations[parent].name())];
        }
    }
    std::cout << "index_bytes=" << image->size()
              << " locations=" << index->locations.size()
              << " prerequisite_rows=" << index->prerequisites.size()
              << " resolved_edges=" << edges << " roots=" << roots << '\n';
    if (index->locations.empty()) {
        std::cerr << "VACUOUS: no locations; no retail population measured\n";
        return 3;
    }
    std::cout << "versions=";
    for (std::size_t i = 0; i < 5; ++i)
        std::cout << (i == 0 ? "" : ",") << index->header.raw_words[i];
    std::cout << " opaque_memory_map_bytes=" << index->memory_map_bytes.size() << '\n';
    std::cout << "unique_names=" << index_names.size()
              << " hash_mismatches=" << hash_mismatches
              << " non_pack_keys=" << non_pack_keys << '\n';
    std::size_t mismatches = hash_mismatches + non_pack_keys;
    if (index_names.size() != index->locations.size()) ++mismatches;
    for (const auto& [name, count] : parent_counts)
        std::cout << "prerequisite=" << name << " edges=" << count << '\n';

    if (!root.empty()) {
        const auto paths = openusm::fs::list_files_recursive(root);
        if (!paths) {
            std::cerr << "pack walk failed: " << openusm::to_string(paths.error()) << '\n';
            return 1;
        }
        std::set<std::string> disk_names;
        std::map<std::string, std::uint64_t> disk_sizes;
        std::size_t packs = 0, size_mismatches = 0;
        for (const auto& path : *paths) {
            if (openusm::fs::extension_of(path) != ".PCPACK") continue;
            ++packs;
            const auto name = folded(std::filesystem::u8path(path).stem().u8string());
            disk_names.insert(name);
            const auto size = openusm::fs::file_size(path);
            if (!size) { std::cerr << "cannot size " << path << '\n'; return 1; }
            disk_sizes.emplace(name, *size);
        }
        for (const auto& row : index->locations) {
            const auto pos = disk_sizes.find(folded(std::string(row.name())));
            if (pos == disk_sizes.end() || pos->second != row.raw_words[3]) ++size_mismatches;
        }
        const bool names_match = disk_names == index_names;
        std::cout << "disk_packs=" << packs << " unique_disk_names=" << disk_names.size()
                  << " filename_set_match=" << (names_match ? "yes" : "no")
                  << " size_mismatches=" << size_mismatches << '\n';
        if (packs == 0) {
            std::cerr << "VACUOUS: no PCPACK files under the supplied root\n";
            return 3;
        }
        if (!names_match || disk_names.size() != packs || size_mismatches != 0) ++mismatches;
    }

    if (!selected.empty()) {
        std::size_t matched = 0;
        for (const auto& row : index->locations) {
            if (folded(std::string(row.name())) != folded(selected)) continue;
            ++matched;
            std::cout << "pack=" << row.name() << " direct_prerequisites="
                      << row.prerequisite_count() << '\n';
            for (std::size_t j = 0; j < row.prerequisite_count(); ++j) {
                const auto parent = index->prerequisite_indices[row.prerequisite_offset() + j];
                std::cout << "  " << index->locations[parent].name() << '\n';
            }
        }
        if (matched != 1) {
            std::cerr << "requested pack matched " << matched << " rows\n";
            return 1;
        }
    }
    std::cout << "scope=serialized_dependencies runtime_selection=NOT_RUN\n";
    return mismatches == 0 ? 0 : 1;
}
