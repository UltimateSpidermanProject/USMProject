// Synthetic metadata cases test index software, not a retail format claim.
// The Corpus case separately checks conservation against all parsed vectors.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "resource/directory_index.h"
#include "test_harness.h"

using openusm::resource::DirectoryIndex;
using openusm::resource::GenericDirectoryKey;
using openusm::resource::TlDirectoryKey;

namespace {

openusm::format::PcPackDirectory metadata_fixture() {
    openusm::format::PcPackDirectory directory;
    for (const auto& key : {GenericDirectoryKey{7, 1}, GenericDirectoryKey{7, 2},
                            GenericDirectoryKey{0, 0}, GenericDirectoryKey{7, 1},
                            GenericDirectoryKey{7, 0xFFFFFFFFu},
                            GenericDirectoryKey{7, 0xFFu},
                            GenericDirectoryKey{0xFFFFFFFFu, 7}}) {
        openusm::format::GenericDirectoryEntry row;
        row.name_hash = key.name_hash;
        row.key_type = key.key_type;
        directory.generic_entries.push_back(row);
    }
    for (const auto& key : {TlDirectoryKey{7, 1}, TlDirectoryKey{7, 2},
                            TlDirectoryKey{7, 1}, TlDirectoryKey{0, 1}}) {
        openusm::format::TlDirectoryEntry row;
        row.name_hash = key.name_hash;
        row.tl_type = key.tl_type;
        // Deliberately leave every vector_index at zero: this ordinal belongs
        // to its typed vector, not to the flattened tl_entries vector.
        directory.tl_entries.push_back(row);
    }
    return directory;
}

}  // namespace

OPENUSM_TEST(DirectoryIndex, synthetic_exact_keys_preserve_domains_duplicates_and_order) {
    const auto directory = metadata_fixture();
    const DirectoryIndex index(directory);
    CHECK_TRUE((index.generic_matches({7, 1}) == DirectoryIndex::Matches{0, 3}));
    CHECK_TRUE((index.generic_matches({7, 2}) == DirectoryIndex::Matches{1}));
    CHECK_TRUE((index.tl_matches({7, 1}) == DirectoryIndex::Matches{0, 2}));
    CHECK_TRUE((index.tl_matches({7, 2}) == DirectoryIndex::Matches{1}));
    CHECK_EQ(index.generic_entry_count(), directory.generic_entries.size());
    CHECK_EQ(index.tl_entry_count(), directory.tl_entries.size());
}

OPENUSM_TEST(DirectoryIndex, synthetic_raw_type_width_zero_hash_and_zero_payload_survive) {
    const auto directory = metadata_fixture();
    const DirectoryIndex index(directory);
    CHECK_TRUE((index.generic_matches({0, 0}) == DirectoryIndex::Matches{2}));
    CHECK_TRUE((index.tl_matches({0, 1}) == DirectoryIndex::Matches{3}));
    CHECK_TRUE((index.generic_matches({7, 0xFFFFFFFFu}) == DirectoryIndex::Matches{4}));
    CHECK_TRUE((index.generic_matches({7, 0xFFu}) == DirectoryIndex::Matches{5}));
    CHECK_TRUE((index.generic_matches({0xFFFFFFFFu, 7}) == DirectoryIndex::Matches{6}));
    CHECK_EQ(directory.generic_entries[4].payload_size, 0u);
    CHECK_EQ(directory.tl_entries[3].payload_size, 0u);
}

OPENUSM_TEST(DirectoryIndex, synthetic_missing_hash_or_type_and_default_empty_are_empty) {
    const DirectoryIndex index(metadata_fixture());
    CHECK_TRUE(index.generic_matches({8, 1}).empty());
    CHECK_TRUE(index.generic_matches({7, 3}).empty());
    CHECK_TRUE(index.tl_matches({8, 1}).empty());
    CHECK_TRUE(index.tl_matches({7, 3}).empty());
    const DirectoryIndex empty;
    CHECK_EQ(empty.generic_entry_count(), std::size_t{0});
    CHECK_EQ(empty.tl_entry_count(), std::size_t{0});
    CHECK_TRUE(empty.generic_matches({0, 0}).empty());
    CHECK_TRUE(empty.tl_matches({0, 0}).empty());
}

OPENUSM_TEST(DirectoryIndex, synthetic_copy_move_and_replacement_do_not_borrow_input) {
    DirectoryIndex snapshot;
    {
        const auto input = metadata_fixture();
        snapshot = DirectoryIndex(input);
    }
    auto copy = snapshot;
    auto moved = std::move(copy);
    snapshot = DirectoryIndex{};
    CHECK_TRUE((moved.generic_matches({7, 1}) == DirectoryIndex::Matches{0, 3}));
    CHECK_TRUE((moved.tl_matches({7, 1}) == DirectoryIndex::Matches{0, 2}));
    CHECK_TRUE(snapshot.generic_matches({7, 1}).empty());
    CHECK_EQ(snapshot.generic_entry_count(), std::size_t{0});
    auto changed = metadata_fixture();
    changed.generic_entries.erase(changed.generic_entries.begin());
    moved = DirectoryIndex(changed);
    CHECK_TRUE((moved.generic_matches({7, 1}) == DirectoryIndex::Matches{2}));
    CHECK_EQ(moved.generic_entry_count(), changed.generic_entries.size());
}

OPENUSM_TEST(DirectoryIndexCorpus, every_exact_key_recovers_all_original_vector_positions) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') {
        SKIP_AT("set OPENUSM_CORPUS to run the complete read-only directory-index comparison");
    }
    const auto paths = openusm::fs::list_files_recursive(root);
    CHECK_OK(paths, "explicit corpus directory must enumerate");
    // Independent reference uses ordered pair keys, not production's packed
    // integer key. Each row is appended exactly once in its original order.
    using Expected = std::map<std::pair<std::uint32_t, std::uint32_t>,
                              DirectoryIndex::Matches>;
    std::size_t packs = 0, parsed = 0, errors = 0, mismatches = 0;
    std::size_t generic = 0, tl = 0, recovered = 0, zero_tl = 0;
    std::size_t generic_keys = 0, tl_keys = 0, duplicate_groups = 0;
    for (const auto& path : *paths) {
        if (openusm::fs::extension_of(path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(path);
        if (!image) { ++errors; continue; }
        const auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) { ++errors; continue; }
        ++parsed;
        const DirectoryIndex index(*directory);
        Expected expected_generic, expected_tl;
        for (std::size_t i = 0; i < directory->generic_entries.size(); ++i) {
            const auto& row = directory->generic_entries[i];
            expected_generic[{row.name_hash, row.key_type}].push_back(i);
        }
        for (std::size_t i = 0; i < directory->tl_entries.size(); ++i) {
            const auto& row = directory->tl_entries[i];
            expected_tl[{row.name_hash, row.tl_type}].push_back(i);
            if (row.payload_size == 0) ++zero_tl;
        }
        generic += directory->generic_entries.size();
        tl += directory->tl_entries.size();
        generic_keys += expected_generic.size();
        tl_keys += expected_tl.size();
        if (index.generic_entry_count() != directory->generic_entries.size() ||
            index.tl_entry_count() != directory->tl_entries.size()) ++mismatches;
        for (const auto& [key, positions] : expected_generic) {
            const auto& found = index.generic_matches({key.first, key.second});
            if (found != positions) ++mismatches;
            recovered += found.size();
            if (positions.size() > 1) ++duplicate_groups;
        }
        for (const auto& [key, positions] : expected_tl) {
            const auto& found = index.tl_matches({key.first, static_cast<std::uint8_t>(key.second)});
            if (found != positions) ++mismatches;
            recovered += found.size();
            if (positions.size() > 1) ++duplicate_groups;
        }
    }
    // Positive controls precede assertions. A failed/empty walk cannot prove
    // the negative claim that no lookup mismatches were found.
    std::printf("PCPACK exact-key index: packs=%zu parsed=%zu generic=%zu tl=%zu "
                "generic_keys=%zu tl_keys=%zu duplicate_groups=%zu recovered=%zu "
                "zero_tl=%zu errors=%zu mismatches=%zu\n", packs, parsed, generic, tl,
                generic_keys, tl_keys, duplicate_groups, recovered, zero_tl, errors, mismatches);
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(parsed, packs);
    CHECK_EQ(errors, std::size_t{0});
    CHECK_EQ(generic, std::size_t{30501});
    CHECK_EQ(tl, std::size_t{87841});
    CHECK_EQ(generic_keys, std::size_t{30501});
    CHECK_EQ(tl_keys, std::size_t{84702});
    CHECK_EQ(duplicate_groups, std::size_t{1835});
    CHECK_EQ(recovered, std::size_t{118342});
    CHECK_EQ(zero_tl, std::size_t{71287});
    CHECK_EQ(mismatches, std::size_t{0});
}
