// Synthetic cases verify software contracts only. Corpus evidence uses actual
// serialized mesh_file_locations, independently of legacy scan candidates.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "core/byte_reader.h"
#include "core/file_system.h"
#include "format/pcmesh.h"
#include "format/pcmesh_geometry.h"
#include "format/pcpack_directory.h"
#include "test_harness.h"

namespace {
constexpr std::size_t kMaterial = 0x80, kMesh = 0xC0, kSection = 0x240;

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i)
        b[at + i] = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
}

void fixed(std::vector<std::uint8_t>& b, std::size_t at, const std::string& text) {
    put32(b, at, 0xC0000000u | static_cast<std::uint32_t>(at));
    std::copy(text.begin(), text.end(), b.begin() + static_cast<std::ptrdiff_t>(at + 4));
    b[at + 31] = 0xB5;  // Bytes after NUL are retained; no padding rule invented.
}

std::vector<std::uint8_t> fixture() {
    std::vector<std::uint8_t> b(0x400, 0);
    put32(b, 0, 0x204D4350u);  // PCM-space, little-endian.
    put32(b, 4, 0x601);
    put32(b, 8, 3);
    put32(b, 12, 0x20);
    put32(b, 0x20, 0x01000018u);
    put32(b, 0x24, static_cast<std::uint32_t>(kMaterial));
    put32(b, 0x28, 0x11223344u);
    put32(b, 0x2C, 0x02000040u);
    put32(b, 0x30, static_cast<std::uint32_t>(kMesh));
    put32(b, 0x34, 0x55667788u);
    put32(b, 0x38, 0x03000007u);
    put32(b, 0x3C, 0x110);
    put32(b, 0x40, 0x99AABBCCu);
    b[0x110] = 0xFE;
    put32(b, kMaterial, 0x140);
    put32(b, kMaterial + 4, 0x160);
    put32(b, kMaterial + 8, 0xDEADBEEFu);
    put32(b, kMesh, 0x180);
    put32(b, kMesh + 4, 0x01020304u);
    put32(b, kMesh + 8, 2);
    put32(b, kMesh + 12, 0x200);
    put32(b, kMesh + 16, 1);
    put32(b, kMesh + 20, 0x340);
    put32(b, kMesh + 24, 1);
    put32(b, kMesh + 28, 0x380);
    put32(b, kMesh + 0x30, 0x3F800000u);
    put32(b, kMesh + 0x3C, 0xCAFEBABEu);
    fixed(b, 0x140, "material");
    fixed(b, 0x160, "shader_unknown");
    fixed(b, 0x180, "mesh");
    fixed(b, 0x1A0, "uslod");
    fixed(b, 0x1C0, "external_mesh");
    put32(b, 0x200, 0xAABBCCDDu);
    put32(b, 0x204, static_cast<std::uint32_t>(kSection));
    put32(b, 0x208, 0x01234567u);
    put32(b, 0x20C, 0x2C0);
    put32(b, kSection, 0x140);
    put32(b, kSection + 4, 0xFEEDFACEu);
    put32(b, kSection + 8, 2);
    put32(b, kSection + 12, 0x3B0);
    put32(b, kSection + 0x28, 4);
    put32(b, kSection + 0x2C, 3);
    put32(b, kSection + 0x30, 0x3A0);
    put32(b, kSection + 0x38, 3);
    put32(b, kSection + 0x3C, 0x3C0);
    put32(b, kSection + 0x40, 40);  // Includes 4 tail bytes after 3*12 vertices.
    put32(b, kSection + 0x48, 12);
    put32(b, kSection + 0x54, 0x390);
    put32(b, 0x2C0, 0x140);  // Second section has empty arrays and no definition.
    put32(b, 0x380, 0x1C0);
    put32(b, 0x384, 0x41200000u);
    put32(b, 0x390, 0x1A0);
    put32(b, 0x394, 0x87654321u);
    b[0x3A2] = 1;
    b[0x3A4] = 2;
    put32(b, 0x3CC, 0x3F800000u);  // Vertex 1: (1,0,0).
    put32(b, 0x3DC, 0x3F800000u);  // Vertex 2: (0,1,0).
    return b;
}

openusm::Result<openusm::format::Pcmesh> parse(const std::vector<std::uint8_t>& b) {
    return openusm::format::parse_pcmesh(b.data(), b.size());
}

void hash_byte(std::uint64_t& hash, std::uint8_t byte) {
    hash = (hash ^ byte) * 1099511628211ull;
}
void hash_word(std::uint64_t& hash, std::uint32_t word) {
    for (std::size_t i = 0; i < 4; ++i)
        hash_byte(hash, static_cast<std::uint8_t>((word >> (8u * i)) & 0xFFu));
}
template<std::size_t N>
void hash_words(std::uint64_t& hash, const std::array<std::uint32_t, N>& words) {
    for (const auto word : words) hash_word(hash, word);
}
void hash_name(std::uint64_t& hash, const openusm::format::PcmeshFixedString& name) {
    hash_word(hash, name.hash);
    for (const auto byte : name.raw_bytes) hash_byte(hash, byte);
}
}  // namespace

OPENUSM_TEST(PcmeshContainer, owns_raw_metadata_with_container_absolute_references) {
    auto b = fixture();
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->header.version(), 0x601u);
    CHECK_EQ(r->directory.size(), std::size_t{3});
    CHECK_EQ(r->materials.size(), std::size_t{1});
    CHECK_EQ(r->meshes.size(), std::size_t{1});
    CHECK_EQ(r->directory[2].kind(), 3u);
    CHECK_EQ(r->directory[2].object_span().offset, std::size_t{0x110});
    CHECK_EQ(r->directory[2].object_span().size, std::size_t{7});
    CHECK_EQ(r->directory[2].raw_words[2], 0x99AABBCCu);
    CHECK_EQ(r->materials[0].name.text(), "material");
    CHECK_EQ(r->materials[0].shader.text(), "shader_unknown");
    CHECK_EQ(r->materials[0].raw_words[2], 0xDEADBEEFu);
    CHECK_EQ(r->materials[0].name.raw_bytes.back(), 0xB5u);
    const auto& mesh = r->meshes[0];
    CHECK_EQ(mesh.name.text(), "mesh");
    CHECK_EQ(mesh.raw_words[15], 0xCAFEBABEu);
    CHECK_EQ(mesh.sections.size(), std::size_t{2});
    CHECK_EQ(mesh.bones.offset, std::size_t{0x340});
    CHECK_EQ(mesh.bones.size, std::size_t{64});
    CHECK_EQ(mesh.lods[0].name.text(), "external_mesh");
    CHECK_EQ(mesh.lods[0].raw_words[1], 0x41200000u);
    const auto& section = mesh.sections[0];
    CHECK_EQ(section.offset, kSection);
    CHECK_EQ(section.table_raw_words[0], 0xAABBCCDDu);
    CHECK_EQ(section.raw_words[1], 0xFEEDFACEu);
    CHECK_EQ(section.vertex_definition_raw_words[1], 0x87654321u);
    CHECK_EQ(section.vertex_definition_name.text(), "uslod");
    CHECK_EQ(section.vertices.offset, std::size_t{0x3C0});
    CHECK_EQ(section.vertices.size, std::size_t{40});
    CHECK_EQ(section.indices.size, std::size_t{6});
    CHECK_EQ(section.palette.size, std::size_t{4});
    CHECK_FALSE(mesh.sections[1].has_vertex_definition);
    std::fill(b.begin(), b.end(), 0);
    CHECK_EQ(mesh.name.text(), "mesh");
    CHECK_EQ(section.vertex_definition_name.text(), "uslod");
}

OPENUSM_TEST(PcmeshContainer, existing_vertex_and_topology_helpers_consume_explicit_borrowed_spans) {
    const auto b = fixture();
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    const auto& section = r->meshes[0].sections[0];
    const auto vertex_bytes = section.vertices.slice(b.data(), b.size());
    CHECK_TRUE(vertex_bytes.has_value());
    CHECK_EQ(vertex_bytes->data, b.data() + 0x3C0);
    const auto* layout = section.known_layout();
    CHECK_TRUE(layout != nullptr);
    const auto position = openusm::format::vertex_position(vertex_bytes->data + 12, *layout);
    CHECK_TRUE(position.has_value());
    CHECK_EQ((*position)[0], 1.0f);
    const auto index_bytes = section.indices.slice(b.data(), b.size());
    CHECK_TRUE(index_bytes.has_value());
    openusm::ByteReader reader(index_bytes->data, index_bytes->size);
    std::array<std::uint16_t, 3> indices{};
    for (auto& index : indices) {
        const auto value = reader.u16();
        CHECK_TRUE(value.has_value());
        index = *value;
    }
    const auto triangles = openusm::format::expand_indices(indices.data(), indices.size(),
                                                         section.primitive(), section.vertex_count());
    CHECK_TRUE(triangles.has_value());
    CHECK_EQ(triangles->size(), std::size_t{1});
    CHECK_EQ((*triangles)[0].v[2], 2u);
    CHECK_FALSE(section.vertices.slice(b.data(), 0x3C8).has_value());
    CHECK_FALSE(section.vertices.slice(nullptr, b.size()).has_value());
    const openusm::format::PcmeshSpan bad{static_cast<std::size_t>(-1), 2};
    CHECK_FALSE(bad.slice(b.data(), b.size()).has_value());
}

OPENUSM_TEST(PcmeshContainer, raw_float_bits_and_unknown_names_or_primitives_are_not_guessed) {
    auto b = fixture();
    put32(b, kMesh + 0x30, 0x7FC00000u);
    put32(b, 0x384, 0xFF800000u);
    put32(b, kSection + 0x28, 0xFFFFFFFFu);
    b[0x1A4] = 'X';
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->meshes[0].raw_words[12], 0x7FC00000u);
    CHECK_EQ(r->meshes[0].lods[0].raw_words[1], 0xFF800000u);
    CHECK_EQ(r->meshes[0].sections[0].primitive(), 0xFFFFFFFFu);
    CHECK_TRUE(r->meshes[0].sections[0].known_layout() == nullptr);
}

OPENUSM_TEST(PcmeshContainer, empty_material_only_and_unknown_only_containers_remain_metadata) {
    auto b = fixture();
    put32(b, 8, 0);
    put32(b, 12, 0);
    const auto empty = parse(b);
    CHECK_TRUE(empty.has_value());
    CHECK_TRUE(empty->directory.empty());
    b = fixture();
    put32(b, 8, 1);
    const auto material = parse(b);
    CHECK_TRUE(material.has_value());
    CHECK_EQ(material->materials.size(), std::size_t{1});
    CHECK_TRUE(material->meshes.empty());
    put32(b, 0x20, 0x7F000018u);
    const auto unknown = parse(b);
    CHECK_TRUE(unknown.has_value());
    CHECK_EQ(unknown->directory[0].kind(), 0x7Fu);
    CHECK_TRUE(unknown->materials.empty());
    CHECK_TRUE(unknown->meshes.empty());
}

OPENUSM_TEST(PcmeshContainer, unaligned_input_and_repeated_section_references_preserve_order) {
    auto b = fixture();
    put32(b, 0x20C, static_cast<std::uint32_t>(kSection));
    b.insert(b.begin(), 0xCC);
    const auto r = openusm::format::parse_pcmesh(b.data() + 1, b.size() - 1);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->meshes[0].sections.size(), std::size_t{2});
    CHECK_EQ(r->meshes[0].sections[1].offset, kSection);
    CHECK_EQ(r->meshes[0].sections[1].table_index, std::size_t{1});
    CHECK_EQ(r->meshes[0].sections[1].table_raw_words[0], 0x01234567u);
}

OPENUSM_TEST(PcmeshContainerNegative, headers_versions_and_binding_are_checked) {
    auto b = fixture();
    CHECK_FALSE(openusm::format::parse_pcmesh(nullptr, b.size()).has_value());
    for (std::size_t length = 0; length < 20; ++length)
        CHECK_FALSE(openusm::format::parse_pcmesh(b.data(), length).has_value());
    b[0] = 0;
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 4, 0x602);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 16, 1);
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(PcmeshContainerNegative, directory_objects_and_required_strings_are_bounded) {
    for (const auto at : {std::size_t{12}, std::size_t{0x24}, std::size_t{0x30},
                          kMaterial, kMaterial + 4, kMesh}) {
        auto b = fixture(); put32(b, at, 0);
        CHECK_FALSE(parse(b).has_value());
        b = fixture(); put32(b, at, 0xFFFFFFF0u);
        CHECK_FALSE(parse(b).has_value());
    }
    auto b = fixture(); put32(b, 8, 0x80000001u);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 0x20, 0x01000017u);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 0x2C, 0x0200003Fu);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); std::fill_n(b.begin() + 0x144, 28, 0x41);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 0x3C, 0x3FE);
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(PcmeshContainerNegative, nested_arrays_and_products_cannot_wrap_or_read_outside_container) {
    for (const auto at : {kMesh + 12, kMesh + 20, kMesh + 28,
                          kSection + 12, kSection + 0x30, kSection + 0x3C}) {
        auto b = fixture(); put32(b, at, 0);
        CHECK_FALSE(parse(b).has_value());
        b = fixture(); put32(b, at, 0xFFFFFFF0u);
        CHECK_FALSE(parse(b).has_value());
    }
    for (const auto at : {kMesh + 8, kMesh + 16, kMesh + 24,
                          kSection + 8, kSection + 0x2C, kSection + 0x38}) {
        auto b = fixture(); put32(b, at, 0x80000001u);
        CHECK_FALSE(parse(b).has_value());
    }
    auto b = fixture(); put32(b, kSection + 0x48, 0);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, kSection + 0x40, 35);
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, kSection + 0x54, 0x3FC);  // Only 4 of 8 bytes remain.
    CHECK_FALSE(parse(b).has_value());
    b = fixture(); put32(b, 0x204, 0);
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(PcmeshContainerNegative, even_empty_array_offsets_must_be_in_the_container) {
    for (const auto at : {std::size_t{0x2C0 + 0x0C}, std::size_t{0x2C0 + 0x30},
                          std::size_t{0x2C0 + 0x3C}}) {
        auto b = fixture(); put32(b, at, 0x401);
        CHECK_FALSE(parse(b).has_value());
        b = fixture(); put32(b, at, 0x400);
        CHECK_TRUE(parse(b).has_value());
    }
}

OPENUSM_TEST(PcmeshContainerCorpus, actual_tl2_rows_match_independent_structure_counts) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for actual serialized TL2 rows");
    std::error_code ec;
    std::filesystem::directory_iterator it(std::filesystem::u8path(root), ec), end;
    std::size_t walk_errors = static_cast<std::size_t>(static_cast<bool>(ec));
    std::vector<std::string> paths;
    while (!ec && it != end) {
        std::error_code item_error;
        const bool regular = it->is_regular_file(item_error);
        if (item_error) ++walk_errors;
        else if (regular && openusm::fs::extension_of(it->path().u8string()) == ".PCPACK")
            paths.push_back(it->path().u8string());
        it.increment(ec);
        if (ec) ++walk_errors;
    }
    // Canonical corpus order is bytewise UTF-8, not Windows Path's folded
    // ordering (which moves CAR_ before CARA). Python uses the same byte key.
    std::sort(paths.begin(), paths.end());
    std::size_t records = 0, rows = 0, parsed = 0, objects = 0, materials = 0, meshes = 0;
    std::size_t sections = 0, unknown = 0, errors = 0, zero = 0, vertices = 0, indices = 0;
    std::size_t bones = 0, lods = 0, layout_unknown = 0;
    std::uint64_t hash = 14695981039346656037ull;
    constexpr char domain[] = "PCMESH_TL2_METADATA_V1";
    for (const char byte : domain) hash_byte(hash, static_cast<std::uint8_t>(byte));
    for (std::size_t pack_index = 0; pack_index < paths.size(); ++pack_index) {
        const auto bytes = openusm::fs::read_file(paths[pack_index]);
        if (!bytes) { ++errors; continue; }
        const auto directory = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!directory) { ++errors; continue; }
        records += directory->generic_entries.size() + directory->tl_entries.size();
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 2) continue;
            ++rows;
            if (row.payload_size == 0) { ++zero; continue; }
            if (row.payload_offset > bytes->size() || row.payload_size > bytes->size() - row.payload_offset) {
                ++errors; continue;
            }
            const auto r = openusm::format::parse_pcmesh(
                bytes->data() + static_cast<std::size_t>(row.payload_offset), row.payload_size);
            if (!r) { ++errors; continue; }
            ++parsed;
            objects += r->directory.size();
            materials += r->materials.size();
            meshes += r->meshes.size();
            hash_word(hash, static_cast<std::uint32_t>(pack_index));
            hash_word(hash, static_cast<std::uint32_t>(row.vector_index));
            hash_word(hash, row.payload_size);
            hash_words(hash, r->header.raw_words);
            for (const auto& object : r->directory) {
                hash_words(hash, object.raw_words);
                if (object.kind() != 1 && object.kind() != 2) ++unknown;
            }
            for (const auto& material : r->materials) {
                hash_words(hash, material.raw_words);
                hash_name(hash, material.name);
                hash_name(hash, material.shader);
            }
            for (const auto& mesh : r->meshes) {
                sections += mesh.sections.size();
                bones += mesh.bone_count();
                lods += mesh.lods.size();
                hash_words(hash, mesh.raw_words);
                hash_name(hash, mesh.name);
                for (const auto& section : mesh.sections) {
                    vertices += section.vertex_count(); indices += section.index_count();
                    if (section.known_layout() == nullptr) ++layout_unknown;
                    hash_words(hash, section.table_raw_words);
                    hash_words(hash, section.raw_words);
                    hash_name(hash, section.material_name);
                    if (section.has_vertex_definition) {
                        hash_words(hash, section.vertex_definition_raw_words);
                        hash_name(hash, section.vertex_definition_name);
                    }
                }
                for (const auto& lod : mesh.lods) {
                    hash_words(hash, lod.raw_words);
                    hash_name(hash, lod.name);
                }
            }
        }
    }
    std::printf("PCMESH actual TL2: packs=%zu records=%zu rows=%zu parsed=%zu zero=%zu "
                "objects=%zu materials=%zu meshes=%zu sections=%zu unknown=%zu vertices=%zu "
                "indices=%zu bones=%zu lods=%zu layout_unknown=%zu errors=%zu walk_errors=%zu "
                "metadata_fnv1a64=%08x%08x\n", paths.size(), records, rows, parsed, zero,
                objects, materials, meshes, sections, unknown, vertices, indices, bones, lods,
                layout_unknown, errors, walk_errors, static_cast<unsigned>(hash >> 32),
                static_cast<unsigned>(hash & 0xFFFFFFFFu));
    CHECK_EQ(walk_errors, std::size_t{0});
    CHECK_EQ(errors, std::size_t{0});
    CHECK_EQ(paths.size(), std::size_t{618});
    CHECK_EQ(records, std::size_t{118342});
    CHECK_EQ(rows, std::size_t{3871});
    CHECK_EQ(parsed, rows);
    CHECK_EQ(zero, std::size_t{0});
    CHECK_EQ(objects, std::size_t{54261});
    CHECK_EQ(materials, std::size_t{28761});
    CHECK_EQ(meshes, std::size_t{25500});
    CHECK_EQ(sections, std::size_t{71992});
    CHECK_EQ(unknown, std::size_t{0});
    CHECK_EQ(vertices, std::size_t{4571583});
    CHECK_EQ(indices, std::size_t{7512377});
    CHECK_EQ(bones, std::size_t{103800});
    CHECK_EQ(lods, std::size_t{1101});
    CHECK_EQ(layout_unknown, std::size_t{0});
    CHECK_EQ(hash, std::uint64_t{0x27A29780AD33A7B3ull});
}
