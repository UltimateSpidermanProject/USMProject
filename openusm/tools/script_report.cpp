// script_report: lists what a retail mission script does.
//
//   script_report PACK_DIR MISSION_PACK SCRIPT_NAME [--dictionary FILE] [--slf-names FILE]
//
// PACK_DIR holds the retail PC packs. The script library function table
// (all_slc_functions_mac, SLF_LIST, in CITY_ARENA.PCPACK) gives the 32-bit
// word of every library function per class; a library call operand (LFR) is
// a (class, function) pair into that table (SOURCE_CODE: vm_executable
// link_un_mash, slc_manager::un_mash_all_funcs). The optional retail
// string_hash_dictionary.txt names script functions and library words.
//
// For every script function the tool prints, in bytecode order, the script
// functions it calls (BSR), the library functions it calls (BSL) and the
// string and number literals it pushes. Nothing is executed and nothing is written.

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"

namespace {

[[noreturn]] void fail(const std::string& message) {
    std::fprintf(stderr, "script_report: %s\n", message.c_str());
    std::exit(1);
}

struct Pack {
    std::vector<std::uint8_t> bytes;
    openusm::format::PcPackDirectory directory;
};

Pack read_pack(const std::filesystem::path& path) {
    auto bytes = openusm::fs::read_file(path.string());
    if (!bytes) fail("cannot read " + path.string());
    auto directory = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) fail("not a PCPACK: " + path.string());
    return {std::move(*bytes), std::move(*directory)};
}

std::optional<openusm::format::PcPackPayloadView> generic(const Pack& pack, std::uint32_t hash,
                                                          std::optional<std::uint32_t> type) {
    for (const auto& row : pack.directory.generic_entries) {
        if (row.name_hash != hash || !row.payload_size || (type && row.key_type != *type)) continue;
        if (auto view = openusm::format::pcpack_payload_view(pack.bytes.data(), pack.bytes.size(), row)) return *view;
    }
    return std::nullopt;
}

std::uint32_t read_u32(const std::uint8_t* data) {
    std::uint32_t value = 0;
    std::memcpy(&value, data, 4);
    return value;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: script_report PACK_DIR MISSION_PACK SCRIPT_NAME [--dictionary FILE] [--slf-names FILE]\n");
        return 2;
    }
    const std::filesystem::path root = argv[1];
    if (std::string(argv[2]) == "--script-text") {
        // script_report PACK_DIR --script-text LANGUAGE: id<TAB>text for the
        // script section of globaltext_<LANGUAGE>_PS2 (type 48), the table the
        // script text calls index (load_s01_tutorial verifies ids 41/42).
        const std::string language = argv[3];
        const auto locale = read_pack(root / ("GLOBALTEXT_" + language + ".PCPACK"));
        const auto table = generic(locale, openusm::retail_hash("globaltext_" + language + "_PS2"), 48u);
        if (!table) fail("text table not found");
        const auto* data = table->data;
        const auto size = table->size;
        if (size < 16) fail("truncated text table");
        const auto offsets = read_u32(data), count = read_u32(data + 4), base = read_u32(data + 8),
                   script_count = read_u32(data + 12);
        if (script_count > count || offsets > base || base >= size || count > (base - offsets) / 4)
            fail("invalid text table");
        for (std::uint32_t id = 0; id < script_count; ++id) {
            const auto index = count - script_count + id;
            const auto offset = read_u32(data + offsets + 4 * std::size_t{index});
            if (!offset || offset >= size - base) continue;
            const auto* text = reinterpret_cast<const char*>(data + base + offset);
            const auto* end = static_cast<const char*>(std::memchr(text, 0, size - base - offset));
            if (!end) continue;
            std::string value(text, end);
            for (auto& c : value) if (c == '\n' || c == '\t') c = ' ';
            std::printf("%u\t%s\n", id, value.c_str());
        }
        return 0;
    }
    std::filesystem::path dictionary_path = root / "string_hash_dictionary.txt";
    std::filesystem::path slf_names_path;
    for (int i = 4; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--dictionary") dictionary_path = argv[++i];
        else if (std::string(argv[i]) == "--slf-names") slf_names_path = argv[++i];
    }
    // class<TAB>slot<TAB>signature, produced by analysis/slf_names.py.
    std::map<std::pair<unsigned, unsigned>, std::string> library_names;
    if (!slf_names_path.empty()) {
        std::ifstream in(slf_names_path);
        unsigned c = 0, f = 0;
        std::string signature;
        while (in >> c >> f >> signature) library_names[{c, f}] = signature;
        if (library_names.empty()) fail("no names in " + slf_names_path.string());
    }

    std::map<std::uint32_t, std::string> names;
    if (std::ifstream dictionary(dictionary_path); dictionary) {
        std::string line;
        while (std::getline(dictionary, line)) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            try {
                names.emplace(static_cast<std::uint32_t>(std::stoul(line.substr(0, tab), nullptr, 0)), line.substr(tab + 1));
            } catch (...) {
            }
        }
    }
    const auto name_of = [&](std::uint32_t hash) {
        const auto found = names.find(hash);
        if (found != names.end()) return found->second;
        char text[16];
        std::snprintf(text, sizeof(text), "0x%08X", hash);
        return std::string(text);
    };

    // Library function table: class count, then per class a count and words.
    const auto arena = read_pack(root / "CITY_ARENA.PCPACK");
    const auto table = generic(arena, openusm::retail_hash("all_slc_functions_mac"), std::nullopt);
    if (!table) fail("all_slc_functions_mac not found in CITY_ARENA.PCPACK");
    std::vector<std::vector<std::uint32_t>> library;
    {
        const auto* data = table->data;
        const auto size = table->size;
        if (size < 4) fail("truncated SLF list");
        const auto classes = read_u32(data);
        std::size_t cursor = 4;
        for (std::uint32_t c = 0; c < classes; ++c) {
            if (cursor + 4 > size) fail("truncated SLF list class");
            const auto count = read_u32(data + cursor);
            cursor += 4;
            if (count > (size - cursor) / 4) fail("SLF list class exceeds payload");
            std::vector<std::uint32_t> words(count);
            for (std::uint32_t f = 0; f < count; ++f) words[f] = read_u32(data + cursor + 4 * f);
            cursor += 4 * std::size_t{count};
            library.push_back(std::move(words));
        }
        std::printf("SLF_LIST classes=%zu bytes=%zu used=%zu counts=", library.size(), size, cursor);
        for (const auto& words : library) std::printf("%zu,", words.size());
        std::printf("\n");
    }

    const auto mission = read_pack(root / (std::string(argv[2]) + ".PCPACK"));
    const auto bytes = generic(mission, openusm::retail_hash(argv[3]), 15u);
    if (!bytes) fail(std::string("script ") + argv[3] + " not found in " + argv[2]);
    const auto script = openusm::format::parse_pc_script(bytes->data, bytes->size);
    if (!script) fail("script does not parse");
    std::printf("SCRIPT name=%s functions=%zu strings=%zu words=%zu\n", argv[3], script->functions.size(),
                script->strings.size(), script->code.size());

    constexpr std::uint8_t kBsl = 4, kBsr = 5, kPsh = 29;
    constexpr std::uint8_t kArgNum = 1, kArgStr = 3, kArgLfr = 10;
    std::size_t total_library = 0, unresolved = 0;
    for (const auto& function : script->functions) {
        const auto decoded = openusm::format::decode_pc_script_function(*script, function);
        std::printf("FUNC %s owner=%s words=%zu\n", name_of(function.full_name).c_str(),
                    name_of(function.owner).c_str(), function.word_count);
        if (!decoded) {
            std::printf("  ! undecodable\n");
            continue;
        }
        std::vector<std::string> pending;
        for (const auto& instruction : *decoded) {
            if (instruction.opcode == kPsh && instruction.argument_type == kArgNum) {
                // SOURCE_CODE: vm_thread reads the first operand word as the high half.
                const auto bits = (std::uint32_t{instruction.arguments[0]} << 16) | instruction.arguments[1];
                float value = 0;
                std::memcpy(&value, &bits, sizeof(value));
                char text[32];
                std::snprintf(text, sizeof(text), "%g", static_cast<double>(value));
                pending.push_back(text);
                continue;
            }
            if (instruction.opcode == kPsh && instruction.argument_type == kArgStr) {
                const auto index = instruction.arguments[0];
                pending.push_back(index < script->strings.size() ? "\"" + script->strings[index] + "\"" : "\"?\"");
                continue;
            }
            if (instruction.opcode == kBsl && instruction.argument_type == kArgLfr) {
                ++total_library;
                const auto c = instruction.arguments[0], f = instruction.arguments[1];
                std::string target;
                if (const auto named = library_names.find({c, f}); named != library_names.end()) target = named->second;
                else if (c < library.size() && f < library[c].size()) target = name_of(library[c][f]);
                else {
                    target = "?";
                    ++unresolved;
                }
                std::ostringstream args;
                for (const auto& text : pending) args << ' ' << text;
                std::printf("  @%04zx lib c%u f%u %s%s\n", instruction.word, c, f, target.c_str(), args.str().c_str());
                pending.clear();
                continue;
            }
            if (instruction.opcode == kBsr) {
                const auto target = openusm::format::resolve_pc_script_function(*script, instruction);
                std::printf("  @%04zx call %s\n", instruction.word,
                            target ? name_of(script->functions[*target].full_name).c_str() : "?");
                pending.clear();
            }
        }
    }
    std::printf("SUMMARY library_calls=%zu unresolved=%zu\n", total_library, unresolved);
    return 0;
}
