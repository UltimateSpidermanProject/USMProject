#include "format/pc_script.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <new>
#include <utility>

#include "core/byte_reader.h"
#include "format/generic_mash_header.h"

namespace openusm::format {
namespace {

template<class T>
T take(Result<T> result) {
    if (!result) throw result.error();
    return std::move(*result);
}

void require(bool condition, Error error = Error::ValidationFailed) {
    if (!condition) throw error;
}

void align(ByteReader& cursor, std::size_t boundary) {
    take(cursor.bytes((boundary-cursor.offset()%boundary)%boundary));
}

void skip_table(ByteReader& cursor, std::size_t count, std::size_t width) {
    require(count <= cursor.remaining()/width,Error::TruncatedInput);
    take(cursor.bytes(count*width));
}

}  // namespace

Result<PcScriptExecutable> parse_pc_script(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto container = take(mash::parse_generic_mash_header(data,size,0));
        require(static_cast<std::size_t>(container.field_8) == size,Error::BadSize);
        ByteReader cursor(data,size);
        take(cursor.bytes(mash::kGenericMashHeaderSize));
        // SOURCE_CODE: script_executable::un_mash lays out code, objects,
        // name indices, permanent strings and link records in that order.
        const auto* image = take(cursor.bytes(0x5c));
        const ByteReader header(image,0x5c);
        const auto* name_end = static_cast<const std::uint8_t*>(std::memchr(image,0,32));
        require(name_end && name_end != image);
        PcScriptExecutable script;
        script.name.assign(reinterpret_cast<const char*>(image),reinterpret_cast<const char*>(name_end));
        const auto code_bytes = take(header.u32_at(0x24));
        const auto objects = take(header.u32_at(0x30));
        const auto strings = take(header.u32_at(0x3c));
        const auto links = take(header.u32_at(0x58));
        require(code_bytes && !(code_bytes & 1u) && objects,Error::BadSize);
        require(code_bytes <= cursor.remaining(),Error::TruncatedInput);
        script.code.reserve(code_bytes/2);
        for (std::size_t i = 0; i < code_bytes/2; ++i) script.code.push_back(take(cursor.u16()));
        const auto read_function = [&](std::uint32_t owner) {
            const ByteReader function(take(cursor.bytes(0x24)),0x24);
            const auto first_byte = take(function.u32_at(0x10));
            const auto count = take(function.u32_at(0x14));
            const auto flags = take(function.u32_at(0x1c));
            // SOURCE_CODE: vm_executable::un_mash converts a byte offset to
            // a word pointer. vm_executable::link_un_mash counts words.
            require((flags & 4u) && !(first_byte & 1u));
            const std::size_t first = first_byte/2;
            require(first <= script.code.size() && count <= script.code.size()-first,Error::OffsetOutOfRange);
            script.functions.push_back({owner,take(function.u32_at(4)),take(function.u32_at(8)),
                                        take(function.u32_at(0x0c)),flags,first,count});
        };
        align(cursor,4);
        require(objects <= cursor.remaining()/0x38,Error::TruncatedInput);
        skip_table(cursor,objects,4);
        script.objects.reserve(objects);
        std::vector<PcScriptExecutable::ObjectFunctions> object_functions;
        object_functions.reserve(objects);
        for (std::size_t i = 0; i < objects; ++i) {
            align(cursor,8);
            const ByteReader object(take(cursor.bytes(0x34)),0x34);
            const auto owner = take(object.u32_at(0));
            const auto functions = take(object.u32_at(0x24));
            script.objects.push_back(owner);
            require(take(object.u32_at(0x18)) & 1u);
            align(cursor,4);
            take(cursor.bytes(take(object.u32_at(0x10))));
            align(cursor,4);
            require(functions <= cursor.remaining()/(4+0x24),Error::TruncatedInput);
            skip_table(cursor,functions,4);
            object_functions.push_back({script.functions.size(),functions});
            for (std::size_t j = 0; j < functions; ++j) read_function(owner);
        }
        align(cursor,4);
        std::vector<bool> seen(objects);
        std::vector<std::uint32_t> sorted_owners;
        sorted_owners.reserve(objects);
        script.functions_by_object_name.reserve(objects);
        for (std::size_t i = 0; i < objects; ++i) {
            const auto index = take(cursor.u32());
            require(index < objects && !seen[index],Error::OffsetOutOfRange);
            seen[index] = true;
            sorted_owners.push_back(script.objects[index]);
            script.functions_by_object_name.push_back(object_functions[index]);
        }
        align(cursor,4);
        require(strings <= cursor.remaining()/8,Error::TruncatedInput);
        skip_table(cursor,strings,4);
        script.strings.reserve(strings);
        for (std::size_t i = 0; i < strings; ++i) {
            align(cursor,4);
            const auto length = take(cursor.u32());
            const auto* value = take(cursor.bytes(length));
            require(length && value[length-1] == 0);
            script.strings.emplace_back(reinterpret_cast<const char*>(value),length-1);
        }
        align(cursor,4);
        require(links <= cursor.remaining()/28,Error::TruncatedInput);
        std::vector<std::uint32_t> extra_functions;
        script.link_records = links;
        for (std::size_t i = 0; i < links; ++i) {
            const ByteReader link(take(cursor.bytes(28)),28);
            const auto owner = take(link.u32_at(24));
            require(owner < objects,Error::OffsetOutOfRange);
            if (take(link.u32_at(16)) == 0xffffffffu) extra_functions.push_back(sorted_owners[owner]);
        }
        for (const auto owner : extra_functions) read_function(owner);
        align(cursor,16);
        require(cursor.at_end(),Error::BadSize);
        return script;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::size_t> resolve_pc_script_function(
    const PcScriptExecutable& script, const PcScriptInstruction& instruction) noexcept {
    // vm_executable::link_un_mash resolves SFR with find_object(name index)
    // then get_func(slot). Extra definitions from the link table aren't in
    // the object's function-pointer array.
    if (instruction.argument_type != 9) return Error::ValidationFailed;
    const auto object = instruction.arguments[0];
    const auto slot = instruction.arguments[1];
    if (object >= script.functions_by_object_name.size()) return Error::OffsetOutOfRange;
    const auto& functions = script.functions_by_object_name[object];
    if (functions.first >= script.functions.size() ||
        slot >= functions.count || slot >= script.functions.size()-functions.first)
        return Error::OffsetOutOfRange;
    return functions.first+slot;
}

Result<std::vector<PcScriptInstruction>> decode_pc_script_function(
    const PcScriptExecutable& script, const PcScriptFunction& function) noexcept {
    try {
        require(function.first_word <= script.code.size() &&
                function.word_count <= script.code.size()-function.first_word,Error::OffsetOutOfRange);
        const auto end = function.first_word+function.word_count;
        auto cursor = function.first_word;
        const auto word = [&] {
            require(cursor < end,Error::TruncatedInput);
            return script.code[cursor++];
        };
        // SOURCE_CODE: vm_executable::link_un_mash consumes the optional
        // data size and these operand widths before it resolves references.
        constexpr std::array<int,18> widths{{0,2,2,2,1,1,1,1,2,2,2,2,-1,-1,-1,2,2,2}};
        std::vector<PcScriptInstruction> instructions;
        while (cursor < end) {
            PcScriptInstruction instruction;
            instruction.word = cursor;
            const auto encoded = word();
            instruction.opcode = static_cast<std::uint8_t>(encoded >> 8);
            instruction.argument_type = static_cast<std::uint8_t>(encoded & 0x7fu);
            const auto type = instruction.argument_type;
            require(type < widths.size() && widths[type] >= 0,Error::UnknownClassId);
            if (encoded & 0x80u) instruction.data_bytes = word();
            for (std::size_t i = 0; i < static_cast<std::size_t>(widths[type]); ++i)
                instruction.arguments[i] = word();
            instructions.push_back(instruction);
        }
        return instructions;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<PcScriptInstance>> parse_pc_script_instances(const std::uint8_t* data,
    std::size_t size) noexcept {
    try {
        const auto header = take(mash::parse_generic_mash_header(data,size,0));
        const ByteReader image(data,static_cast<std::size_t>(header.field_8));
        require(!header.is_flagged(mash::kFlagInUse | mash::kFlagClassed));
        const auto instances = take(image.u32_at(0x14));
        const auto arguments = take(image.u32_at(0x1c));
        const auto bytes = take(image.u32_at(0x24));
        require(instances >> 16 == 0x100 && arguments >> 16 == 0x100);
        // PC 0x599780 reads the 12-byte instance and 8-byte argument vectors,
        // followed by the initializers consumed by 0x58FE10 and 0x5A3790.
        constexpr std::size_t rows = 0x28;
        const std::size_t count = instances & 0xffffu, arg_count = arguments & 0xffffu;
        const std::size_t arg_rows = rows + count*12;
        const std::size_t blob_start = arg_rows + arg_count*8;
        ByteReader values(data,image.size());
        values.seek(blob_start);
        std::vector<PcScriptInstance> result(count);
        std::vector<std::uint32_t> names;
        names.reserve(count);
        const auto float_at = [](std::uint32_t bits) {
            float value;
            std::memcpy(&value,&bits,sizeof(value));
            require(std::isfinite(value));
            return value;
        };
        std::size_t next_arg = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto row = rows + i*12;
            names.push_back(take(image.u32_at(row)));
            const auto link = take(image.u32_at(row+8));
            auto& instance = result[i];
            const auto parent = static_cast<std::uint8_t>(link >> 16);
            if (parent != 0xffu) {
                require(parent < count && parent != i);
                result[parent].children.push_back({static_cast<std::uint16_t>(link),i});
            }
            const auto n = link >> 24;
            require(n <= arg_count-next_arg);
            for (std::size_t j = 0; j < n; ++j,++next_arg) {
                const auto key = take(image.u32_at(arg_rows+next_arg*8));
                const auto type = (key >> 16) & 0xffu;
                if (type == 0) {
                    align(values,4);
                    take(values.u32());
                } else if (type == 3) {
                    align(values,4);
                    PcScriptInstance::Vector vector{static_cast<std::uint16_t>(key),{}};
                    for (auto& component : vector.value) component = float_at(take(values.u32()));
                    // 0x8003 applies the mission transform at runtime.
                    if (!(key & 0x80000000u)) instance.vectors.push_back(vector);
                } else if (type == 4) {
                    align(values,4);
                    // PC 0x5A3790 copies an absolute pose or composes it
                    // with the mission transform for initializer 0x8004.
                    PcScriptInstance::Pose pose{static_cast<std::uint16_t>(key),{},0,
                                                (key & 0x80000000u) != 0};
                    for (auto& component : pose.position) component = float_at(take(values.u32()));
                    pose.yaw = float_at(take(values.u32()));
                    instance.poses.push_back(pose);
                }
            }
        }
        require(next_arg == arg_count);
        align(values,4);
        const auto* strings = take(values.bytes(bytes));
        for (std::size_t i = 0; i < count; ++i) {
            const auto offset = names[i];
            require(offset < bytes);
            const auto* end = static_cast<const std::uint8_t*>(std::memchr(strings+offset,0,bytes-offset));
            require(end && end != strings+offset);
            result[i].name.assign(reinterpret_cast<const char*>(strings+offset),
                                  static_cast<std::size_t>(end-(strings+offset)));
        }
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<float> run_pc_script_numeric(const PcScriptExecutable& script,
    const PcScriptFunction& function, float argument) noexcept {
    const auto decoded = decode_pc_script_function(script, function);
    if (!decoded) return decoded.error();
    const auto& code = *decoded;
    if (code.empty() || !std::isfinite(argument)) return Error::ValidationFailed;
    // CHUCK addresses stack slots relative to SP in bytes. The return
    // sequence may read a slot after SPA has moved SP below it.
    std::array<std::optional<float>, 64> stack{};
    stack.front() = argument;
    int sp = 1;
    std::size_t pc = 0;
    constexpr auto capacity = static_cast<int>(std::tuple_size<decltype(stack)>::value);
    constexpr std::size_t instruction_budget = 16384;
    const auto signed_operand = [](std::uint16_t bits) {
        return static_cast<int>(bits) - (bits & 0x8000u ? 65536 : 0);
    };
    for (std::size_t executed = 0; executed < instruction_budget; ++executed) {
        if (pc >= code.size()) return Error::OffsetOutOfRange;
        const auto& op = code[pc++];
        const auto type = op.argument_type;
        const auto offset = signed_operand(op.arguments[0]);
        if (op.data_bytes != 4) return Error::ValidationFailed;
        switch (op.opcode) {
        case 2: // BF
        case 3: { // BRA
            if (type != 5 || offset % 2 != 0 || pc >= code.size()) return Error::ValidationFailed;
            if (op.opcode == 2) {
                if (!sp || !stack[static_cast<std::size_t>(sp-1)]) return Error::ValidationFailed;
                if (*stack[static_cast<std::size_t>(--sp)] != 0) break;
            }
            const auto target = static_cast<std::int64_t>(code[pc].word) + offset / 2;
            if (target < 0) return Error::OffsetOutOfRange;
            const auto word = static_cast<std::size_t>(target);
            const auto branch = std::lower_bound(code.begin(), code.end(), word,
                [](const auto& instruction, std::size_t value) { return instruction.word < value; });
            if (branch == code.end() || branch->word != word) return Error::OffsetOutOfRange;
            pc = static_cast<std::size_t>(branch - code.begin());
            break;
        }
        case 11: { // EQ
            if (type != 0 || sp < 2) return Error::ValidationFailed;
            const auto rhs = stack[static_cast<std::size_t>(--sp)];
            auto& lhs = stack[static_cast<std::size_t>(sp-1)];
            if (!rhs || !lhs) return Error::ValidationFailed;
            lhs = *lhs == *rhs ? 1.0f : 0.0f;
            break;
        }
        case 28: // POP SPR
        case 29: { // PSH NUM or SPR
            if (op.opcode == 29 && type == 1) {
                if (sp >= capacity) return Error::BadSize;
                const auto bits = (static_cast<std::uint32_t>(op.arguments[0]) << 16) | op.arguments[1];
                float value;
                std::memcpy(&value, &bits, sizeof(bits));
                if (!std::isfinite(value)) return Error::ValidationFailed;
                stack[static_cast<std::size_t>(sp++)] = value;
                break;
            }
            if (type != 6 || offset % 4 != 0) return Error::ValidationFailed;
            const auto slot = sp + offset / 4;
            if (slot < 0 || slot >= capacity) return Error::OffsetOutOfRange;
            auto& value = stack[static_cast<std::size_t>(slot)];
            if (op.opcode == 28) {
                if (!sp || !stack[static_cast<std::size_t>(sp-1)]) return Error::ValidationFailed;
                value = stack[static_cast<std::size_t>(--sp)];
            } else {
                if (sp >= capacity || !value) return Error::ValidationFailed;
                stack[static_cast<std::size_t>(sp++)] = value;
            }
            break;
        }
        case 30: // RET
            if ((type != 0 && type != 4) || sp != 1 || !stack.front()) return Error::ValidationFailed;
            return *stack.front();
        case 33: // SPA
            if (type != 4 || offset % 4 != 0) return Error::ValidationFailed;
            sp += offset / 4;
            if (sp < 0 || sp > capacity) return Error::OffsetOutOfRange;
            break;
        default: return Error::UnknownClassId;
        }
    }
    return Error::ValidationFailed;
}

}  // namespace openusm::format
