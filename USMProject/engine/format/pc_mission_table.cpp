#include "format/pc_mission_table.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "core/byte_reader.h"
#include "format/generic_mash_header.h"

namespace openusm::format {
namespace {

template <class T>
T checked(Result<T> result) {
    if (!result) throw result.error();
    return std::move(*result);
}

float finite_float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    if (!std::isfinite(value)) throw Error::ValidationFailed;
    return value;
}

struct MissionCursor {
    ByteReader reader;
    std::size_t position;

    std::size_t take(std::size_t bytes, std::size_t alignment = 4) {
        const auto padding = (alignment - position % alignment) % alignment;
        if (position > reader.size() || padding > reader.size() - position ||
            bytes > reader.size() - position - padding)
            throw Error::TruncatedInput;
        const auto start = position + padding;
        position = start + bytes;
        return start;
    }

    std::size_t vector(std::size_t descriptor, std::size_t stride, std::size_t& count) {
        const auto dimensions = checked(reader.u32_at(descriptor + 4));
        if ((dimensions >> 16) != 0x0100) throw Error::ValidationFailed;
        count = dimensions & 0xffffu;
        return take(count * stride);
    }

    std::string text() {
        const auto length = checked(reader.u32_at(take(4)));
        const auto offset = take(length, 1);
        if (!length) return {};
        const auto* str = reinterpret_cast<const char*>(reader.data() + offset);
        if (str[length - 1] != '\0' || std::memchr(str, 0, length - 1))
            throw Error::ValidationFailed;
        return {str, length - 1};
    }
};

template <std::size_t N>
std::array<float, N> floats(const ByteReader& reader, std::size_t start) {
    std::array<float, N> values{};
    for (auto& value : values) {
        value = finite_float(checked(reader.u32_at(start)));
        start += 4;
    }
    return values;
}

template <std::size_t N>
auto float_vector(MissionCursor& cursor, std::size_t descriptor) {
    std::size_t count = 0;
    const auto start = cursor.vector(descriptor, N * 4, count);
    std::vector<std::array<float, N>> values;
    values.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        values.push_back(floats<N>(cursor.reader, start + i * N * 4));
    return values;
}

std::vector<PcMissionStateTest> read_tests(MissionCursor& cursor, std::size_t descriptor) {
    std::size_t count = 0;
    const auto start = cursor.vector(descriptor, 12, count);
    const auto& reader = cursor.reader;
    std::vector<PcMissionStateTest> tests;
    tests.reserve(count);
    // PC 0x005BB900 rebases stored byte offsets into the game or shared
    // variable containers. Preserve those references without binding a VM.
    for (std::size_t i = 0; i < count; ++i) {
        const auto at = start + i * 12;
        const auto flags = checked(reader.u32_at(at + 8));
        const auto right = checked(reader.u32_at(at + 4));
        PcMissionStateTest test{
            {flags & 0x40 ? MissionVariableStorage::Game : MissionVariableStorage::Shared,
             checked(reader.u32_at(at))}, std::nullopt, 0, flags};
        if (flags & 0x180)
            test.right = MissionVariable{flags & 0x80 ? MissionVariableStorage::Game :
                                                        MissionVariableStorage::Shared, right};
        else
            test.constant = finite_float(right);
        tests.push_back(test);
    }
    return tests;
}

PcMissionSlice read_slice(const ByteReader& reader, std::size_t at, std::size_t pool_size) {
    const auto count = checked(reader.u32_at(at + 4));
    if (!count) return {};
    const auto first = checked(reader.u32_at(at)) & 0xffffu;
    if (first > pool_size || count > pool_size - first) throw Error::ValidationFailed;
    return {first, count};
}

PcMissionInstance read_instance(MissionCursor& cursor, const PcMissionTable& table, std::size_t at) {
    const auto& r = cursor.reader;
    if (checked(r.u32_at(at)) != 0x31415926u) throw Error::ValidationFailed;
    PcMissionInstance result;
    result.position = floats<3>(r, at + 8);
    result.flags = checked(r.u32_at(at + 0x54));
    result.patrol = checked(r.u32_at(at + 0x60));
    // PC 0x005CB970 advances over a 16-aligned matrix even when its
    // bit 0 is clear. get_key_po only exposes the matrix with bit 0 set.
    const auto matrix = cursor.take(64, 16);
    if (result.flags & 1u) result.transform = floats<16>(r, matrix);
    result.tests = read_tests(cursor, at + 0x58);
    if (result.flags & 6u) result.key = cursor.text();
    if (result.flags & 8u) result.script_data = cursor.text();
    result.markers = read_slice(r, at + 0x1c, table.markers.size());
    result.camera_markers = read_slice(r, at + 0x24, table.camera_markers.size());
    result.transform_markers = read_slice(r, at + 0x2c, table.transform_markers.size());
    result.camera_transform_markers = read_slice(r, at + 0x34, table.camera_transform_markers.size());
    result.numbers = read_slice(r, at + 0x3c, table.numbers.size());
    result.strings = read_slice(r, at + 0x44, table.strings.size());
    result.positions = read_slice(r, at + 0x4c, table.positions.size());
    return result;
}

}  // namespace

bool PcMissionStateTest::compare(float lhs, float rhs) const noexcept {
    // PC 0x005BBA00. The first branch tests the x87 equality status (C3);
    // the source corpus reconstruction inverts the first comparison.
    if (flags & 1u) return lhs == rhs;
    if (flags & 2u) return lhs != rhs;
    if (flags & 4u) return lhs > rhs;
    if (flags & 8u) return lhs < rhs;
    if (flags & 0x10u) return lhs >= rhs;
    if (flags & 0x20u) return lhs <= rhs;
    return false;
}

std::optional<float> PcMissionVariables::get(std::uint32_t byte_offset) const noexcept {
    const auto bits = ByteReader(initial_data.data(), initial_data.size()).u32_at(byte_offset);
    if (!bits) return std::nullopt;
    float value;
    std::memcpy(&value, &*bits, sizeof(value));
    if (!std::isfinite(value)) return std::nullopt;
    return value;
}

bool PcMissionVariables::set(std::string_view name, float value) noexcept {
    if (!std::isfinite(value)) return false;
    const auto symbol = std::find_if(symbols.begin(), symbols.end(),
        [&](const auto& item) { return item.name == name; });
    if (symbol == symbols.end() || !get(symbol->byte_offset)) return false;
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    for (unsigned i = 0; i < 4; ++i)
        initial_data[symbol->byte_offset + i] = static_cast<std::uint8_t>(bits >> (8 * i));
    return true;
}

Result<PcMissionVariables> parse_pc_mission_variables(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = checked(mash::parse_generic_mash_header(data, size, 0));
        if (header.is_flagged(mash::kFlagClassed | mash::kFlagInUse)) return Error::ValidationFailed;
        const auto end = static_cast<std::size_t>(header.field_8);
        constexpr std::size_t start = mash::kGenericMashHeaderSize;
        MissionCursor cursor{ByteReader(data, end), start + 0x1c};
        const auto length = checked(cursor.reader.u32_at(start));
        const auto count = checked(cursor.reader.u32_at(start + 0x10));
        const auto initial = cursor.take(length);
        if (count > end / 8) return Error::BadSize;
        const auto rows = cursor.take(static_cast<std::size_t>(count) * 8);
        PcMissionVariables result;
        result.initial_data.assign(data + initial, data + initial + length);
        result.symbols.reserve(count);
        // script_var_container consumes the initial byte block, the offset
        // records and then their names in offset-record order.
        for (std::size_t i = 0; i < count; ++i) {
            const auto offset = checked(cursor.reader.u32_at(rows + i * 8 + 4));
            if (offset >= length) return Error::ValidationFailed;
            auto name = cursor.text();
            if (name.empty()) return Error::ValidationFailed;
            result.symbols.push_back({std::move(name), offset});
        }
        if (end - cursor.position >= 16) return Error::BadSize;
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

bool matches_pc_mission_state(const std::vector<PcMissionStateTest>& tests,
    const PcMissionVariables& game, const PcMissionVariables& shared) noexcept {
    const auto read = [&](MissionVariable ref) {
        return (ref.storage == MissionVariableStorage::Game ? game : shared).get(ref.byte_offset);
    };
    return std::all_of(tests.begin(), tests.end(), [&](const auto& test) {
        const auto lhs = read(test.left);
        const auto rhs = test.right ? read(*test.right) : std::optional<float>{test.constant};
        return lhs && rhs && test.compare(*lhs, *rhs);
    });
}

Result<PcMissionTable> parse_pc_mission_table(const std::uint8_t* data, std::size_t size) noexcept {
    constexpr std::size_t header_size = mash::kGenericMashHeaderSize;
    constexpr std::size_t root_size = 0x48;
    try {
        const auto header = checked(mash::parse_generic_mash_header(data, size, 0));
        if (header.is_flagged(mash::kFlagClassed | mash::kFlagInUse)) return Error::ValidationFailed;
        const auto end = static_cast<std::size_t>(header.field_8);
        if (end < header_size + root_size) return Error::TruncatedInput;
        MissionCursor main{ByteReader(data, end), header_size + root_size};
        MissionCursor shared{ByteReader(data, size), end};
        PcMissionTable result;
        // PC 0x005C6010 walks these eight vectors in order. The string
        // pointer vector consumes its strings from the separate shared tail.
        result.markers = float_vector<3>(main, header_size);
        result.camera_markers = float_vector<6>(main, header_size + 8);
        result.transform_markers = float_vector<12>(main, header_size + 0x10);
        result.camera_transform_markers = float_vector<12>(main, header_size + 0x18);
        std::size_t count = 0;
        const auto numbers = main.vector(header_size + 0x20, 4, count);
        result.numbers.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            result.numbers.push_back(finite_float(checked(main.reader.u32_at(numbers + i * 4))));
        main.vector(header_size + 0x28, 4, count);
        result.strings.reserve(count);
        for (std::size_t i = 0; i < count; ++i) result.strings.push_back(shared.text());
        result.positions = float_vector<3>(main, header_size + 0x30);
        const auto conditions = main.vector(header_size + 0x38, 0x34, count);
        result.conditions.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto at = conditions + i * 0x34;
            auto& condition = result.conditions.emplace_back();
            condition.ranges = floats<2>(main.reader, at);
            condition.flags = checked(main.reader.u32_at(at + 0x28));
            condition.field_20 = static_cast<std::uint8_t>(checked(main.reader.u32_at(at + 0x20)));
            std::size_t instances = 0;
            const auto instance_start = main.vector(at + 8, 0x68, instances);
            condition.instances.reserve(instances);
            for (std::size_t j = 0; j < instances; ++j)
                condition.instances.push_back(read_instance(main, result, instance_start + j * 0x68));
            condition.tests = read_tests(main, at + 0x10);
            condition.script = main.text();
            condition.tag = main.text();
            condition.field_2c = main.text();
            condition.field_30 = main.text();
            if (condition.script.empty()) return Error::ValidationFailed;
        }
        if (end - main.position >= 16 || size - shared.position >= 16) return Error::BadSize;
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format
