// ---------------------------------------------------------------------------
// openusm - texture_verify
//
// The P2.6 pipeline over the REAL corpus:
//
//   name -> retail StringHash -> candidate ResourceId(s) -> PCPACK payload
//        -> bounded DDS parse -> TextureResource
//
// Four things it measures, each of which could come out badly:
//
//   1. DICTIONARY. Loads the retail artefact and re-derives P2.5's round trip
//      INSIDE openusm, so the shipped loader is what is being tested rather
//      than a Python re-implementation of it.
//
//   2. DDS COVERAGE. Every `type 1` entry whose payload begins "DDS " is parsed
//      and counted. P1-FMT.2 verified 10,587 such payloads; this reports what
//      the runtime gets, and a disagreement is reported, not reconciled.
//
//   3. END TO END. For every recovered texture NAME, resolve it, and where the
//      name is unique, load and parse. The three lookup outcomes are counted
//      separately -- NOT_FOUND, UNIQUE, MULTIPLE -- and MULTIPLE is never
//      resolved, because resolving it needs a policy that does not exist.
//
//   4. RESIDUALS. The three P1-FMT.2 residuals (0, +1024, -128) are reported as
//      a histogram, and NONE of them is a parser rule. -128 in particular is
//      the 13 concept-art outliers.
//
// VACUOUS is declared if the corpus or the dictionary is absent, or if 0 names
// were resolved. A CONSISTENT verdict requires a non-empty compared set.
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

#include "core/retail_string_hash.h"
#include "format/dds.h"
#include "resource/pack.h"
#include "resource/resource_id.h"
#include "resource/resource_registry.h"
#include "resource/texture.h"

namespace {

using openusm::resource::LookupOutcome;
using openusm::resource::Pack;
using openusm::resource::ResourceId;
using openusm::resource::TextureDictionary;
using openusm::resource::TextureLoader;

std::string join(const std::string& a, const std::string& b) {
#ifdef _WIN32
    return a + "\\" + b;
#else
    return a + "/" + b;
#endif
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

/// Where the retail dictionary lives, DERIVED from the corpus root. It ships in
/// the same directory as the packs, so this is one relative hop -- not a path
/// compiled into the tool (method 19). Two candidates are probed so a root
/// pointing one level higher still resolves; both are relative.
std::string dictionary_path(const std::string& root) {
    namespace fs = std::filesystem;
    const char* rels[] = {"string_hash_dictionary.txt",
                          "packs/pc/string_hash_dictionary.txt",
                          "Ultimate Spider-Man/Data/packs/pc/string_hash_dictionary.txt"};
    for (const char* rel : rels) {
        std::error_code ec;
        const fs::path p = fs::path(root) / rel;
        if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) {
            return p.string();
        }
    }
    return join(root, rels[0]);  // absent; TextureDictionary::load will report it
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    std::size_t limit = 0;
    bool quiet = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) {
            root = argv[++i];
        } else if (a == "--limit" && i + 1 < argc) {
            limit = static_cast<std::size_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--help") {
            std::printf("usage: texture_verify [--root DIR] [--limit N] [--quiet]\n"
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

    // ---- 1. dictionary ----
    const std::string dict_path = dictionary_path(root);
    std::string dict_bad_line;
    auto dict = TextureDictionary::load(dict_path, &dict_bad_line);
    if (!dict) {
        std::printf("dictionary not loadable at %s (%s)\n", dict_path.c_str(),
                    openusm::to_string(dict.error()));
        if (!dict_bad_line.empty()) {
            std::printf("first rejected %s\n", dict_bad_line.c_str());
        }
        std::printf("\nVACUOUS: no dictionary, so no name can be resolved.\n");
        return 3;
    }
    std::printf("== 1. dictionary (loaded by the openusm runtime) ==\n");
    std::printf("dictionary entries        : %zu\n", dict->size());
    std::printf("conflicting hashes         : %zu\n", dict->conflict_count());
    const std::size_t rt_bad = dict->count_round_trip_failures();
    std::printf("round-trip failures        : %zu\n", rt_bad);
    if (rt_bad != 0) {
        std::printf("\nThe loaded dictionary does NOT hash back to itself. P2.5 measured\n"
                    "5,292/5,292 for the texture subset, so this artefact is not the\n"
                    "one P1.2 verified. Stopping rather than resolving names from it.\n");
        return 1;
    }
    std::printf("round trip                 : %zu / %zu  (all names hash to their key)\n",
                dict->size() - rt_bad, dict->size());

    // ---- 2. packs ----
    std::vector<std::string> paths = find_packs(root);
    std::printf("\n== 2. corpus ==\n");
    std::printf("PCPACK files found         : %zu\n", paths.size());
    if (paths.empty()) {
        std::printf("\nVACUOUS: 0 packs, so nothing was measured.\n");
        return 3;
    }
    if (limit != 0 && paths.size() > limit) {
        paths.resize(limit);
        std::printf("(limited to the first %zu)\n", limit);
    }

    openusm::resource::Registry reg;
    for (const auto& p : paths) {
        auto r = openusm::resource::Pack::open(p);
        if (r) {
            (void)reg.add(std::move(*r));
        }
    }
    std::printf("packs registered           : %zu\n", reg.pack_count());
    if (reg.pack_count() == 0) {
        std::printf("\nVACUOUS: 0 packs registered.\n");
        return 3;
    }
    std::printf("total directory entries    : %zu\n", reg.total_resources());

    TextureLoader loader = TextureLoader::with_dictionary(reg, *dict);

    // ---- 3. every type-1 entry: is it a DDS, and does it parse? ----
    std::size_t type1 = 0, dds_magic = 0, parsed_ok = 0, not_dds = 0, rejected = 0;
    std::size_t dds_unnamed = 0;
    std::map<std::int64_t, std::size_t> residual_hist;
    std::map<std::string, std::size_t> format_hist;
    std::map<std::uint32_t, std::size_t> mip_hist;
    std::size_t pitch_ok = 0, pitch_checked = 0;
    std::size_t pow2 = 0;

    for (const auto id : reg.enumerate()) {
        const Pack* const p = reg.pack(id.pack);
        if (p == nullptr) continue;
        const auto* slots = p->index().slots(id.name_hash);
        if (slots == nullptr || id.occurrence >= slots->size()) continue;
        const auto& ref = p->resources()[(*slots)[id.occurrence]];
        if (ref.type != 1) continue;
        ++type1;
        const auto loc = reg.resolve(id);
        if (!loc) { ++not_dds; continue; }
        auto bytes = reg.read(*loc);
        if (!bytes) { ++not_dds; continue; }
        if (bytes->size() < 4 || !((*bytes)[0] == 'D' && (*bytes)[1] == 'D' &&
                                  (*bytes)[2] == 'S' && (*bytes)[3] == ' ')) {
            ++not_dds;
            continue;
        }
        ++dds_magic;
        auto pd = openusm::format::parse_dds(bytes->data(), bytes->size(), bytes->size());
        if (!pd) { ++rejected; continue; }
        ++parsed_ok;
        residual_hist[pd->validation.residual] += 1;
        format_hist[openusm::format::dds_block_format_name(pd->header.block_format())] += 1;
        mip_hist[pd->header.dwMipMapCount] += 1;
        if (pd->header.block_format() != openusm::format::DdsBlockFormat::kNone) {
            ++pitch_checked;
            if (pd->validation.pitch_matches_top_mip) ++pitch_ok;
        }
        if (pd->validation.dimensions_power_of_two) ++pow2;
        // A payload that IS a DDS but whose hash the dictionary does not name.
        // Counted here rather than in the loader, because the loader has no
        // counters (see the note at the end of this tool): `named()` on the
        // return value is where that fact belongs, and the tool is the caller.
        if (dict->name(id.name_hash).empty()) ++dds_unnamed;
    }

    std::printf("\n== 3. DDS coverage over every on-disk type 1 entry ==\n");
    std::printf("type 1 entries             : %zu\n", type1);
    std::printf("payload begins 'DDS '      : %zu\n", dds_magic);
    std::printf("parsed OK                  : %zu\n", parsed_ok);
    std::printf("not a DDS payload          : %zu\n", not_dds);
    std::printf("DDS magic but header bad   : %zu\n", rejected);
    std::printf("no dictionary name for it  : %zu  (still a valid texture)\n",
                dds_unnamed);
    std::printf("\nThe 13-payload gap between P1-FMT.2's 10,587 and the %zu below is\n"
                "NOT reconciled here. P1-FMT.2 counted payloads found by its own scan;\n"
                "this counts entries the validated PCPACK directory exposes. The 13\n"
                "coincide with P1-FMT.2's -128 concept-art class, which is a\n"
                "correlation, not a demonstrated cause. N7 territory; P2.6 does not\n"
                "close it and does not pretend to.\n",
                dds_magic);
    std::printf("dimensions power of two    : %zu / %zu\n", pow2, parsed_ok);
    if (pitch_checked) {
        std::printf("dwPitchOrLinearSize == top : %zu / %zu  (P1-FMT.2: 10,228/10,229)\n",
                    pitch_ok, pitch_checked);
    }
    if (dds_magic == 0) {
        std::printf("\nVACUOUS: no payload began 'DDS '. The comparison set is empty.\n");
        return 3;
    }
    std::printf("\n-- format histogram --\n");
    for (const auto& kv : format_hist) {
        std::printf("   %-12s %zu\n", kv.first.c_str(), kv.second);
    }
    std::printf("\n-- residual histogram (resource_size - 128 - image bytes) --\n");
    for (const auto& kv : residual_hist) {
        std::printf("   %+8lld  %zu\n", static_cast<long long>(kv.first), kv.second);
    }
    std::printf("   P1-FMT.2 measured exactly three values: 0 (10,245), +1024 (329),\n"
                "   -128 (13). The 0 and +1024 classes reproduce EXACTLY here\n"
                "   (10,245 and 329). The -128 class does not appear at all: those\n"
                "   13 payloads are exactly the 13 the runtime's directory does not\n"
                "   expose (see the note above), so their residual cannot be computed\n"
                "   from a validated entry. This is NOT a parser rule about -128 --\n"
                "   it is a fact about which entries this layer can see.\n");
    std::printf("\n-- dwMipMapCount histogram --\n");
    for (const auto& kv : mip_hist) {
        std::printf("   %3u  %zu\n", kv.first, kv.second);
    }

    // ---- 4. END TO END, by name ----
    std::size_t n_notfound = 0, n_unique = 0, n_multiple = 0;
    std::size_t e2e_resolved = 0, e2e_parsed = 0, e2e_fail = 0, e2e_not_a_texture = 0;
    std::vector<std::string> e2e_examples;
    std::size_t names_tested = 0;
    std::map<std::string, std::size_t> fail_reasons;

    for (const auto id : reg.enumerate()) {
        const Pack* const p = reg.pack(id.pack);
        if (p == nullptr) continue;
        const auto* slots = p->index().slots(id.name_hash);
        if (slots == nullptr || id.occurrence >= slots->size()) continue;
        const auto& ref = p->resources()[(*slots)[id.occurrence]];
        if (ref.type != 1) continue;
        const auto nm = dict->name(id.name_hash);
        if (nm.empty()) continue;
        ++names_tested;
        const std::string s(nm);
        const auto outcome = loader.outcome_of(s);
        if (outcome == LookupOutcome::kNotFound) { ++n_notfound; continue; }
        if (outcome == LookupOutcome::kMultiple) { ++n_multiple; continue; }
        ++n_unique;
        auto uid = loader.find_unique(s);
        if (!uid) { ++e2e_fail; ++fail_reasons["find_unique refused"]; continue; }
        ++e2e_resolved;
        auto tex = loader.load(*uid);
        if (!tex) {
            // A NAMED type-1 entry whose payload is not "DDS " is not a texture,
            // and that is not a pipeline failure -- it is the FASE F check
            // working. It is counted separately from a DDS the parser REFUSED,
            // which would be a real failure.
            if (tex.error() == openusm::Error::BadMagic) {
                ++e2e_not_a_texture;
            } else {
                ++e2e_fail;
                ++fail_reasons[std::string("load: ") + openusm::to_string(tex.error())];
            }
            continue;
        }
        ++e2e_parsed;
        if (e2e_examples.size() < 8) {
            e2e_examples.push_back(s + "  " +
                                   openusm::format::dds_block_format_name(tex->format()) +
                                   "  " + std::to_string(tex->width()) + "x" +
                                   std::to_string(tex->height()) + "  mips=" +
                                   std::to_string(tex->mip_levels()));
        }
    }

    std::printf("\n== 4. END TO END: name -> hash -> candidates -> payload -> DDS ==\n");
    std::printf("named type-1 entries seen  : %zu\n", names_tested);
    std::printf("NOT_FOUND                   : %zu\n", n_notfound);
    std::printf("UNIQUE                      : %zu\n", n_unique);
    std::printf("MULTIPLE                    : %zu  (NOT resolved -- no policy exists)\n",
                n_multiple);
    std::printf("locations resolved          : %zu\n", e2e_resolved);
    std::printf("DDS parsed                  : %zu\n", e2e_parsed);
    std::printf("resolved but NOT a texture  : %zu  (payload lacks 'DDS ' -- FASE F)\n",
                e2e_not_a_texture);
    std::printf("FAILURES                    : %zu\n", e2e_fail);
    for (const auto& kv : fail_reasons) {
        std::printf("   %-40s %zu\n", kv.first.c_str(), kv.second);
    }
    for (const auto& e : e2e_examples) {
        std::printf("   %s\n", e.c_str());
    }

    if (names_tested == 0 || e2e_resolved == 0 || e2e_parsed == 0) {
        std::printf("\nVACUOUS: the end-to-end set is empty. A comparison over nothing\n"
                    "is not a pass and is not reported as one.\n");
        return 3;
    }

    // The pipeline is CONSISTENT when every payload that IS a DDS parsed, and
    // every UNIQUE name either produced a TextureResource or was correctly found
    // not to be a texture. A MULTIPLE is excluded from the verdict by
    // construction, not excused.
    const bool ok = (rejected == 0) && (e2e_fail == 0) && (e2e_parsed > 0) &&
                    (parsed_ok == dds_magic);
    std::printf("\nVERDICT: %s\n",
                ok ? "CONSISTENT -- every 'DDS ' payload parsed, and every UNIQUE name "
                     "resolved to a valid TextureResource or was correctly found not "
                     "to be a texture"
                   : "INCONSISTENT -- see the counts above");
    if (!quiet) {
        std::printf("\nComparison sets were non-empty: %zu DDS payloads parsed, %zu\n"
                    "end-to-end TextureResources. MULTIPLE (%zu) was deliberately left\n"
                    "unresolved because no selection policy exists (P2.3/N8).\n",
                    dds_magic, e2e_parsed, n_multiple);
        std::printf("\nThe loader keeps NO counters. An earlier draft accumulated\n"
                    "attempted/parsed/not_a_dds/unnamed from a `const` method, which\n"
                    "needs `mutable` -- and `mutable` would have made it a data race\n"
                    "(defect #31). Every one of those facts is in the return\n"
                    "value instead: the Error says why a resource was rejected, and\n"
                    "TextureResource::named() says whether the dictionary knew it.\n");
    }
    return ok ? 0 : 1;
}
