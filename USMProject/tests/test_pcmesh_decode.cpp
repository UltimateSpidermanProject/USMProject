// Synthetic PCMESH decode fixtures exercise software only (reference #13).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::AttributeConfidence;
using openusm::format::decode_pcmesh_mesh;
using openusm::format::parse_pcmesh;

namespace {

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) {
        b[at + i] = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
    }
}

void put16(std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t value) {
    b[at] = static_cast<std::uint8_t>(value & 0xFFu);
    b[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
}

void put_f32(std::vector<std::uint8_t>& b, std::size_t at, float value) {
    std::uint32_t bits = 0;
    static_assert(sizeof(float) == 4, "float must be IEEE-754 binary32");
    std::memcpy(&bits, &value, 4);
    put32(b, at, bits);
}

void fixed(std::vector<std::uint8_t>& b, std::size_t at, const std::string& text) {
    put32(b, at, 0xC0000000u | static_cast<std::uint32_t>(at));
    std::copy(text.begin(), text.end(), b.begin() + static_cast<std::ptrdiff_t>(at + 4));
}

// One mesh, one section, stride-12 uslod positions, optional indexed list/strip.
std::vector<std::uint8_t> mesh_fixture(std::uint32_t primitive,
                                       bool indexed,
                                       const std::array<std::array<float, 3>, 3>& positions,
                                       const std::array<std::uint16_t, 3>& indices) {
    constexpr std::size_t kMesh = 0x80;
    constexpr std::size_t kSection = 0x140;
    constexpr std::size_t kSectionTable = 0x120;
    constexpr std::size_t kDef = 0x1C0;
    constexpr std::size_t kNameMesh = 0x1E0;
    constexpr std::size_t kNameMat = 0x200;
    constexpr std::size_t kNameDef = 0x220;
    constexpr std::size_t kVerts = 0x240;
    constexpr std::size_t kIndices = 0x270;

    std::vector<std::uint8_t> b(0x280, 0);
    put32(b, 0, 0x204D4350u);
    put32(b, 4, 0x601);
    put32(b, 8, 1);
    put32(b, 12, 0x20);
    put32(b, 0x20, 0x02000040u);
    put32(b, 0x24, static_cast<std::uint32_t>(kMesh));

    put32(b, kMesh, static_cast<std::uint32_t>(kNameMesh));
    put32(b, kMesh + 8, 1);   // section_count
    put32(b, kMesh + 12, static_cast<std::uint32_t>(kSectionTable));
    put32(b, kMesh + 16, 0);  // bones
    put32(b, kMesh + 20, 0);
    put32(b, kMesh + 24, 0);  // lods
    put32(b, kMesh + 28, 0);

    put32(b, kSectionTable, 0xAABBCCDDu);
    put32(b, kSectionTable + 4, static_cast<std::uint32_t>(kSection));

    put32(b, kSection, static_cast<std::uint32_t>(kNameMat));
    put32(b, kSection + 0x28, primitive);
    put32(b, kSection + 0x2C, indexed ? 3u : 0u);
    put32(b, kSection + 0x30, indexed ? static_cast<std::uint32_t>(kIndices) : 0u);
    put32(b, kSection + 0x38, 3);  // vertex_count
    put32(b, kSection + 0x3C, static_cast<std::uint32_t>(kVerts));
    put32(b, kSection + 0x40, 36);  // vertex_bytes
    put32(b, kSection + 0x48, 12);  // stride
    put32(b, kSection + 0x54, static_cast<std::uint32_t>(kDef));

    put32(b, kDef, static_cast<std::uint32_t>(kNameDef));
    put32(b, kDef + 4, 0x11223344u);

    fixed(b, kNameMesh, "mesh");
    fixed(b, kNameMat, "material");
    fixed(b, kNameDef, "uslod");

    for (std::size_t i = 0; i < 3; ++i) {
        put_f32(b, kVerts + i * 12 + 0, positions[i][0]);
        put_f32(b, kVerts + i * 12 + 4, positions[i][1]);
        put_f32(b, kVerts + i * 12 + 8, positions[i][2]);
    }
    if (indexed) {
        for (std::size_t i = 0; i < 3; ++i) {
            put16(b, kIndices + i * 2, indices[i]);
        }
    }
    return b;
}

}  // namespace

OPENUSM_TEST(PcmeshDecode, synthetic_indexed_list_decodes_positions) {
    const std::array<std::array<float, 3>, 3> positions{{
        {{0.f, 0.f, 0.f}},
        {{1.f, 0.f, 0.f}},
        {{0.f, 1.f, 0.f}},
    }};
    const auto bytes = mesh_fixture(4, true, positions, {{0, 1, 2}});
    const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
    CHECK_OK(parsed, "synthetic PCMESH parses");
    const auto decoded = decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 0);
    CHECK_OK(decoded, "indexed list decodes");
    CHECK_EQ(decoded->vertices.size(), std::size_t{3});
    CHECK_EQ(decoded->indices.size(), std::size_t{3});
    CHECK_EQ(decoded->sections.size(), std::size_t{1});
    CHECK_TRUE(decoded->sections[0].indexed_source);
    CHECK_TRUE(decoded->sections[0].position_confidence ==
               AttributeConfidence::kVerified);
    CHECK_FALSE(decoded->vertices[0].normal.has_value());
    CHECK_FALSE(decoded->vertices[0].uv0.has_value());
    CHECK_EQ(decoded->indices[0], 0u);
    CHECK_EQ(decoded->indices[1], 1u);
    CHECK_EQ(decoded->indices[2], 2u);
    CHECK_TRUE(decoded->bounds.has_value());
    CHECK_TRUE(decoded->bounds->max[0] == 1.f);
}

OPENUSM_TEST(PcmeshDecode, synthetic_strip_and_nonindexed_list_paths) {
    const std::array<std::array<float, 3>, 3> positions{{
        {{0.f, 0.f, 0.f}},
        {{1.f, 0.f, 0.f}},
        {{0.f, 1.f, 0.f}},
    }};
    {
        const auto bytes = mesh_fixture(5, true, positions, {{0, 1, 2}});
        const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
        CHECK_OK(parsed, "strip fixture parses");
        const auto decoded = decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 0);
        CHECK_OK(decoded, "indexed strip expands to one triangle");
        CHECK_EQ(decoded->indices.size(), std::size_t{3});
    }
    {
        const auto bytes = mesh_fixture(4, false, positions, {{0, 0, 0}});
        const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
        CHECK_OK(parsed, "nonindexed fixture parses");
        const auto decoded = decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 0);
        CHECK_OK(decoded, "nonindexed list uses sequential indices");
        CHECK_FALSE(decoded->sections[0].indexed_source);
        CHECK_EQ(decoded->indices.size(), std::size_t{3});
    }
}

OPENUSM_TEST(PcmeshDecode, synthetic_rejects_unsupported_and_bad_tails) {
    const std::array<std::array<float, 3>, 3> positions{{
        {{0.f, 0.f, 0.f}},
        {{1.f, 0.f, 0.f}},
        {{0.f, 1.f, 0.f}},
    }};
    {
        auto bytes = mesh_fixture(6, true, positions, {{0, 1, 2}});
        const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
        CHECK_OK(parsed, "fan fixture still parses as metadata");
        CHECK_ERR(decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 0),
                  Error::UnknownClassId, "triangle fans are refused");
    }
    {
        auto bytes = mesh_fixture(4, true, positions, {{0, 1, 2}});
        // Force an indexed-list tail of one leftover index.
        put32(bytes, 0x140 + 0x2C, 4);
        put16(bytes, 0x270 + 6, 0);
        // Grow buffer so the fourth u16 exists inside the declared index span.
        bytes.resize(0x278, 0);
        put32(bytes, 0x140 + 0x30, 0x270);
        // Re-declare index array extent by keeping offset; parser uses count*2.
        const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
        CHECK_OK(parsed, "tailed list still parses");
        CHECK_ERR(decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 0),
                  Error::BadSize, "indexed list tails are rejected");
    }
    {
        const auto bytes = mesh_fixture(4, true, positions, {{0, 1, 2}});
        const auto parsed = parse_pcmesh(bytes.data(), bytes.size());
        CHECK_OK(parsed, "control parse");
        CHECK_ERR(decode_pcmesh_mesh(bytes.data(), bytes.size(), *parsed, 1),
                  Error::OffsetOutOfRange, "mesh index out of range");
    }
}
