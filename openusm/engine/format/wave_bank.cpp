// ---------------------------------------------------------------------------
// openusm - WAVE sound bank container parser
//
// The rules and their evidence are documented in wave_bank.h. This file is the
// implementation and adds nothing that header does not already justify.
//
// EVERY constraint is checked against the REAL FILE SIZE, never against an
// expected entry count, and the arithmetic is done in std::uint64_t so a hostile
// header cannot wrap it. A bank that fails is rejected whole; nothing is
// repaired and nothing is partially returned.
// ---------------------------------------------------------------------------
#include "format/wave_bank.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace openusm::format {
namespace {

/// Reads a fixed-width little-endian scalar at an absolute offset, refusing a
/// read that would run past the end of the image.
[[nodiscard]] bool u32_at(const std::uint8_t* d, std::size_t n, std::size_t off,
                          std::uint32_t& out) noexcept {
    if (off > n || n - off < 4) return false;
    out = static_cast<std::uint32_t>(d[off]) |
          (static_cast<std::uint32_t>(d[off + 1]) << 8) |
          (static_cast<std::uint32_t>(d[off + 2]) << 16) |
          (static_cast<std::uint32_t>(d[off + 3]) << 24);
    return true;
}

[[nodiscard]] bool u8_at(const std::uint8_t* d, std::size_t n, std::size_t off,
                         std::uint8_t& out) noexcept {
    if (off >= n) return false;
    out = d[off];
    return true;
}

[[nodiscard]] bool is_aligned_4k(std::uint32_t v) noexcept {
    return (v & 0xFFFu) == 0u;
}

/// [a, a+len) overlaps [b, b+blen) when both are non-empty. Overflow-safe: the
/// lengths are added in 64-bit so a huge length cannot wrap past a small start.
[[nodiscard]] bool spans_overlap(std::uint32_t a, std::uint64_t alen,
                                 std::uint32_t b, std::uint64_t blen) noexcept {
    if (alen == 0 || blen == 0) return false;
    const std::uint64_t a0 = a;
    const std::uint64_t a1 = a0 + alen;
    const std::uint64_t b0 = b;
    const std::uint64_t b1 = b0 + blen;
    return a0 < b1 && b0 < a1;
}

}  // namespace

const char* describe(WaveBankViolation v) noexcept {
    switch (v) {
        case WaveBankViolation::None: return "none";
        case WaveBankViolation::BadMagic: return "magic is not WAVEBK11";
        case WaveBankViolation::HeaderSizeBelowMinimum:
            return "header_size below the verified 0x1000 minimum";
        case WaveBankViolation::HeaderSizeMisaligned:
            return "header_size is not 4 KiB aligned";
        case WaveBankViolation::HeaderSizePastFile:
            return "header_size lies past the end of the file";
        case WaveBankViolation::HeaderSizeAboveCap:
            return "header_size above the verified 16 MiB cap";
        case WaveBankViolation::CountZero: return "count is zero";
        case WaveBankViolation::CountAboveMax:
            return "count above the verified 65535 maximum";
        case WaveBankViolation::EntryTableBelowMinimum:
            return "entry table offset below the verified 0x100 minimum";
        case WaveBankViolation::EntryTablePastFile:
            return "entry table lies past the end of the file";
        case WaveBankViolation::EntryTableTruncated:
            return "entry table is truncated by the end of the file";
        case WaveBankViolation::ParametersBelowEntryTable:
            return "parameters offset lies below the entry table";
        case WaveBankViolation::ParametersPlusSizePastHeader:
            return "parameters + parameter_size lies past header_size";
        case WaveBankViolation::StringsBelowParameters:
            return "strings offset lies below parameters + parameter_size";
        case WaveBankViolation::StringsPlusSizePastHeader:
            return "strings + string_size lies past header_size";
        case WaveBankViolation::GroupOffsetPastStrings:
            return "an entry group offset lies past the strings block";
        case WaveBankViolation::GroupStringUnterminated:
            return "an entry group string is not NUL-terminated in bounds";
        case WaveBankViolation::OverlappingPayloads:
            return "two entry payloads overlap";
    }
    return "unknown violation";
}

std::vector<const WaveBankEntry*> WaveBank::find_all(RetailStringHash name) const {
    std::vector<const WaveBankEntry*> out;
    for (const auto& e : entries) {
        if (e.hash == name) out.push_back(&e);
    }
    return out;
}

Result<WaveBank> parse_wave_bank(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr) return Error::ReadFailed;

    // ---- magic. VERIFIED 128/128. ----------------------------------------
    constexpr std::size_t kMagicLen = 8;
    if (size < kMagicLen) return Error::TruncatedInput;
    for (std::size_t i = 0; i < kMagicLen; ++i) {
        if (data[i] != static_cast<std::uint8_t>(kWaveBankMagic[i])) {
            return Error::BadMagic;
        }
    }

    WaveBank out;
    WaveBankHeader& h = out.header;
    h.header_size = 0; h.header_0x14 = 0; h.declared_bank_size = 0;
    h.header_0x1c = 0; h.count = 0; h.entry_table_offset = 0;
    h.parameter_size = 0; h.parameters_offset = 0;
    h.string_size = 0; h.strings_offset = 0;

    // ---- the scalar header fields ----------------------------------------
    std::uint32_t tmp = 0;
    if (!u32_at(data, size, 0x10, h.header_size)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x14, h.header_0x14)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x18, h.declared_bank_size)) {
        return Error::TruncatedInput;
    }
    if (!u32_at(data, size, 0x1C, h.header_0x1c)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x40, h.count)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x44, h.entry_table_offset)) {
        return Error::TruncatedInput;
    }
    if (!u32_at(data, size, 0x50, h.parameter_size)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x54, h.parameters_offset)) {
        return Error::TruncatedInput;
    }
    if (!u32_at(data, size, 0x60, h.string_size)) return Error::TruncatedInput;
    if (!u32_at(data, size, 0x64, h.strings_offset)) return Error::TruncatedInput;

    // ---- 32-byte NUL-padded name at 0x20. VERIFIED == filename stem. ------
    // The field is NUL-padded, so the scan is bounded by the field and the
    // padding is not part of the name.
    {
        constexpr std::size_t kNameOff = 0x20;
        constexpr std::size_t kNameLen = 32;
        if (kNameOff > size || size - kNameOff < kNameLen) {
            return Error::TruncatedInput;
        }
        std::size_t end = kNameOff;
        const std::size_t limit = kNameOff + kNameLen;
        while (end < limit && data[end] != 0) ++end;
        h.name.assign(reinterpret_cast<const char*>(data + kNameOff),
                      end - kNameOff);
    }

    // ---- header_size. Four VERIFIED constraints, checked separately so the
    // failure names which one. ---------------------------------------------
    if (h.header_size < kWaveBankHeaderSizeMin) {
        return Error::BadSize;  // below the verified minimum
    }
    if (!is_aligned_4k(h.header_size)) return Error::MisalignedOffset;
    if (static_cast<std::uint64_t>(h.header_size) >
        static_cast<std::uint64_t>(size)) {
        return Error::BadSize;  // lies past the end of the file
    }
    if (h.header_size > kWaveBankHeaderSizeCap) return Error::BadSize;

    // ---- count. VERIFIED 1..65535. ---------------------------------------
    if (h.count == 0) return Error::BadSize;
    if (h.count > kWaveBankCountMax) return Error::BadSize;

    // ---- entry table. VERIFIED >= 0x100 and inside the file. -------------
    if (h.entry_table_offset < kWaveBankEntryTableMin) {
        return Error::OffsetOutOfRange;
    }
    if (static_cast<std::uint64_t>(h.entry_table_offset) >
        static_cast<std::uint64_t>(size)) {
        return Error::OffsetOutOfRange;
    }
    {
        // 64-bit so count * 0x28 cannot wrap a 32-bit offset.
        const std::uint64_t table_bytes =
            static_cast<std::uint64_t>(h.count) * kWaveBankEntryStride;
        const std::uint64_t table_start = h.entry_table_offset;
        if (table_start + table_bytes > static_cast<std::uint64_t>(size)) {
            return Error::TruncatedInput;
        }
    }

    // ---- metadata ordering. Four VERIFIED constraints. --------------------
    {
        const std::uint64_t hs = h.header_size;
        if (static_cast<std::uint64_t>(h.parameters_offset) <
            static_cast<std::uint64_t>(h.entry_table_offset) +
                static_cast<std::uint64_t>(h.count) * kWaveBankEntryStride) {
            return Error::OffsetOutOfRange;
        }
        if (static_cast<std::uint64_t>(h.parameters_offset) +
                h.parameter_size > hs) {
            return Error::BadSize;
        }
        if (static_cast<std::uint64_t>(h.strings_offset) <
            static_cast<std::uint64_t>(h.parameters_offset) +
                h.parameter_size) {
            return Error::OffsetOutOfRange;
        }
        if (static_cast<std::uint64_t>(h.strings_offset) + h.string_size > hs) {
            return Error::BadSize;
        }
    }

    // ---- the entry table. -------------------------------------------------
    WaveBankStats& st = out.stats;
    st.file_size = size;
    st.entries = h.count;
    // Every counter below is zero-initialised by the struct and then INCREMENTED
    // from the measured entries. Nothing here is pre-seeded to a corpus figure,
    // so no expected value can leak into a count.

    std::set<std::string> groups;
    out.entries.reserve(h.count);
    for (std::uint32_t i = 0; i < h.count; ++i) {
        const std::size_t e =
            static_cast<std::size_t>(h.entry_table_offset) +
            static_cast<std::size_t>(i) * kWaveBankEntryStride;
        WaveBankEntry w;
        if (!u32_at(data, size, e + 0x00, w.hash)) return Error::TruncatedInput;
        if (!u8_at(data, size, e + 0x04, w.codec)) return Error::TruncatedInput;
        if (!u8_at(data, size, e + 0x05, w.flags)) return Error::TruncatedInput;
        if (!u8_at(data, size, e + 0x06, w.channels)) return Error::TruncatedInput;
        if (!u8_at(data, size, e + 0x07, w.reserved_07)) {
            return Error::TruncatedInput;
        }
        if (!u32_at(data, size, e + 0x08, w.bytes)) return Error::TruncatedInput;
        if (!u32_at(data, size, e + 0x0C, w.frames)) return Error::TruncatedInput;
        if (!u32_at(data, size, e + 0x10, w.group_offset)) {
            return Error::TruncatedInput;
        }
        if (!u32_at(data, size, e + 0x14, w.param)) return Error::TruncatedInput;
        if (!u32_at(data, size, e + 0x18, w.coefficients)) {
            return Error::TruncatedInput;
        }
        if (!u32_at(data, size, e + 0x1C, w.offset)) return Error::TruncatedInput;
        if (!u32_at(data, size, e + 0x20, w.rate)) return Error::TruncatedInput;
        if (!u32_at(data, size, e + 0x24, w.reserved_24)) {
            return Error::TruncatedInput;
        }

        // A block too short for its own mask leaves the defaults: retail reads
        // the parameters lazily and nothing else depends on them.
        if (std::uint32_t low = 0, high = 0; w.param < h.parameter_size && h.parameter_size - w.param >= 8 &&
            u32_at(data, size, h.parameters_offset + std::size_t{w.param}, low) &&
            u32_at(data, size, h.parameters_offset + std::size_t{w.param} + 4, high)) {
            const std::uint64_t mask = (std::uint64_t{high} << 32) | low;
            const auto read = [&](unsigned bit, float& out_value) {
                if (!(mask >> bit & 1u)) return false;
                std::size_t rank = 0;
                for (unsigned lower = 0; lower < bit; ++lower) rank += static_cast<std::size_t>(mask >> lower & 1u);
                const std::size_t at = w.param + 8 + rank * 4;
                std::uint32_t bits = 0;
                if (at + 4 > h.parameter_size || !u32_at(data, size, h.parameters_offset + at, bits)) return false;
                float value;
                std::memcpy(&value, &bits, sizeof(value));
                if (!std::isfinite(value)) return false;
                out_value = value;
                return true;
            };
            w.parameters.present = read(0, w.parameters.volume);
            read(1, w.parameters.pitch);
            read(0x19, w.parameters.near_distance);
            read(0x1A, w.parameters.far_distance);
            read(0x1B, w.parameters.doppler);
        }

        // ---- group string: bounds-checked against the strings block, and the
        // scan for the terminator is bounded by that block too, so an
        // unterminated string cannot walk into the payload. -----------------
        {
            const std::uint64_t gs = h.strings_offset;
            const std::uint64_t gend = gs + h.string_size;
            const std::uint64_t target = gs + w.group_offset;
            if (w.group_offset >= h.string_size) return Error::OffsetOutOfRange;
            std::size_t p = static_cast<std::size_t>(target);
            const std::size_t limit = static_cast<std::size_t>(gend);
            if (p >= limit) return Error::OffsetOutOfRange;
            std::size_t end = p;
            while (end < limit && data[end] != 0) ++end;
            if (end >= limit) return Error::TruncatedInput;
            w.group.assign(reinterpret_cast<const char*>(data + p), end - p);
        }

        // ---- counting. Only COUNTS, never an assertion: the facts below are
        // measured populations, and two of them were FALSIFIED as invariants.
        //
        // The population split is decided ONCE, from the header, and applied to
        // every entry. Deciding it per entry -- from the offset -- is the defect
        // the corpus caught: it made 3,066 of the 94 resident banks' entries
        // look addressable.
        if (out.is_resident()) {
            ++st.entries_in_resident_banks;
        } else {
            ++st.entries_in_streamed_banks;
        }
        if (w.offset == 0) {
            ++st.entries_with_the_zero_sentinel;
        }
        if (w.codec == kWaveBankCodecObserved) ++st.entries_codec_7;
        if (w.coefficients == kWaveBankCoefficientMarker) {
            ++st.entries_coefficients_marker;
        }
        if (w.bytes == w.frames) ++st.entries_where_bytes_equals_frames;
        groups.insert(w.group);
        out.entries.push_back(std::move(w));
    }
    st.distinct_groups = groups.size();
    if (out.is_resident()) {
        ++st.banks_resident;
    } else {
        ++st.banks_streamed;
    }

    // Verify streamed ranges against each other. Individual section and
    // file bounds are checked when opening each payload.
    if (out.payload_base() == ResidentPayloadBase::KnownAfterHeader) {
        for (std::size_t i = 0; i < out.entries.size(); ++i) {
            const WaveBankEntry& a = out.entries[i];
            for (std::size_t j = i + 1; j < out.entries.size(); ++j) {
                const WaveBankEntry& b = out.entries[j];
                if (spans_overlap(a.offset, a.bytes, b.offset, b.bytes)) {
                    return Error::ValidationFailed;
                }
            }
        }
    }

    (void)tmp;
    return out;
}

Result<WaveBank> parse_wave_bank(const std::vector<std::uint8_t>& v) {
    return parse_wave_bank(v.data(), v.size());
}

Result<std::size_t> wave_bank_file_offset(const WaveBankHeader& header,
                                          const WaveBankEntry& entry, std::size_t file_size) noexcept {
    const bool resident = header.population() == BankPopulation::Resident;
    const std::uint64_t start = resident ? header.header_size : header.declared_bank_size;
    const std::uint64_t length = resident ? header.header_0x14 : header.header_0x1c;
    const std::uint64_t offset = (resident ? start : 0u) + entry.offset;
    const auto end = offset+entry.bytes;
    if (!entry.bytes || offset < header.header_size || end > file_size ||
        (length && (offset < start || end > start+length))) return Error::OffsetOutOfRange;
    return static_cast<std::size_t>(offset);
}

bool WaveBank::entry_is_addressable(const WaveBankEntry& entry) const noexcept {
    return wave_bank_file_offset(header,entry,stats.file_size).has_value();
}

Result<WavePcm> decode_wave_ima(const WaveBankEntry& entry, const std::uint8_t* encoded, std::size_t size) {
    if (!encoded || !entry.rate || !entry.frames || !entry.bytes || size < entry.bytes) return Error::BadSize;
    if (entry.codec != kWaveBankCodecObserved || (entry.channels != 0 && entry.channels != 3))
        return Error::BadVersion;
    // PC 0x81E320 / 0x81E430: low nibble first. Mono alternates both nibbles
    // through one predictor. Stereo maintains independent channel state.
    constexpr int steps[]{
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,
        107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,
        876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,
        4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,
        20350,22385,24623,27086,29794,32767};
    constexpr int adjust[]{-1,-1,-1,-1,2,4,6,8};
    WavePcm pcm;
    pcm.rate = entry.rate;
    pcm.channels = entry.channels == 3 ? 2u : 1u;
    const auto samples = std::min<std::uint64_t>(static_cast<std::uint64_t>(entry.frames)*pcm.channels,
                                                 static_cast<std::uint64_t>(entry.bytes)*2);
    if (samples > pcm.samples.max_size()) return Error::BadSize;
    pcm.samples.resize(static_cast<std::size_t>(samples));
    int predictor[2]{}, index[2]{};
    for (std::size_t i = 0; i < pcm.samples.size(); ++i) {
        const auto nibble = (static_cast<unsigned>(encoded[i/2]) >> ((i%2)*4)) & 15u;
        const auto channel = i%pcm.channels;
        const int step = steps[index[channel]];
        int delta = step >> 3;
        if (nibble & 4u) delta += step;
        if (nibble & 2u) delta += step >> 1;
        if (nibble & 1u) delta += step >> 2;
        predictor[channel] = std::clamp(predictor[channel]+(nibble & 8u ? -delta : delta),-32768,32767);
        index[channel] = std::clamp(index[channel]+adjust[nibble & 7u],0,88);
        pcm.samples[i] = static_cast<std::int16_t>(predictor[channel]);
    }
    return pcm;
}

}  // namespace openusm::format