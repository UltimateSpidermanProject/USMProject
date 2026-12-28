// ---------------------------------------------------------------------------
// openusm - pack_verify
//
// Walks real .PCPACK files through the openusm resource layer and prints what
// it actually derives from the corpus. The point is the CROSS-CHECK, and the
// point of a cross-check is that a disagreement is visible: this tool does not
// take the expected figures as input and does not adjust itself to reach them.
// It prints the derived totals, and a human compares them with the committed
// evidence artefacts.
//
// READ-ONLY. Opens 'rb' only. Writes nothing anywhere.
//
// Derived paths only: the corpus root comes from --root or $OPENUSM_CORPUS and
// the pack list is walked from there. No pack name, offset or directory is
// compiled in (method 19).
//
// NOTE ON THE EXPECTED ENTRY COUNT. The ledger records 19,616 directory
// entries; analysis/pcpack_directory.py reproducibly reports 19,634 over the
// same 618 packs. That gap is an open, non-blocking discrepancy (N7 in
// docs/research/pcmesh-analysis.md) and is NOT resolved by this tool. What this tool
// establishes is which figure the openusm RUNTIME derives -- i.e. whether the
// C++ scanner is a faithful transcription of the Python predicate, which is the
// only question that belongs to P2.1.
// ---------------------------------------------------------------------------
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

namespace {

struct Totals {
    std::size_t packs_found = 0;
    std::size_t packs_opened = 0;
    std::size_t packs_failed = 0;
    std::size_t entries = 0;
    std::size_t entries_type_known = 0;
    std::size_t entries_zero_rel = 0;
    std::size_t safety_key_failures = 0;
    std::size_t identity_holds = 0;
    std::size_t res_dir_mash_past_eof = 0;
    std::size_t named_by_own_hash = 0;
    std::map<std::uint16_t, std::size_t> type_histogram;
};

void walk(const std::string& dir, std::vector<std::string>& out) {
    // std::filesystem rather than a hand-rolled walk: recursion depth and
    // error handling come for free. Checked existence first, because a missing
    // path walks to nothing and reports an empty corpus as a silent success.
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(dir, ec) || ec) {
        return;
    }
    for (fs::recursive_directory_iterator it(dir, ec), end; it != end; it.increment(ec)) {
        if (ec) {
            continue;
        }
        if (!it->is_regular_file(ec)) {
            continue;
        }
        std::string name = it->path().filename().string();
        std::string up = name;
        for (char& c : up) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        if (up.size() > 7 && up.compare(up.size() - 7, 7, ".PCPACK") == 0) {
            out.push_back(it->path().string());
        }
    }
}

/// The first four bytes of a payload, named. Evidence, not assumption: the
/// magic is read, never assumed from the type field.
const char* magic_at(const std::vector<std::uint8_t>& img, std::uint32_t off) {
    static char buf[32];
    if (off + 4 > img.size()) {
        return "OUT_OF_FILE";
    }
    if (img[off + 0] == 'P' && img[off + 1] == 'C' && img[off + 2] == 'M' &&
        img[off + 3] == ' ') {
        return "PCM_MESH";
    }
    if (img[off + 0] == 'D' && img[off + 1] == 'D' && img[off + 2] == 'S' &&
        img[off + 3] == ' ') {
        return "DDS_TEXTURE";
    }
    const std::uint32_t m = static_cast<std::uint32_t>(img[off]) |
                            (static_cast<std::uint32_t>(img[off + 1]) << 8) |
                            (static_cast<std::uint32_t>(img[off + 2]) << 16) |
                            (static_cast<std::uint32_t>(img[off + 3]) << 24);
    if (m == 0x00010101u) {
        return "PCANIM_MAGIC";
    }
    bool printable = true;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::uint8_t c = img[off + i];
        if (c < 0x20u || c > 0x7Eu) {
            printable = false;
        }
    }
    if (printable) {
        std::snprintf(buf, sizeof(buf), "ASCII");
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "OTHER");
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    std::size_t limit = 0;  // 0 = every pack
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) {
            root = argv[++i];
        } else if (a == "--limit" && i + 1 < argc) {
            limit = static_cast<std::size_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--help") {
            std::printf("usage: pack_verify [--root DIR] [--limit N]\n"
                        "  DIR defaults to $OPENUSM_CORPUS.\n"
                        "  Read-only. Writes nothing.\n");
            return 0;
        }
    }
    if (root.empty()) {
        if (const char* env = std::getenv("OPENUSM_CORPUS")) {
            root = env;
        }
    }
    if (root.empty()) {
        std::printf("no corpus root: pass --root DIR or set OPENUSM_CORPUS\n");
        return 2;
    }

    std::vector<std::string> packs;
    walk(root, packs);
    std::printf("corpus root          : %s\n", root.c_str());
    std::printf("PCPACK files found   : %zu\n", packs.size());
    if (packs.empty()) {
        // A negative is not evidence until a positive control proves the tool
        // ran. Zero packs found means the walk matched nothing, and that must
        // never be reported as "the corpus has no packs".
        std::printf("\nVACUOUS: the walk found 0 packs, so nothing was measured.\n");
        return 3;
    }
    if (limit != 0 && packs.size() > limit) {
        packs.resize(limit);
        std::printf("(limited to the first %zu)\n", limit);
    }

    Totals t;
    std::map<std::string, std::size_t> magic_histogram;
    std::vector<std::string> failures;

    for (const auto& p : packs) {
        ++t.packs_found;
        auto r = openusm::resource::Pack::open(p);
        if (!r) {
            ++t.packs_failed;
            if (failures.size() < 20) {
                failures.push_back(p + "  (" + openusm::to_string(r.error()) + ")");
            }
            continue;
        }
        ++t.packs_opened;
        const auto& st = r->stats();
        t.entries += st.directory_entries;
        t.entries_type_known += st.entries_with_known_type;
        t.safety_key_failures += st.safety_key_failures;
        t.identity_holds += st.directory_end_identity_holds;
        t.res_dir_mash_past_eof += st.res_dir_mash_size_past_eof;

        // A POSITIVE CONTROL, printed inline: the runtime is told to hash the
        // pack's own file name and asked whether that hash is in the directory.
        // P1.4 established entry name == retail_hash(lower(pack_name)), so a
        // low hit rate here would mean the hash or the name derivation is
        // wrong, and a reader could not tell that from a silent zero.
        std::string base = p;
        const std::size_t slash = base.find_last_of("/\\");
        if (slash != std::string::npos) {
            base = base.substr(slash + 1);
        }
        if (base.size() > 7) {
            base = base.substr(0, base.size() - 7);  // strip .PCPACK
        }
        const auto own = openusm::retail_hash(base);
        if (r->count_of(own) > 0) {
            ++t.named_by_own_hash;
        }

        for (const auto& res : r->resources()) {
            ++t.type_histogram[res.type];
            if (res.rel_offset == 0) {
                ++t.entries_zero_rel;
            }
            const char* m = magic_at(r->image(), res.offset);
            ++magic_histogram[std::string(openusm::format::resource_type_name(res.type)) +
                              " -> " + m];
        }
    }

    std::printf("\n== derived from the corpus ==\n");
    std::printf("packs found            : %zu\n", t.packs_found);
    std::printf("packs opened           : %zu\n", t.packs_opened);
    std::printf("packs failed to open   : %zu\n", t.packs_failed);
    std::printf("directory entries      : %zu\n", t.entries);
    std::printf("  of which known type  : %zu\n", t.entries_type_known);
    std::printf("  of which rel_offset 0: %zu\n", t.entries_zero_rel);
    std::printf("safety-key failures    : %zu\n", t.safety_key_failures);
    std::printf("res_dir_mash identity  : %zu packs hold\n", t.identity_holds);
    std::printf("res_dir_mash past EOF  : %zu\n", t.res_dir_mash_past_eof);
    std::printf("\n-- POSITIVE CONTROL --\n");
    std::printf("packs whose own name hash is in the directory: %zu / %zu\n",
                t.named_by_own_hash, t.packs_opened);
    if (t.packs_opened == 0) {
        std::printf("\nVACUOUS: 0 packs opened, so every figure above is zero for\n"
                    "no interesting reason. Treat this run as no evidence.\n");
        return 3;
    }
    if (t.entries == 0) {
        std::printf("\nVACUOUS: the scan found 0 entries in %zu opened packs.\n",
                    t.packs_opened);
        return 3;
    }

    std::printf("\n-- entry type histogram (on-disk tlresource_type) --\n");
    for (const auto& kv : t.type_histogram) {
        std::printf("   type %-3u %-14s : %zu\n", kv.first,
                    openusm::format::resource_type_name(kv.first), kv.second);
    }
    std::printf("\n-- type -> payload magic, re-derived by reading the bytes --\n");
    for (const auto& kv : magic_histogram) {
        std::printf("   %-34s : %zu\n", kv.first.c_str(), kv.second);
    }
    if (!failures.empty()) {
        std::printf("\n-- packs that failed to open (first %zu) --\n", failures.size());
        for (const auto& f : failures) {
            std::printf("   %s\n", f.c_str());
        }
    }

    std::printf("\nThe ledger records 19,616 directory entries. This run derived "
                "%zu.\n", t.entries);
    std::printf("That difference is the OPEN discrepancy N7, not something this\n"
                "tool resolves. See docs/research/pcmesh-analysis.md.\n");
    return 0;
}
