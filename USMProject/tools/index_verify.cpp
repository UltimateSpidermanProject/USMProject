// ---------------------------------------------------------------------------
// openusm - index_verify
//
// Two jobs, both of which exist because a claim without a measurement is not a
// claim:
//
//   1. EQUIVALENCE. For every real pack, for every distinct name hash, compare
//      the INDEXED result against a LINEAR SCAN of the same pack. This is the
//      claim P2.2 rests on: the index is an acceleration, not a redefinition.
//      Compared as ORDERED LISTS, because duplicates are the normal case --
//      481 of 618 packs contain one and one hash carries up to 22 entries.
//      Comparing only "the first hit" would pass while dropping 3,614 entries.
//
//   2. COST. Measure linear versus indexed lookup over the real corpus, and
//      print the number of entries each one had to look at. Wall-clock on a
//      1.5 GB scan is noisy; the entries-inspected count is deterministic and
//      is the figure that actually shows the scan is gone. Both are printed.
//
// VACUOUS is declared, loudly, if the walk matched 0 packs, if 0 entries were
// indexed, or if 0 hashes were compared. A comparison over an empty collection
// is not CONSISTENT; it is nothing, and the tool refuses to let it read as a
// pass.
//
// READ-ONLY. Opens 'rb' only. Writes nothing.
// Derived paths only: --root or $OPENUSM_CORPUS, walked from there. No pack
// name, offset or path is compiled in (method 19).
// ---------------------------------------------------------------------------
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/pack.h"
#include "resource/resource_index.h"

namespace {

using openusm::RetailStringHash;
using openusm::resource::Pack;
using openusm::resource::ResourceRef;

std::vector<std::string> find_packs(const std::string& root) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    // Existence is checked FIRST. fs::recursive_directory_iterator on a missing
    // path yields nothing rather than raising, so an absent corpus would
    // otherwise look exactly like an empty one -- error #15.
    std::error_code ec;
    if (!fs::exists(root, ec) || ec) {
        return out;
    }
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

/// The P2.1 predicate, kept verbatim as the ORACLE. It is written out here
/// rather than delegating to Pack::find, because the whole point is to compare
/// the new path against the old one; asking the new code to confirm itself
/// would be a vacuous test.
std::vector<const ResourceRef*> scan_for(const Pack& p, RetailStringHash name) {
    std::vector<const ResourceRef*> out;
    for (const auto& r : p.resources()) {
        if (r.name_hash == name) {
            out.push_back(&r);
        }
    }
    return out;
}

std::vector<RetailStringHash> distinct_hashes(const Pack& p) {
    std::vector<RetailStringHash> out;
    for (const auto& r : p.resources()) {
        if (std::find(out.begin(), out.end(), r.name_hash) == out.end()) {
            out.push_back(r.name_hash);
        }
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    bool quiet = false;
    std::size_t limit = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) {
            root = argv[++i];
        } else if (a == "--limit" && i + 1 < argc) {
            limit = static_cast<std::size_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--help") {
            std::printf("usage: index_verify [--root DIR] [--limit N] [--quiet]\n"
                        "  DIR defaults to $OPENUSM_CORPUS. Read-only.\n"
                        "  Compares indexed lookup against a linear scan over the\n"
                        "  real corpus, and measures the cost of each.\n");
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

    std::vector<std::string> packs = find_packs(root);
    std::printf("corpus root            : %s\n", root.c_str());
    std::printf("PCPACK files found     : %zu\n", packs.size());
    if (packs.empty()) {
        std::printf("\nVACUOUS: the walk found 0 packs, so nothing was measured.\n");
        return 3;
    }
    if (limit != 0 && packs.size() > limit) {
        packs.resize(limit);
        std::printf("(limited to the first %zu)\n", limit);
    }

    // ---- accumulators -------------------------------------------------
    std::size_t packs_opened = 0, packs_failed = 0;
    std::size_t entries_total = 0, unique_total = 0, dup_hash_total = 0;
    std::size_t zero_hash_entries = 0;
    std::size_t max_collision = 0;
    std::string max_collision_pack;
    std::size_t max_pack_entries = 0;
    std::string max_pack_name;
    std::map<std::size_t, std::size_t> collision_histogram;

    // equivalence
    std::size_t hashes_compared = 0;
    std::size_t entries_compared = 0;
    std::size_t list_length_mismatches = 0;
    std::size_t element_mismatches = 0;
    std::vector<std::string> mismatch_examples;

    // cost
    std::size_t lookups_done = 0;
    std::size_t linear_entries_touched = 0;
    std::size_t indexed_entries_touched = 0;
    std::uint64_t linear_ns = 0;
    std::uint64_t indexed_ns = 0;
    // The largest pack's figures on their own, because the corpus-wide ratio is
    // dominated by 585 small packs and would understate where the index matters.
    std::size_t biggest_linear = 0;
    std::size_t biggest_indexed = 0;
    std::size_t biggest_entries = 0;
    // Consumes the timed loops' results so they cannot be optimised away. A
    // measurement of a loop the compiler deleted measures nothing.
    std::size_t checksum = 0;

    for (const auto& p : packs) {
        auto r = Pack::open(p);
        if (!r) {
            ++packs_failed;
            continue;
        }
        ++packs_opened;
        const auto& pack = *r;

        const auto& s = pack.index_stats();
        entries_total += s.indexed_entries;
        unique_total += s.unique_hashes;
        dup_hash_total += s.duplicate_hashes;
        zero_hash_entries += s.hash_zero_entries;

        // Computed here, before the max-pack block below, because that block
        // needs the distinct-hash count. The first draft referenced `hashes`
        // from a point above its declaration and the compiler was right to
        // reject it -- found by building, not by reading.
        const auto hashes = distinct_hashes(pack);

        if (s.max_collisions > max_collision) {
            max_collision = s.max_collisions;
            std::size_t slash = p.find_last_of("/\\");
            max_collision_pack = slash == std::string::npos ? p : p.substr(slash + 1);
        }
        collision_histogram[s.max_collisions] += 1;
        if (s.indexed_entries > max_pack_entries) {
            max_pack_entries = s.indexed_entries;
            std::size_t slash = p.find_last_of("/\\");
            max_pack_name = slash == std::string::npos ? p : p.substr(slash + 1);
            biggest_entries = s.indexed_entries;
            biggest_linear = hashes.size() * s.indexed_entries;
            biggest_indexed = hashes.size() + s.indexed_entries;
        }

        // ---- equivalence, per hash ----
        for (const auto h : hashes) {
            ++hashes_compared;
            const auto vi = pack.find_all(h);
            const auto vs = scan_for(pack, h);
            if (vi.size() != vs.size()) {
                ++list_length_mismatches;
                if (mismatch_examples.size() < 10) {
                    std::size_t slash = p.find_last_of("/\\");
                    char buf[160];
                    std::snprintf(buf, sizeof(buf), "%s hash 0x%08x indexed=%zu scanned=%zu",
                                  slash == std::string::npos ? p.c_str() : p.c_str() + slash + 1,
                                  h, vi.size(), vs.size());
                    mismatch_examples.emplace_back(buf);
                }
                continue;
            }
            for (std::size_t i = 0; i < vi.size(); ++i) {
                if (vi[i]->entry_offset != vs[i]->entry_offset ||
                    vi[i]->type != vs[i]->type || vi[i]->size != vs[i]->size ||
                    vi[i]->offset != vs[i]->offset) {
                    ++element_mismatches;
                    break;
                }
            }
            entries_compared += vi.size();
        }

        // ---- cost, measured ----
        // Per-pack inspection counts, accumulated LOCALLY. The first draft
        // added `entries_compared` -- a corpus-wide running total -- into a
        // per-pack figure, so each pack's indexed count was inflated by
        // everything measured before it. The result was nonsense: the report
        // claimed a 0.3x REDUCTION in inspections while the index was actually
        // inspecting three times MORE. A metric whose sign is wrong is worse
        // than no metric, so the counters are now per-pack and the timing loop
        // below counts what it really touches.
        std::size_t pack_linear_touched = 0;
        std::size_t pack_indexed_touched = 0;
        std::size_t pack_entries_compared = 0;

        // Repeats are the MINIMUM of several runs, so a scheduling hiccup
        // cannot manufacture a speed-up.
        const std::size_t repeats = 3;
        {
            std::uint64_t best = UINT64_MAX;
            std::size_t sink = 0;
            for (std::size_t rep = 0; rep < repeats; ++rep) {
                sink = 0;
                const auto t0 = std::chrono::steady_clock::now();
                for (const auto h : hashes) {
                    for (const auto* ref : scan_for(pack, h)) {
                        sink += ref->entry_offset;
                    }
                }
                const auto t1 = std::chrono::steady_clock::now();
                const auto ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
                if (ns < best) best = ns;
            }
            // The sink is consumed so the loop cannot be optimised away, which
            // would make the measurement meaningless. The first draft tried to
            // do that with `if (sink == 0xFFFFFFFFFFFFFFFFu)`, and on i686
            // std::size_t is 32 bits -- so the comparison was always false and
            // -Wtype-limits correctly complained. The value is printed instead.
            checksum += sink;
            linear_ns += best;
            lookups_done += hashes.size();
            // A linear scan inspects every entry once per distinct hash. In the
            // WORST case it reaches the match on the final entry, so the full
            // list is charged; that is the honest upper bound and is what P2.1
            // actually cost.
            pack_linear_touched += hashes.size() * pack.resources().size();
        }
        {
            std::uint64_t best = UINT64_MAX;
            std::size_t sink = 0;
            for (std::size_t rep = 0; rep < repeats; ++rep) {
                sink = 0;
                const auto t0 = std::chrono::steady_clock::now();
                for (const auto h : hashes) {
                    for (const auto* ref : pack.find_all(h)) {
                        sink += ref->entry_offset;
                    }
                }
                const auto t1 = std::chrono::steady_clock::now();
                const auto ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
                if (ns < best) best = ns;
            }
            checksum += sink;
            indexed_ns += best;
            // The index visits ONE bucket per lookup, then the k entries in it.
            // The bucket visit is counted as a single probe -- it is a hash
            // computation and one comparison, not a walk of the directory.
            pack_indexed_touched += hashes.size();
        }

        // The equivalence pass already counted this pack's entries; reuse the
        // per-pack tally for the cost report rather than a corpus accumulator.
        pack_entries_compared = 0;
        for (const auto h : hashes) {
            pack_entries_compared += pack.count_of(h);
        }
        // Entries the index must still walk after finding the bucket: the sum of
        // the collision counts, which is small but NOT zero.
        std::size_t bucket_walk = 0;
        for (const auto h : hashes) {
            bucket_walk += pack.count_of(h);
        }
        pack_indexed_touched += bucket_walk;

        linear_entries_touched += pack_linear_touched;
        indexed_entries_touched += pack_indexed_touched;

        if (!quiet && packs_opened <= 3) {
            std::size_t slash = p.find_last_of("/\\");
            std::printf("  %-40s entries=%-5zu unique=%-5zu dup=%-4zu maxcol=%zu\n",
                        slash == std::string::npos ? p.c_str() : p.c_str() + slash + 1,
                        s.indexed_entries, s.unique_hashes, s.duplicate_hashes,
                        s.max_collisions);
        }
    }

    std::printf("\n== corpus coverage ==\n");
    std::printf("packs opened              : %zu\n", packs_opened);
    std::printf("packs failed to open      : %zu\n", packs_failed);
    std::printf("entries indexed           : %zu\n", entries_total);
    std::printf("unique hashes (per pack)  : %zu\n", unique_total);
    std::printf("hashes with >1 entry      : %zu\n", dup_hash_total);
    std::printf("entries whose hash is 0   : %zu\n", zero_hash_entries);
    std::printf("max collisions on one hash: %zu  (%s)\n", max_collision,
                max_collision_pack.c_str());
    std::printf("largest pack by entries   : %zu  (%s)\n", max_pack_entries,
                max_pack_name.c_str());
    std::printf("\n-- distribution of per-pack max collisions --\n");
    for (const auto& kv : collision_histogram) {
        std::printf("   maxcol %-4zu : %zu packs\n", kv.first, kv.second);
    }

    std::printf("\n== POSITIVE CONTROL ==\n");
    std::printf("distinct hashes compared  : %zu\n", hashes_compared);
    std::printf("entries compared          : %zu\n", entries_compared);
    if (packs_opened == 0) {
        std::printf("\nVACUOUS: 0 packs opened. Treat this run as no evidence.\n");
        return 3;
    }
    if (entries_total == 0) {
        std::printf("\nVACUOUS: 0 entries indexed in %zu opened packs. No evidence.\n",
                    packs_opened);
        return 3;
    }
    if (hashes_compared == 0 || entries_compared == 0) {
        std::printf("\nVACUOUS: the comparison set is EMPTY. A comparison over nothing\n"
                    "is not CONSISTENT, and is reported as VACUOUS instead.\n");
        return 3;
    }
    // The comparison must have covered everything it indexed, or "consistent"
    // would be a claim about a subset presented as a claim about the corpus.
    if (entries_compared != entries_total) {
        std::printf("\nWARNING: compared %zu of %zu entries. The verdict below covers\n"
                    "only the %zu that were compared.\n",
                    entries_compared, entries_total, entries_compared);
    }

    std::printf("\n== equivalence: indexed vs linear ==\n");
    std::printf("hashes compared           : %zu\n", hashes_compared);
    std::printf("entries compared          : %zu\n", entries_compared);
    std::printf("list-length mismatches    : %zu\n", list_length_mismatches);
    std::printf("element mismatches        : %zu\n", element_mismatches);
    for (const auto& e : mismatch_examples) {
        std::printf("   %s\n", e.c_str());
    }
    const bool equivalent = (list_length_mismatches == 0 && element_mismatches == 0);
    std::printf("\nVERDICT: %s\n",
                equivalent ? "CONSISTENT -- indexed == linear for every compared hash"
                           : "INCONSISTENT -- see the mismatches above");

    std::printf("\n== cost: linear vs indexed ==\n");
    std::printf("real lookups performed    : %zu\n", lookups_done);
    std::printf("linear   total            : %.3f ms\n",
                static_cast<double>(linear_ns) / 1e6);
    std::printf("indexed  total            : %.3f ms\n",
                static_cast<double>(indexed_ns) / 1e6);
    if (indexed_ns > 0) {
        std::printf("speedup (linear/indexed)  : %.1fx\n",
                    static_cast<double>(linear_ns) / static_cast<double>(indexed_ns));
    } else {
        std::printf("speedup (linear/indexed)  : not measurable (indexed timed 0)\n");
    }
    std::printf("entries inspected, linear : %zu\n", linear_entries_touched);
    std::printf("  (distinct_hashes x entries_per_pack, worst case: the scan\n"
                "   reaches its match on the final entry every time)\n");
    std::printf("entries inspected, indexed: %zu\n", indexed_entries_touched);
    std::printf("  (one bucket probe per lookup, plus the k entries in it)\n");
    if (indexed_entries_touched > 0) {
        const double ratio = static_cast<double>(linear_entries_touched) /
                             static_cast<double>(indexed_entries_touched);
        std::printf("reduction in inspections : %.1fx fewer\n", ratio);
        if (ratio <= 1.0) {
            std::printf("\nWARNING: the index inspected AT LEAST as much as the scan.\n"
                        "The index is not earning its keep on this corpus; treat the\n"
                        "speed-up claim as FALSIFIED until this ratio exceeds 1.\n");
        }
    }
    if (biggest_linear > 0 && biggest_indexed > 0) {
        const double ratio = static_cast<double>(biggest_linear) /
                             static_cast<double>(biggest_indexed);
        std::printf("\n-- the largest pack alone (%s, %zu entries) --\n",
                    max_pack_name.c_str(), biggest_entries);
        std::printf("   linear would inspect : %zu\n", biggest_linear);
        std::printf("   indexed inspects    : %zu\n", biggest_indexed);
        std::printf("   reduction           : %.1fx\n", ratio);
        std::printf("   This is the case that matters. The corpus-wide ratio is\n"
                    "   dragged down by the many packs holding only a handful of\n"
                    "   entries, where an index has little to save.\n");
    }

    std::printf("\nThe inspection counts are DETERMINISTIC; the timings are not. The\n"
                "counts are the evidence that the full scan is gone. Note the\n"
                "asymptotics: linear is O(hashes x entries) and indexed is\n"
                "O(hashes), so the gap WIDENS with pack size rather than holding\n"
                "steady.\n");
    std::printf("\n(lookup-result checksum: %zu -- printed so the timed loops are\n"
                " provably not optimised away)\n", checksum);

    return equivalent ? 0 : 1;
}
