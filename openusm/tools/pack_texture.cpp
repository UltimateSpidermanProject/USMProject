// Shared retail/USMProject texture tool. Same-size edits and explicitly experimental
// append/redirect relocation; no executable patching. Outputs stay in OS temp.
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include "asset_tool_io.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_texture_patch.h"
#include "format/dds_image.h"
#include "format/amalgapak.h"
#include "resource/directory_texture.h"

namespace {
using namespace openusm::asset_tool;

struct Options {
    std::string command;
    fs::path pack, out, dds, modified, dictionary, source_pack;
    std::optional<std::size_t> row;
    bool fit_hero_slot = false;
};

std::string quote(const std::string& s) {
    std::string result = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (const char c : s) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') { result += '\\'; result += c; }
        else if (byte < 32) {
            result += "\\u00"; result += hex[byte >> 4]; result += hex[byte & 15];
        } else result += c;
    }
    return result + '"';
}

std::string hex_hash(std::uint32_t value) {
    char text[11];
    std::snprintf(text, sizeof(text), "0x%08x", static_cast<unsigned>(value));
    return text;
}

Options options(int argc, char** argv) {
    if (argc < 3) fail("usage: pack_texture list|extract|preview|diagnostic|replace|verify|relocate|verify-relocated|resize-index INPUT "
                      "[--row N] [--out PATH] [--dds DDS] [--modified PACK] [--source-pack PACK] [--dictionary TXT] [--fit-hero-slot]");
    Options o;
    o.command = argv[1]; o.pack = fs::u8path(argv[2]);
    for (int i = 3; i < argc;) {
        if (std::strcmp(argv[i], "--fit-hero-slot") == 0) {
            if (o.command != "resize-index" || o.fit_hero_slot) fail("unexpected --fit-hero-slot");
            o.fit_hero_slot = true;
            ++i;
            continue;
        }
        if (i + 1 == argc) fail("missing option value");
        const std::string key = argv[i], value = argv[i + 1];
        if (key == "--row" && !o.row) {
            if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) fail("row must be an unsigned decimal ordinal");
            const auto n = std::stoull(value);
            if (n > std::numeric_limits<std::size_t>::max()) fail("row is too large");
            o.row = static_cast<std::size_t>(n);
        } else if (key == "--out" && o.out.empty()) o.out = fs::u8path(value);
        else if (key == "--dds" && o.dds.empty()) o.dds = fs::u8path(value);
        else if (key == "--modified" && o.modified.empty()) o.modified = fs::u8path(value);
        else if (key == "--dictionary" && o.dictionary.empty()) o.dictionary = fs::u8path(value);
        else if (key == "--source-pack" && o.source_pack.empty()) o.source_pack = fs::u8path(value);
        else fail("unknown or repeated option: " + key);
        i += 2;
    }
    const bool inventory = o.command == "list" || o.command == "extract";
    const bool diagnostic = o.command == "diagnostic";
    const bool preview = o.command == "preview";
    const bool replace = o.command == "replace" || o.command == "relocate";
    const bool verify = o.command == "verify" || o.command == "verify-relocated";
    if (o.command == "resize-index") {
        if (o.source_pack.empty() || o.modified.empty() || o.out.empty() || !o.row ||
            !o.dds.empty() || !o.dictionary.empty()) fail("resize-index requires --source-pack, --modified, --row and --out only");
        return o;
    }
    if (!inventory && !diagnostic && !preview && !replace && !verify) fail("unknown command");
    if ((!inventory && !o.row) || ((o.command == "extract" || diagnostic || preview || replace) && o.out.empty()) ||
        (replace && o.dds.empty()) || (verify && o.modified.empty())) fail("missing required option");
    if ((!replace && !o.dds.empty()) || (!verify && !o.modified.empty()) ||
        ((o.command == "list" || verify) && !o.out.empty()) ||
        (!inventory && !o.dictionary.empty()) || !o.source_pack.empty()) fail("option does not apply to this command");
    return o;
}

std::string texture_file(const openusm::format::TlDirectoryEntry& row) {
    return "texture_" + std::to_string(row.vector_index) + "_" + hex_hash(row.name_hash) + ".dds";
}

std::string inventory(const Options& o, const Bytes& pack,
                      const openusm::format::PcPackDirectory& directory,
                      const openusm::resource::TextureDictionary* dictionary,
                      const fs::path& extract_to) {
    std::string json = "{\n  \"schema\": \"openusm.pcpack-textures.v1\",\n  \"pack\": " +
        quote(fs::absolute(o.pack).u8string()) + ",\n  \"pack_bytes\": " + std::to_string(pack.size()) +
        ",\n  \"identity\": \"pack + tl_type + vector_index; hash alone is not unique\",\n  \"textures\": [";
    std::size_t count = 0, valid = 0, editable = 0;
    for (const auto& row : directory.tl_entries) {
        if (row.tl_type != 1 || (o.row && row.vector_index != *o.row)) continue;
        // parse_dds is a metadata reader with a caller-controlled mip loop.
        // Bound the declaration before inventorying untrusted editor inputs.
        const auto offset = static_cast<std::size_t>(row.payload_offset);
        const bool bounded = row.payload_size >= 128 && offset <= pack.size() &&
            row.payload_size <= pack.size() - offset &&
            (std::uint32_t{pack[offset + 28]} | (std::uint32_t{pack[offset + 29]} << 8) |
             (std::uint32_t{pack[offset + 30]} << 16) | (std::uint32_t{pack[offset + 31]} << 24)) <= 33;
        const auto texture = bounded ? openusm::resource::parse_directory_texture(pack.data(), pack.size(), row, dictionary)
            : openusm::Result<openusm::resource::DirectoryTextureView>(openusm::Error::BadSize);
        std::string reason;
        const auto patch = openusm::format::inspect_pcpack_texture_patch(pack.data(), pack.size(), row.vector_index, &reason);
        if (count++ != 0) json += ',';
        json += "\n    {\"vector_index\": " + std::to_string(row.vector_index) +
            ", \"tl_type\": 1, \"name_hash\": " + quote(hex_hash(row.name_hash)) +
            ", \"record_offset\": " + std::to_string(row.record_offset) +
            ", \"payload_offset\": " + std::to_string(row.payload_offset) +
            ", \"payload_bytes\": " + std::to_string(row.payload_size);
        if (texture) {
            ++valid;
            const auto& dds = texture->dds;
            json += ", \"name\": " + (texture->named() ? quote(texture->name) : "null") +
                ", \"width\": " + std::to_string(dds.header.dwWidth) +
                ", \"height\": " + std::to_string(dds.header.dwHeight) +
                ", \"mip_levels\": " + std::to_string(dds.header.mip_levels()) +
                ", \"format\": " + quote(openusm::format::dds_block_format_name(dds.header.block_format())) +
                ", \"file\": " + quote(texture_file(row));
            if (!extract_to.empty()) write_new(extract_to / texture_file(row), texture->payload.data, texture->payload.size);
        } else {
            json += ", \"dds_error\": " + quote(openusm::to_string(texture.error()));
            if (!extract_to.empty() && o.row) fail("selected row is not an extractable DDS: " + std::to_string(row.vector_index));
        }
        editable += static_cast<std::size_t>(static_cast<bool>(patch));
        json += ", \"replaceable_v1\": " + std::string(patch ? "true" : "false") +
            ", \"generic_texture_aliases\": " + (patch ? std::to_string(patch->generic_texture_aliases) : "null") +
            ", \"replacement_reason\": " + (patch ? "null" : quote(reason)) + '}';
    }
    if (o.row && count == 0) fail("selected texture row does not exist");
    json += "\n  ],\n  \"texture_rows\": " + std::to_string(count) +
        ",\n  \"dds_parsed\": " + std::to_string(valid) +
        ",\n  \"replaceable_v1\": " + std::to_string(editable) + "\n}\n";
    return json;
}

std::uint32_t decode_mips(const Bytes& pack, std::size_t row) {
    const auto patch = openusm::format::inspect_pcpack_texture_patch(pack.data(), pack.size(), row);
    if (!patch) fail("cannot inspect patched DDS for USMProject decoding");
    for (std::uint32_t mip = 0; mip < patch->dds.header.mip_levels(); ++mip) {
        const auto decoded = openusm::format::decode_dds_image(pack.data() + patch->payload_offset,
            patch->payload_size, mip);
        if (!decoded) fail("USMProject could not decode mip " + std::to_string(mip));
    }
    return patch->dds.header.mip_levels();
}

void print_verification(std::size_t changed, std::size_t row, std::uint32_t mips) {
    std::printf("{\"structural_verification\": \"PASS\", \"texture_row\": %zu, "
                "\"changed_image_bytes\": %zu, \"outside_image_changed_bytes\": 0, "
                "\"noop\": %s, \"openusm_decode\": \"PASS\", \"decoded_mips\": %u, "
                "\"retail_runtime\": \"UNKNOWN\"}\n",
                row, changed, changed == 0 ? "true" : "false", static_cast<unsigned>(mips));
}

void relocation_report(const Bytes& original, const Bytes& modified, std::size_t row) {
    std::string reason;
    const auto check = openusm::format::verify_pcpack_texture_relocation(original.data(), original.size(),
        modified.data(), modified.size(), row, &reason);
    if (!check) fail(reason);
    const auto target = openusm::format::inspect_pcpack_texture_patch(modified.data(), modified.size(), row);
    if (!target) fail("relocated texture cannot be inspected");
    const auto mips = decode_mips(modified, row);
    std::printf("{\"relocation_verification\": \"PASS\", \"texture_row\": %zu, "
        "\"original_pack_bytes\": %zu, \"modified_pack_bytes\": %zu, \"new_payload_offset\": %zu, "
        "\"new_payload_bytes\": %zu, \"width\": %u, \"height\": %u, \"decoded_mips\": %u, "
        "\"openusm_decode\": \"PASS\", \"retail_runtime\": \"UNKNOWN\", \"catalog_update_required\": true}\n",
        row, original.size(), modified.size(), target->payload_offset, target->payload_size,
        static_cast<unsigned>(target->dds.header.dwWidth), static_cast<unsigned>(target->dds.header.dwHeight),
        static_cast<unsigned>(mips));
}

void resize_index(const Options& o, const Bytes& index_image) {
    const auto source = read(o.source_pack), modified = read(o.modified);
    std::string reason;
    const auto checked = openusm::format::verify_pcpack_texture_relocation(source.data(), source.size(),
        modified.data(), modified.size(), *o.row, &reason);
    if (!checked) fail("index input pair: " + reason);
    if (source.size() > 0x7FFFFFFFu || modified.size() > 0x7FFFFFFFu) fail("pack exceeds signed size field");
    const auto index = openusm::format::parse_amalgapak(index_image.data(), index_image.size());
    if (!index) fail(std::string("amalgapak: ") + openusm::to_string(index.error()));
    const auto stem = o.source_pack.stem().u8string();
    const auto hash = openusm::retail_hash(stem);
    std::optional<openusm::format::AmalgapakKey> key;
    for (const auto& location : index->locations) {
        if (location.key_hash != hash || openusm::retail_hash(location.name()) != hash) continue;
        // Exact spelling comparison after ASCII case folding, never hash alone.
        const auto equal_name = [](std::string_view a, std::string_view b) {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; };
                if (lower(a[i]) != lower(b[i])) return false;
            }
            return true;
        };
        if (!equal_name(location.name(), stem)) continue;
        if (key) fail("ambiguous pack identity in the index");
        key = openusm::format::AmalgapakKey{location.key_hash, location.key_type};
    }
    if (!key) fail("source pack filename/hash does not identify a unique index location");
    const auto output = openusm::format::resize_standalone_pack_index(index_image.data(), index_image.size(),
        *key, static_cast<std::uint32_t>(source.size()), static_cast<std::uint32_t>(modified.size()), o.fit_hero_slot);
    if (!output) fail(std::string("index size edit: ") + openusm::to_string(output.error()));
    const auto path = safe_output(o.out);
    write_new(path, output->data(), output->size());
    if (read(path) != *output) fail("index output readback differs");
    const auto reparsed = openusm::format::parse_amalgapak(output->data(), output->size());
    if (!reparsed) fail("edited index does not parse");
    std::size_t changed = 0;
    for (std::size_t i = 0; i < output->size(); ++i) changed += static_cast<std::size_t>((*output)[i] != index_image[i]);
    std::printf("{\"index_verification\": \"PASS\", \"pack_name\": %s, \"old_pack_bytes\": %zu, "
        "\"new_pack_bytes\": %zu, \"changed_index_bytes\": %zu, \"slot_budget_validation\": \"%s\"}\n",
        quote(stem).c_str(), source.size(), modified.size(), changed,
        o.fit_hero_slot ? "PC_HERO_MAPS_FIT" : "UNKNOWN");
}

void preview(const Bytes& pack, const openusm::format::PcPackDirectory& directory,
             std::size_t index, const fs::path& output) {
    for (const auto& row : directory.tl_entries) {
        if (row.tl_type != 1 || row.vector_index != index) continue;
        if (row.payload_size < 128) fail("DDS header is truncated");
        const auto decoded = openusm::format::decode_dds_image(
            pack.data() + static_cast<std::size_t>(row.payload_offset), row.payload_size);
        if (!decoded) fail(std::string("USMProject preview: ") + openusm::to_string(decoded.error()));
        if (decoded->rgba.size() > std::numeric_limits<std::uint32_t>::max() - 54u) fail("preview is too large for BMP");
        Bytes bmp(54 + decoded->rgba.size(), 0);
        const auto put = [&](std::size_t at, std::uint32_t value) {
            for (unsigned i = 0; i < 4; ++i) bmp[at + i] = static_cast<std::uint8_t>(value >> (8u * i));
        };
        bmp[0] = 'B'; bmp[1] = 'M';
        put(2, static_cast<std::uint32_t>(bmp.size())); put(10, 54); put(14, 40);
        put(18, decoded->width); put(22, 0u - decoded->height); // Top-down BGRA.
        bmp[26] = 1; bmp[28] = 32;
        for (std::size_t i = 0; i < decoded->rgba.size(); i += 4) {
            bmp[54 + i] = decoded->rgba[i + 2]; bmp[55 + i] = decoded->rgba[i + 1];
            bmp[56 + i] = decoded->rgba[i]; bmp[57 + i] = decoded->rgba[i + 3];
        }
        write_new(output, bmp.data(), bmp.size());
        std::printf("{\"preview_bmp\": %s, \"texture_row\": %zu, \"openusm_decode\": \"PASS\"}\n",
                    quote(output.u8string()).c_str(), index);
        return;
    }
    fail("texture row not found");
}

int run(const Options& o) {
    const auto pack = read(o.pack);
    if (o.command == "resize-index") { resize_index(o, pack); return 0; }
    const auto directory = openusm::format::parse_pcpack_directory(pack.data(), pack.size());
    if (!directory) fail(std::string("PCPACK directory: ") + openusm::to_string(directory.error()));
    if (o.command == "list" || o.command == "extract") {
        std::optional<openusm::resource::TextureDictionary> dictionary;
        if (!o.dictionary.empty()) {
            std::string reason;
            auto loaded = openusm::resource::TextureDictionary::load(o.dictionary.u8string(), &reason);
            if (!loaded) fail("dictionary: " + reason);
            if (loaded->conflict_count() != 0 || loaded->count_round_trip_failures() != 0) fail("dictionary has conflicts or invalid hashes");
            dictionary = std::move(*loaded);
        }
        fs::path output;
        if (o.command == "extract") {
            output = safe_output(o.out);
            if (!fs::create_directory(output)) fail("cannot create extraction directory");
        }
        const auto manifest = inventory(o, pack, *directory, dictionary ? &*dictionary : nullptr, output);
        if (!output.empty()) write_new(output / "manifest.json", manifest);
        std::fputs(manifest.c_str(), stdout);
        return 0;
    }
    const auto row = *o.row;
    std::string reason;
    if (o.command == "verify-relocated") {
        relocation_report(pack, read(o.modified), row);
        return 0;
    }
    if (o.command == "verify") {
        const auto modified = read(o.modified);
        const auto checked = openusm::format::verify_pcpack_texture_patch(
            pack.data(), pack.size(), modified.data(), modified.size(), row, &reason);
        if (!checked) fail(reason);
        print_verification(*checked, row, decode_mips(modified, row));
        return 0;
    }
    const auto output = safe_output(o.out);
    if (o.command == "preview") { preview(pack, *directory, row, output); return 0; }
    const auto target = openusm::format::inspect_pcpack_texture_patch(pack.data(), pack.size(), row, &reason);
    if (!target) fail(reason);
    if (o.command == "diagnostic") {
        // Opaque magenta in every mip. It is deliberately conspicuous and is
        // test content, not an enhancement or a measurement of retail behavior.
        Bytes dds(pack.begin() + static_cast<std::ptrdiff_t>(target->payload_offset),
                  pack.begin() + static_cast<std::ptrdiff_t>(target->payload_offset + target->payload_size));
        const auto stride = openusm::format::dds_bytes_per_block(target->dds.header.block_format());
        for (std::size_t at = openusm::format::kDdsHeaderTotal; at < dds.size(); at += stride) {
            std::fill_n(dds.data() + at, stride, std::uint8_t{0});
            const auto color = at + (stride == 8 ? 0u : 8u);
            if (stride != 8) std::fill_n(dds.data() + at, 8, std::uint8_t{0xFF});
            dds[color] = 0x1F; dds[color + 1] = 0xF8;  // RGB565 magenta, index 0.
        }
        write_new(output, dds.data(), dds.size());
        std::printf("{\"diagnostic_dds\": %s, \"texture_row\": %zu, \"color\": \"opaque magenta\"}\n",
                    quote(output.u8string()).c_str(), row);
        return 0;
    }
    const auto replacement = read(o.dds);
    if (o.command == "relocate") {
        const auto modified = openusm::format::relocate_pcpack_texture(pack.data(), pack.size(), row,
            replacement.data(), replacement.size(), &reason);
        if (!modified) fail(reason);
        // Validate and decode before creating an output, then repeat on readback.
        const auto checked = openusm::format::verify_pcpack_texture_relocation(pack.data(), pack.size(),
            modified->data(), modified->size(), row, &reason);
        if (!checked) fail(reason);
        decode_mips(*modified, row);
        write_new(output, modified->data(), modified->size());
        relocation_report(pack, read(output), row);
        return 0;
    }
    auto modified = pack;
    const auto patched = openusm::format::replace_pcpack_texture(modified.data(), modified.size(), row,
        replacement.data(), replacement.size(), &reason);
    if (!patched) fail(reason);
    const auto checked = openusm::format::verify_pcpack_texture_patch(pack.data(), pack.size(),
        modified.data(), modified.size(), row, &reason);
    if (!checked) fail(reason);
    write_new(output, modified.data(), modified.size());
    const auto persisted = read(output);
    const auto readback = openusm::format::verify_pcpack_texture_patch(pack.data(), pack.size(),
        persisted.data(), persisted.size(), row, &reason);
    if (!readback) fail("output readback failed: " + reason);
    print_verification(*readback, row, decode_mips(persisted, row));
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    try { return run(options(argc, argv)); }
    catch (const std::exception& e) {
        std::fprintf(stderr, "pack_texture: %s\n", e.what());
        return 1;
    }
}
