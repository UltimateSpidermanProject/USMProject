// ---------------------------------------------------------------------------
// openusm - PCPACK resource index and lookup
//
// This is the resource layer, deliberately separate from the format layer:
//   format/resource_pack.h  parses bytes into header/entry records (no I/O)
//   resource/pack.h          owns the file image, indexes it, looks things up
// That separation is what lets the parser be tested byte-for-byte without a
// filesystem and the pack be tested against real assets without a parser.
//
// THE API IS MINIMAL ON PURPOSE. It can open a pack, enumerate its resources,
// find one by hash and read one payload's bytes. It does NOT and must not yet
// grow loadTexture / loadMesh / playSound: those need formats whose payloads are
// not understood, and offering them would be implementing a hypothesis.
//
// EVERY BOUND IS CHECKED AGAINST THE REAL FILE SIZE, never against an expected
// entry count. If a pack does not parse, this says so rather than returning a
// partial index.
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/resource_index.h"

namespace openusm::resource {

/// One 12-byte window visited by the P1.4 four-byte candidate scan. A window
/// is only a confirmed directory entry when its status is kAcceptedByP14Predicate; rejected
/// windows are scan diagnostics, not established records. Raw words and the
/// candidate-window offset are retained so the decision is inspectable.
///
/// Repeated name_hash values do not imply resource identity, and this structure
/// does not imply a cross-pack selection policy.
struct DirectoryCandidate {
    std::uint32_t name_hash = 0;
    std::uint32_t type_and_size = 0;  ///< raw packed word; type = & 0xFF, size = >> 8
    std::uint32_t rel_offset = 0;    ///< as stored, relative to data_base
    std::uint32_t scan_offset = 0;  ///< byte offset of this 12-byte candidate window

    [[nodiscard]] constexpr std::uint16_t type() const noexcept {
        return static_cast<std::uint16_t>(type_and_size & 0xFFu);
    }
    [[nodiscard]] constexpr std::uint32_t size() const noexcept {
        return type_and_size >> 8;
    }
    [[nodiscard]] constexpr bool has_known_type() const noexcept {
        return format::is_known_resource_type(type());
    }

    /// Whether this candidate window passed the P1.4 predicate.
    ///
    /// `kRejectedTruncated` is UNREACHABLE BY CONSTRUCTION from a real scan,
    /// and that is recorded rather than papered over: the loop stops at
    /// `at + kResourceEntrySize <= dir_end`, so every enumerated offset already
    /// has all 12 bytes, and the only other parse failure is a null data
    /// pointer, which a non-empty `image_` cannot produce. It is retained as a
    /// total enumeration of the parse contract, not as a reachable outcome.
    /// Enumerating partial entries would require widening the loop past the
    /// P1.4 boundary, which changes the population -- see pack.cpp.
    enum class Status : std::uint8_t {
        kAcceptedByP14Predicate,
        kRejectedTruncated,
        kRejectedUnknownType,
        kRejectedInvalidSize,
        kRejectedOffsetPastPayload,
    };
    Status status = Status::kAcceptedByP14Predicate;
};

/// A resolved, in-bounds resource. `offset` is an ABSOLUTE position in the pack
/// file; the directory stores a value relative to data_base, and the two are
/// combined exactly once, here, so the coordinate base is never ambiguous.
struct ResourceRef {
    RetailStringHash name_hash = 0;
    std::uint16_t type = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;      ///< absolute, in the pack file
    std::uint32_t rel_offset = 0;  ///< as stored, relative to data_base
    std::uint32_t entry_offset = 0;  ///< where the 12-byte record sits

    [[nodiscard]] bool has_known_type() const noexcept {
        return format::is_known_resource_type(type);
    }
    [[nodiscard]] const char* type_name() const noexcept {
        return format::resource_type_name(type);
    }
};

struct PackStats {
    std::size_t file_size = 0;
    std::uint32_t directory_offset = 0;
    std::uint32_t data_base = 0;
    std::uint32_t res_dir_mash_size = 0;
    std::uint32_t directory_end_identity_holds = 0;
    /// 1 when res_dir_mash_size lay past EOF and the scan region was clamped.
    /// Expected 0 across the shipped corpus; non-zero means a corrupt header.
    std::size_t res_dir_mash_size_past_eof = 0;
    std::size_t directory_entries = 0;
    std::size_t entries_with_known_type = 0;
    std::size_t entries_with_zero_size = 0;
    /// Safety-key failures, counted before the pack is rejected. The shipped
    /// corpus gives 0/618; a non-zero value is why a pack failed to open.
    std::size_t safety_key_failures = 0;
};

class Pack {
public:
    /// Reads and validates a pack image. On failure nothing is retained.
    [[nodiscard]] static Result<Pack> open(const std::string& path);
    /// Validates an already-loaded image. Used by the tests so malformed input
    /// can be exercised without writing files.
    [[nodiscard]] static Result<Pack> from_bytes(std::vector<std::uint8_t> image);

    [[nodiscard]] const format::ResourcePackHeader& header() const noexcept { return header_; }
    [[nodiscard]] const format::ResourceMashHeader& mash() const noexcept { return mash_; }
    [[nodiscard]] const PackStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const std::vector<ResourceRef>& resources() const noexcept { return resources_; }
    /// All 12-byte windows visited by the P1.4 four-byte candidate scan, including
    /// rejected windows. Rejected windows are NOT established directory records.
    /// Use resources() for candidates accepted by the P1.4 predicate.
    [[nodiscard]] const std::vector<DirectoryCandidate>& scan_candidates() const noexcept {
        return scan_candidates_;
    }
    [[nodiscard]] std::size_t size() const noexcept { return image_.size(); }
    [[nodiscard]] const std::vector<std::uint8_t>& image() const noexcept { return image_; }

    /// First entry with this name hash, or nullptr when the pack holds none.
    ///
    /// INDEXED as of P2.2. P2.1 scanned all entries linearly. The index returns
    /// the same entry, because the per-hash lists are built in ascending
    /// directory order -- so "first" means what it meant before. Duplicates are
    /// the norm in this corpus, not an edge case: 481 of 618 packs contain one
    /// and a single hash carries up to 22 entries. Use find_all() when the
    /// distinction matters; find() exists for the common "give me one" case.
    [[nodiscard]] const ResourceRef* find(RetailStringHash name) const noexcept;

    /// EVERY entry with this name hash, in ascending directory order. This is
    /// the honest answer to "what does this name resolve to", and it is what the
    /// P2.2 equivalence test compares against a linear scan.
    [[nodiscard]] std::vector<const ResourceRef*> find_all(
        RetailStringHash name) const;

    /// Number of entries carrying this name hash. Measured 0..22 in the corpus.
    [[nodiscard]] std::size_t count_of(RetailStringHash name) const noexcept;

    /// First entry of this type, or nullptr when the pack holds none. Still a
    /// linear scan over the entries: the corpus has at most 12 types and one
    /// pass is cheaper than a second index, which would be a structure paid for
    /// on every open to serve a query asked once.
    [[nodiscard]] const ResourceRef* find_first_of_type(
        format::ResourceType type) const noexcept;

    /// The name index and the duplication facts measured while building it.
    [[nodiscard]] const ResourceIndex& index() const noexcept { return index_; }
    [[nodiscard]] const IndexStats& index_stats() const noexcept {
        return index_.stats();
    }

    /// Copies a payload out. Refuses a ref that does not lie inside the file,
    /// and refuses integer wraparound in the size arithmetic.
    [[nodiscard]] Result<std::vector<std::uint8_t>> read(const ResourceRef& ref) const;
    /// A borrowed view. Valid only while the Pack is alive and unmodified.
    [[nodiscard]] Result<const std::uint8_t*> view(const ResourceRef& ref) const noexcept;

private:
    [[nodiscard]] Result<void> validate();

    std::vector<std::uint8_t> image_;
    format::ResourcePackHeader header_{};
    format::ResourceMashHeader mash_{};
    PackStats stats_{};
    std::vector<DirectoryCandidate> scan_candidates_;
    std::vector<ResourceRef> resources_;
    /// Built from `resources_` at the end of validate(), so it can never drift
    /// out of step with the accepted resource list: there is no second place to add
    /// an accepted entry. Holds INDICES into `resources_`, so moving or copying a Pack
    /// leaves it valid.
    ResourceIndex index_;
};

}  // namespace openusm::resource
