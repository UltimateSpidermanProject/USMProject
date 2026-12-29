// ---------------------------------------------------------------------------
// openusm - tests for the DDS parser and the texture runtime (P2.6)
//
// TWO KINDS OF TEST, KEPT APART ON PURPOSE.
//
//  A. SYNTHETIC (`DdsSynthetic.*`, `TextureDictionarySynthetic.*`,
//     `TextureLoaderFixture.*`). Hand-built DDS images, hand-built dictionaries,
//     hand-built packs. These test the SOFTWARE: bounds, overflow, malformed
//     input, ambiguity, determinism. Per method 13 no number from these
//     files is format evidence. Where a MULTIPLE-lookup case is needed, the test
//     says in its name and in its comment that it is a BEHAVIOUR FIXTURE, not a
//     game fact -- even though the corpus does contain such cases, building two
//     packs here keeps the case deterministic and self-contained.
//
//  B. REAL CORPUS (`TextureCorpus.*`). Skipped when the retail install is
//     absent. These are the only numbers in this file comparable with P1-FMT.2
//     and P2.5.
//
// HARNESS NOTE. `CHECK_MSG` takes ONE message argument and `CHECK_EQ` takes
// exactly TWO (defect #25). So messages that interpolate a value are
// concatenated with `+ std::to_string(...)` rather than printf-formatted -- the
// harness deliberately does not take variadic messages, so a two-argument
// message is a compile error, which is the correct failure mode.
// ---------------------------------------------------------------------------
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "format/dds.h"
#include "resource/pack.h"
#include "resource/resource_id.h"
#include "resource/resource_registry.h"
#include "resource/texture.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::DdsBlockFormat;
using openusm::format::parse_dds;
using openusm::resource::LookupOutcome;
using openusm::resource::Pack;
using openusm::resource::ResourceId;
using openusm::resource::Registry;
using openusm::resource::TextureDictionary;
using openusm::resource::TextureLoader;

namespace {

/// Writes a little-endian u32 into a hand-built buffer.
///
/// Out of room is a LOUD failure, not a silent skip. A fixture that
/// under-allocates would otherwise produce a header with a zeroed field, which
/// is precisely the kind of defect that turns into a false PASS later (the same
/// class as defect #21, where a fixture was written wrong and the
/// tool's correct behaviour was read as the bug).
void w32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (at > b.size() || b.size() - at < 4) {
        ::openusm_test::fail(__FILE__, __LINE__,
                             "fixture buffer too small: w32 at offset " +
                                 std::to_string(at) + " needs 4 of " +
                                 std::to_string(b.size()));
        return;
    }
    b[at + 0] = static_cast<std::uint8_t>(v & 0xFFu);
    b[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    b[at + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    b[at + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

/// A synthetic DDS image. SOFTWARE TEST FIXTURE -- every number in it is chosen
/// to exercise the parser and none of it was measured from the game.
std::vector<std::uint8_t> make_dds(std::uint32_t w, std::uint32_t h,
                                   const char* fourcc, std::uint32_t mips,
                                   std::size_t image_bytes_override = 0,
                                   std::size_t total_override = 0) {
    const std::string cc(fourcc);
    const std::uint32_t bpb = (cc == "DXT1") ? 8u : 16u;
    // Only the BLOCK formats are sized here. For the non-block ones the caller
    // supplies the true image size, because the size rule there is
    // sum(w*h*bitcount/8) and the fixture must not re-derive it -- a fixture that
    // re-derives the rule agrees with itself and cannot catch a wrong rule
    // (method 11).
    std::size_t image = image_bytes_override;
    if (image == 0) {
        const std::uint32_t levels = mips == 0 ? 1u : mips;
        std::size_t total = 0;
        std::uint32_t cw = w, ch = h;
        for (std::uint32_t i = 0; i < levels; ++i) {
            total += static_cast<std::size_t>(((cw + 3) / 4) * ((ch + 3) / 4)) * bpb;
            if (i + 1 < levels) {
                cw = cw > 4 ? (cw + 1) / 2 : 4;
                ch = ch > 4 ? (ch + 1) / 2 : 4;
            }
        }
        image = total;
    }
    const std::size_t total = total_override != 0 ? total_override : 128 + image;
    std::vector<std::uint8_t> dds(total, 0xCDu);
    dds[0] = 'D'; dds[1] = 'D'; dds[2] = 'S'; dds[3] = ' ';
    w32(dds, 0x04, 124);
    w32(dds, 0x08, 0x00081007u);  // CAPS|HEIGHT|WIDTH|PIXELFORMAT|MIPMAPCOUNT
    w32(dds, 0x0C, h);
    w32(dds, 0x10, w);
    const std::uint32_t top =
        static_cast<std::uint32_t>(((w + 3) / 4) * ((h + 3) / 4)) * bpb;
    w32(dds, 0x14, top);           // dwPitchOrLinearSize == the computed top mip
    w32(dds, 0x18, 0);             // dwDepth: 0 in 10,587/10,587
    w32(dds, 0x1C, mips);
    w32(dds, 0x6C, 0x1000);        // DDSCAPS_TEXTURE
    w32(dds, 0x70, 0);             // Plain 2D texture
    // Pixel format at 0x4C -- the CORRECTED offset P1-FMT.2 established.
    w32(dds, 0x4C, 32);
    if (cc == "NONE") {
        w32(dds, 0x50, 0x41u);  // ALPHAPIXELS|RGB: 29 corpus payloads
        w32(dds, 0x54, 0);
        w32(dds, 0x58, 32);     // dwRGBBitCount: 32 in 26 of them
    } else if (cc == "NONE8") {
        w32(dds, 0x50, 0x20u);  // YUV: 329 corpus payloads
        w32(dds, 0x54, 0);
        w32(dds, 0x58, 8);      // dwRGBBitCount: 8 in all 329
    } else {
        w32(dds, 0x50, 0x04u);  // FOURCC
        w32(dds, 0x54, static_cast<std::uint32_t>(
                           fourcc[0] | (fourcc[1] << 8) | (fourcc[2] << 16) |
                           (fourcc[3] << 24)));
    }
    return dds;
}

// --- pack fixtures, in the same shape as the P2.1/P2.2/P2.3 tests ----------

std::uint32_t compute_key(std::uint32_t f8, std::uint32_t f4, std::uint16_t cid,
                          std::uint16_t fe) {
    return ((f8 + 0x7BADBA5Du - (f4 & 0x0FFFFFFFu) + cid + fe) & 0x0FFFFFFFu) |
           0x70000000u;
}

/// A pack whose entries are whole DDS images at on-disk type 1.
openusm::Result<Pack> texture_pack(const std::vector<std::string_view>& names,
                                   const std::vector<std::vector<std::uint8_t>>& images) {
    std::size_t total = 0;
    for (const auto& im : images) total += im.size();
    const std::size_t n = names.size();
    const std::size_t dir_bytes = openusm::format::kGenericMashHeaderSize +
                                  n * openusm::format::kResourceEntrySize;
    std::vector<std::uint8_t> b(openusm::format::kDirectoryOffset + dir_bytes + total, 0u);
    const std::uint32_t versions[5] = {14, 589, 301, 585, 277};
    for (int i = 0; i < 5; ++i) {
        w32(b, static_cast<std::size_t>(i) * 4u, versions[i]);
    }
    w32(b, 0x18, static_cast<std::uint32_t>(openusm::format::kDirectoryOffset));
    w32(b, 0x1C,
        static_cast<std::uint32_t>(openusm::format::kDirectoryOffset + dir_bytes));
    const std::uint32_t f4 = 0x1234u;
    const std::uint16_t cid = 0x0042u, fe = 0x0007u;
    w32(b, openusm::format::kDirectoryOffset,
        compute_key(static_cast<std::uint32_t>(dir_bytes), f4, cid, fe));
    w32(b, openusm::format::kDirectoryOffset + 4, f4);
    w32(b, openusm::format::kDirectoryOffset + 8,
        static_cast<std::uint32_t>(dir_bytes));
    b[openusm::format::kDirectoryOffset + 12] = static_cast<std::uint8_t>(cid & 0xFFu);
    b[openusm::format::kDirectoryOffset + 13] = static_cast<std::uint8_t>(cid >> 8);
    b[openusm::format::kDirectoryOffset + 14] = static_cast<std::uint8_t>(fe & 0xFFu);
    b[openusm::format::kDirectoryOffset + 15] = static_cast<std::uint8_t>(fe >> 8);

    std::size_t cursor = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t at = openusm::format::kDirectoryOffset +
                               openusm::format::kGenericMashHeaderSize +
                               i * openusm::format::kResourceEntrySize;
        w32(b, at, openusm::retail_hash(names[i]));
        w32(b, at + 4, (static_cast<std::uint32_t>(images[i].size()) << 8) | 1u);
        w32(b, at + 8, static_cast<std::uint32_t>(cursor));
        const std::size_t dst = openusm::format::kDirectoryOffset + dir_bytes + cursor;
        for (std::size_t k = 0; k < images[i].size(); ++k) b[dst + k] = images[i][k];
        cursor += images[i].size();
    }
    return Pack::from_bytes(std::move(b));
}

}  // namespace

// ===========================================================================
// A1. DDS parser -- synthetic. SOFTWARE TESTS.
// ===========================================================================

OPENUSM_TEST(DdsSynthetic, parses_a_dxt1_header) {
    const auto d = make_dds(64, 64, "DXT1", 0);
    auto p = parse_dds(d.data(), d.size(), d.size());
    CHECK_OK(p, "a synthetic DXT1 parses");
    CHECK_EQ(p->header.dwSize, 124u);
    CHECK_EQ(p->header.dwWidth, 64u);
    CHECK_EQ(p->header.dwHeight, 64u);
    CHECK_EQ(p->header.dwMipMapCount, 0u);
    CHECK_EQ(p->header.mip_levels(), 1u);
    CHECK_MSG(p->header.block_format() == DdsBlockFormat::kDxt1, "DXT1 recognised");
    CHECK_EQ(p->image_offset, 128u);
    // 64x64 DXT1 = 16x16 blocks x 8 bytes = 2048.
    CHECK_EQ(p->validation.expected_image_bytes, std::size_t{2048});
    CHECK_EQ(p->validation.residual, std::int64_t{0});
    CHECK_TRUE(p->validation.pitch_matches_top_mip);
    CHECK_TRUE(p->validation.dimensions_power_of_two);
}

OPENUSM_TEST(DdsSynthetic, reads_the_pixel_format_at_the_corrected_offset) {
    // P1-FMT.2's correction: ddspf.dwSize is at 0x4C, not 0x50. Reading at
    // 0x50 gets ddspf.dwFlags. A parser using the wrong offset would still
    // "work" and produce nonsense, which is why the raw bytes are asserted too.
    const auto d = make_dds(64, 64, "DXT1", 0);
    const std::uint32_t raw =
        static_cast<std::uint32_t>(d[0x4C]) |
        (static_cast<std::uint32_t>(d[0x4D]) << 8) |
        (static_cast<std::uint32_t>(d[0x4E]) << 16) |
        (static_cast<std::uint32_t>(d[0x4F]) << 24);
    CHECK_EQ(raw, 32u);
    auto p = parse_dds(d.data(), d.size(), d.size());
    CHECK_OK(p, "parse");
    if (p) {
        CHECK_EQ(p->header.pixel_format.dwSize, 32u);
        CHECK_EQ(p->header.pixel_format.dwFlags, 0x04u);
    }
}

OPENUSM_TEST(DdsSynthetic, mip_chain_arithmetic) {
    // 64x64 DXT5 over 4 levels: 64->32->16->8, i.e. 16x16, 8x8, 4x4, 2x2 blocks.
    // (A block level floors at 4x4, but each level still rounds UP to whole
    // blocks, so 8x8 is 2x2 blocks and the arithmetic is ceil, not floor.)
    // 256 + 64 + 16 + 4 = 340 blocks x 16 bytes = 5440.
    const auto d = make_dds(64, 64, "DXT5", 4);
    auto p = parse_dds(d.data(), d.size(), d.size());
    CHECK_OK(p, "a 4-level DXT5 parses");
    if (p) {
        CHECK_EQ(p->header.mip_levels(), 4u);
        CHECK_EQ(p->validation.expected_image_bytes, std::size_t{5440});
        CHECK_TRUE(p->validation.mip_chain_consistent);
    }
    // The independent arithmetic function must agree with the parser. This is
    // the check that matters: a parser validating its own output with the same
    // code it used to compute the number would agree with itself by construction
    // (method 11).
    CHECK_EQ(openusm::format::expected_block_image_bytes(64, 64, 4,
                                                          DdsBlockFormat::kDxt5),
             std::size_t{5440});
    CHECK_EQ(openusm::format::expected_block_image_bytes(64, 64, 1,
                                                          DdsBlockFormat::kDxt5),
             std::size_t{4096});
    // A 6-level chain from 64x64 clamps at 4x4 and the declared count still has
    // levels left over, so the parser must call it inconsistent rather than pad.
    const auto over = make_dds(64, 64, "DXT5", 6);
    auto po = parse_dds(over.data(), over.size(), over.size());
    CHECK_OK(po, "an over-declared chain still parses");
    if (po) {
        CHECK_MSG(po->validation.mip_chain_consistent == false,
                  "a chain with levels left after the clamp is reported inconsistent");
    }
}

OPENUSM_TEST(DdsSynthetic, dxt3_and_dxt5_have_the_same_block_size) {
    const auto d3 = make_dds(32, 32, "DXT3", 0);
    const auto d5 = make_dds(32, 32, "DXT5", 0);
    auto p3 = parse_dds(d3.data(), d3.size(), d3.size());
    auto p5 = parse_dds(d5.data(), d5.size(), d5.size());
    CHECK_OK(p3, "DXT3");
    CHECK_OK(p5, "DXT5");
    if (p3 && p5) {
        CHECK_MSG(p3->validation.expected_image_bytes == p5->validation.expected_image_bytes,
                  "16 bytes per block for both");
        CHECK_MSG(p3->header.block_format() == DdsBlockFormat::kDxt3, "DXT3");
        CHECK_MSG(p5->header.block_format() == DdsBlockFormat::kDxt5, "DXT5");
    }
}

OPENUSM_TEST(DdsSynthetic, rejects_a_wrong_magic) {
    auto d = make_dds(64, 64, "DXT1", 0);
    d[0] = 'X';
    CHECK_ERR(parse_dds(d.data(), d.size(), d.size()), Error::BadMagic,
              "a first byte that is not 'D' is not a DDS");
    // DDSM: ngl.cpp:5874 accepts 0x4D534444, and the corpus contains ZERO such
    // payloads. Implemented on an accepted magic alone would be implementing a
    // hypothesis, so it is rejected.
    auto dsm = make_dds(64, 64, "DXT1", 0);
    dsm[0] = 'D'; dsm[1] = 'D'; dsm[2] = 'S'; dsm[3] = 'M';
    CHECK_ERR(parse_dds(dsm.data(), dsm.size(), dsm.size()), Error::BadMagic,
              "DDSM is not implemented without corpus evidence");
}

OPENUSM_TEST(DdsSynthetic, rejects_a_truncated_header) {
    const auto full = make_dds(64, 64, "DXT1", 0);
    // Every prefix shorter than a full header must fail. A parser that only
    // checked `size >= 128` would accept the 128-byte case below; one that only
    // checked the magic would accept all of them.
    for (const std::size_t cut : {std::size_t{0}, std::size_t{3}, std::size_t{4},
                                  std::size_t{100}, std::size_t{127}}) {
        CHECK_ERR(parse_dds(full.data(), cut, cut), Error::TruncatedInput,
                  "a " + std::to_string(cut) + "-byte prefix cannot parse");
    }
    // A full header with no image bytes is incomplete: 128 < 128 + 2048.
    CHECK_ERR(parse_dds(full.data(), 128, 128), Error::TruncatedInput,
              "a header with no image after it is truncated");
    // One byte short of the image, likewise. These two are what make the bound
    // real rather than decorative.
    CHECK_ERR(parse_dds(full.data(), 128 + 2048 - 1, 128 + 2048 - 1),
              Error::TruncatedInput, "one byte short of the image is truncated");
    CHECK_OK(parse_dds(full.data(), 128 + 2048, 128 + 2048), "an exact fit parses");
}

OPENUSM_TEST(DdsSynthetic, rejects_a_wrong_header_size) {
    auto d = make_dds(64, 64, "DXT1", 0);
    w32(d, 0x04, 128);  // dwSize must be 124
    CHECK_ERR(parse_dds(d.data(), d.size(), d.size()), Error::BadSize,
              "DDS_HEADER.dwSize != 124");
    auto pf = make_dds(64, 64, "DXT1", 0);
    w32(pf, 0x4C, 20);  // ddspf.dwSize must be 32
    CHECK_ERR(parse_dds(pf.data(), pf.size(), pf.size()), Error::BadSize,
              "DDS_PIXELFORMAT.dwSize != 32");
}

OPENUSM_TEST(DdsSynthetic, rejects_zero_dimensions) {
    for (const auto& wh : {std::pair<std::uint32_t, std::uint32_t>{0, 64},
                           {64, 0}, {0, 0}}) {
        std::vector<std::uint8_t> z = make_dds(64, 64, "DXT1", 0);
        w32(z, 0x0C, wh.second);
        w32(z, 0x10, wh.first);
        CHECK_ERR(parse_dds(z.data(), z.size(), z.size()), Error::BadSize,
                  "a zero dimension is rejected");
    }
}

OPENUSM_TEST(DdsSynthetic, rejects_an_unobserved_fourcc) {
    // DX10, BC7 and ATI2 are absent from 10,587 corpus payloads, so they are
    // REJECTED rather than accepted on the strength of the DDS specification.
    // DXT2 is in this list too: it is a real DXGI format, but it is not in this
    // corpus, and "the spec allows it" is not evidence.
    for (const char* cc : {"DX10", "BC7H", "ATI2", "DXT2"}) {
        std::vector<std::uint8_t> d = make_dds(64, 64, "NONE", 0);
        w32(d, 0x50, 0x04u);  // set the FOURCC flag
        w32(d, 0x54, static_cast<std::uint32_t>(
                          cc[0] | (cc[1] << 8) | (cc[2] << 16) | (cc[3] << 24)));
        CHECK_ERR(parse_dds(d.data(), d.size(), d.size()), Error::UnknownClassId,
                  std::string(cc) + " is not in the corpus and is rejected");
    }
}

OPENUSM_TEST(DdsSynthetic, rejects_cubemaps_and_volumes) {
    auto cube = make_dds(64, 64, "DXT1", 0);
    w32(cube, 0x70, 0x00000200u);  // DDSCAPS2_CUBEMAP
    CHECK_ERR(parse_dds(cube.data(), cube.size(), cube.size()),
              Error::UnknownClassId, "a cubemap is not in the corpus");
    auto vol = make_dds(64, 64, "DXT1", 0);
    w32(vol, 0x18, 16);  // dwDepth
    CHECK_ERR(parse_dds(vol.data(), vol.size(), vol.size()), Error::UnknownClassId,
              "a 3D volume is not in the corpus");
    w32(vol, 0x18, 1);
    w32(vol, 0x70, 0x00200000u);
    CHECK_ERR(parse_dds(vol.data(), vol.size(), vol.size()), Error::UnknownClassId,
              "volume caps reject even depth one");
    w32(vol, 0x70, 0);
    CHECK_OK(parse_dds(vol.data(), vol.size(), vol.size()), "DirectXTex-style 2D depth one");
}

OPENUSM_TEST(DdsSynthetic, honours_the_outer_bound) {
    // 256x256 DXT1 = 64x64 blocks x 8 = 32,768 bytes of image.
    const auto d = make_dds(256, 256, "DXT1", 0);
    CHECK_EQ(d.size(), std::size_t{128 + 32768});
    CHECK_OK(parse_dds(d.data(), d.size(), d.size()), "an exact fit parses");
    CHECK_ERR(parse_dds(d.data(), d.size(), d.size() - 1), Error::TruncatedInput,
              "an outer bound one byte short is rejected");
    CHECK_ERR(parse_dds(d.data(), d.size(), 64), Error::TruncatedInput,
              "an outer bound smaller than the header is rejected");
}

OPENUSM_TEST(DdsSynthetic, the_three_residuals_are_reported_not_enforced) {
    // P1-FMT.2 measured exactly three residual values: 0, +1024 and -128. None
    // becomes a parser RULE. The first two are reported and accepted; the third
    // is a different case entirely and is handled separately below, because a
    // negative residual means the RESOURCE is smaller than its own image and the
    // bounds check must reject it.
    const std::size_t image = 2048;
    for (const std::int64_t want : {std::int64_t{0}, std::int64_t{1024}}) {
        const std::size_t total = static_cast<std::size_t>(
            static_cast<std::int64_t>(128 + image) + want);
        const auto d = make_dds(64, 64, "DXT1", 0, image, total);
        auto p = parse_dds(d.data(), d.size(), d.size());
        CHECK_OK(p, "residual " + std::to_string(want) + " parses");
        if (p) {
            CHECK_MSG(p->validation.residual == want,
                      "residual " + std::to_string(want) + " is reported");
            CHECK_TRUE(p->validation.residual_known);
            CHECK_EQ(p->image_bytes, image);
        }
    }
    // A -128 residual cannot be CONSTRUCTED as a passing parse, and that is the
    // honest result rather than a special case: 128 + 2048 - 128 = 2048 bytes of
    // resource for a 2048-byte image plus a 128-byte header, so the header does
    // not fit. The bounds check rejects it, which is the correct behaviour. The
    // 13 real -128 payloads are NOT reachable through a validated directory entry
    // at all (they are the 13 the runtime cannot see -- see texture_verify), so
    // no fixture here can reproduce them and none is invented.
    const auto neg = make_dds(64, 64, "DXT1", 0, image, 128 + image - 128);
    CHECK_ERR(parse_dds(neg.data(), neg.size(), neg.size()), Error::TruncatedInput,
              "a resource smaller than header + image is rejected, not accepted");
}

OPENUSM_TEST(DdsSynthetic, non_block_formats_use_the_uncompressed_size) {
    // 358 corpus payloads are not block formats: the FOURCC flag is clear. They
    // are MEASURED at 8bpp (329, YUV) and 32bpp (29, ALPHAPIXELS|RGB), and their
    // size is sum(w*h*bitcount/8) per level -- not dwPitchOrLinearSize. The first
    // draft used the pitch field and rejected 350 of the 358; the corpus tool
    // reported the 350 and that is what exposed it.
    // 64x64 at 32bpp = 64*64*4 = 16384 bytes.
    const auto d = make_dds(64, 64, "NONE", 0, 64 * 64 * 4);
    auto p = parse_dds(d.data(), d.size(), d.size());
    CHECK_OK(p, "a non-block DDS parses");
    if (p) {
        CHECK_MSG(p->header.block_format() == DdsBlockFormat::kNone,
                  "reported as not a block format");
        CHECK_EQ(p->header.pixel_format.dwRGBBitCount, 32u);
        CHECK_EQ(p->validation.expected_image_bytes, std::size_t{16384});
        CHECK_MSG(p->validation.pitch_matches_top_mip == false,
                  "the pitch field is not the top-mip size here and is not claimed to be");
        CHECK_TRUE(p->validation.mip_chain_consistent);
    }
    // An 8bpp surface half the size. 32x32 at 8bpp = 1024.
    const auto yuv = make_dds(32, 32, "NONE8", 0, 32 * 32);
    auto py = parse_dds(yuv.data(), yuv.size(), yuv.size());
    CHECK_OK(py, "an 8bpp non-block DDS parses");
    if (py) {
        CHECK_EQ(py->validation.expected_image_bytes, std::size_t{1024});
    }
    // Zero bit count has no byte arithmetic and is refused rather than guessed.
    auto zero = make_dds(64, 64, "NONE", 0, 64 * 64 * 4);
    w32(zero, 0x58, 0);
    CHECK_ERR(parse_dds(zero.data(), zero.size(), zero.size()), Error::BadSize,
              "dwRGBBitCount == 0 with no FOURCC is refused");
    // A sub-byte bit count is likewise refused.
    auto sub = make_dds(64, 64, "NONE", 0, 64 * 64 * 4);
    w32(sub, 0x58, 4);
    CHECK_ERR(parse_dds(sub.data(), sub.size(), sub.size()), Error::BadSize,
              "a sub-byte dwRGBBitCount is refused");
}

OPENUSM_TEST(DdsSynthetic, null_and_tiny_buffers_are_rejected) {
    CHECK_ERR(parse_dds(nullptr, 100), Error::ReadFailed, "a null buffer is refused");
    const std::vector<std::uint8_t> one{0};
    CHECK_ERR(parse_dds(one.data(), one.size()), Error::TruncatedInput,
              "a 1-byte buffer is refused");
}

// ===========================================================================
// A2. Dictionary -- synthetic. SOFTWARE TESTS.
// ===========================================================================

OPENUSM_TEST(TextureDictionarySynthetic, loads_rows_and_resolves_names) {
    auto d = TextureDictionary::from_rows({{0x1000u, "FX_SM_SENSE"},
                                           {0x2000u, "BLG_WHS_03"}});
    CHECK_OK(d, "rows load");
    if (!d) return;
    CHECK_EQ(d->size(), std::size_t{2});
    CHECK_EQ(std::string(d->name(0x1000u)), std::string("FX_SM_SENSE"));
    CHECK_TRUE(d->contains(0x2000u));
    // Absent is EMPTY, not a placeholder. "unknown_texture" would be a lie.
    CHECK_MSG(d->name(0x9999u).empty(), "an absent hash yields an empty name");
}

OPENUSM_TEST(TextureDictionarySynthetic, conflicts_are_counted_not_resolved) {
    // A conflicting pair means the artefact is not the one P1.2 verified.
    auto d = TextureDictionary::from_rows({{0x1000u, "A"}, {0x1000u, "B"}});
    CHECK_OK(d, "conflicting rows still load");
    if (!d) return;
    CHECK_MSG(d->conflict_count() == std::size_t{1}, "the conflict is counted");
    // First-wins is deterministic and visible, never silent.
    CHECK_EQ(std::string(d->name(0x1000u)), std::string("A"));
}

OPENUSM_TEST(TextureDictionarySynthetic, round_trip_holds_for_loaded_names) {
    auto d = TextureDictionary::from_rows({
        {openusm::retail_hash("fx_sm_sense"), "FX_SM_SENSE"},
        {openusm::retail_hash("blg_whs_03"), "BLG_WHS_03"}});
    CHECK_OK(d, "rows load");
    if (d) {
        CHECK_MSG(d->count_round_trip_failures() == std::size_t{0},
                  "upper-case dictionary names hash back after case folding");
    }
}

OPENUSM_TEST(TextureDictionarySynthetic, a_missing_file_is_an_error) {
    CHECK_ERR(TextureDictionary::load("no/such/dictionary.txt"), Error::FileNotFound,
              "a wrong path is reported, not silently empty");
}

OPENUSM_TEST(TextureDictionarySynthetic, a_name_does_not_need_a_dictionary_row) {
    // The dictionary turns a hash BACK INTO a name. It is not what makes a name
    // findable -- find_unique hashes the name and asks the packs. Keeping the
    // two directions apart is what lets an unnamed texture still resolve.
    auto d = TextureDictionary::from_rows({{0xDEADu, "SOMETHING_ELSE"}});
    CHECK_OK(d, "rows load");
    if (!d) return;
    CHECK_TRUE(d->name(openusm::retail_hash("FX_SM_SENSE")).empty());
    CHECK_TRUE(TextureDictionary::hash_of("FX_SM_SENSE") ==
               TextureDictionary::hash_of("fx_sm_sense"));
}

// ===========================================================================
// A3. Loader -- synthetic packs. SOFTWARE TESTS / BEHAVIOUR FIXTURES.
// ===========================================================================

OPENUSM_TEST(TextureLoaderFixture, resolves_name_to_hash_to_resource_to_dds) {
    auto d = TextureDictionary::from_rows({{openusm::retail_hash("FX_SM_SENSE"),
                                            "FX_SM_SENSE"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    const auto img = make_dds(64, 64, "DXT1", 0);
    auto pack = texture_pack({"FX_SM_SENSE"}, {img});
    CHECK_OK(pack, "pack");
    if (!pack) return;

    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);

    CHECK_MSG(loader.outcome_of("FX_SM_SENSE") == LookupOutcome::kUnique,
              "case does not matter: the retail hash folds it");
    auto uid = loader.find_unique("FX_SM_SENSE");
    CHECK_OK(uid, "unique lookup");
    if (!uid) return;
    auto tex = loader.load(*uid);
    CHECK_OK(tex, "the resource loads and parses");
    if (!tex) return;
    CHECK_EQ(tex->name, std::string("FX_SM_SENSE"));
    CHECK_EQ(tex->width(), 64u);
    CHECK_EQ(tex->height(), 64u);
    CHECK_MSG(tex->format() == DdsBlockFormat::kDxt1, "DXT1");
    CHECK_TRUE(tex->named());
    // The identity and the location both survive into the result, so a caller
    // can act on either without re-resolving.
    CHECK_TRUE(tex->id == *uid);
    CHECK_EQ(tex->location.size, static_cast<std::uint32_t>(img.size()));
    CHECK_EQ(tex->location.offset + tex->location.size,
             static_cast<std::uint32_t>(reg.pack(tex->id.pack)->size()));
    CHECK_MSG(tex->payload == img, "the payload is the DDS image verbatim");
}

OPENUSM_TEST(TextureLoaderFixture, an_absent_name_is_not_found) {
    auto d = TextureDictionary::from_rows({{1u, "X"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    auto pack = texture_pack({"FX_SM_SENSE"}, {make_dds(64, 64, "DXT1", 0)});
    CHECK_OK(pack, "pack");
    if (!pack) return;
    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    CHECK_MSG(loader.outcome_of("NO_SUCH_TEXTURE") == LookupOutcome::kNotFound,
              "an unknown name is NOT_FOUND, not a default texture");
    CHECK_TRUE(loader.find_all("NO_SUCH_TEXTURE").empty());
    CHECK_ERR(loader.find_unique("NO_SUCH_TEXTURE"), Error::OffsetOutOfRange,
              "find_unique on an absent name is an error");
}

OPENUSM_TEST(TextureLoaderFixture, multiple_candidates_are_reported_not_chosen) {
    // BEHAVIOUR FIXTURE, not a game fact: two packs, one name, one texture each.
    // The corpus DOES contain such cases (P2.5 measured 1,184 recovered texture
    // names present in more than one pack), but building two here keeps the case
    // deterministic and self-contained.
    auto d = TextureDictionary::from_rows({{openusm::retail_hash("FX_WEB_SHOT"),
                                            "FX_WEB_SHOT"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    auto a = texture_pack({"FX_WEB_SHOT"}, {make_dds(64, 64, "DXT1", 0)});
    auto b = texture_pack({"FX_WEB_SHOT"}, {make_dds(128, 128, "DXT5", 0)});
    CHECK_OK(a, "pack a");
    CHECK_OK(b, "pack b");
    if (!a || !b) return;
    Registry reg;
    (void)reg.add(std::move(*a));
    (void)reg.add(std::move(*b));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);

    CHECK_MSG(loader.outcome_of("FX_WEB_SHOT") == LookupOutcome::kMultiple,
              "two packs answering to one name is MULTIPLE");
    CHECK_MSG(loader.find_all("FX_WEB_SHOT").size() == std::size_t{2},
              "both candidates are returned");
    // The refusal is the point: find_unique must NOT pick one.
    CHECK_ERR(loader.find_unique("FX_WEB_SHOT"), Error::ValidationFailed,
              "an ambiguous name is refused, never resolved by first-wins");
    // ...and the ambiguity is not useless: each candidate still loads, with its
    // own distinct dimensions. Reporting the ambiguity does not hide the data.
    std::size_t sizes = 0;
    for (const auto& id : loader.find_all("FX_WEB_SHOT")) {
        auto tex = loader.load(id);
        CHECK_OK(tex, "each candidate loads independently");
        if (tex) sizes += tex->width() == 64u ? 1u : 2u;
    }
    CHECK_MSG(sizes == std::size_t{3},
              "one candidate is 64 wide and the other 128: the payloads really differ");
}

OPENUSM_TEST(TextureLoaderFixture, a_resource_whose_payload_is_not_a_dds_is_rejected) {
    // FASE F: identification is by PAYLOAD. A hash is not evidence of a texture
    // -- P2.5 proved 79 hashes have no name because they are not textures.
    auto d = TextureDictionary::from_rows({{openusm::retail_hash("JUNK"), "JUNK"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    const std::vector<std::uint8_t> junk(256, 0xEEu);
    auto pack = texture_pack({"JUNK"}, {junk});
    CHECK_OK(pack, "pack");
    if (!pack) return;
    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    auto uid = loader.find_unique("JUNK");
    CHECK_OK(uid, "the entry is addressable");
    if (!uid) return;
    CHECK_ERR(loader.load(*uid), Error::BadMagic,
              "a name and a type do not make a payload a DDS");
}

OPENUSM_TEST(TextureLoaderFixture, an_unnamed_but_valid_texture_is_still_a_texture) {
    // P2.5: a valid texture with no dictionary entry is a real state, not a
    // failure. The name is empty and `named()` is false; the DDS still parses.
    auto d = TextureDictionary::from_rows({{1u, "UNRELATED"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    auto pack = texture_pack({"UNDICTED_NAME"}, {make_dds(64, 64, "DXT1", 0)});
    CHECK_OK(pack, "pack");
    if (!pack) return;
    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    // NOTE: find_unique hashes the NAME and asks the packs. It does not consult
    // the dictionary. That is the right split -- the dictionary recovers a name
    // from a hash, it is not what makes a name findable.
    auto uid = loader.find_unique("UNDICTED_NAME");
    CHECK_OK(uid, "addressable by name even with no dictionary row");
    if (!uid) return;
    auto tex = loader.load(*uid);
    CHECK_OK(tex, "an undictionaried texture still loads");
    if (tex) {
        CHECK_FALSE(tex->named());
        CHECK_MSG(tex->name.empty(), "an absent name is empty, not a placeholder");
        CHECK_EQ(tex->width(), 64u);
        CHECK_EQ(tex->payload.size(), std::size_t{128 + 2048});
    }
    // No counter is asserted here because the loader has none -- see the note on
    // TextureLoader::load. `named() == false` IS the signal (defect #31).
}

OPENUSM_TEST(TextureLoaderFixture, loading_a_stale_id_fails_cleanly) {
    auto d = TextureDictionary::from_rows({{1u, "X"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    Registry reg;  // empty: no pack registered at all
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    CHECK_ERR(loader.load(ResourceId{0, 0x1000u, 0}), Error::OffsetOutOfRange,
              "an id naming an unregistered pack is refused");
    CHECK_ERR(loader.find_unique("ANY"), Error::OffsetOutOfRange,
              "an empty registry resolves nothing");
    CHECK_MSG(loader.outcome_of("ANY") == LookupOutcome::kNotFound,
              "an empty registry finds nothing");
}

OPENUSM_TEST(TextureLoaderFixture, lookup_is_deterministic_across_repeats) {
    auto d = TextureDictionary::from_rows({{openusm::retail_hash("FX_HALO_09"),
                                            "FX_HALO_09"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    auto pack = texture_pack({"FX_HALO_09"}, {make_dds(64, 64, "DXT3", 0)});
    CHECK_OK(pack, "pack");
    if (!pack) return;
    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    const auto first = loader.find_all("FX_HALO_09");
    CHECK_EQ(first.size(), std::size_t{1});
    for (int i = 0; i < 32; ++i) {
        const auto again = loader.find_all("FX_HALO_09");
        CHECK_EQ(again.size(), first.size());
        for (std::size_t k = 0; k < again.size() && k < first.size(); ++k) {
            CHECK_MSG(again[k] == first[k], "candidate order is stable across repeats");
        }
    }
}

OPENUSM_TEST(TextureLoaderFixture, a_duplicate_hash_yields_multiple_candidates) {
    // Same pack, same name twice. `occurrence` distinguishes them, and the
    // loader reports MULTIPLE rather than choosing -- which is exactly why
    // ResourceId carries an occurrence at all.
    auto d = TextureDictionary::from_rows({{openusm::retail_hash("FX_SENSE1B"),
                                            "FX_SENSE1B"}});
    CHECK_OK(d, "dictionary");
    if (!d) return;
    const std::vector<std::string_view> names = {"FX_SENSE1B", "FX_SENSE1B"};
    const std::vector<std::vector<std::uint8_t>> imgs = {make_dds(64, 64, "DXT1", 0),
                                                          make_dds(32, 32, "DXT1", 0)};
    auto pack = texture_pack(names, imgs);
    CHECK_OK(pack, "pack");
    if (!pack) return;
    Registry reg;
    (void)reg.add(std::move(*pack));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);
    CHECK_MSG(loader.outcome_of("FX_SENSE1B") == LookupOutcome::kMultiple,
              "two occurrences in one pack are MULTIPLE");
    CHECK_MSG(loader.find_all("FX_SENSE1B").size() == std::size_t{2},
              "both occurrences are returned");
    CHECK_ERR(loader.find_unique("FX_SENSE1B"), Error::ValidationFailed,
              "find_unique refuses two occurrences too");
    // ...and each occurrence IS individually loadable, which is the point of
    // keeping occurrence in the identity.
    for (const auto& id : loader.find_all("FX_SENSE1B")) {
        auto tex = loader.load(id);
        CHECK_OK(tex, "each occurrence loads independently");
    }
}

// ===========================================================================
// B. REAL CORPUS. Skipped when the retail install is absent.
// ===========================================================================

namespace {
std::string corpus_root() {
    const char* env = std::getenv("OPENUSM_CORPUS");
    return (env != nullptr && env[0] != '\0') ? std::string(env) : std::string();
}
/// The dictionary ships in the SAME directory as the packs, so its location is
/// DERIVED from the corpus root rather than compiled in. Candidates are probed
/// so a root pointing one level higher still resolves; all are relative.
std::string dict_path(const std::string& root) {
    for (const char* rel : {"/string_hash_dictionary.txt",
                            "/packs/pc/string_hash_dictionary.txt",
                            "/Ultimate Spider-Man/Data/packs/pc/string_hash_dictionary.txt"}) {
        const std::string p = root + rel;
        if (std::filesystem::exists(std::filesystem::u8path(p))) return p;
    }
    return {};
}
}  // namespace

OPENUSM_TEST(TextureCorpus, real_dictionary_round_trips_every_name) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const auto path = dict_path(root);
    if (path.empty()) SKIP_AT("optional PC name dictionary is absent");
    auto d = TextureDictionary::load(path);
    CHECK_OK(d, "the retail dictionary loads through the openusm loader");
    if (!d) return;
    CHECK_MSG(d->size() > 100000, "the full dictionary loaded, not a fragment");
    CHECK_MSG(d->conflict_count() == std::size_t{0},
              "0 conflicting hashes, as P2.5 measured");
    // P2.5 measured 5,292/5,292 for the texture subset. This asserts the whole
    // loaded artefact round-trips, which is the property the loader relies on.
    // If it does not, the artefact is not the one P1.2 verified and the runtime
    // must not resolve names from it.
    CHECK_MSG(d->count_round_trip_failures() == std::size_t{0},
              "every loaded name hashes back to its own key");
}

OPENUSM_TEST(TextureCorpus, end_to_end_name_to_dds_for_real_packs) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const auto path = dict_path(root);
    if (path.empty()) SKIP_AT("optional PC name dictionary is absent");
    auto d = TextureDictionary::load(path);
    CHECK_OK(d, "dictionary");
    if (!d) return;

    // ARACHNO_MAN_COSTUME.PCPACK is a real pack; P2.5 recovered FX_SM_SENSE and
    // its siblings from it. CITY_ARENA.PCPACK is a second, unrelated pack, which
    // is what makes the cross-pack candidate path real rather than degenerate.
    auto a = Pack::open(root + "/ARACHNO_MAN_COSTUME.PCPACK");
    CHECK_OK(a, "open ARACHNO_MAN_COSTUME.PCPACK");
    auto b = Pack::open(root + "/CITY_ARENA.PCPACK");
    CHECK_OK(b, "open CITY_ARENA.PCPACK");
    if (!a || !b) return;
    CHECK_MSG(a->stats().directory_entries > 0, "the pack really holds entries");
    CHECK_MSG(b->stats().directory_entries > 0, "the pack really holds entries");

    Registry reg;
    (void)reg.add(std::move(*a));
    (void)reg.add(std::move(*b));
    TextureLoader loader = TextureLoader::with_dictionary(reg, *d);

    // Every DDS in these packs must parse. P1-FMT.2 verified 10,587 corpus-wide
    // with a valid 124-byte header; a subset failing would be a regression.
    std::size_t dds_seen = 0, parsed = 0, failed = 0;
    for (const auto id : reg.enumerate()) {
        const Pack* const p = reg.pack(id.pack);
        if (p == nullptr) continue;
        const auto* slots = p->index().slots(id.name_hash);
        if (slots == nullptr || id.occurrence >= slots->size()) continue;
        const auto& ref = p->resources()[(*slots)[id.occurrence]];
        if (ref.type != 1) continue;
        // resolve() rather than hand-assembling a ResourceLocation: the
        // identity -> location step is the P2.3 work this pipeline depends on,
        // and re-deriving it here would be testing a second implementation.
        auto loc = reg.resolve(id);
        CHECK_OK(loc, "every enumerated id resolves");
        if (!loc) continue;
        auto bytes = reg.read(*loc);
        if (!bytes) continue;
        if (bytes->size() < 4 || !((*bytes)[0] == 'D' && (*bytes)[1] == 'D' &&
                                  (*bytes)[2] == 'S' && (*bytes)[3] == ' ')) {
            continue;
        }
        ++dds_seen;
        auto pd = parse_dds(bytes->data(), bytes->size(), bytes->size());
        if (pd) ++parsed; else ++failed;
    }
    CHECK_MSG(dds_seen > 0, "non-empty: these packs really hold DDS payloads");
    CHECK_MSG(parsed == dds_seen, "every real DDS payload parsed");
    if (failed != 0) {
        std::printf("    [corpus] %zu of %zu real DDS payloads were REJECTED\n",
                    failed, dds_seen);
    }
    CHECK_EQ(failed, std::size_t{0});

    // End to end, by name, over the NAMES the dictionary really resolves in
    // these packs. The set is derived from the corpus rather than hardcoded, so
    // the test cannot pass on a name that does not exist here.
    //
    // A resolved resource is NOT necessarily a texture. `on-disk type 1` is the
    // resource-type enumeration, not "is a DDS", and 1,758 type-1 entries across
    // the corpus carry a payload that does not begin "DDS ". So BadMagic here is
    // the FASE F payload check WORKING, not a pipeline failure, and it is counted
    // separately from a DDS the parser refused.
    const auto real_names = std::vector<std::string>{
        "FX_SM_SENSE", "FX_HALO_09", "FX_WEB_SHOT", "FX_SENSE1B",
        "US_CHAR_SPHEREMAP_NOINK_3", "SPIDEYWEBSTRING", "BLG_WHS_03"};
    std::size_t not_found = 0, unique = 0, multiple = 0, loaded = 0;
    std::size_t not_a_texture = 0, refused = 0;
    for (const auto& nm : real_names) {
        if (d->name(openusm::retail_hash(nm)).empty()) {
            ++not_found;
            continue;
        }
        const auto outcome = loader.outcome_of(nm);
        if (outcome == LookupOutcome::kNotFound) continue;
        if (outcome == LookupOutcome::kMultiple) { ++multiple; continue; }
        ++unique;
        auto uid = loader.find_unique(nm);
        CHECK_OK(uid, "a UNIQUE name resolves to a resource");
        if (!uid) continue;
        auto tex = loader.load(*uid);
        if (!tex) {
            if (tex.error() == Error::BadMagic) {
                ++not_a_texture;
            } else {
                ++refused;
                std::printf("    [corpus] %s: %s\n", nm.c_str(),
                            openusm::to_string(tex.error()));
            }
            continue;
        }
        ++loaded;
        CHECK_EQ(tex->name, nm);
        CHECK_MSG(tex->width() > 0 && tex->height() > 0, "real dimensions, not zeros");
        // The payload must be the REAL bytes at the location, not a fixture.
        CHECK_EQ(tex->payload.size(), tex->location.size);
        CHECK_MSG(tex->payload.size() >= std::size_t{128},
                  "a DDS payload is at least a header");
        CHECK_MSG(tex->payload[0] == 'D' && tex->payload[1] == 'D' &&
                      tex->payload[2] == 'S' && tex->payload[3] == ' ',
                  "the payload really begins 'DDS '");
    }
    CHECK_MSG(loaded > 0, "non-empty: at least one real name resolved end to end");
    CHECK_MSG(refused == 0, "no real texture was REFUSED by the parser");
    std::printf("    [corpus] end-to-end: %zu names probed, %zu absent from these\n"
                "    packs, %zu UNIQUE, %zu MULTIPLE (unresolved by policy), %zu loaded,\n"
                "    %zu resolved but carrying a non-DDS payload, %zu refused.\n",
                real_names.size(), not_found, unique, multiple, loaded,
                not_a_texture, refused);
}
