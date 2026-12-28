#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "core/file_system.h"

namespace openusm::asset_tool {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

[[noreturn]] inline void fail(const std::string& text) { throw std::runtime_error(text); }

inline Bytes read(const fs::path& path) {
    auto bytes = openusm::fs::read_file(path.u8string());
    if (!bytes) fail(path.u8string() + ": " + openusm::to_string(bytes.error()));
    return std::move(*bytes);
}

inline bool within(const fs::path& path, const fs::path& root) {
    // Component comparison, not a string prefix (foo != foo-elsewhere).
    auto p = path.begin();
    for (auto r = root.begin(); r != root.end(); ++r, ++p) {
        if (p == path.end()) return false;
#ifdef _WIN32
        if (_wcsicmp(p->c_str(), r->c_str()) != 0) return false;
#else
        if (*p != *r) return false;
#endif
    }
    return true;
}

inline fs::path safe_output(const fs::path& requested) {
    const auto result = fs::weakly_canonical(fs::absolute(requested));
    const auto temp = fs::canonical(fs::temp_directory_path());
    const auto repository = fs::weakly_canonical(fs::u8path(OPENUSM_REPOSITORY_ROOT));
    if (result == temp || !within(result, temp) || within(result, repository)) {
        fail("output must be inside the OS temporary directory and outside the repository");
    }
    // Also covers relocated checkouts and Windows binaries cross-built under
    // WSL, whose compiled source spelling may not be a Windows drive path.
    for (auto ancestor = result.parent_path(); !ancestor.empty();) {
        if (fs::exists(ancestor / ".git")) fail("output must stay outside a repository checkout");
        const auto parent = ancestor.parent_path();
        if (parent == ancestor) break;
        ancestor = parent;
    }
    if (fs::exists(fs::symlink_status(result))) fail("output already exists; choose a new path");
    if (!fs::is_directory(result.parent_path())) fail("output parent directory does not exist");
    return result;
}

// Exclusive creation: never truncates an existing original, even by hard link.
inline void write_new(const fs::path& path, const std::uint8_t* data, std::size_t size) {
#ifdef _WIN32
    const int fd = _wopen(path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                          _S_IREAD | _S_IWRITE);
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
#endif
    if (fd < 0) fail("cannot create new output: " + path.u8string());
    bool ok = true;
    std::size_t done = 0;
    while (done < size) {
        const auto chunk = static_cast<unsigned>(std::min(size - done, std::size_t{1} << 20));
#ifdef _WIN32
        const auto count = _write(fd, data + done, chunk);
#else
        const auto count = ::write(fd, data + done, chunk);
#endif
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { ok = false; break; }
        done += static_cast<std::size_t>(count);
    }
#ifdef _WIN32
    if (_close(fd) != 0) ok = false;
#else
    if (::close(fd) != 0) ok = false;
#endif
    if (!ok) {
        fs::remove(path);
        fail("output write failed: " + path.u8string());
    }
}

inline void write_new(const fs::path& path, const std::string& text) {
    write_new(path, reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

}  // namespace openusm::asset_tool
