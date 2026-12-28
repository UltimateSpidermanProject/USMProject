#include "format/ai_state_graph.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

namespace openusm::format {
namespace {

// All widths come from the documented PC in-place images; no native casts.
class Cursor {
public:
    Cursor(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
    bool fits(std::size_t bytes) const { return bytes <= size_ - pos; }
    std::uint32_t word(std::size_t offset) const {
        return std::uint32_t{data_[offset]} |
            (std::uint32_t{data_[offset + 1]} << 8) |
            (std::uint32_t{data_[offset + 2]} << 16) |
            (std::uint32_t{data_[offset + 3]} << 24);
    }
    template <std::size_t N>
    bool words(std::array<std::uint32_t, N>& out) {
        if (!fits(N * 4)) return false;
        for (auto& value : out) { value = word(pos); pos += 4; }
        return true;
    }
    Error zero_slots(std::size_t count) {
        if (count > (size_ - pos) / 4) return Error::TruncatedInput;
        for (std::size_t i = 0; i < count; ++i) {
            if (word(pos) != 0) return Error::ValidationFailed;
            pos += 4;
        }
        return Error::Ok;
    }
    Result<AsgRange> take(std::size_t count, std::size_t width = 1) {
        if (count > remaining() / width) return Error::TruncatedInput;
        const AsgRange range{pos, count * width};
        pos += range.size;
        return range;
    }
    const std::uint8_t* data() const { return data_; }
    std::size_t remaining() const { return size_ - pos; }
    std::size_t pos = 0;
private:
    const std::uint8_t* data_;
    std::size_t size_;
};

Error count_error(std::uint32_t count, std::size_t limit) {
    if (count > 0x7FFFFFFFu) return Error::NegativeSize;
    return count > limit ? Error::BadSize : Error::Ok;
}

Error read_params(Cursor& cursor, std::optional<std::array<std::uint32_t, 6>>& descriptor,
                  std::vector<std::uint32_t>& pointer_words, std::vector<AsgParam>& params) {
    static constexpr std::array<std::size_t, 8> tails{{0, 0, 0, 32, 12, 8, 0, 0}};
    std::array<std::uint32_t, 6> words{};
    if (!cursor.words(words)) return Error::TruncatedInput;
    descriptor = words;
    const auto count = words[1];
    if (const auto error = count_error(count, 256); error != Error::Ok) return error;
    if (words[2] == 0 && count != 0) return Error::ValidationFailed;
    if (count > cursor.remaining() / 16) return Error::TruncatedInput;
    pointer_words.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        pointer_words.push_back(cursor.word(cursor.pos));
        cursor.pos += 4;
    }
    params.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        AsgParam param;
        param.range.offset = cursor.pos;
        std::array<std::uint32_t, 3> values{};
        if (!cursor.words(values)) return Error::TruncatedInput;
        param.value_bits = values[0];
        param.type = values[1];
        param.name_hash = values[2];
        if (param.type >= tails.size()) return Error::ValidationFailed;
        param.tail_size = tails[param.type];
        const auto tail = cursor.take(param.tail_size);
        if (!tail) return tail.error();
        std::memcpy(param.tail.data(), cursor.data() + tail->offset, tail->size);
        param.range.size = cursor.pos - param.range.offset;
        params.push_back(std::move(param));
    }
    return Error::Ok;
}

Result<AsgState> read_state(Cursor& cursor) {
    AsgState state;
    state.range.offset = cursor.pos;
    if (!cursor.words(state.words)) return Error::TruncatedInput;
    if (state.words[1] != 0) {
        const auto error = read_params(cursor, state.param_array_words, state.param_pointer_words, state.params);
        if (error != Error::Ok) return error;
    }
    state.range.size = cursor.pos - state.range.offset;
    return state;
}

Result<AiStateGraph> parse_graph(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < 0x34) return Error::TruncatedInput;
    if (size > 64u * 1024u * 1024u) return Error::BadSize;
    Cursor cursor(data, size);
    AiStateGraph graph;
    graph.payload_size = size;
    if (!cursor.words(graph.header_words)) return Error::TruncatedInput;
    if (graph.header_words[1] != 55) return Error::ValidationFailed;
    const auto state_count = graph.header_words[3];
    const auto base_count = graph.header_words[9];
    for (auto count : {state_count, base_count}) {
        const auto error = count_error(count, 65536);
        if (error != Error::Ok) return error;
    }
    if (state_count > cursor.remaining() / 28) return Error::TruncatedInput;
    auto error = cursor.zero_slots(state_count);
    if (error != Error::Ok) return error;
    graph.states.reserve(state_count);
    for (std::uint32_t i = 0; i < state_count; ++i) {
        auto state = read_state(cursor);
        if (!state) return state.error();
        graph.states.push_back(std::move(*state));
    }
    graph.cursor_after_states = cursor.pos;
    if (base_count > cursor.remaining() / 32) return Error::TruncatedInput;
    error = cursor.zero_slots(base_count);
    if (error != Error::Ok) return error;
    graph.base_states.reserve(base_count);
    for (std::uint32_t i = 0; i < base_count; ++i) {
        AsgBaseState state;
        state.range = {cursor.pos, 0x1C};
        if (!cursor.words(state.words)) return Error::TruncatedInput;
        graph.base_states.push_back(state);
    }
    if (graph.header_words[7] != 0) {
        auto state = read_state(cursor);
        if (!state) return state.error();
        graph.field_1c = std::move(*state);
        const auto range = graph.field_1c->range;
        for (std::size_t i = 0; i < graph.states.size(); ++i) {
            const auto candidate = graph.states[i].range;
            if (candidate.size == range.size &&
                std::equal(data + candidate.offset, data + candidate.offset + candidate.size,
                           data + range.offset)) graph.field_1c_matches.push_back(i);
        }
    }
    if (cursor.pos != size) return Error::BadSize;
    return graph;
}

constexpr std::uint32_t kCustomMashSentry = 0x15badbadu;

// Descriptor count and data token are at the same offsets in mVector and
// mVectorBasic. Only mVector consumes a serialized pointer table.
Result<std::size_t> begin_vector(Cursor& cursor, std::size_t descriptor,
                                 std::size_t record_size, bool pointer_table = true) {
    const auto count = cursor.word(descriptor + 4);
    if (const auto error = count_error(count, 65536); error != Error::Ok) return error;
    const bool present = cursor.word(descriptor + 8) != 0;
    if (count && !present) return Error::ValidationFailed;
    if (count > cursor.remaining() / (record_size + (pointer_table ? 4u : 0u))) {
        return Error::TruncatedInput;
    }
    if (pointer_table) {
        const auto slots = cursor.take(count, 4);
        if (!slots) return slots.error();
    }
    return static_cast<std::size_t>(count);
}

Result<AsgRange> read_vector_range(Cursor& cursor, std::size_t descriptor,
                                   std::size_t record_size, bool pointer_table = true) {
    const auto count = begin_vector(cursor, descriptor, record_size, pointer_table);
    if (!count) return count.error();
    return cursor.take(*count, record_size);
}

Result<ComboSystem> read_combo(Cursor& cursor) {
    // PC 0x489720 walks the four vectors in order. Move and chain images
    // each consume their own nested streams before the next image.
    const auto header = cursor.take(0x50);
    if (!header) return header.error();
    ComboSystem combo;
    combo.image = *header;
    const auto moves = begin_vector(cursor, header->offset, 0xc8);
    if (!moves) return moves.error();
    combo.moves.reserve(*moves);
    for (std::size_t i = 0; i < *moves; ++i) {
        const auto image = cursor.take(0xc8);
        if (!image) return image.error();
        ComboMove move;
        move.image = *image;
        // PC mString stores the stream length in guts when field_C is
        // the sentry. The other serialized shape keeps the sentry in guts.
        const auto guts = cursor.word(image->offset + 0x18);
        std::uint32_t length = 0;
        if (cursor.word(image->offset + 0x1c) == kCustomMashSentry) length = guts;
        else if (guts == kCustomMashSentry) length = cursor.word(image->offset + 0x14);
        if (length > 0xffffu) return Error::BadSize;
        if (length) {
            const auto string = cursor.take(static_cast<std::size_t>(length) + 1);
            if (!string) return string.error();
            if (cursor.data()[string->offset + length] != 0) return Error::ValidationFailed;
            move.string = {string->offset, length};
            const auto pad = cursor.take((4 - cursor.pos % 4) % 4);
            if (!pad) return pad.error();
        }
        const auto links = read_vector_range(cursor, image->offset + 0xb0, 0x14);
        if (!links) return links.error();
        move.links = *links;
        combo.moves.push_back(move);
    }
    const auto chains = begin_vector(cursor, header->offset + 0x14, 0x44);
    if (!chains) return chains.error();
    combo.chains.reserve(*chains);
    for (std::size_t i = 0; i < *chains; ++i) {
        const auto image = cursor.take(0x44);
        if (!image) return image.error();
        const auto telegraphs = read_vector_range(cursor, image->offset, 0xc);
        if (!telegraphs) return telegraphs.error();
        const auto integers = read_vector_range(cursor, image->offset + 0x1c, 4, false);
        if (!integers) return integers.error();
        combo.chains.push_back({*image, *telegraphs, *integers});
    }
    const auto weapons = read_vector_range(cursor, header->offset + 0x28, 0x24);
    if (!weapons) return weapons.error();
    combo.weapons = *weapons;
    const auto hashes = begin_vector(cursor, header->offset + 0x3c, 4);
    if (!hashes) return hashes.error();
    combo.hashes.reserve(*hashes);
    for (std::size_t i = 0; i < *hashes; ++i) {
        combo.hashes.push_back(cursor.word(cursor.pos));
        cursor.pos += 4;
    }
    combo.image.size = cursor.pos - combo.image.offset;
    return combo;
}

Result<BaseAi> parse_base_ai_payload(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < 0x48) return Error::TruncatedInput;
    if (size > 64u * 1024u * 1024u) return Error::BadSize;
    Cursor cursor(data, size);
    BaseAi ai;
    if (!cursor.words(ai.header_words)) return Error::TruncatedInput;
    if (ai.header_words[1] != 0) {
        const auto error = read_params(cursor, ai.param_array_words, ai.param_pointer_words, ai.params);
        if (error != Error::Ok) return error;
    }
    const auto read_keys = [&](std::size_t descriptor, std::vector<BaseAiGraphKey>& keys) {
        const auto range = read_vector_range(cursor, descriptor, 8);
        if (!range) return range.error();
        keys.reserve(range->size / 8);
        for (std::size_t i = 0; i < range->size; i += 8) {
            const auto at = range->offset + i;
            keys.push_back({cursor.word(at), cursor.word(at + 4)});
        }
        return Error::Ok;
    };
    if (const auto error = read_keys(0x14, ai.base_graphs); error != Error::Ok) return error;
    if (const auto error = read_keys(0x28, ai.locomotion_graphs); error != Error::Ok) return error;
    if (ai.header_words[4] != 0) {
        auto combo = read_combo(cursor);
        if (!combo) return combo.error();
        ai.combo = std::move(*combo);
    }
    std::array<std::uint32_t, 1> arena_size{};
    if (!cursor.words(arena_size)) return Error::TruncatedInput;
    const auto pad = cursor.take((16 - cursor.pos % 16) % 16);
    if (!pad) return pad.error();
    const auto arena = cursor.take(arena_size[0]);
    if (!arena) return arena.error();
    ai.arena = *arena;
    std::array<std::uint32_t, 1> sentry{};
    if (!cursor.words(sentry)) return Error::TruncatedInput;
    if (sentry[0] != kCustomMashSentry) return Error::BadMagic;
    if (cursor.pos != size) return Error::BadSize;
    return ai;
}

}  // namespace

Result<AiStateGraph> parse_ai_state_graph(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        return parse_graph(data, size);
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<BaseAi> parse_base_ai(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        return parse_base_ai_payload(data, size);
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format
