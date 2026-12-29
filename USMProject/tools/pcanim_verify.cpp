// Read-only corpus control over explicitly selected vector-boundary TL8 rows.
// --manifest emits metadata only, for comparison with an independent walker.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

#include "core/file_system.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"

namespace {

void manifest(const std::string& pack, std::size_t row,
              const openusm::format::PcanimBank& bank) {
    const std::string prefix = pack + '\t' + std::to_string(row) + '\t';
    std::cout << "B\t" << prefix << bank.payload_size << '\t' << bank.header_words[1]
              << '\t' << bank.header_words[12] << '\t' << bank.header_words[13]
              << '\t' << bank.skeletons.size() << '\t' << bank.clips.size()
              << '\t' << bank.name.hash << '\t' << bank.name.text() << '\n';
    for (std::size_t i = 0; i < bank.skeletons.size(); ++i) {
        const auto& name = bank.skeletons[i];
        std::cout << "S\t" << prefix << i << '\t' << name.hash << '\t' << name.text() << '\n';
    }
    for (std::size_t i = 0; i < bank.clips.size(); ++i) {
        const auto& clip = bank.clips[i];
        std::cout << "C\t" << prefix << i << '\t' << clip.range.offset << '\t'
                  << clip.range.size << '\t' << clip.next_relative << '\t'
                  << clip.name.hash << '\t' << clip.name.text() << '\t'
                  << clip.skeleton_index << '\t' << clip.version << '\t'
                  << clip.header_words[14] << '\n';
        if (clip.form != openusm::format::PcanimClipForm::kCharacter) continue;
        for (std::size_t d = 0; d < clip.directories.size(); ++d) {
            const auto& directory = clip.directories[d];
            std::cout << "D\t" << prefix << i << '\t' << d << '\t'
                      << directory.relative_offset << '\t' << directory.table.size
                      << '\t' << directory.components.size() << '\n';
            for (std::size_t j = 0; j < directory.components.size(); ++j) {
                const auto& component = directory.components[j];
                std::cout << "P\t" << prefix << i << '\t' << d << '\t' << j
                          << '\t' << component.address_rank << '\t'
                          << component.relative_offset << '\t'
                          << component.bounds.offset << '\t' << component.bounds.size << '\n';
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string root;
    bool emit_manifest = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--pc-root" && i + 1 < argc && root.empty()) root = argv[++i];
        else if (argument == "--manifest" && !emit_manifest) emit_manifest = true;
        else {
            std::fprintf(stderr, "usage: pcanim_verify --pc-root ROOT [--manifest]\n");
            return 2;
        }
    }
    if (root.empty()) {
        std::fprintf(stderr, "usage: pcanim_verify --pc-root ROOT [--manifest]\n");
        return 2;
    }
    const auto paths = openusm::fs::list_files_recursive(root);
    if (!paths) {
        std::fprintf(stderr, "Cannot enumerate input: %s\n", openusm::to_string(paths.error()));
        return 1;
    }
    std::size_t packs = 0, parsed_packs = 0, rows = 0, banks = 0, clips = 0;
    std::size_t directories = 0, components = 0, errors = 0;
    std::size_t character = 0, generic = 0, pedestrian = 0;
    for (const auto& path : *paths) {
        if (openusm::fs::extension_of(path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(path);
        if (!image) {
            ++errors;
            std::fprintf(stderr, "%s: %s\n", path.c_str(), openusm::to_string(image.error()));
            continue;
        }
        const auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) {
            ++errors;
            std::fprintf(stderr, "%s: directory %s\n", path.c_str(), openusm::to_string(directory.error()));
            continue;
        }
        ++parsed_packs;
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 8) continue;
            ++rows;
            if (row.payload_size == 0 || row.payload_offset > image->size() ||
                row.payload_size > image->size() - static_cast<std::size_t>(row.payload_offset)) {
                ++errors;
                std::fprintf(stderr, "%s: unreadable TL8 row %zu\n", path.c_str(), row.vector_index);
                continue;
            }
            const auto bank = openusm::format::parse_pcanim(
                image->data() + static_cast<std::size_t>(row.payload_offset), row.payload_size);
            if (!bank) {
                ++errors;
                std::fprintf(stderr, "%s: TL8 row %zu: %s\n", path.c_str(), row.vector_index,
                             openusm::to_string(bank.error()));
                continue;
            }
            ++banks;
            clips += bank->clips.size();
            for (const auto& clip : bank->clips) {
                if (clip.form == openusm::format::PcanimClipForm::kCharacter) {
                    ++character;
                    directories += 2;
                    for (const auto& d : clip.directories) components += d.components.size();
                } else if (clip.form == openusm::format::PcanimClipForm::kGeneric) ++generic;
                else ++pedestrian;
            }
            if (emit_manifest) manifest(std::filesystem::path(path).filename().string(), row.vector_index, *bank);
        }
    }
    // Controls are always printed, including failures and empty inputs.
    auto* report = emit_manifest ? stderr : stdout;
    std::fprintf(report, "PCANIM vector corpus: packs=%zu parsed_packs=%zu tl8_rows=%zu banks=%zu "
                 "clips=%zu directories=%zu components=%zu character=%zu generic=%zu pedestrian=%zu errors=%zu\n",
                 packs, parsed_packs, rows, banks, clips, directories, components,
                 character, generic, pedestrian, errors);
    if (packs == 0 || banks == 0) {
        std::fprintf(stderr, "VACUOUS: a nonempty pack walk and parsed bank control are required\n");
        return 3;
    }
    if (!std::cout) return 1;
    return errors == 0 ? 0 : 1;
}
