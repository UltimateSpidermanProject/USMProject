#include "format/gab_database.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/byte_reader.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"

namespace openusm::format {
namespace {

int fold(char c) noexcept { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : static_cast<unsigned char>(c); }

int compare_id(std::string_view a, std::string_view b) noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
        const int x = i < a.size() ? fold(a[i]) : 0, y = i < b.size() ? fold(b[i]) : 0;
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}

}  // namespace

Result<GabDatabase> GabDatabase::from_pack(const std::uint8_t* data, std::size_t size) {
    const auto directory = parse_pcpack_directory(data, size);
    if (!directory) return directory.error();
    const GenericDirectoryEntry* selected = nullptr;
    for (const auto& row : directory->generic_entries) {
        if (row.key_type != kGabDatabaseKeyType || !row.payload_size) continue;
        if (selected) return Error::ValidationFailed;
        selected = &row;
    }
    if (!selected) return Error::ValidationFailed;
    const auto view = pcpack_payload_view(data, size, *selected);
    if (!view) return view.error();
    return parse(view->data, view->size);
}

Result<GabDatabase> GabDatabase::parse(const std::uint8_t* data, std::size_t size) {
    if (!data || size < 20) return Error::TruncatedInput;
    const ByteReader bytes(data, size);
    const auto word = [&](std::size_t at) { return *bytes.u32_at(at); };
    const auto fits = [&](std::size_t at, std::size_t count, std::size_t each) {
        return at <= size && count <= (size - at) / each;
    };
    const std::size_t speakers = word(4);
    std::size_t at = 20;
    if (!fits(at, speakers, 4)) return Error::TruncatedInput;
    at += speakers * 4;
    GabDatabase out;
    out.speakers_.reserve(speakers);
    for (std::size_t s = 0; s < speakers; ++s) {
        if (!fits(at, 1, 24)) return Error::TruncatedInput;
        GabSpeaker speaker;
        speaker.id.assign(reinterpret_cast<const char*>(data + at), 3);
        const std::size_t expressions = word(at + 8);
        at += 24;
        if (!fits(at, expressions, 4)) return Error::TruncatedInput;
        at += expressions * 4;
        speaker.expressions.reserve(expressions);
        for (std::size_t e = 0; e < expressions; ++e) {
            if (!fits(at, 1, 24)) return Error::TruncatedInput;
            GabExpression expression;
            expression.name = word(at);
            const auto cooldown = word(at + 4);
            std::memcpy(&expression.cooldown, &cooldown, 4);
            const std::size_t lines = word(at + 12);
            at += 24;
            if (!fits(at, lines, 8)) return Error::TruncatedInput;
            if (!std::isfinite(expression.cooldown) || expression.cooldown < 0) return Error::ValidationFailed;
            for (std::size_t i = 0; i < lines; ++i, at += 8) expression.lines.push_back({word(at), word(at + 4)});
            // The binary search needs ascending hashes.
            if (e && speaker.expressions.back().name >= expression.name) return Error::ValidationFailed;
            speaker.expressions.push_back(std::move(expression));
        }
        if (s && compare_id(out.speakers_.back().id, speaker.id) >= 0) return Error::ValidationFailed;
        out.speakers_.push_back(std::move(speaker));
    }
    if (at != size) return Error::BadSize;
    return out;
}

const GabExpression* GabDatabase::find(std::string_view speaker, RetailStringHash expression) const noexcept {
    const auto who = std::lower_bound(speakers_.begin(), speakers_.end(), speaker,
                                      [](const auto& row, std::string_view id) { return compare_id(row.id, id) < 0; });
    if (who == speakers_.end() || compare_id(who->id, speaker) != 0) return nullptr;
    const auto& rows = who->expressions;
    const auto what = std::lower_bound(rows.begin(), rows.end(), expression,
                                       [](const auto& row, RetailStringHash name) { return row.name < name; });
    return what == rows.end() || what->name != expression ? nullptr : &*what;
}

}  // namespace openusm::format
