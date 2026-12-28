// ---------------------------------------------------------------------------
// openusm - texture name dictionary and DDS texture loader
//
// Texture directory lookup
// The PC dictionary associates a hexadecimal ID with a name. Read it from
// Data/packs/pc/string_hash_dictionary.txt in the player's installation.
// The validation set covers 5,292 names in a dictionary of 142,496 entries.
// Format reference: USM_src_code-main/src/texture_resource_handler.cpp, lines 47-50.
//
// WHAT IS NOT HERE, AND WHY
// ------------------------
//   * No `find_one(name)`. P2.5 measured 1,184 recovered texture names that
//     appear in more than one pack, and P2.3 measured 128 cross-pack hashes (hash-only grouping) whose
//     payloads DIFFER. Resolving a name to one resource would be inventing a
//     selection policy. `find_all` returns candidates and reports ambiguity.
//   * No `pack_name` derivation. P1.4's "entry name == retail_hash(pack_name)"
//     holds for the PCANIM corpus and for only 1.2% of texture entries, so a
//     texture's name comes from the dictionary or from nowhere.
//   * No DDSM. `ngl.cpp:5874` accepts 0x4D534444, and the corpus contains ZERO
//     such payloads. Implemented on the strength of an accepted magic would be
//     implementing a hypothesis.
//   * No filesystem load by name. Everything goes through a Pack, so bounds stay
//     the Pack's business.
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"
#include "format/dds.h"
#include "resource/resource_id.h"
#include "resource/resource_registry.h"

namespace openusm::resource {

/// hash -> name, loaded from the retail dictionary artefact.
///
/// CONFLICTS ARE AN ERROR, NOT A SILENT WINNER. P2.5 measured 0 conflicting
/// hashes in the shipped `.txt`, and a conflict there would mean the artefact is
/// not the one P1.2 verified. `load` reports the count rather than picking one,
/// because a first-wins dictionary would quietly mis-name a texture.
class TextureDictionary {
public:
    /// Parses the retail `string_hash_dictionary.txt` format: a header line, a
    /// dashed rule, then `0x%08x<TAB>string` rows. The shipped file is CRLF and
    /// the trailing `\r` is stripped per line.
    ///
    /// A malformed row is an error. It is NOT skipped: a skipped row is a
    /// silently missing texture name, and the whole point of this class is that
    /// a name is either found or reported absent.
    ///
    /// `bad_line`, when non-null, receives a description of the FIRST line that
    /// failed. A bare `ValidationFailed` says "your file is wrong" without saying
    /// where, and the caller cannot act on that.
    [[nodiscard]] static Result<TextureDictionary> load(const std::string& path,
                                                        std::string* bad_line = nullptr);

    /// Builds from rows already in memory. The tests use this so a dictionary
    /// can be exercised without the licensed corpus, and it is the same code
    /// path `load` uses, so the tests test the real thing.
    [[nodiscard]] static Result<TextureDictionary> from_rows(
        const std::vector<std::pair<std::uint32_t, std::string>>& rows);

    /// The name for a hash, or an empty string_view when absent.
    /// NOT "unknown_texture" and NOT a synthesised placeholder: absent must be
    /// distinguishable from named.
    [[nodiscard]] std::string_view name(RetailStringHash hash) const noexcept;

    /// The retail hash of a name. Provided so a caller can go name -> hash, but
    /// the hash is computed, never stored twice.
    [[nodiscard]] static RetailStringHash hash_of(std::string_view name) noexcept {
        return retail_hash(name);
    }

    [[nodiscard]] std::size_t size() const noexcept { return by_hash_.size(); }
    [[nodiscard]] std::size_t conflict_count() const noexcept { return conflicts_; }
    [[nodiscard]] bool contains(RetailStringHash h) const noexcept {
        return by_hash_.find(h) != by_hash_.end();
    }

    /// Round trip over the whole dictionary: how many names hash back to their
    /// own key. P2.5 measured 5,292/5,292 for the texture subset; this reports
    /// it for whatever was loaded, so a caller can assert rather than trust.
    [[nodiscard]] std::size_t count_round_trip_failures() const;

private:
    std::unordered_map<RetailStringHash, std::string> by_hash_;
    std::size_t conflicts_ = 0;
};

/// A texture, as far as P2 can legitimately represent one. Pixels are NOT
/// decoded -- that is P3 -- so this is validated metadata plus the payload it
/// was read from.
struct TextureResource {
    ResourceId id{};                          ///< which resource
    ResourceLocation location{};              ///< where its bytes are
    std::string name;                         ///< resolved from the dictionary
    format::ParsedDds dds{};                  ///< the parsed header
    /// The bytes actually read. Held by value because a view into the Pack
    /// would be invalidated by the next read, and a texture outlives one call.
    std::vector<std::uint8_t> payload;

    [[nodiscard]] std::uint32_t width() const noexcept { return dds.header.dwWidth; }
    [[nodiscard]] std::uint32_t height() const noexcept { return dds.header.dwHeight; }
    [[nodiscard]] format::DdsBlockFormat format() const noexcept {
        return dds.header.block_format();
    }
    [[nodiscard]] std::uint32_t mip_levels() const noexcept {
        return dds.header.mip_levels();
    }
    /// True when the dictionary knew this name. False is a real state: P2.5
    /// proved 79 hashes have no name because those entries are scan artefacts
    /// and not textures at all.
    [[nodiscard]] bool named() const noexcept { return !name.empty(); }
};

/// How many candidates a lookup produced. Reported rather than acted on, because
/// acting on MULTIPLE means choosing, and choosing needs a policy.
enum class LookupOutcome {
    kNotFound,  ///< no pack answers to this name
    kUnique,    ///< exactly one candidate
    kMultiple,  ///< more than one; the caller must decide
};

/// Resolves texture names against a registry.
///
/// Every method takes a Registry explicitly rather than owning one, so a texture
/// is always resolved against a known set of packs and a ResourceLocation can
/// never outlive the registry that issued its PackId.
class TextureLoader {
public:
    [[nodiscard]] static TextureLoader with_dictionary(const Registry& reg,
                                                       const TextureDictionary& dict);

    /// name -> retail hash -> every ResourceId answering to it, across packs.
    /// Never picks one.
    [[nodiscard]] std::vector<ResourceId> find_all(std::string_view name) const;

    /// The outcome of `find_all`, so a caller can branch without counting.
    [[nodiscard]] LookupOutcome outcome_of(std::string_view name) const;

    /// name -> the single candidate, ONLY when there is exactly one. A MULTIPLE
    /// result is an Error, never a silent first-wins. This is the one place a
    /// caller could be tempted to pick, so the pick is refused here rather than
    /// left to each call site.
    [[nodiscard]] Result<ResourceId> find_unique(std::string_view name) const;

    /// Reads and parses one resource. Bounded strictly by the ResourceLocation:
    /// the bytes come from the Pack, and a DDS claiming more than the location
    /// holds is rejected rather than truncated.
    ///
    /// WHY THERE ARE NO COUNTERS HERE. An earlier draft kept
    /// `attempted / parsed / not_a_dds / unnamed / rejected_header` and
    /// incremented them from this `const` method. It does not compile without
    /// `mutable`, and `mutable` would have been the WRONG fix: an increment in a
    /// const read path is a data race, the results stay correct while it races,
    /// and it is therefore invisible in testing and real under concurrency.
    /// That is defect #31, reproduced. So the counters are gone, and every
    /// fact they carried is visible in the RETURN VALUE instead -- the Error
    /// says why a resource was rejected, and `TextureResource::named()` says
    /// whether the dictionary knew its name. A caller counts its own calls.
    [[nodiscard]] Result<TextureResource> load(const ResourceId& id) const;

private:
    const Registry* registry_ = nullptr;
    const TextureDictionary* dict_ = nullptr;
};

}  // namespace openusm::resource
