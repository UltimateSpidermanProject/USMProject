// ---------------------------------------------------------------------------
// openusm - pristine PC PCMESH container metadata
//
// SOURCE_CODE provenance: mod_pcmesh_source.h's header, directory, generic
// material, mesh and section field reads; analysis/pcmesh_structure.py is a
// separate corpus cross-check. All serialized references are absolute within
// the PCMESH container, even when outside a directory object's declared size.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "format/pcmesh_vertex.h"

namespace openusm::format {

inline constexpr std::size_t kPcmeshHeaderSize = 0x14;
inline constexpr std::size_t kPcmeshDirectoryEntrySize = 12;
inline constexpr std::size_t kPcmeshFixedStringSize = 32;
inline constexpr std::size_t kPcmeshMaterialHeaderSize = 0x18;
inline constexpr std::size_t kPcmeshMeshHeaderSize = 0x40;
inline constexpr std::size_t kPcmeshSectionHeaderSize = 0x60;
inline constexpr std::size_t kPcmeshSectionReferenceSize = 8;
inline constexpr std::size_t kPcmeshLodSize = 8;
inline constexpr std::size_t kPcmeshBoneSize = 64;
inline constexpr std::size_t kPcmeshVertexDefinitionSize = 8;
inline constexpr std::uint32_t kPcmeshSupportedVersion = 0x601;

// Transient borrowed view returned only when a caller supplies the bytes.
// The caller must retain those same container bytes for the view's lifetime.
struct PcmeshBytes {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
};

struct PcmeshSpan {
    std::size_t offset = 0;  // Container-absolute, never object-relative.
    std::size_t size = 0;

    [[nodiscard]] Result<PcmeshBytes> slice(
        const std::uint8_t* data, std::size_t container_size) const noexcept;
};

struct PcmeshFixedString {
    std::size_t offset = 0;
    std::uint32_t hash = 0;
    std::array<std::uint8_t, 28> raw_bytes{};

    // Owning metadata supplies this bounded view; its lifetime follows *this,
    // independently of the original container. Empty text is valid. Raw bytes
    // after the first NUL and the unverified name hash remain preserved.
    [[nodiscard]] std::string_view text() const noexcept;
};

struct PcmeshHeader {
    std::array<std::uint32_t, 5> raw_words{};

    [[nodiscard]] std::uint32_t version() const noexcept { return raw_words[1]; }
    [[nodiscard]] std::uint32_t directory_count() const noexcept { return raw_words[2]; }
    [[nodiscard]] std::uint32_t directory_offset() const noexcept { return raw_words[3]; }
    [[nodiscard]] std::uint32_t binding_state() const noexcept { return raw_words[4]; }
};

struct PcmeshDirectoryEntry {
    std::size_t record_offset = 0;
    // +00 low24 = byte size, high8 = kind; +04 = absolute object offset;
    // +08 is opaque. Unknown kinds retain the same checked object span.
    std::array<std::uint32_t, 3> raw_words{};

    [[nodiscard]] std::uint8_t kind() const noexcept {
        return static_cast<std::uint8_t>(raw_words[0] >> 24);
    }
    [[nodiscard]] PcmeshSpan object_span() const noexcept {
        return {static_cast<std::size_t>(raw_words[1]),
                static_cast<std::size_t>(raw_words[0] & 0x00FFFFFFu)};
    }
};

struct PcmeshMaterial {
    std::size_t directory_index = 0;
    std::array<std::uint32_t, 6> raw_words{};
    PcmeshFixedString name;
    PcmeshFixedString shader;
};

struct PcmeshLod {
    std::size_t record_offset = 0;
    // +00 fixed-string offset; +04 preserves the source-named range's raw
    // float bits. No local/external mesh link is chosen from its name.
    std::array<std::uint32_t, 2> raw_words{};
    PcmeshFixedString name;
};

struct PcmeshSection {
    std::size_t offset = 0;
    std::size_t table_index = 0;
    // Section-reference +00 is opaque, +04 is the section's absolute offset.
    std::array<std::uint32_t, 2> table_raw_words{};
    std::array<std::uint32_t, 24> raw_words{};
    PcmeshFixedString material_name;
    bool has_vertex_definition = false;
    std::array<std::uint32_t, 2> vertex_definition_raw_words{};
    PcmeshFixedString vertex_definition_name;
    PcmeshSpan vertices;  // Entire declared vertex byte buffer, including tail.
    PcmeshSpan indices;   // index_count() little-endian u16 values.
    PcmeshSpan palette;   // Opaque source-named palette's u16 values.

    [[nodiscard]] std::uint32_t primitive() const noexcept { return raw_words[10]; }
    [[nodiscard]] std::uint32_t index_count() const noexcept { return raw_words[11]; }
    [[nodiscard]] std::uint32_t vertex_count() const noexcept { return raw_words[14]; }
    [[nodiscard]] std::uint32_t vertex_bytes() const noexcept { return raw_words[16]; }
    [[nodiscard]] std::uint32_t stride() const noexcept { return raw_words[18]; }
    [[nodiscard]] std::uint32_t palette_count() const noexcept { return raw_words[2]; }
    // Reuses the independently evidenced vertex table. Unknown names/strides
    // remain valid metadata and return nullptr; no vertex bytes are decoded.
    [[nodiscard]] const VertexLayout* known_layout() const noexcept;
};

struct PcmeshMesh {
    std::size_t directory_index = 0;
    // Retains sphere-center/radius float bits and all unknown header fields.
    std::array<std::uint32_t, 16> raw_words{};
    PcmeshFixedString name;
    PcmeshSpan bones;  // bone_count() opaque 64-byte records; no transforms.
    PcmeshSpan section_table;
    PcmeshSpan lod_table;
    std::vector<PcmeshSection> sections;
    std::vector<PcmeshLod> lods;

    [[nodiscard]] std::uint32_t bone_count() const noexcept { return raw_words[4]; }
    [[nodiscard]] std::uint32_t section_count() const noexcept { return raw_words[2]; }
    [[nodiscard]] std::uint32_t lod_count() const noexcept { return raw_words[6]; }
};

struct Pcmesh {
    PcmeshHeader header;
    std::vector<PcmeshDirectoryEntry> directory;
    std::vector<PcmeshMaterial> materials;
    std::vector<PcmeshMesh> meshes;
};

// Pure owning metadata reader: performs no I/O, retains no input pointer,
// modifies no bytes, and does not rebase or bind anything. Only the source's
// PCM-space magic, version 0x601 and pristine/unbound header are supported.
// Empty and material-only containers are accepted: a mod-swap consumer's
// requirement that a mesh exist is not imposed on the container format.
//
// All table/array/object/string extents are checked against the container,
// including zero-count offsets. Required strings need a nonzero offset and a
// NUL within their 28-byte text field. Mesh/material declared sizes must fit
// their minimum headers; referenced data may extend beyond those object spans.
// Unknown object kinds, header words, shader/definition names, strides and
// primitive values are preserved. A nonzero vertex count needs nonzero stride,
// and count*stride must fit the declared vertex byte buffer.
//
// Bone matrices, geometry floats and LOD ranges retain raw bits. No finite-
// value, material-family, palette/skeleton, index-value, morph, local-name
// resolution, GPU or topology policy is invented here. Callers may explicitly
// use the existing vertex decoders / expand_indices after obtaining data.
//
// Occurrences and stored order are preserved, including repeated references.
// Metadata work/storage grows with visited metadata occurrences, potentially
// exceeding input size when serialized tables are shared; geometry buffers
// are represented by coordinates and never copied. Allocation failures return
// OutOfMemory, including container length limits.
[[nodiscard]] Result<Pcmesh> parse_pcmesh(
    const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format
