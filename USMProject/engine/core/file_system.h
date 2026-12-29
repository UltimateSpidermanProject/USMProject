// ---------------------------------------------------------------------------
// openusm - minimal filesystem abstraction
//
// The retail engine reaches the filesystem through `nfl`, whose PS2 build has an
// ISO9660 backend — VERIFIED, from the literal `nfl_iso9660_find failure for %s`
// in /SLUS_212.85. On PC it goes through Win32.
//
// openusm needs only four operations, so it declares four and backs them with
// std::filesystem. That keeps tools portable and keeps the retail file layer out
// of the engine.
//
// Deliberately NOT modelled yet:
//   * the retail pack/PAK virtual filesystem (a container presented as paths) —
//     see engine/format/ when that parser lands;
//   * `os_file system is locked; no file access allowed` (VERIFIED retail
//     literal) — a re-entrancy lock is a real retail behaviour and is UNKNOWN
//     in detail, so it is not faked here.
//
// No asset path is ever embedded in the engine; callers pass paths in.
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::fs {

struct FileInfo {
    std::string path;
    std::uint64_t size = 0;
    bool is_directory = false;
};

[[nodiscard]] bool exists(const std::string& path);
[[nodiscard]] bool is_directory(const std::string& path);
[[nodiscard]] bool is_regular_file(const std::string& path);
[[nodiscard]] Result<std::uint64_t> file_size(const std::string& path);

[[nodiscard]] Result<std::vector<std::uint8_t>> read_file(const std::string& path);

[[nodiscard]] Result<void> write_file(const std::string& path,
                                      const void* data,
                                      std::size_t size);

[[nodiscard]] Result<std::vector<FileInfo>> list_directory(const std::string& path);

// Lists files under `root`, recursively, sorted by path. Symlinks are not
// followed. Returns only regular files.
[[nodiscard]] Result<std::vector<std::string>> list_files_recursive(
    const std::string& root);

// Extension including the dot, upper-cased; empty when there is none.
// `.PCPACK` -> ".PCPACK". Used for asset-type dispatch by the tools.
[[nodiscard]] std::string extension_of(const std::string& path);

}  // namespace openusm::fs