#include "resource/sound_bank.h"

#include <fstream>
#include <iterator>
#include <set>

namespace openusm::resource {
namespace {

/// SoundBankError travels as an Error so it composes with Result<T,E>. The
/// value is namespaced above the format-level errors so the two cannot collide.
[[nodiscard]] Error to_error(SoundBankError e) noexcept {
    return static_cast<Error>(static_cast<std::uint32_t>(e));
}

}  // namespace

Result<SoundBank> SoundBank::open(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Error::FileNotFound;
    }
    std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    if (image.empty()) {
        return Error::ReadFailed;
    }
    return from_bytes(std::move(image));
}

Result<SoundBank> SoundBank::from_bytes(std::vector<std::uint8_t> image) {
    auto parsed = format::parse_wave_bank(image);
    if (!parsed) {
        return parsed.error();
    }
    SoundBank sb;
    sb.image_ = std::move(image);
    sb.bank_ = std::move(*parsed);
    auto v = sb.finish();
    if (!v) {
        return v.error();
    }
    return sb;
}

Result<void> SoundBank::finish() {
    stats_ = SoundBankStats{};
    stats_.file_size = image_.size();
    stats_.entries = bank_.entries.size();
    stats_.entries_in_resident_banks = bank_.stats.entries_in_resident_banks;
    stats_.entries_in_streamed_banks = bank_.stats.entries_in_streamed_banks;
    stats_.entries_with_the_zero_sentinel =
        bank_.stats.entries_with_the_zero_sentinel;
    stats_.distinct_groups = bank_.stats.distinct_groups;
    stats_.entries_where_bytes_equals_frames =
        bank_.stats.entries_where_bytes_equals_frames;

    // Distinct hashes, counted per bank. The evidence has this unique within a
    // bank in 128/128 banks; the distinct total is reported rather than assumed.
    std::set<RetailStringHash> hs;
    for (const auto& e : bank_.entries) hs.insert(e.hash);
    stats_.distinct_hashes = hs.size();
    return Ok{};
}

std::vector<const format::WaveBankEntry*> SoundBank::find_all(
    RetailStringHash h) const {
    return bank_.find_all(h);
}

Result<const std::uint8_t*> SoundBank::view_payload(
    const format::WaveBankEntry& e) const noexcept {
    const auto begin = format::wave_bank_file_offset(bank_.header,e,image_.size());
    if (!begin) return to_error(SoundBankError::PayloadOutOfRange);
    return image_.data() + *begin;
}

Result<std::vector<std::uint8_t>> SoundBank::read_payload(
    const format::WaveBankEntry& e) const {
    auto v = view_payload(e);
    if (!v) {
        return v.error();
    }
    // The size is copied from the SAME value the bounds check used, so the copy
    // cannot disagree with the decision to allow it.
    return std::vector<std::uint8_t>(*v, *v + e.bytes);
}

}  // namespace openusm::resource