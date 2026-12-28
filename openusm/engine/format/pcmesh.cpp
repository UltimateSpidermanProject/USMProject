#include "format/pcmesh.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <utility>

namespace openusm::format {
namespace {

std::uint32_t read_u32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

// A Reader is temporary parsing state. No pointer from it enters Pcmesh or
// its owning metadata; retained data references are checked coordinates only.
struct Reader {
    const std::uint8_t* data;
    std::size_t size;

    [[nodiscard]] Result<PcmeshSpan> span(
        std::uint32_t raw_offset, std::size_t length) const noexcept {
        const auto offset = static_cast<std::size_t>(raw_offset);
        if (offset > size || length > size - offset) {
            return Error::OffsetOutOfRange;
        }
        return PcmeshSpan{offset, length};
    }

    [[nodiscard]] Result<PcmeshSpan> array(
        std::uint32_t raw_offset, std::uint32_t raw_count,
        std::size_t stride) const noexcept {
        const auto offset = static_cast<std::size_t>(raw_offset);
        const auto count = static_cast<std::size_t>(raw_count);
        if (count != 0 && offset == 0) return Error::OffsetOutOfRange;
        if (offset > size) return Error::OffsetOutOfRange;
        if (stride == 0) {
            if (count != 0) return Error::BadSize;
            return PcmeshSpan{offset, 0};
        }
        // Divide the remaining extent before multiplying. Both the product
        // and subsequent offset additions remain bounded on i686 as well.
        if (count > (size - offset) / stride) return Error::OffsetOutOfRange;
        return PcmeshSpan{offset, count * stride};
    }

    // Used only after checking the entire containing header/table extent.
    template <std::size_t Count>
    void words(std::size_t offset,
               std::array<std::uint32_t, Count>& output) const noexcept {
        for (std::size_t i = 0; i < Count; ++i) {
            output[i] = read_u32(data + offset + i * sizeof(std::uint32_t));
        }
    }

    [[nodiscard]] Result<PcmeshFixedString> fixed_string(
        std::uint32_t offset) const noexcept {
        if (offset == 0) return Error::OffsetOutOfRange;
        const auto extent = span(offset, kPcmeshFixedStringSize);
        if (!extent) return extent.error();

        PcmeshFixedString result;
        result.offset = extent->offset;
        result.hash = read_u32(data + result.offset);
        std::copy_n(data + result.offset + 4, result.raw_bytes.size(),
                    result.raw_bytes.begin());
        if (std::find(result.raw_bytes.begin(), result.raw_bytes.end(),
                      std::uint8_t{0}) == result.raw_bytes.end()) {
            return Error::ValidationFailed;
        }
        return result;
    }
};

Result<PcmeshMaterial> read_material(const Reader& reader,
                                     const PcmeshDirectoryEntry& entry,
                                     std::size_t directory_index) noexcept {
    const auto object = entry.object_span();
    if (object.size < kPcmeshMaterialHeaderSize) return Error::TruncatedInput;
    PcmeshMaterial material;
    material.directory_index = directory_index;
    reader.words(object.offset, material.raw_words);
    const auto name = reader.fixed_string(material.raw_words[0]);
    if (!name) return name.error();
    const auto shader = reader.fixed_string(material.raw_words[1]);
    if (!shader) return shader.error();
    material.name = *name;
    material.shader = *shader;
    return material;
}

Result<PcmeshSection> read_section(
    const Reader& reader, const std::array<std::uint32_t, 2>& reference,
    std::size_t table_index) noexcept {
    if (reference[1] == 0) return Error::OffsetOutOfRange;
    const auto header = reader.span(reference[1], kPcmeshSectionHeaderSize);
    if (!header) return header.error();

    PcmeshSection section;
    section.offset = header->offset;
    section.table_index = table_index;
    section.table_raw_words = reference;
    reader.words(section.offset, section.raw_words);
    const auto material_name = reader.fixed_string(section.raw_words[0]);
    if (!material_name) return material_name.error();
    section.material_name = *material_name;

    const auto palette = reader.array(section.raw_words[3], section.palette_count(), 2);
    if (!palette) return palette.error();
    section.palette = *palette;
    const auto indices = reader.array(section.raw_words[12], section.index_count(), 2);
    if (!indices) return indices.error();
    section.indices = *indices;

    if (section.vertex_count() != 0 && section.stride() == 0) return Error::BadSize;
    const auto used_vertices = reader.array(section.raw_words[15],
                                            section.vertex_count(), section.stride());
    if (!used_vertices) return used_vertices.error();
    if (used_vertices->size > section.vertex_bytes()) return Error::TruncatedInput;
    const auto vertices = reader.span(section.raw_words[15], section.vertex_bytes());
    if (!vertices) return vertices.error();
    section.vertices = *vertices;

    const auto definition = section.raw_words[21];
    if (definition != 0) {
        const auto definition_header = reader.span(definition, kPcmeshVertexDefinitionSize);
        if (!definition_header) return definition_header.error();
        reader.words(definition_header->offset, section.vertex_definition_raw_words);
        const auto name = reader.fixed_string(section.vertex_definition_raw_words[0]);
        if (!name) return name.error();
        section.has_vertex_definition = true;
        section.vertex_definition_name = *name;
    }
    return section;
}

// This helper intentionally permits allocation exceptions to reach the public
// parser's catch block rather than placing a noexcept boundary around vectors.
Result<PcmeshMesh> read_mesh(const Reader& reader,
                            const PcmeshDirectoryEntry& entry,
                            std::size_t directory_index) {
    const auto object = entry.object_span();
    if (object.size < kPcmeshMeshHeaderSize) return Error::TruncatedInput;
    PcmeshMesh mesh;
    mesh.directory_index = directory_index;
    reader.words(object.offset, mesh.raw_words);
    const auto name = reader.fixed_string(mesh.raw_words[0]);
    if (!name) return name.error();
    mesh.name = *name;

    const auto bones = reader.array(mesh.raw_words[5], mesh.bone_count(), kPcmeshBoneSize);
    if (!bones) return bones.error();
    mesh.bones = *bones;
    const auto lod_table = reader.array(mesh.raw_words[7], mesh.lod_count(), kPcmeshLodSize);
    if (!lod_table) return lod_table.error();
    mesh.lod_table = *lod_table;
    const auto section_table = reader.array(mesh.raw_words[3], mesh.section_count(),
                                            kPcmeshSectionReferenceSize);
    if (!section_table) return section_table.error();
    mesh.section_table = *section_table;

    mesh.lods.reserve(mesh.lod_count());
    for (std::size_t i = 0; i < mesh.lod_count(); ++i) {
        PcmeshLod lod;
        lod.record_offset = mesh.lod_table.offset + i * kPcmeshLodSize;
        reader.words(lod.record_offset, lod.raw_words);
        const auto lod_name = reader.fixed_string(lod.raw_words[0]);
        if (!lod_name) return lod_name.error();
        lod.name = *lod_name;
        mesh.lods.push_back(std::move(lod));
    }
    mesh.sections.reserve(mesh.section_count());
    for (std::size_t i = 0; i < mesh.section_count(); ++i) {
        std::array<std::uint32_t, 2> reference{};
        reader.words(mesh.section_table.offset + i * kPcmeshSectionReferenceSize, reference);
        auto section = read_section(reader, reference, i);
        if (!section) return section.error();
        mesh.sections.push_back(std::move(*section));
    }
    return mesh;
}

}  // namespace

Result<PcmeshBytes> PcmeshSpan::slice(
    const std::uint8_t* data, std::size_t container_size) const noexcept {
    if (data == nullptr && (container_size != 0 || size != 0)) {
        return Error::TruncatedInput;
    }
    if (offset > container_size || size > container_size - offset) {
        return Error::OffsetOutOfRange;
    }
    // Avoid even null + 0 pointer arithmetic for the valid empty/null view.
    return PcmeshBytes{data == nullptr ? nullptr : data + offset, size};
}

std::string_view PcmeshFixedString::text() const noexcept {
    std::size_t length = 0;
    while (length < raw_bytes.size() && raw_bytes[length] != 0) ++length;
    return {reinterpret_cast<const char*>(raw_bytes.data()), length};
}

const VertexLayout* PcmeshSection::known_layout() const noexcept {
    return has_vertex_definition
        ? vertex_layout_for_stride(vertex_definition_name.text(), stride())
        : nullptr;
}

Result<Pcmesh> parse_pcmesh(const std::uint8_t* data, std::size_t size) noexcept {
    if (data == nullptr || size < kPcmeshHeaderSize) return Error::TruncatedInput;
    if (data[0] != 'P' || data[1] != 'C' || data[2] != 'M' || data[3] != ' ') {
        return Error::BadMagic;
    }
    const Reader reader{data, size};
    PcmeshHeader header;
    reader.words(0, header.raw_words);
    if (header.version() != kPcmeshSupportedVersion) return Error::BadVersion;
    if (header.binding_state() != 0) return Error::ValidationFailed;
    const auto directory = reader.array(header.directory_offset(), header.directory_count(),
                                         kPcmeshDirectoryEntrySize);
    if (!directory) return directory.error();

    try {
        Pcmesh result;
        result.header = header;
        result.directory.reserve(header.directory_count());
        for (std::size_t i = 0; i < header.directory_count(); ++i) {
            PcmeshDirectoryEntry entry;
            entry.record_offset = directory->offset + i * kPcmeshDirectoryEntrySize;
            reader.words(entry.record_offset, entry.raw_words);
            const auto object = entry.object_span();
            if (object.offset == 0) return Error::OffsetOutOfRange;
            const auto extent = reader.span(entry.raw_words[1], object.size);
            if (!extent) return extent.error();
            // Bound every entry, including kinds whose contents are unknown.
            result.directory.push_back(entry);
            if (entry.kind() == 1) {
                auto material = read_material(reader, entry, i);
                if (!material) return material.error();
                result.materials.push_back(std::move(*material));
            } else if (entry.kind() == 2) {
                auto mesh = read_mesh(reader, entry, i);
                if (!mesh) return mesh.error();
                result.meshes.push_back(std::move(*mesh));
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    } catch (const std::length_error&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format
