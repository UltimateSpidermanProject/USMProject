#include "format/pcanim.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <set>
#include <utility>

#include "core/byte_reader.h"

namespace openusm::format {
namespace {

constexpr std::size_t kMaxBankSize = 512u * 1024u * 1024u;
constexpr std::size_t kClipHeaderSize = 0x40;

bool contains(std::size_t size, std::size_t offset, std::size_t length) noexcept {
    return offset <= size && length <= size - offset;
}

Result<PcanimName> read_name(const ByteReader& reader, std::size_t offset) {
    if (!contains(reader.size(), offset, 32)) return Error::TruncatedInput;
    const auto hash = reader.u32_at(offset);
    if (!hash) return hash.error();
    if (*hash == 0) return Error::ValidationFailed;
    PcanimName name;
    name.hash = *hash;
    std::memcpy(name.raw_text.data(), reader.data() + offset + 4, 28);
    std::size_t length = 0;
    while (length < name.raw_text.size() && name.raw_text[length] != 0) {
        const auto byte = name.raw_text[length];
        if (byte < 0x20 || byte > 0x7E) return Error::ValidationFailed;
        ++length;
    }
    if (length == 0 || length == name.raw_text.size()) {
        return Error::ValidationFailed;
    }
    return name;
}

Result<PcanimComponentDirectory> read_directory(
    const std::uint8_t* data, const PcanimClip& clip, std::uint32_t relative) {
    const std::size_t rel = relative;
    if (rel < 0x58) return Error::OffsetOutOfRange;
    if ((rel & 3u) != 0) return Error::MisalignedOffset;
    if (!contains(clip.range.size, rel, 4)) return Error::TruncatedInput;
    ByteReader reader(data + clip.range.offset, clip.range.size);
    const auto count_result = reader.u32_at(rel);
    if (!count_result) return count_result.error();
    const std::size_t count = *count_result;
    if (count > 4096) return Error::BadSize;
    const std::size_t table_bytes = (count + 1) * 4;
    if (!contains(clip.range.size, rel, table_bytes)) return Error::TruncatedInput;

    PcanimComponentDirectory directory;
    directory.relative_offset = relative;
    directory.table = {clip.range.offset + rel, table_bytes};
    std::vector<std::uint32_t> ordered;
    ordered.reserve(count);
    directory.components.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = reader.u32_at(rel + 4 + i * 4);
        if (!value) return value.error();
        const std::size_t component = *value;
        if (component < table_bytes || component >= clip.range.size - rel) {
            return Error::OffsetOutOfRange;
        }
        PcanimComponent entry;
        entry.relative_offset = *value;
        directory.components.push_back(entry);
        ordered.push_back(*value);
    }
    std::sort(ordered.begin(), ordered.end());
    for (auto& component : directory.components) {
        const auto begin = std::lower_bound(ordered.begin(), ordered.end(),
                                            component.relative_offset);
        const auto next = std::upper_bound(begin, ordered.end(),
                                           component.relative_offset);
        component.address_rank = static_cast<std::size_t>(begin - ordered.begin());
        const std::size_t end = next == ordered.end()
            ? clip.range.size - rel : static_cast<std::size_t>(*next);
        component.bounds = {clip.range.offset + rel + component.relative_offset,
                            end - component.relative_offset};
    }
    return directory;
}

Result<PcanimBank> parse_bank(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr) return Error::ReadFailed;
    if (size < 0x70) return Error::TruncatedInput;
    if (size > kMaxBankSize) return Error::FileTooLarge;
    ByteReader reader(data, size);
    PcanimBank bank;
    bank.payload_size = size;
    for (std::size_t i = 0; i < bank.header_words.size(); ++i) {
        const auto word = reader.u32_at(i * 4);
        if (!word) return word.error();
        bank.header_words[i] = *word;
    }
    if (bank.header_words[0] != kPcanimMagic) return Error::BadMagic;
    if ((bank.header_words[1] & 8u) != 0) return Error::ValidationFailed;
    const std::size_t skeleton_count = bank.header_words[3];
    if (skeleton_count == 0 || skeleton_count > 128 ||
        bank.header_words[2] != skeleton_count * 32) return Error::ValidationFailed;
    if (!contains(size, 0x48, skeleton_count * 32)) return Error::TruncatedInput;
    const auto bank_name = read_name(reader, 0x10);
    if (!bank_name) return bank_name.error();
    bank.name = *bank_name;
    std::set<std::uint32_t> skeleton_hashes;
    bank.skeletons.reserve(skeleton_count);
    for (std::size_t i = 0; i < skeleton_count; ++i) {
        const auto name = read_name(reader, 0x48 + i * 32);
        if (!name) return name.error();
        if (!skeleton_hashes.insert(name->hash).second) return Error::ValidationFailed;
        bank.skeletons.push_back(*name);
    }
    const std::size_t expected_first = (0x48 + skeleton_count * 32 + 15) & ~std::size_t{15};
    std::size_t cursor = bank.header_words[13];
    if (cursor != expected_first) return Error::ValidationFailed;

    for (;;) {
        if (bank.clips.size() >= 65536) return Error::BadSize;
        if ((cursor & 15u) != 0) return Error::MisalignedOffset;
        if (!contains(size, cursor, kClipHeaderSize)) return Error::TruncatedInput;
        PcanimClip clip;
        for (std::size_t i = 0; i < clip.header_words.size(); ++i) {
            const auto word = reader.u32_at(cursor + i * 4);
            if (!word) return word.error();
            clip.header_words[i] = *word;
        }
        clip.next_relative = clip.header_words[1];
        std::size_t end = size;
        if (clip.next_relative != 0) {
            const std::size_t next = clip.next_relative;
            if ((next & 15u) != 0) return Error::MisalignedOffset;
            if (next < kClipHeaderSize) return Error::ValidationFailed;
            // Check subtraction bounds before adding, including on i686.
            if (next > size - cursor ||
                kClipHeaderSize > size - cursor - next) return Error::OffsetOutOfRange;
            end = cursor + next;
        }
        clip.range = {cursor, end - cursor};
        clip.opaque_payload = {cursor + kClipHeaderSize, clip.range.size - kClipHeaderSize};
        const auto name = read_name(reader, cursor + 8);
        if (!name) return name.error();
        clip.name = *name;
        clip.skeleton_index = clip.header_words[10];
        if (clip.skeleton_index >= skeleton_count) return Error::ValidationFailed;
        clip.version = clip.header_words[11];
        static_assert(sizeof(float) == sizeof(std::uint32_t), "PC duration uses binary32");
        std::memcpy(&clip.duration, &clip.header_words[14], sizeof(float));
        if (!std::isfinite(clip.duration) || clip.duration <= 0) return Error::ValidationFailed;

        std::size_t frame_count_offset = 0x50;
        if (clip.version == 0x10003u) {
            clip.form = PcanimClipForm::kCharacter;
            if (clip.range.size < 0x58) return Error::TruncatedInput;
            const auto flags = reader.u32_at(cursor + 0x40);
            const auto animation = reader.u32_at(cursor + 0x44);
            const auto pose = reader.u32_at(cursor + 0x48);
            if (!flags) return flags.error();
            if (!animation) return animation.error();
            if (!pose) return pose.error();
            clip.flags_relative_offset = *flags;
            if (*flags < 0x58 || !contains(clip.range.size, *flags, 4) ||
                *flags > *animation) return Error::OffsetOutOfRange;
            if ((*flags & 3u) != 0) return Error::MisalignedOffset;
            auto anim_directory = read_directory(data, clip, *animation);
            if (!anim_directory) return anim_directory.error();
            auto pose_directory = read_directory(data, clip, *pose);
            if (!pose_directory) return pose_directory.error();
            clip.directories[0] = std::move(*anim_directory);
            clip.directories[1] = std::move(*pose_directory);
        } else if (clip.version == 0x10200u) {
            if (clip.range.size < 0x84) return Error::TruncatedInput;
            clip.form = PcanimClipForm::kGeneric;
            frame_count_offset = 0x44;
        } else if (clip.version == 0x500u) {
            if (clip.range.size < 0x70) return Error::TruncatedInput;
            clip.form = PcanimClipForm::kPedestrian;
            frame_count_offset = 0x60;
        } else {
            return Error::BadVersion;
        }
        const auto frame_count = reader.u32_at(cursor + frame_count_offset);
        if (!frame_count) return frame_count.error();
        clip.frame_count = *frame_count;
        bank.clips.push_back(std::move(clip));
        if (bank.clips.back().next_relative == 0) break;
        cursor = end;
    }
    return bank;
}

}  // namespace

std::string_view PcanimName::text() const noexcept {
    std::size_t length = 0;
    while (length < raw_text.size() && raw_text[length] != 0) ++length;
    return {reinterpret_cast<const char*>(raw_text.data()), length};
}

Result<PcanimBank> parse_pcanim(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        return parse_bank(data, size);
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

PcanimClipIndex::PcanimClipIndex(const PcanimBank& bank) {
    hashes_.reserve(bank.clips.size());
    names_.reserve(bank.clips.size());
    for (std::size_t i = 0; i < bank.clips.size(); ++i) {
        const auto& name = bank.clips[i].name;
        hashes_[name.hash].push_back(i);
        names_[std::string(name.text())].push_back(i);
    }
}

const PcanimClipIndex::Matches& PcanimClipIndex::by_hash(std::uint32_t hash) const {
    static const Matches empty;
    const auto found = hashes_.find(hash);
    return found == hashes_.end() ? empty : found->second;
}

const PcanimClipIndex::Matches& PcanimClipIndex::by_name(std::string_view name) const {
    static const Matches empty;
    const auto found = names_.find(std::string(name));
    return found == names_.end() ? empty : found->second;
}

}  // namespace openusm::format
