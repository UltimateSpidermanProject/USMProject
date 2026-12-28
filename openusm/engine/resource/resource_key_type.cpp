#include "resource/resource_key_type.h"

#include <cstring>

namespace openusm::resource {
namespace {

/// Exact string equality. NOT case-insensitive, and not made so: the table's
/// own strings are exact and no evidence says retail folded case when matching
/// them. A case-insensitive compare would silently treat `.pcanim` and
/// `.PCANIM` as the same extension, which is a claim about retail behaviour
/// that nobody has made.
bool eq(const char* a, std::string_view b) noexcept {
    if (a == nullptr) {
        return false;
    }
    const std::size_t n = std::strlen(a);
    return n == b.size() && std::memcmp(a, b.data(), n) == 0;
}

}  // namespace

std::vector<ResourceKeyType> find_by_pc_extension(std::string_view ext) {
    std::vector<ResourceKeyType> out;
    for (std::size_t i = 0; i < kResourceKeyTypeCount; ++i) {
        if (eq(kResourceKeyTypes[i].pc_extension, ext)) {
            out.push_back(ResourceKeyType{static_cast<std::uint32_t>(i)});
        }
    }
    return out;
}

std::vector<ResourceKeyType> find_by_pc_directory(std::string_view dir) {
    std::vector<ResourceKeyType> out;
    for (std::size_t i = 0; i < kResourceKeyTypeCount; ++i) {
        if (eq(kResourceKeyTypes[i].pc_directory, dir)) {
            out.push_back(ResourceKeyType{static_cast<std::uint32_t>(i)});
        }
    }
    return out;
}

std::vector<ResourceKeyType> find_by_singular_name(std::string_view name) {
    std::vector<ResourceKeyType> out;
    for (std::size_t i = 0; i < kResourceKeyTypeCount; ++i) {
        if (eq(kResourceKeyTypes[i].singular_name, name)) {
            out.push_back(ResourceKeyType{static_cast<std::uint32_t>(i)});
        }
    }
    return out;
}

KeyTypeTableStats table_stats() noexcept {
    KeyTypeTableStats s;
    s.rows = kResourceKeyTypeCount;
    s.blocks = kResourceKeyTypeBlockCount;
    s.total_entries = kResourceKeyTypeTableSize;

    // Extensions per row, counted so "shared" is measured rather than asserted.
    std::size_t max_per_ext = 0;
    for (std::size_t i = 0; i < kResourceKeyTypeCount; ++i) {
        const auto& d = kResourceKeyTypes[i];
        if (eq(d.singular_name, "unknown")) {
            ++s.sentinel_rows;
        }
        // A divergent row is one where the four extensions are not all equal.
        if (!(eq(d.ps2_extension, d.xbox_extension) &&
              eq(d.ps2_extension, d.gamecube_extension) &&
              eq(d.ps2_extension, d.pc_extension))) {
            ++s.platform_divergent_rows;
        }
        if (!(eq(d.ps2_directory, d.xbox_directory) &&
              eq(d.ps2_directory, d.gamecube_directory) &&
              eq(d.ps2_directory, d.pc_directory))) {
            ++s.platform_divergent_dirs;
        }
        // Count how many rows carry this exact extension, skipping the `none`
        // sentinel so 70 rows all naming "none" is not called "shared".
        if (!eq(d.pc_extension, "none")) {
            std::size_t n = 0;
            for (std::size_t j = 0; j < kResourceKeyTypeCount; ++j) {
                if (eq(kResourceKeyTypes[j].pc_extension, d.pc_extension)) {
                    ++n;
                }
            }
            if (n > max_per_ext) {
                max_per_ext = n;
            }
        }
    }
    s.max_rows_per_extension = max_per_ext;
    // Shared = some extension carried by more than one row. Counted by
    // collecting first occurrences, so an extension on 3 rows counts once.
    for (std::size_t i = 0; i < kResourceKeyTypeCount; ++i) {
        const char* e = kResourceKeyTypes[i].pc_extension;
        if (eq(e, "none")) {
            continue;
        }
        bool first = true;
        for (std::size_t j = 0; j < i; ++j) {
            if (eq(kResourceKeyTypes[j].pc_extension, e)) {
                first = false;
                break;
            }
        }
        if (first) {
            std::size_t n = 0;
            for (std::size_t j = 0; j < kResourceKeyTypeCount; ++j) {
                if (eq(kResourceKeyTypes[j].pc_extension, e)) {
                    ++n;
                }
            }
            if (n > 1) {
                ++s.shared_pc_extensions;
            }
        }
    }
    return s;
}

}  // namespace openusm::resource
