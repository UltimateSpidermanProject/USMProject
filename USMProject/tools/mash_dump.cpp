// ---------------------------------------------------------------------------
// openusm - mash_dump
//
// Host-side inspector for retail mash assets. Reads a mash image from disk,
// validates the generic_mash_header byte-for-byte against the layout openusm
// reproduces, and prints the derived cursor positions.
//
// This is the first vertical slice end to end:
//     host tool  ->  byte-exact format parser  ->  self-contained engine module
//
// It reads assets the user supplies. No asset path is baked in and no retail
// asset is written, copied or redistributed.
//
// Usage:
//     mash_dump <file> [--hexdumpsize N] [--no-hexdump]
//     mash_dump --list <directory>          list candidate mash files
//
// Exit codes: 0 ok, 1 usage error, 2 read error, 3 validation failure.
// ---------------------------------------------------------------------------
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/byte_reader.h"
#include "core/file_system.h"
#include "core/log.h"
#include "core/result.h"
#include "core/string_hash.h"
#include "format/generic_mash.h"
#include "format/mash_info_struct.h"

namespace {

constexpr int kExitOk = 0;
constexpr int kExitUsage = 1;
constexpr int kExitRead = 2;
constexpr int kExitValidation = 3;

// Extensions seen in the retail install that are candidate mash images.
// VERIFIED from the retail install inventory and the PS2 string table:
//   .pcmash / .ps2mash / .xbmash / .gcmash and the *meshdef companions.
bool looks_like_mash(const std::string& path) {
    const std::string ext = openusm::fs::extension_of(path);
    return ext == ".PCMASH" || ext == ".PS2MASH" || ext == ".XBMASH" ||
           ext == ".GCMASH" || ext == ".MESHDEF" || ext == ".SKELETON";
}

// ---------------------------------------------------------------------------
// Container discrimination.
//
// A mash image and a resource pack are BOTH little-endian blobs that begin
// with 16 or more readable bytes, and a mash header is only 0x10 long, so
// "the file is big enough" is not a discriminator. Without one, this tool
// cheerfully reads a .PCPACK as a mash and prints a confident, wholly
// meaningless report -- safety key MISMATCH, payload_size 1.3 GB from a 4 KB
// file, a header full of ASCII. That happened, and it is worse than a refusal
// because every line of it looks like a finding.
//
// resource_pack_header is VALIDATE_SIZE(..., 0x2C) (src/resource_pack_header.cpp:13)
// and is laid out as 5 version dwords then 6 int32s. The decisive field is
// directory_offset at 0x18: retail asserts the directory's generic_mash_header
// sits at pack_file_header + directory_offset
// (src/resource_pack_streamer.cpp:712), and every one of the 618 shipped packs
// carries 0x30. VERIFIED across all 618.
//
// This lives in the tool rather than in engine/format/ on purpose: P0 extracts
// one format (the mash), and a pack extractor is a P1 deliverable. Identifying
// the container so the tool can refuse correctly is a bug fix, not a second
// extraction.
// ---------------------------------------------------------------------------
constexpr std::size_t kPackHeaderSize = 0x2C;
constexpr std::uint32_t kPackDirectoryOffsetField = 0x18;

bool looks_like_resource_pack(const std::vector<std::uint8_t>& image) {
    if (image.size() < kPackHeaderSize) return false;
    std::uint32_t directory_offset = 0;
    std::memcpy(&directory_offset, image.data() + kPackDirectoryOffsetField,
                sizeof(directory_offset));
    return directory_offset == 0x30u;
}

void explain_resource_pack(const std::string& path,
                           const std::vector<std::uint8_t>& image) {
    std::uint32_t versions[5] = {0, 0, 0, 0, 0};
    std::memcpy(versions, image.data(), sizeof(versions));
    std::int32_t rest[6] = {0, 0, 0, 0, 0, 0};
    std::memcpy(rest, image.data() + 0x14, sizeof(rest));

    std::fprintf(stderr,
                 "'%s' is a resource PACK, not a mash image.\n"
                 "\n"
                 "  It opens with resource_pack_header (%zu bytes,\n"
                 "  VALIDATE_SIZE 0x2C at src/resource_pack_header.cpp:13):\n"
                 "    version tuple   : %u, %u, %u, %u, %u\n"
                 "    field_14        : %d\n"
                 "    directory_offset: 0x%X   <- the directory's\n"
                 "                                 generic_mash_header\n"
                 "                                 lives here\n"
                 "    res_dir_mash_size: %d\n"
                 "    field_20/24/28  : %d, %d, %d\n"
                 "\n"
                 "  A mash dump of this file would be meaningless. The pack\n"
                 "  directory itself is a mash; open it at directory_offset.\n",
                 path.c_str(), kPackHeaderSize, versions[0], versions[1],
                 versions[2], versions[3], versions[4], rest[0],
                 static_cast<unsigned>(rest[1]), rest[2], rest[3], rest[4],
                 rest[5]);
}

int usage(const char* argv0) {
    std::fprintf(stderr,
                 "usage:\n"
                 "  %s <file> [--hexdumpsize N] [--no-hexdump]\n"
                 "  %s --list <directory>\n",
                 argv0, argv0);
    return kExitUsage;
}

void print_hexdump(const char* label, const std::uint8_t* data,
                   std::size_t size, std::size_t limit) {
    const std::size_t n = size < limit ? size : limit;
    std::printf("\n%s (%zu bytes%s):\n", label, n, n < size ? ", truncated" : "");
    for (std::size_t i = 0; i < n; i += 16) {
        std::printf("  %08zX  ", i);
        for (std::size_t j = 0; j < 16; ++j) {
            if (i + j < n) {
                std::printf("%02X ", data[i + j]);
            } else {
                std::printf("   ");
            }
        }
        std::printf(" |");
        for (std::size_t j = 0; j < 16 && i + j < n; ++j) {
            const std::uint8_t c = data[i + j];
            std::printf("%c", (c >= 0x20 && c < 0x7F) ? c : '.');
        }
        std::printf("|\n");
    }
}

int list_mash_files(const std::string& directory) {
    auto files = openusm::fs::list_files_recursive(directory);
    if (!files) {
        std::fprintf(stderr, "cannot list '%s': %s\n", directory.c_str(),
                     openusm::to_string(files.error()));
        return kExitRead;
    }

    std::size_t count = 0;
    std::size_t total_bytes = 0;
    for (const auto& f : files.value()) {
        if (!looks_like_mash(f)) continue;
        auto size = openusm::fs::file_size(f);
        const std::uint64_t n = size ? size.value() : 0;
        std::printf("%12llu  %s\n", static_cast<unsigned long long>(n),
                    f.c_str());
        ++count;
        total_bytes += static_cast<std::size_t>(n);
    }
    std::printf("\n%zu file(s), %zu bytes total\n", count, total_bytes);
    return count == 0 ? kExitValidation : kExitOk;
}

int dump(const std::string& path, std::size_t hexdump_size,
         bool want_hexdump) {
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) {
        std::fprintf(stderr, "cannot read '%s': %s\n", path.c_str(),
                     openusm::to_string(bytes.error()));
        return kExitRead;
    }
    std::vector<std::uint8_t>& image = bytes.value();

    // Refuse a container we know is not a mash, BEFORE printing anything that
    // could be mistaken for a result. See the note above looks_like_resource_pack.
    if (looks_like_resource_pack(image)) {
        explain_resource_pack(path, image);
        return kExitValidation;
    }

    // ---- header ----------------------------------------------------------
    if (image.size() < openusm::mash::kGenericMashHeaderSize) {
        std::fprintf(stderr,
                     "'%s' is %zu bytes, too small for a %zu-byte mash "
                     "header\n",
                     path.c_str(), image.size(),
                     openusm::mash::kGenericMashHeaderSize);
        return kExitValidation;
    }

    openusm::mash::GenericMashHeader header{};
    std::memcpy(&header, image.data(), sizeof(header));

    // Positive evidence that this IS a mash, not merely that it is big enough.
    //
    // `field_8` is an END offset (get_mash_data() is `this + field_8`, and every
    // branch of parse_generic_mash_init subtracts sizeof(header) from it), so for
    // any real mash it must fall strictly inside the file and past the header.
    // This is a structural invariant of the extracted parser, not a heuristic.
    //
    // It matters because the alternative is confidently reporting nonsense. Given
    // a 2,510-byte C source file, this tool used to print "payload_size
    // 1969189977 bytes" and a safety-key mismatch, which reads exactly like a
    // finding and is nothing of the kind.
    // field_8 is a signed 32-bit field but a negative value is impossible for a
    // real end offset, so widen once and keep the unsigned type for the
    // comparisons and for the diagnostics.
    const auto field_8 = static_cast<std::uint32_t>(header.field_8);
    const std::size_t end_offset = field_8;
    if (end_offset <= openusm::mash::kGenericMashHeaderSize ||
        end_offset > image.size()) {
        std::fprintf(stderr,
                     "'%s' does not look like a mash image.\n"
                     "\n"
                     "  A mash header's field_8 is the payload END offset, so it\n"
                     "  must lie in (0x%X, file size]. Here it is 0x%X (%u) against a\n"
                     "  %lu-byte file.\n"
                     "\n"
                     "  Refusing to dump it: every derived number below would be\n"
                     "  arithmetic on a coincidence.\n",
                     path.c_str(),
                     static_cast<unsigned>(openusm::mash::kGenericMashHeaderSize),
                     field_8, field_8,
                     static_cast<unsigned long>(image.size()));
        return kExitValidation;
    }

    std::printf("file            : %s\n", path.c_str());
    std::printf("size            : %zu bytes\n", image.size());
    std::printf("extension       : %s\n",
                openusm::fs::extension_of(path).c_str());
    std::printf("\ngeneric_mash_header (0x10 bytes, little-endian):\n");
    std::printf("  safety_key    : 0x%08X\n", header.safety_key);
    std::printf("  field_4       : 0x%08X  flags%s%s%s\n", header.field_4,
                header.is_flagged(openusm::mash::kFlagClassed) ? " CLASSED" : "",
                header.is_flagged(openusm::mash::kFlagInUse) ? " IN_USE" : "",
                header.is_flagged(0x20000000u) ? " 0x20000000" : "");
    std::printf("  field_8       : %d  (0x%X) payload END offset\n",
                header.field_8, static_cast<unsigned>(header.field_8));
    std::printf("  class_id      : %u\n",
                static_cast<unsigned>(header.get_class_id()));
    std::printf("  field_E       : 0x%04X%s\n", header.field_E,
                (header.field_E & openusm::mash::kSkeletonIfcFlag)
                    ? "  (skeleton ifc)"
                    : "");

    // ---- derived quantities ---------------------------------------------
    const std::uint32_t expected_key = header.generate_safety_key();
    std::printf("\nderived:\n");
    std::printf("  safety_key check      : %s (stored 0x%08X, computed 0x%08X)\n",
                header.safety_key == expected_key ? "MATCH" : "MISMATCH",
                header.safety_key, expected_key);
    std::printf("  mashed vtable sentinel : 0x%08X (bytes %02X %02X %02X %02X)\n",
                openusm::mash::kMashVTable, openusm::mash::kMashVTableVal[0],
                openusm::mash::kMashVTableVal[1],
                openusm::mash::kMashVTableVal[2],
                openusm::mash::kMashVTableVal[3]);

    auto payload = header.payload_size();
    if (payload) {
        std::printf("  payload_size           : %zu bytes (field_8 - 0x10)\n",
                    payload.value());
        if (payload.value() + openusm::mash::kGenericMashHeaderSize !=
            image.size()) {
            std::printf("  note                   : payload ends at 0x%lX but the "
                        "file is 0x%lX bytes (trailing data, or the mash is "
                        "embedded in a larger container)\n",
                        static_cast<unsigned long>(
                            payload.value() +
                            openusm::mash::kGenericMashHeaderSize),
                        static_cast<unsigned long>(image.size()));
        }
    } else {
        std::printf("  payload_size           : INVALID (%s)\n",
                    openusm::to_string(payload.error()));
    }

    // ---- parser dry run --------------------------------------------------
    // Walks the payload with the extracted MashInfoStruct so the tool exercises
    // the same code the engine will.
    if (payload) {
        openusm::mash::MashInfoStruct info(
            image.data(), static_cast<std::int32_t>(image.size()));
        auto first = info.read_from_buffer(
            static_cast<std::int32_t>(
                std::min<std::size_t>(payload.value(), 0x40)),
            /*align=*/4);
        if (first) {
            std::printf("\nMashInfoStruct walk:\n");
            std::printf("  cursor after first read : %d bytes\n",
                        info.buffer_size_used());
            std::printf("  remaining               : %d bytes\n",
                        info.bytes_remaining());
        } else {
            std::printf("\nMashInfoStruct walk: rejected (%s)\n",
                        openusm::to_string(first.error()));
        }
    }

    std::printf("\nUSMProject StringHash of the path (NOT the retail hash):\n");
    std::printf("  hash_string_view        : 0x%08X\n", openusm::hash_string_view(path));
    std::printf("  hash_string_view_ci     : 0x%08X\n", openusm::hash_string_view_ci(path));

    if (want_hexdump) {
        print_hexdump("\nheader + first payload bytes", image.data(),
                      image.size(), hexdump_size);
    }

    // A mismatched safety key is worth reporting but is not fatal: the retail
    // loader only asserts, and some assets in the wild are unpacked in place.
    return header.safety_key == expected_key ? kExitOk : kExitValidation;
}

}  // namespace

int main(int argc, char** argv) {
    openusm::set_log_level(openusm::LogLevel::Warning);

    if (argc < 2) return usage(argv[0]);

    std::string path;
    std::size_t hexdump_size = 0x100;
    bool want_hexdump = true;

    int i = 1;
    if (std::strcmp(argv[i], "--list") == 0) {
        if (i + 1 >= argc) return usage(argv[0]);
        return list_mash_files(argv[i + 1]);
    }

    for (; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--no-hexdump") {
            want_hexdump = false;
        } else if (arg == "--hexdumpsize" && i + 1 < argc) {
            hexdump_size = std::strtoul(argv[++i], nullptr, 0);
        } else if (path.empty()) {
            path = arg;
        } else {
            std::fprintf(stderr, "unexpected argument '%s'\n", arg.c_str());
            return usage(argv[0]);
        }
    }

    if (path.empty()) return usage(argv[0]);
    return dump(path, hexdump_size, want_hexdump);
}
