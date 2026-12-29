// PC WAVEBK11 metadata and IMA ADPCM payloads. Evidence is recorded in
// docs/research/wbk-analysis.md and DECOMPILATION_STATUS.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/byte_reader.h"
#include "core/result.h"
#include "core/retail_string_hash.h"

namespace openusm::format {

/// The 8-byte bank magic, VERIFIED in 128/128 banks.
inline constexpr char kWaveBankMagic[9] = "WAVEBK11";

/// The two populations, discriminated by header 0x14. The partition is exact:
/// 0x14 == 0 in precisely the 34 STREAMS banks and in no others.
enum class BankPopulation : std::uint8_t {
    /// header 0x14 == 0. Payload follows the header, so it is fully bounded.
    Streamed = 0,
    /// header 0x14 != 0. Payload starts at header_size.
    Resident = 1,
};

/// PC 0x79B15B reads the resident audio immediately after the metadata.
enum class ResidentPayloadBase : std::uint8_t { KnownAfterHeader, HeaderRelative };

struct WaveBankHeader {
    /// header +0x10. 4 KiB aligned, >= 0x1000, <= file size, <= 16 MiB.
    std::uint32_t header_size = 0;
    /// header +0x14. Zero selects Streamed; non-zero selects Resident. This is
    /// the single field that partitions the corpus.
    std::uint32_t header_0x14 = 0;
    /// header +0x18 -- "file size (resident) / stream_start (streamed)".
    ///
    /// NAMED DELIBERATELY. This is NOT the same field as WaveBankEntry::
    /// coefficients, which is entry +0x18. See the file header. The one
    /// measured fact that is safe is the section 3 correlation: this equals the
    /// file size in precisely the 94 CITY_ARENA banks.
    std::uint32_t declared_bank_size = 0;
    /// header +0x1C -- zero (resident) / stream_size (streamed).
    std::uint32_t header_0x1c = 0;
    /// header +0x20. VERIFIED == the filename stem in 128/128 banks. NUL-padded
    /// to 32 bytes.
    std::string name;
    /// header +0x40. VERIFIED in 1..65535.
    std::uint32_t count = 0;
    /// header +0x44. The entry table offset. VERIFIED == 0x100 in 128/128 banks,
    /// and always >= 0x100 and inside the file.
    std::uint32_t entry_table_offset = 0;
    /// header +0x50 / +0x54.
    std::uint32_t parameter_size = 0;
    std::uint32_t parameters_offset = 0;
    /// header +0x60 / +0x64.
    std::uint32_t string_size = 0;
    std::uint32_t strings_offset = 0;

    [[nodiscard]] BankPopulation population() const noexcept {
        return header_0x14 == 0 ? BankPopulation::Streamed
                                : BankPopulation::Resident;
    }
};

/// The playback parameters of a wave: a 64-bit mask at parameters_offset +
/// entry.param followed by one float per set bit, in bit order (PC 0x798320,
/// 0x798050). VERIFIED in the 128 banks: all 12,068 entries carry volume (bit
/// 0), pitch (1), near (0x19), far (0x1A) and doppler (0x1B); none carries the
/// time dilation (0xC) or the rolloff (0x1C).
struct WaveParameters {
    float volume = 1, pitch = 1;
    float near_distance = 0, far_distance = 0;
    float doppler = 0;
    bool present = false;
};

/// One entry. Stride is VERIFIED as 0x28 in 128/128 banks.
struct WaveBankEntry {
    /// entry +0x00. VERIFIED unique WITHIN a bank in 128/128 banks; 290 hashes
    /// are shared ACROSS banks. The hash is NOT a hash of anything in the file
    /// (`retail_hash(group)` matches 0 of 747), so no pre-image is offered.
    RetailStringHash hash = 0;
    /// entry +0x04. VERIFIED == 7 in 12,068/12,068 entries. What codec 7 *is*
    /// is SOURCE_EVIDENCE (PC raw IMA ADPCM), not a measurement, and this
    /// runtime does not act on it.
    std::uint8_t codec = 0;
    /// entry +0x05. Takes 12 values across the corpus. NO bit is decoded: the
    /// only evidence for loop flags is two source comments (N4). Raw.
    std::uint8_t flags = 0;
    /// entry +0x06. PC uses 0 for mono and 3 for stereo.
    std::uint8_t channels = 0;
    /// entry +0x07. VERIFIED == 0 in 12,068/12,068 entries.
    std::uint8_t reserved_07 = 0;
    /// entry +0x08. Compressed size in bytes as stored. The packing rule is
    /// Encoded PCM frame count; payload alignment can truncate the final samples.
    std::uint32_t bytes = 0;
    /// entry +0x0C.
    std::uint32_t frames = 0;
    /// entry +0x10. An offset into the strings block. VERIFIED to resolve to a
    /// valid NUL-terminated string in 12,068/12,068 entries, and to be one of
    /// exactly 7 categories.
    std::uint32_t group_offset = 0;
    /// The group string, resolved at parse time and bounds-checked against
    /// string_size.
    std::string group;
    /// entry +0x14: offset of the parameters in the parameters block.
    std::uint32_t param = 0;
    WaveParameters parameters;
    /// entry +0x18. VERIFIED == 0xFFFFFFFF in 12,068/12,068 entries.
    ///
    /// NAMED DELIBERATELY. NOT the same field as WaveBankHeader::
    /// declared_bank_size, which is header +0x18. See the file header.
    std::uint32_t coefficients = 0;
    /// Absolute for a streamed bank, relative to header_size for a resident bank.
    std::uint32_t offset = 0;
    /// entry +0x20. 12 distinct rates, 6,000-48,000 Hz, dominated by 24 kHz.
    std::uint32_t rate = 0;
    /// entry +0x24. Zero in the resident validator; no claim is made here.
    std::uint32_t reserved_24 = 0;
};

/// Counts and the population facts, kept apart from the invariants above.
struct WaveBankStats {
    std::size_t file_size = 0;
    std::size_t banks_resident = 0;
    std::size_t banks_streamed = 0;
    std::size_t entries = 0;
    /// 3,160 of 12,068 entries are resident.
    std::size_t entries_in_resident_banks = 0;
    /// 8,908 of 12,068 corpus-wide: entries in the 34 streamed banks, each of
    /// which IS addressable.
    std::size_t entries_in_streamed_banks = 0;
    /// 94 of 12,068 corpus-wide: entries whose stored offset is 0. Measured as
    /// EXACTLY ONE per resident bank, which is why the sentinel identifies the
    /// base as the unresolved quantity rather than marking one entry.
    std::size_t entries_with_the_zero_sentinel = 0;
    std::size_t entries_codec_7 = 0;
    std::size_t entries_coefficients_marker = 0;
    /// POPULATION FACT, not an invariant: 58 / 12,068 entries corpus-wide.
    std::size_t entries_where_bytes_equals_frames = 0;
    std::size_t distinct_groups = 0;
};

/// A parsed bank. Owns nothing but the strings; it borrows the caller's image
/// through a `std::string_view`-free copy of every field it exposes, so a caller
/// may free the image as soon as parsing returns.
struct WaveBank {
    WaveBankHeader header{};
    std::vector<WaveBankEntry> entries;
    WaveBankStats stats{};

    [[nodiscard]] std::size_t entry_count() const noexcept {
        return entries.size();
    }
    /// Every entry carrying this hash, in table order. VERIFIED unique within a
    /// bank, so this returns at most one; it is a vector because the corpus fact
    /// is "unique within a bank", not "unique in the world".
    [[nodiscard]] std::vector<const WaveBankEntry*> find_all(
        RetailStringHash name) const;
    [[nodiscard]] bool is_resident() const noexcept {
        return header.population() == BankPopulation::Resident;
    }
    [[nodiscard]] ResidentPayloadBase payload_base() const noexcept {
        return is_resident() ? ResidentPayloadBase::HeaderRelative : ResidentPayloadBase::KnownAfterHeader;
    }
    [[nodiscard]] bool entry_is_addressable(const WaveBankEntry& entry) const noexcept;
};

/// Parses metadata. It only requires the bytes through header_size.
[[nodiscard]] Result<WaveBank> parse_wave_bank(const std::uint8_t* data, std::size_t size);
[[nodiscard]] Result<WaveBank> parse_wave_bank(const std::vector<std::uint8_t>& v);

/// Validates an entry against its bank's payload section and the actual file size.
[[nodiscard]] Result<std::size_t> wave_bank_file_offset(
    const WaveBankHeader& header, const WaveBankEntry& entry, std::size_t file_size) noexcept;

struct WavePcm {
    std::uint32_t rate = 0;
    unsigned channels = 0;
    std::vector<std::int16_t> samples;
};

[[nodiscard]] Result<WavePcm> decode_wave_ima(
    const WaveBankEntry& entry, const std::uint8_t* encoded, std::size_t size);

/// Header constraints, VERIFIED 128/128, as named predicates so a caller can
/// report WHICH one failed instead of only that something did.
enum class WaveBankViolation : std::uint8_t {
    None = 0,
    BadMagic,
    HeaderSizeBelowMinimum,
    HeaderSizeMisaligned,
    HeaderSizePastFile,
    HeaderSizeAboveCap,
    CountZero,
    CountAboveMax,
    EntryTableBelowMinimum,
    EntryTablePastFile,
    EntryTableTruncated,
    ParametersBelowEntryTable,
    ParametersPlusSizePastHeader,
    StringsBelowParameters,
    StringsPlusSizePastHeader,
    GroupOffsetPastStrings,
    GroupStringUnterminated,
    OverlappingPayloads,
};

[[nodiscard]] const char* describe(WaveBankViolation v) noexcept;

/// Maximum header_size the evidence observed a bound for. VERIFIED <= 16 MiB in
/// 128/128 banks.
inline constexpr std::uint32_t kWaveBankHeaderSizeCap = 16u * 1024u * 1024u;
/// Minimum header_size. VERIFIED >= 0x1000 in 128/128 banks.
inline constexpr std::uint32_t kWaveBankHeaderSizeMin = 0x1000u;
/// Minimum entry table offset. VERIFIED >= 0x100 in 128/128 banks.
inline constexpr std::uint32_t kWaveBankEntryTableMin = 0x100u;
/// Entry stride. VERIFIED 0x28 in 128/128 banks.
inline constexpr std::size_t kWaveBankEntryStride = 0x28u;
/// Maximum count. VERIFIED <= 65535 in 128/128 banks.
inline constexpr std::uint32_t kWaveBankCountMax = 65535u;
/// The coefficient word observed in 12,068/12,068 entries.
inline constexpr std::uint32_t kWaveBankCoefficientMarker = 0xFFFFFFFFu;
/// The codec byte observed in 12,068/12,068 entries.
inline constexpr std::uint8_t kWaveBankCodecObserved = 7u;

}  // namespace openusm::format