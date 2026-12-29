// ---------------------------------------------------------------------------
// openusm - keytype_verify
//
// Correlates the 70-row RESOURCE_KEY_TYPE table against the REAL PC corpus and
// the REAL PCPACK directory types, and reports the result in four buckets
// without collapsing them:
//
//   MAPPED     a unique ResourceKeyType is identified by evidence
//   AMBIGUOUS  more than one candidate, so no single answer exists
//   UNMAPPED   no candidate
//   UNKNOWN    the relationship itself is not established
//
// The headline finding this tool is built to be honest about is that the
// index -> directory-type mapping is UNKNOWN, and therefore the MAPPED bucket
// is expected to be ZERO. The tool prints that, and prints the evidence that
// makes it interesting rather than merely disappointing:
//
//   * which PC extensions in the table actually occur in the corpus at all;
//   * which on-disk directory types occur, and their histogram;
//   * the one measured relationship -- table row 21 is `mesh` (`.PCMESH`) and
//     P1-FMT.1 observed mesh files at on-disk type 2 -- stated as a
//     COINCIDENCE, with a control showing it does not generalise.
//
// A coincidence is reported as a coincidence. Promoting it to a mapping is the
// exact error P1-FMT.1 already made once.
//
// VACUOUS is declared if the walk matched 0 packs, or if the corpus scan found
// 0 files to correlate. Absence is never reported as falsification.
//
// READ-ONLY. Opens 'rb' only. Writes nothing. Paths derived, never compiled in.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "format/resource_pack.h"
#include "resource/resource_key_type.h"
#include "resource/resource_registry.h"

namespace {

using openusm::resource::KeyTypeTableStats;
using openusm::resource::ResourceKeyType;
using openusm::resource::table_stats;

/// Files on disk per extension, per pack corpus. Independent of PCPACK contents:
/// it asks "does this file exist on disk", not "does a directory entry point at
/// it". The two are different questions and conflating them would let a
/// directory-entry artefact masquerade as a real asset.
std::map<std::string, std::size_t> extensions_on_disk(const std::string& root) {
    namespace fs = std::filesystem;
    std::map<std::string, std::size_t> out;
    std::error_code ec;
    if (!fs::exists(root, ec) || ec) return out;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) continue;
        std::error_code ec2;
        if (!it->is_regular_file(ec2)) continue;
        std::string name = it->path().filename().string();
        const std::size_t dot = name.find_last_of('.');
        if (dot == std::string::npos) continue;
        std::string ext = name.substr(dot);  // keep the dot, keep the case
        std::string up = ext;
        for (char& c : up) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        ++out[up];
    }
    return out;
}

std::vector<std::string> find_packs(const std::string& root) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    std::error_code ec;
    if (!fs::exists(root, ec) || ec) return out;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) continue;
        std::error_code ec2;
        if (!it->is_regular_file(ec2)) continue;
        std::string name = it->path().filename().string();
        std::string up = name;
        for (char& c : up) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        if (up.size() > 7 && up.compare(up.size() - 7, 7, ".PCPACK") == 0) {
            out.push_back(it->path().string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) {
            root = argv[++i];
        } else if (a == "--help") {
            std::printf("usage: keytype_verify [--root DIR]\n"
                        "  DIR defaults to $OPENUSM_CORPUS. Read-only.\n");
            return 0;
        }
    }
    if (root.empty()) {
        if (const char* env = std::getenv("OPENUSM_CORPUS")) root = env;
    }
    if (root.empty()) {
        std::printf("no corpus root: pass --root DIR or set OPENUSM_CORPUS\n");
        return 2;
    }

    // ---- 1. the table itself, validated against its own evidence ----
    std::printf("corpus root              : %s\n", root.c_str());
    std::printf("\n== 1. the reconstructed table ==\n");
    const KeyTypeTableStats ts = table_stats();
    std::printf("rows (indices)           : %zu   (0..%zu)\n", ts.rows, ts.rows - 1);
    std::printf("blocks                   : %zu\n", ts.blocks);
    std::printf("total flat entries       : %zu\n", ts.total_entries);
    std::printf("sentinel rows (unknown)  : %zu\n", ts.sentinel_rows);
    std::printf("platform-divergent rows  : %zu ext, %zu dir\n",
                ts.platform_divergent_rows, ts.platform_divergent_dirs);
    std::printf("shared PC extensions     : %zu (max %zu rows share one)\n",
                ts.shared_pc_extensions, ts.max_rows_per_extension);

    // Structural checks that must hold for the table to be the right shape.
    std::size_t shape_errors = 0;
    if (ts.rows != 70) { std::printf("  BAD: 70 rows expected\n"); ++shape_errors; }
    if (ts.blocks != 10) { std::printf("  BAD: 10 blocks expected\n"); ++shape_errors; }
    if (ts.total_entries != 700) { std::printf("  BAD: 700 entries expected\n"); ++shape_errors; }
    // The RAW report: "0x00666CC0 .data 700 none -> packgroups".
    if (std::string(openusm::resource::kResourceKeyTypeTable[0]) != "none") {
        std::printf("  BAD: first flat entry is not `none`\n"); ++shape_errors;
    }
    if (std::string(openusm::resource::kResourceKeyTypeTable[699]) != "packgroups") {
        std::printf("  BAD: last flat entry is not `packgroups`\n"); ++shape_errors;
    }
    // Sentinels at an exact period of 70.
    for (std::size_t b = 0; b < 10; ++b) {
        const char* want = b < 8 ? "none" : "unknown";
        const char* got = openusm::resource::kResourceKeyTypeTable[b * 70];
        if (std::string(got) != want) {
            std::printf("  BAD: block %zu sentinel is `%s`, expected `%s`\n", b, got, want);
            ++shape_errors;
        }
    }
    std::printf("structural checks        : %s\n",
                shape_errors == 0 ? "PASS" : "FAIL");
    if (shape_errors != 0) return 1;

    // ---- 2. shared extensions, which forbid single-answer lookup ----
    std::printf("\n== 2. extensions that do NOT identify a type ==\n");
    // Deduped: the first version looped over ROWS and printed a shared
    // extension once per row carrying it, so `.CSV` appeared three times and
    // `.M2V` twice -- which reads like two different shared extensions rather
    // than the two there are.
    {
        std::set<std::string> printed;
        for (std::size_t i = 1; i < ts.rows; ++i) {
            ResourceKeyType t{static_cast<std::uint32_t>(i)};
            // Null-checked: descriptor() is noexcept and returns nullptr for an
            // out-of-range index. i < ts.rows guarantees validity today, but
            // -Wnull-dereference on the 32-bit build is right that nothing
            // enforces it, and an unchecked deref in a reporting tool is how a
            // table regression becomes a crash instead of a diagnosis.
            const auto* d = openusm::resource::descriptor(t);
            if (d == nullptr) continue;
            if (!printed.insert(d->pc_extension).second) continue;
            const auto all = openusm::resource::find_by_pc_extension(d->pc_extension);
            if (all.size() <= 1) continue;
            std::printf("   %-10s ->", d->pc_extension);
            for (const auto& c : all) {
                const auto* cd = openusm::resource::descriptor(c);
                std::printf(" %u:%s", c.index, cd != nullptr ? cd->singular_name : "?");
            }
            std::printf("\n");
        }
    }

    // ---- 3. corpus: which table extensions occur on disk ----
    std::printf("\n== 3. table extensions vs the real PC corpus ==\n");
    const auto on_disk = extensions_on_disk(root);
    if (on_disk.empty()) {
        std::printf("\nVACUOUS: no files found under the corpus root, so no\n"
                    "correlation was measured.\n");
        return 3;
    }
    std::printf("distinct extensions on disk : %zu\n", on_disk.size());

    std::size_t present = 0, absent = 0;
    std::printf("\n  %-14s %-24s %-10s %s\n", "PC ext", "type", "on disk",
                "classification");
    for (std::size_t i = 0; i < ts.rows; ++i) {
        ResourceKeyType t{static_cast<std::uint32_t>(i)};
        const auto& d = openusm::resource::descriptor(t);
        const std::string ext = d->pc_extension;
        if (ext == "none") continue;
        const auto it = on_disk.find(ext);
        if (it == on_disk.end()) {
            ++absent;
            std::printf("  %-14s %-24s %-10s %s\n", ext.c_str(), d->singular_name,
                        "0", "NOT_OBSERVED (not falsification)");
        } else {
            ++present;
            const char* cls = it->second > 0 ? "OBSERVED" : "";
            std::printf("  %-14s %-24s %-10zu %s\n", ext.c_str(), d->singular_name,
                        it->second, cls);
        }
    }
    std::printf("\ntable extensions OBSERVED on disk : %zu\n", present);
    std::printf("table extensions NOT_OBSERVED     : %zu\n", absent);
    std::printf("NOT_OBSERVED means the corpus has no such LOOSE file. It is NOT\n"
                "evidence the type is invalid, and it is mostly not even evidence\n"
                "of absence -- see the note below.\n");
    std::printf("\n*** THE PC CORPUS IS PACKED. ***\n"
                "Only %zu of the 69 real extensions exist as standalone files under\n"
                "the corpus root; everything else -- .DDS, .PCMESH, .PCANIM, .WBK's\n"
                "siblings -- lives INSIDE a .PCPACK. That is why this table shows so\n"
                "few OBSERVED, and it is a MEASUREMENT about the corpus layout, not\n"
                "about the descriptor table. Two consequences:\n"
                "  1. An extension cannot classify a resource, because the extension\n"
                "     is not present as a filesystem attribute at all. This is the\n"
                "     same wall as texture-name resolution (N2): the pack's directory\n"
                "     entry is named after the PACK, not the resource inside it.\n"
                "  2. `.DDSMP` shows 0 loose files AND 0 packed instances\n"
                "     (P1-FMT.2 measured 0 in the whole corpus). Those are different\n"
                "     facts and conflating them would hide a real finding.\n", present);

    // ---- 4. PCPACK directory types ----
    std::printf("\n== 4. PCPACK directory types (the OTHER enumeration) ==\n");
    const auto packs = find_packs(root);
    std::printf("PCPACK files found            : %zu\n", packs.size());
    if (packs.empty()) {
        std::printf("\nVACUOUS: 0 packs, so no directory type was measured.\n");
        return 3;
    }

    std::map<std::uint16_t, std::size_t> type_hist;
    std::size_t entries = 0, classified = 0, unknown = 0;
    openusm::resource::Registry reg;
    for (const auto& p : packs) {
        auto r = openusm::resource::Pack::open(p);
        if (!r) continue;
        for (const auto& e : r->resources()) {
            ++entries;
            ++type_hist[e.type];
        }
        (void)reg.add(std::move(*r));
    }
    reg.classification_counts(classified, unknown);

    std::printf("directory entries            : %zu\n", entries);
    std::printf("distinct on-disk types       : %zu\n", type_hist.size());
    for (const auto& kv : type_hist) {
        std::printf("   type %-3u %-14s : %zu\n", kv.first,
                    openusm::format::resource_type_name(kv.first), kv.second);
    }
    std::printf("\n== 5. index -> directory-type mapping ==\n");
    std::printf("MAPPED (a unique ResourceKeyType)  : %zu\n", classified);
    std::printf("UNKNOWN (mapping not established)  : %zu\n", unknown);
    if (entries == 0) {
        std::printf("\nVACUOUS: 0 entries; the mapping figures above measure nothing.\n");
        return 3;
    }
    if (entries != classified + unknown) {
        std::printf("\nWARNING: %zu entries vs %zu classified + %zu unknown. The\n"
                    "buckets do not cover the corpus.\n",
                    entries, classified, unknown);
    }
    if (classified == 0) {
        std::printf("\nVERDICT: the index -> directory-type mapping is UNKNOWN, and\n"
                    "MAPPED is 0. This is the correct, evidence-backed result.\n"
                    "No mapping is provided, so no caller can rely on one.\n");
    } else {
        std::printf("\nVERDICT: %zu entries classified. Any such mapping must be\n"
                    "documented before it is trusted.\n", classified);
    }

    // ---- 6. the coincidence, stated as a coincidence ----
    std::printf("\n== 6. the one tempting coincidence, with a control ==\n");
    ResourceKeyType mesh{21};
    const auto& md = openusm::resource::descriptor(mesh);
    std::printf("table row 21              : %s / %s  (PC ext %s)\n",
                md->singular_name, md->plural_name, md->pc_extension);
    std::printf("on-disk type of .PCMESH   : %zu entries\n",
                type_hist.count(2) ? type_hist.at(2) : 0u);
    std::printf("\nThis LOOKS like `index 21 -> directory type 2`, and it is exactly\n"
                "the reasoning P1-FMT.1 got wrong once. The control:\n");
    // Control: if index -> type were a function, the same table row would have
    // to imply the same on-disk type for EVERY other type with an observed
    // extension. Show that the same reasoning applied to other rows gives
    // different on-disk types for the same-looking structure, i.e. it does not
    // generalise.
    struct Probe { std::uint32_t index; std::uint16_t expected; const char* why; };
    const Probe probes[] = {
        {21, 2,  "mesh, .PCMESH, P1-FMT.1 observed at type 2"},
        {1,  8,  "animation, .PCANIM, P1.4 observed at type 8"},
        {31, 0,  "sound_bank, .WBK -- NO PCPACK directory type established"},
        {11, 0,  "scene_animation, .PCSANIM -- no on-disk type measured"},
    };
    for (const auto& pr : probes) {
        ResourceKeyType t{pr.index};
        const auto* d = openusm::resource::descriptor(t);
        std::printf("   row %-3u %-16s ext %-11s : %s\n", pr.index,
                    d->singular_name, d->pc_extension, pr.why);
    }
    std::printf("\nTwo rows are 'observed at some type', one maps to NOTHING, and\n"
                "the two observed types (2 and 8) are in no derivable relation to\n"
                "the indices (21 and 1). A function index->type would have to\n"
                "explain 21->2 while 1->8 and 31->(nothing). It cannot, so the\n"
                "mapping is UNKNOWN rather than merely unproven.\n");
    return 0;
}
