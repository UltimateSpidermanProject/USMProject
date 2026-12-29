// Synthetic cases test view software; the separate corpus case checks only
// bounded byte access and population conservation, not payload semantics.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "core/file_system.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::GenericDirectoryEntry;
using openusm::format::TlDirectoryEntry;
using openusm::format::pcpack_payload_view;

namespace {

constexpr std::array<std::uint8_t, 8> kImage{{0x30, 0xE1, 0x62, 0x13,
                                           0xA4, 0x55, 0xB6, 0x77}};

void check_error(const openusm::Result<openusm::format::PcPackPayloadView>& result,
                 Error expected) {
    CHECK_FALSE(result);
    CHECK_EQ(result.error(), expected);
}

template <typename Row>
void check_borrowed_span() {
    Row row;
    row.payload_offset = 2;
    row.payload_relative = 0xFFFFFFFFu;  // Must not be rebased a second time.
    row.payload_size = 3;
    const auto view = pcpack_payload_view(kImage.data(), kImage.size(), row);
    CHECK_OK(view, "borrow interior bytes");
    CHECK_FALSE(view->empty());
    CHECK_EQ(view->data, kImage.data() + 2);
    CHECK_EQ(view->size, std::size_t{3});
    CHECK_EQ(view->data[0], std::uint8_t{0x62});
    CHECK_EQ(view->data[2], std::uint8_t{0xA4});
}

template <typename Row>
void check_exact_end() {
    Row row;
    row.payload_offset = 6;
    row.payload_size = 2;
    CHECK_OK(pcpack_payload_view(kImage.data(), kImage.size(), row), "last byte exactly at EOF");
    check_error(pcpack_payload_view(kImage.data(), kImage.size() - 1, row), Error::OffsetOutOfRange);
    row.payload_offset = kImage.size();
    row.payload_size = 1;
    check_error(pcpack_payload_view(kImage.data(), kImage.size(), row), Error::OffsetOutOfRange);
    row.payload_offset = 0;
    row.payload_size = static_cast<std::uint32_t>(kImage.size());
    CHECK_OK(pcpack_payload_view(kImage.data(), kImage.size(), row), "whole image span");
}

template <typename Row>
void check_zero_metadata() {
    Row row;
    row.payload_offset = std::numeric_limits<std::uint64_t>::max();
    row.payload_size = 0;
    const auto null_image = pcpack_payload_view(nullptr, 0, row);
    CHECK_OK(null_image, "empty identity requires no image or address calculation");
    CHECK_TRUE(null_image->empty());
    CHECK_TRUE(null_image->data == nullptr);
    CHECK_EQ(null_image->size, std::size_t{0});
    const auto image = pcpack_payload_view(kImage.data(), kImage.size(), row);
    CHECK_OK(image, "out-of-file empty offset must not form a pointer");
    CHECK_TRUE(image->data == nullptr);
    CHECK_EQ(image->size, std::size_t{0});
}

template <typename Row>
void check_null_and_empty_image() {
    Row row;
    row.payload_size = 1;
    check_error(pcpack_payload_view(nullptr, kImage.size(), row), Error::TruncatedInput);
    check_error(pcpack_payload_view(nullptr, 0, row), Error::TruncatedInput);
    check_error(pcpack_payload_view(kImage.data(), 0, row), Error::OffsetOutOfRange);
}

template <typename Row>
void check_wide_offsets() {
    Row row;
    row.payload_size = 1;
    for (const auto offset : {std::uint64_t{0x100000000ull},
                              std::numeric_limits<std::uint64_t>::max()}) {
        row.payload_offset = offset;
        check_error(pcpack_payload_view(kImage.data(), kImage.size(), row), Error::OffsetOutOfRange);
    }
    row.payload_offset = std::numeric_limits<std::uint64_t>::max() - 1;
    row.payload_size = 4;
    // Intentionally invalid span on both targets: no pointer is formed even
    // though image_size here is a synthetic SIZE_MAX, not a real allocation.
    check_error(pcpack_payload_view(kImage.data(), std::numeric_limits<std::size_t>::max(), row), Error::OffsetOutOfRange);
    row.payload_offset = 1;
    row.payload_size = std::numeric_limits<std::uint32_t>::max();
    check_error(pcpack_payload_view(kImage.data(), kImage.size(), row), Error::OffsetOutOfRange);
}

}  // namespace

OPENUSM_TEST(PcPackPayload, synthetic_both_domains_borrow_absolute_spans_without_copying) {
    check_borrowed_span<GenericDirectoryEntry>();
    check_borrowed_span<TlDirectoryEntry>();
}

OPENUSM_TEST(PcPackPayload, synthetic_exact_eof_passes_and_shortened_images_fail) {
    check_exact_end<GenericDirectoryEntry>();
    check_exact_end<TlDirectoryEntry>();
}

OPENUSM_TEST(PcPackPayload, synthetic_zero_sized_rows_form_no_pointer_even_without_an_image) {
    check_zero_metadata<GenericDirectoryEntry>();
    check_zero_metadata<TlDirectoryEntry>();
}

OPENUSM_TEST(PcPackPayload, synthetic_nonempty_null_or_empty_images_have_explicit_errors) {
    check_null_and_empty_image<GenericDirectoryEntry>();
    check_null_and_empty_image<TlDirectoryEntry>();
}

OPENUSM_TEST(PcPackPayload, synthetic_wide_offsets_and_lengths_cannot_wrap_or_narrow) {
    check_wide_offsets<GenericDirectoryEntry>();
    check_wide_offsets<TlDirectoryEntry>();
}

OPENUSM_TEST(PcPackPayloadCorpus, every_vector_row_yields_exact_borrowed_bytes_or_an_empty_view) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for the payload-view census");
    const auto paths = openusm::fs::list_files_recursive(root);
    CHECK_OK(paths, "explicit corpus path must enumerate");
    std::size_t packs = 0, parsed = 0, errors = 0, mismatches = 0;
    std::size_t generic = 0, tl = 0, nonempty_generic = 0, nonempty_tl = 0, empty = 0;
    std::uint64_t generic_bytes = 0, tl_bytes = 0;
    for (const auto& path : *paths) {
        if (openusm::fs::extension_of(path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(path);
        if (!image) { ++errors; continue; }
        const auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) { ++errors; continue; }
        ++parsed;
        const auto check_row = [&](const auto& row, std::size_t& nonempty,
                                   std::uint64_t& bytes) {
            const auto view = pcpack_payload_view(image->data(), image->size(), row);
            if (!view) { ++errors; return; }
            if (row.payload_size == 0) {
                ++empty;
                if (!view->empty() || view->data != nullptr) ++mismatches;
                return;
            }
            ++nonempty;
            bytes += row.payload_size;
            // Independent guard before the test itself forms an expected
            // pointer. Do not let a broken parser cause UB in the assertion.
            if (row.payload_offset > image->size() ||
                std::uint64_t{row.payload_size} > std::uint64_t{image->size()} - row.payload_offset) {
                ++mismatches;
                return;
            }
            if (view->size != row.payload_size || view->empty() ||
                view->data != image->data() + static_cast<std::size_t>(row.payload_offset)) ++mismatches;
        };
        generic += directory->generic_entries.size();
        tl += directory->tl_entries.size();
        for (const auto& row : directory->generic_entries) check_row(row, nonempty_generic, generic_bytes);
        for (const auto& row : directory->tl_entries) check_row(row, nonempty_tl, tl_bytes);
    }
    std::printf("PCPACK borrowed payloads: packs=%zu parsed=%zu generic=%zu tl=%zu "
                "nonempty_generic=%zu nonempty_tl=%zu empty=%zu generic_bytes=%llu "
                "tl_bytes=%llu errors=%zu mismatches=%zu\n", packs, parsed, generic, tl,
                nonempty_generic, nonempty_tl, empty, static_cast<unsigned long long>(generic_bytes),
                static_cast<unsigned long long>(tl_bytes), errors, mismatches);
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(parsed, packs);
    CHECK_EQ(generic, std::size_t{30501});
    CHECK_EQ(tl, std::size_t{87841});
    CHECK_EQ(nonempty_generic, std::size_t{30501});
    CHECK_EQ(nonempty_tl, std::size_t{16554});
    CHECK_EQ(empty, std::size_t{71287});
    CHECK_EQ(nonempty_generic + nonempty_tl + empty, std::size_t{118342});
    CHECK_EQ(generic_bytes, std::uint64_t{509439330});
    CHECK_EQ(tl_bytes, std::uint64_t{445754435});
    CHECK_EQ(errors, std::size_t{0});
    CHECK_EQ(mismatches, std::size_t{0});
}
