#include "resource/texture.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

namespace openusm::resource {
namespace {

/// A row is `0x%08x<TAB>string`. The hash is parsed with strtoul on a
/// NUL-terminated copy, not with a hand-rolled nibble loop, so a malformed row
/// is detectable instead of silently producing a plausible number.
bool parse_row(const std::string& line, std::uint32_t& hash, std::string& name) {
    if (line.size() < 11) {
        return false;  // "0x00000000" plus a tab and at least one char
    }
    if (line[0] != '0' || (line[1] != 'x' && line[1] != 'X')) {
        return false;
    }
    const std::size_t tab = line.find('\t');
    if (tab == std::string::npos) {
        return false;
    }
    const std::string hex = line.substr(2, tab - 2);
    if (hex.size() != 8) {
        return false;
    }
    char* end = nullptr;
    const unsigned long v = std::strtoul(hex.c_str(), &end, 16);
    if (end == nullptr || *end != '\0') {
        return false;
    }
    name = line.substr(tab + 1);
    if (name.empty()) {
        return false;
    }
    hash = static_cast<std::uint32_t>(v);
    return true;
}

}  // namespace

Result<TextureDictionary> TextureDictionary::from_rows(
    const std::vector<std::pair<std::uint32_t, std::string>>& rows) {
    TextureDictionary d;
    for (const auto& kv : rows) {
        const auto it = d.by_hash_.find(kv.first);
        if (it == d.by_hash_.end()) {
            d.by_hash_.emplace(kv.first, kv.second);
        } else if (it->second != kv.second) {
            // A conflicting pair means the artefact is not the one P1.2
            // verified. Counted, not resolved: first-wins would quietly
            // mis-name a texture and the count is what makes it visible.
            ++d.conflicts_;
        }
    }
    return d;
}

/// The header row is literally `hashcode<TAB>string`. Compare 8 characters, NOT
/// 9: the first nine bytes are `hashcode<TAB>`, which does not equal the 8-byte
/// literal `hashcode`. That off-by-one rejected the real header and made the
/// loader refuse the shipped dictionary -- method 9, in my own filter, one
/// checkpoint after writing it down.
constexpr const char* kDictHeader = "hashcode";
constexpr std::size_t kDictHeaderLen = 8;

Result<TextureDictionary> TextureDictionary::load(const std::string& path,
                                                   std::string* bad_line) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Error::FileNotFound;
    }
    std::vector<std::pair<std::uint32_t, std::string>> rows;
    rows.reserve(150000);
    std::string line;
    std::size_t line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '-') {
            continue;  // the dashed rule under the header
        }
        std::uint32_t h = 0;
        std::string s;
        if (parse_row(line, h, s)) {
            rows.emplace_back(h, std::move(s));
        } else if (line.compare(0, kDictHeaderLen, kDictHeader) == 0) {
            continue;  // the header line
        } else {
            // A malformed row is an error, not a skip. A skipped row is a
            // silently missing texture name -- and "which line?" is the first
            // question anyone will ask, so the line is handed back rather than
            // making the caller re-scan the file to find out.
            if (bad_line != nullptr) {
                *bad_line = "line " + std::to_string(line_no) + ": [" + line + "]";
            }
            return Error::ValidationFailed;
        }
    }
    if (rows.empty()) {
        // An empty dictionary is indistinguishable from a wrong path, and a
        // caller would silently see "every name is absent".
        return Error::ReadFailed;
    }
    return from_rows(rows);
}

std::string_view TextureDictionary::name(RetailStringHash hash) const noexcept {
    const auto it = by_hash_.find(hash);
    if (it == by_hash_.end()) {
        return std::string_view{};
    }
    return std::string_view(it->second);
}

std::size_t TextureDictionary::count_round_trip_failures() const {
    std::size_t bad = 0;
    for (const auto& kv : by_hash_) {
        // The dictionary stores names in UPPER case and the hash folds case,
        // so the round trip is on the lower-cased form. P2.5 measured
        // 5,292/5,292 this way.
        std::string lower;
        lower.reserve(kv.second.size());
        for (const char c : kv.second) {
            lower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
        }
        if (retail_hash(std::string_view(lower)) != kv.first) {
            ++bad;
        }
    }
    return bad;
}

// ---------------------------------------------------------------------------
// TextureLoader
// ---------------------------------------------------------------------------

TextureLoader TextureLoader::with_dictionary(const Registry& reg,
                                             const TextureDictionary& dict) {
    TextureLoader loader;
    loader.registry_ = &reg;
    loader.dict_ = &dict;
    return loader;
}

std::vector<ResourceId> TextureLoader::find_all(std::string_view name) const {
    if (registry_ == nullptr) {
        return std::vector<ResourceId>{};
    }
    const RetailStringHash h = TextureDictionary::hash_of(name);
    // Registry::candidates() is already the project's single cross-pack
    // "report the ambiguity" query (P2.3). Reusing it rather than iterating
    // packs here keeps ONE definition of "which resources answer to this hash"
    // -- two implementations would eventually disagree, which is error #12's
    // lesson applied.
    return registry_->candidates(h);
}

LookupOutcome TextureLoader::outcome_of(std::string_view name) const {
    const auto all = find_all(name);
    if (all.empty()) {
        return LookupOutcome::kNotFound;
    }
    return all.size() == 1 ? LookupOutcome::kUnique : LookupOutcome::kMultiple;
}

Result<ResourceId> TextureLoader::find_unique(std::string_view name) const {
    const auto all = find_all(name);
    if (all.empty()) {
        return Error::OffsetOutOfRange;
    }
    if (all.size() > 1) {
        // Refused here, once, rather than left to every call site to get right.
        // Picking the first would be inventing a global selection policy, which
        // N8 measured 128 differing-payload cross-pack hashes under hash-only grouping;
        // payloads.
        return Error::ValidationFailed;
    }
    return all.front();
}

Result<TextureResource> TextureLoader::load(const ResourceId& id) const {
    if (registry_ == nullptr) {
        return Error::ReadFailed;
    }
    const auto loc = registry_->resolve(id);
    if (!loc) {
        return loc.error();
    }
    // The payload is read through the registry, which delegates the bounds
    // decision to Pack::view. The location's offset and size are the ONLY
    // bound the parser gets, which is what makes the read bounded.
    const auto bytes = registry_->read(*loc);
    if (!bytes) {
        return bytes.error();
    }
    // FASE F: identify by PAYLOAD, not by hash, not by ResourceKeyType, not by
    // filename. A hash alone says nothing about what a resource is -- P2.5
    // proved 79 of them are scan artefacts with no payload at all. A hash
    // resolves to a name; it does not classify the bytes.
    if (bytes->size() < 4 || !((*bytes)[0] == 'D' && (*bytes)[1] == 'D' &&
                              (*bytes)[2] == 'S' && (*bytes)[3] == ' ')) {
        return Error::BadMagic;
    }
    const auto parsed = format::parse_dds(bytes->data(), bytes->size(), bytes->size());
    if (!parsed) {
        return parsed.error();
    }

    TextureResource tex;
    tex.id = id;
    tex.location = *loc;
    if (dict_ != nullptr) {
        const auto n = dict_->name(id.name_hash);
        if (!n.empty()) {
            tex.name.assign(n);
        }
    }
    // An empty name is NOT an error: P2.5 proved some texture entries have no
    // name because they are not textures at all. It is a real state, visible as
    // `named() == false`, rather than a failure and rather than a placeholder.
    tex.dds = *parsed;
    tex.payload = std::move(*bytes);
    return tex;
}

}  // namespace openusm::resource
