#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"
#include "format/wave_bank.h"

namespace openusm::resource {

/// Errors this layer adds on top of the parser's. Kept distinct from
/// format's Error set so a caller can tell "the container is malformed" from
/// "the container is fine and the thing you asked for is not addressable".
enum class SoundBankError : std::uint32_t {
    /// The entry's payload would run past the end of the file.
    PayloadOutOfRange = 2,
};

struct SoundBankStats {
    std::size_t file_size = 0;
    std::size_t entries = 0;
    /// 3,160 of 12,068 entries are stored in the resident section.
    std::size_t entries_in_resident_banks = 0;
    /// 8,908 of 12,068 corpus-wide. Each is addressable.
    std::size_t entries_in_streamed_banks = 0;
    /// 94 of 12,068 corpus-wide: exactly one per resident bank.
    std::size_t entries_with_the_zero_sentinel = 0;
    std::size_t distinct_groups = 0;
    std::size_t distinct_hashes = 0;
    /// Population facts, not invariants. Reported so a caller can see them and
    /// asserted by no test. bytes == frames is 58/12,068 corpus-wide.
    std::size_t entries_where_bytes_equals_frames = 0;
};

/// An opened bank. Owns the image, because a payload view has to stay valid for
/// as long as the caller holds it.
class SoundBank {
public:
    /// Opens a standalone .WBK. On failure nothing is retained.
    [[nodiscard]] static Result<SoundBank> open(const std::string& path);
    /// Opens an already-loaded image, so malformed input can be exercised by the
    /// tests without writing files.
    [[nodiscard]] static Result<SoundBank> from_bytes(
        std::vector<std::uint8_t> image);

    [[nodiscard]] const format::WaveBankHeader& header() const noexcept {
        return bank_.header;
    }
    [[nodiscard]] const std::vector<format::WaveBankEntry>& entries()
        const noexcept {
        return bank_.entries;
    }
    [[nodiscard]] const format::WaveBankStats& format_stats() const noexcept {
        return bank_.stats;
    }
    [[nodiscard]] const SoundBankStats& stats() const noexcept { return stats_; }
    [[nodiscard]] std::size_t size() const noexcept { return image_.size(); }
    [[nodiscard]] const std::vector<std::uint8_t>& image() const noexcept {
        return image_;
    }

    /// The 32-byte bank name from the header, which the evidence shows equals
    /// the filename stem in 128/128 banks.
    [[nodiscard]] const std::string& name() const noexcept {
        return bank_.header.name;
    }

    /// The population the header selected. Resident banks are 94 of 128.
    [[nodiscard]] format::BankPopulation population() const noexcept {
        return bank_.header.population();
    }
    [[nodiscard]] bool is_resident() const noexcept {
        return population() == format::BankPopulation::Resident;
    }

    /// Every entry carrying this hash, in table order. The evidence has this
    /// unique WITHIN a bank, and 290 hashes shared ACROSS banks, so this is a
    /// vector: the guarantee is per-bank, not global.
    [[nodiscard]] std::vector<const format::WaveBankEntry*> find_all(
        RetailStringHash h) const;

    [[nodiscard]] format::ResidentPayloadBase payload_base() const noexcept {
        return bank_.payload_base();
    }
    [[nodiscard]] bool entry_is_addressable(const format::WaveBankEntry& e) const noexcept {
        return bank_.entry_is_addressable(e);
    }
    /// Copies a bounded resident or streamed entry from the bank image.
    [[nodiscard]] Result<std::vector<std::uint8_t>> read_payload(
        const format::WaveBankEntry& e) const;

    /// A borrowed view of a bank entry's payload. Valid while this object is
    /// alive and unmodified.
    [[nodiscard]] Result<const std::uint8_t*> view_payload(
        const format::WaveBankEntry& e) const noexcept;

private:
    SoundBank() = default;
    [[nodiscard]] Result<void> finish();

    std::vector<std::uint8_t> image_;
    format::WaveBank bank_{};
    SoundBankStats stats_{};
};

}  // namespace openusm::resource