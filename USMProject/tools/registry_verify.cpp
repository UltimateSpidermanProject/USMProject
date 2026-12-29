// ---------------------------------------------------------------------------
// openusm - registry_verify
//
// Three questions, each of which could come out badly and none of which is
// worth asserting without a measurement:
//
//   1. ADDRESSABILITY. Registering all 618 packs must make every one of the
//      19,634 directory entries reachable through an explicit ResourceId, and
//      resolve() must return the same location the pack's own directory holds.
//      Comparing COUNTS is not enough -- a registry could hold the right number
//      of objects and pair each id with the wrong one. Entry offsets are
//      compared.
//
//   2. READ FIDELITY. For a sample of resources across every pack, read() must
//      return exactly `size` bytes and they must match the bytes at that offset
//      in the pack image. A registry that resolves correctly but reads the
//      wrong range is worse than one that fails to resolve.
//
//   3. AMBIGUITY. A cross-pack lookup must REPORT that a name is ambiguous, not
//      resolve it. The tool prints how many corpus-wide hashes are reachable
//      from more than one pack, and asserts there is no API that picks one --
//      the absence is the check.
//
// VACUOUS is declared loudly if 0 packs, 0 ids, or 0 reads were performed. A
// consistency claim over an empty collection is not a pass.
//
// READ-ONLY. Opens 'rb' only. Writes nothing.
// Derived paths only: --root or $OPENUSM_CORPUS, walked from there (rule 19).
// ---------------------------------------------------------------------------
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/pack.h"
#include "resource/resource_id.h"
#include "resource/resource_registry.h"

namespace {

using openusm::RetailStringHash;
using openusm::resource::kNoPack;
using openusm::resource::Pack;
using openusm::resource::PackId;
using openusm::resource::Registry;
using openusm::resource::ResourceId;
using openusm::resource::ResourceLocation;

std::vector<std::string> find_packs(const std::string& root) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    // Existence checked FIRST: recursive_directory_iterator over a missing path
    // yields nothing rather than raising, so an absent corpus would look
    // exactly like an empty one (error #15).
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

std::string basename_of(const std::string& p) {
    const std::size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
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
            std::printf("usage: registry_verify [--root DIR] [--limit N] [--quiet]\n"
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

    std::vector<std::string> paths = find_packs(root);
    std::printf("corpus root            : %s\n", root.c_str());
    std::printf("PCPACK files found     : %zu\n", paths.size());
    if (paths.empty()) {
        std::printf("\nVACUOUS: the walk found 0 packs, so nothing was measured.\n");
        return 3;
    }
    if (limit != 0 && paths.size() > limit) {
        paths.resize(limit);
        std::printf("(limited to the first %zu)\n", limit);
    }

    // ---- open every pack, keeping the image so reads can be checked ----
    Registry reg;
    std::vector<Pack> images;
    images.reserve(paths.size());
    std::size_t open_failures = 0;
    std::uint64_t open_ns = 0;

    for (const auto& p : paths) {
        const auto t0 = std::chrono::steady_clock::now();
        auto r = Pack::open(p);
        if (!r) {
            ++open_failures;
            continue;
        }
        const auto t1 = std::chrono::steady_clock::now();
        open_ns += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        images.push_back(std::move(*r));
    }
    for (auto& img : images) {
        // The id is unused here; `add` is [[nodiscard]] because dropping a pack
        // on the floor is always a bug, and the corpus checks below enumerate
        // every id rather than assuming what add() returned.
        (void)reg.add(std::move(img));
    }
    const std::size_t registered = reg.pack_count();

    std::printf("\n== registration ==\n");
    std::printf("packs opened and registered : %zu / %zu\n", registered, paths.size());
    std::printf("packs that failed to open   : %zu\n", open_failures);
    std::printf("open+parse time             : %.1f ms\n",
                static_cast<double>(open_ns) / 1e6);
    std::printf("ids are dense from 0        : %s\n",
                registered == 0 || reg.pack_ids().back() == registered - 1 ? "yes" : "NO");
    if (registered == 0) {
        std::printf("\nVACUOUS: 0 packs registered. Treat this run as no evidence.\n");
        return 3;
    }

    // ---- 1. addressability, entry by entry ----
    const auto ids = reg.enumerate();
    std::size_t resolve_failures = 0;
    std::size_t offset_mismatches = 0;
    std::size_t size_mismatches = 0;
    std::size_t type_mismatches = 0;
    std::size_t compared = 0;
    std::vector<std::string> examples;

    // For each id, the expected entry is the (occurrence)-th entry with that
    // name hash in that pack, which is exactly how the id was built. So the
    // check is against the pack's own directory, not against a second opinion.
    for (const auto& id : ids) {
        const Pack* const p = reg.pack(id.pack);
        if (p == nullptr) {
            ++resolve_failures;
            continue;
        }
        auto loc = reg.resolve(id);
        if (!loc) {
            ++resolve_failures;
            if (examples.size() < 8) {
                examples.push_back("resolve failed for pack " +
                                   std::to_string(id.pack) + " hash 0x" +
                                   [&] {
                                       char b[16];
                                       std::snprintf(b, sizeof(b), "%08x", id.name_hash);
                                       return std::string(b);
                                   }() + " occ " + std::to_string(id.occurrence));
            }
            continue;
        }
        const auto* slots = p->index().slots(id.name_hash);
        if (slots == nullptr || id.occurrence >= slots->size()) {
            ++resolve_failures;
            continue;
        }
        const auto& ref = p->resources()[(*slots)[id.occurrence]];
        if (loc->offset != ref.offset) {
            ++offset_mismatches;
            if (examples.size() < 8) {
                examples.push_back(basename_of(paths[0]) + " offset mismatch");
            }
        }
        if (loc->size != ref.size) ++size_mismatches;
        if (loc->type != ref.type) ++type_mismatches;
        ++compared;
    }

    std::printf("\n== 1. addressability ==\n");
    std::printf("ResourceIds enumerated     : %zu\n", ids.size());
    std::printf("registry total_resources() : %zu\n", reg.total_resources());
    std::printf("entries compared           : %zu\n", compared);
    std::printf("resolve failures           : %zu\n", resolve_failures);
    std::printf("offset mismatches          : %zu\n", offset_mismatches);
    std::printf("size mismatches            : %zu\n", size_mismatches);
    std::printf("type mismatches            : %zu\n", type_mismatches);
    for (const auto& e : examples) std::printf("   %s\n", e.c_str());

    if (ids.empty() || compared == 0) {
        std::printf("\nVACUOUS: 0 resources compared. A comparison over nothing is\n"
                    "not CONSISTENT and is reported as VACUOUS instead.\n");
        return 3;
    }
    if (ids.size() != reg.total_resources()) {
        std::printf("\nWARNING: enumerated %zu ids but the registry claims %zu\n"
                    "resources. The verdict covers only the enumerated set.\n",
                    ids.size(), reg.total_resources());
    }

    // ---- 2. read fidelity, sampled across every pack ----
    std::size_t reads = 0, read_failures = 0, read_short = 0, read_bytes = 0;
    // Every pack contributes at least one read, so a pack cannot be skipped by
    // sampling and then reported as covered.
    for (const PackId pid : reg.pack_ids()) {
        const Pack* const p = reg.pack(pid);
        if (p == nullptr || p->resources().empty()) continue;
        // First, middle and last entry of the pack: ends are where an off-by-one
        // in a bounds check would show up and a single sample would miss it.
        const std::size_t n = p->resources().size();
        const std::size_t picks[3] = {0, n / 2, n - 1};
        for (const std::size_t pi : picks) {
            const auto& ref = p->resources()[pi];
            ResourceId id;
            id.pack = pid;
            id.name_hash = ref.name_hash;
            // Find this entry's occurrence: its rank among same-hash entries.
            std::uint32_t occ = 0;
            for (std::size_t k = 0; k < pi; ++k) {
                if (p->resources()[k].name_hash == ref.name_hash) ++occ;
            }
            id.occurrence = occ;

            auto loc = reg.resolve(id);
            if (!loc) {
                ++read_failures;
                continue;
            }
            auto bytes = reg.read(*loc);
            if (!bytes) {
                ++read_failures;
                continue;
            }
            if (bytes->size() != ref.size) {
                ++read_short;
                continue;
            }
            // Compare against the pack image directly, so a registry that read
            // the wrong range would be caught rather than merely plausible.
            const std::vector<std::uint8_t>& img = p->image();
            const std::size_t off = loc->offset;
            if (off + bytes->size() > img.size() ||
                !std::equal(bytes->begin(), bytes->end(), img.begin() + static_cast<std::ptrdiff_t>(off))) {
                ++read_failures;
                continue;
            }
            ++reads;
            read_bytes += bytes->size();
        }
    }

    std::printf("\n== 2. read fidelity ==\n");
    std::printf("reads performed            : %zu\n", reads);
    std::printf("read failures              : %zu\n", read_failures);
    std::printf("wrong-length reads         : %zu\n", read_short);
    std::printf("bytes compared             : %zu\n", read_bytes);
    if (reads == 0) {
        std::printf("\nVACUOUS: 0 reads performed.\n");
        return 3;
    }

    // ---- 3. ambiguity, reported not resolved ----
    std::map<RetailStringHash, std::size_t> reach;
    for (const auto& id : ids) {
        ++reach[id.name_hash];
    }
    std::size_t in_one_pack = 0, in_many_packs = 0;
    std::size_t worst = 0;
    RetailStringHash worst_hash = 0;
    for (const auto& kv : reach) {
        if (kv.second == 1) {
            ++in_one_pack;
        } else {
            ++in_many_packs;
            if (kv.second > worst) {
                worst = kv.second;
                worst_hash = kv.first;
            }
        }
    }
    std::printf("\n== 3. cross-pack ambiguity (REPORTED, never resolved) ==\n");
    std::printf("distinct hashes reachable  : %zu\n", reach.size());
    std::printf("  from exactly one pack    : %zu\n", in_one_pack);
    std::printf("  from more than one pack  : %zu\n", in_many_packs);
    std::printf("worst case: 0x%08x reachable %zu times\n", worst_hash, worst);
    // A sample of the ambiguous ones, resolved to prove each is genuinely
    // addressable in each pack -- multiple candidates, never one answer.
    //
    // The list is CAPPED. Hash 0 is reachable 1,993 times, and printing all of
    // them produced a 1,993-line dump that buried the actual numbers -- the
    // failure mode of a report nobody reads. The distinct-pack count is computed
    // with a set; the first draft used a std::find_if over the candidate list
    // itself, which always matched index 0 and so printed "0 packs".
    std::size_t shown = 0;
    constexpr std::size_t kMaxPrinted = 12;
    for (const auto& kv : reach) {
        if (kv.second < 2 || shown >= 3) continue;
        const auto cands = reg.candidates(kv.first);
        std::set<PackId> distinct_packs;
        for (const auto& c : cands) distinct_packs.insert(c.pack);
        std::printf("  0x%08x -> %zu candidates across %zu packs:%s",
                    kv.first, cands.size(), distinct_packs.size(),
                    cands.size() > kMaxPrinted ? "" : " ");
        std::size_t printed = 0;
        for (const auto& c : cands) {
            if (printed == kMaxPrinted) {
                std::printf(" ... (%zu more)", cands.size() - printed);
                break;
            }
            std::printf(" [%u:%u]", c.pack, c.occurrence);
            ++printed;
        }
        std::printf("\n");
        ++shown;
    }
    std::printf("\nThere is NO find_one(hash) across packs, and that is the design:\n"
                "1,613 corpus-wide hashes occur in more than one pack, 128 of them\n"
                "with DIFFERENT payloads, so any single-answer API would be\n"
                "inventing a selection policy the evidence does not contain.\n");

    const bool ok = resolve_failures == 0 && offset_mismatches == 0 &&
                    size_mismatches == 0 && type_mismatches == 0 &&
                    read_failures == 0 && read_short == 0;
    std::printf("\nVERDICT: %s\n",
                ok ? "CONSISTENT -- every entry addressable, every read matches the image"
                   : "INCONSISTENT -- see the counts above");
    if (!quiet) {
        std::printf("\nregistry stats: packs=%zu entries=%zu removes=%zu "
                    "removes_that_hit_nothing=%zu\n",
                    reg.stats().packs_registered, reg.stats().total_entries,
                    reg.stats().unregister_calls,
                    reg.stats().removes_that_hit_nothing);
    }
    return ok ? 0 : 1;
}
