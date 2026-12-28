#include "file_system.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
// NOMINMAX keeps the Windows headers from defining min/max macros, which
// collide with std::min/std::max everywhere else in this file.
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

#include "core/log.h"

namespace openusm::fs {
namespace {

namespace stdfs = std::filesystem;

// ---------------------------------------------------------------------------
// Path encoding.
//
// openusm passes paths around as UTF-8 std::string everywhere. On Windows the
// std::filesystem native path type is wchar_t (UTF-16), so both directions need
// a real transcode.
//
// std::filesystem::u8path() and path::u8string() are the obvious choices and
// are both on their way out: u8path is deprecated in C++20 and removed in C++23,
// u8string returns a different type in C++20 than in C++17. Spelling the
// conversion out here means the behaviour does not depend on which standard and
// which library are in use, and it costs two Win32 calls.
//
// The non-Windows branch is a no-op wrapper: POSIX paths are already bytes.
// ---------------------------------------------------------------------------
stdfs::path to_path(const std::string& path) {
#if defined(_WIN32)
    if (path.empty()) return stdfs::path();
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, path.c_str(),
                                           static_cast<int>(path.size()),
                                           nullptr, 0);
    if (need <= 0) {
        // Not valid UTF-8. Fall back to a byte-for-byte widening so a
        // non-UTF-8 path still resolves rather than silently becoming empty.
        return stdfs::path(std::wstring(path.begin(), path.end()));
    }
    std::wstring wide(static_cast<std::size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, path.c_str(),
                          static_cast<int>(path.size()), wide.data(), need);
    return stdfs::path(std::move(wide));
#else
    return stdfs::path(path);
#endif
}

std::string to_utf8(const stdfs::path& path) {
#if defined(_WIN32)
    const std::wstring& wide = path.native();
    if (wide.empty()) return {};
    const int need = ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                           static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string utf8(static_cast<std::size_t>(need), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                          static_cast<int>(wide.size()), utf8.data(), need,
                          nullptr, nullptr);
    return utf8;
#else
    return path.string();
#endif
}

}  // namespace

bool exists(const std::string& path) {
    std::error_code ec;
    return stdfs::exists(to_path(path), ec) && !ec;
}

bool is_directory(const std::string& path) {
    std::error_code ec;
    return stdfs::is_directory(to_path(path), ec) && !ec;
}

bool is_regular_file(const std::string& path) {
    std::error_code ec;
    return stdfs::is_regular_file(to_path(path), ec) && !ec;
}

Result<std::uint64_t> file_size(const std::string& path) {
    std::error_code ec;
    const auto n = stdfs::file_size(to_path(path), ec);
    if (ec) {
        OPENUSM_ERROR("file_size(%s) failed: %s", path.c_str(), ec.message().c_str());
        return Error::ReadFailed;
    }
    return static_cast<std::uint64_t>(n);
}

Result<std::vector<std::uint8_t>> read_file(const std::string& path) {
    std::error_code ec;
    if (!stdfs::exists(to_path(path), ec) || ec) {
        OPENUSM_ERROR("read_file: '%s' not found", path.c_str());
        return Error::FileNotFound;
    }
    if (stdfs::is_directory(to_path(path), ec)) {
        OPENUSM_ERROR("read_file: '%s' is a directory", path.c_str());
        return Error::ReadFailed;
    }

    // Read via the stream API rather than file_size + a second open, so a file
    // that grows or shrinks between the two calls cannot desynchronise us.
    std::ifstream ifs(to_path(path), std::ios::binary);
    if (!ifs) {
        OPENUSM_ERROR("read_file: cannot open '%s'", path.c_str());
        return Error::ReadFailed;
    }

    ifs.seekg(0, std::ios::end);
    const std::streamoff end = ifs.tellg();
    if (end < 0) {
        OPENUSM_ERROR("read_file: cannot size '%s'", path.c_str());
        return Error::ReadFailed;
    }
    ifs.seekg(0, std::ios::beg);

    std::vector<std::uint8_t> out(static_cast<std::size_t>(end));
    if (end > 0) {
        // std::streamoff is 64-bit; std::streamsize is the signed type
        // istream::read actually takes. A file bigger than INT_MAX cannot be
        // described by a single read() call, so reject rather than truncate the
        // count and silently read the wrong number of bytes.
        constexpr long long kMaxRead = 0x7FFFFFFFLL;
        if (end > kMaxRead) {
            return Error::FileTooLarge;
        }
        ifs.read(reinterpret_cast<char*>(out.data()),
                 static_cast<std::streamsize>(end));
        // A short read is normal for special files (pipes, some virtual
        // devices); truncate to what we actually got rather than failing.
        out.resize(static_cast<std::size_t>(ifs.gcount()));
    }
    return out;
}

Result<void> write_file(const std::string& path, const void* data, std::size_t size) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        OPENUSM_ERROR("write_file: cannot open '%s' for writing", path.c_str());
        return Error::ReadFailed;
    }
    if (size > 0) {
        ofs.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    if (!ofs) {
        OPENUSM_ERROR("write_file: short write to '%s'", path.c_str());
        return Error::ReadFailed;
    }
    return Ok{};
}

Result<std::vector<FileInfo>> list_directory(const std::string& path) {
    std::error_code ec;
    if (!stdfs::is_directory(to_path(path), ec) || ec) {
        OPENUSM_ERROR("list_directory: '%s' is not a directory", path.c_str());
        return Error::FileNotFound;
    }

    std::vector<FileInfo> out;
    for (stdfs::directory_iterator it(to_path(path), ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        FileInfo info;
        std::error_code ec2;
        info.path = to_utf8(it->path());
        info.size = it->is_regular_file(ec2) ? it->file_size(ec2) : 0;
        info.is_directory = it->is_directory(ec2);
        out.push_back(std::move(info));
    }
    return out;
}

Result<std::vector<std::string>> list_files_recursive(const std::string& root) {
    std::error_code ec;
    if (!stdfs::exists(to_path(root), ec) || ec) {
        return Error::FileNotFound;
    }
    if (!stdfs::is_directory(to_path(root), ec)) {
        return Error::ReadFailed;
    }

    std::vector<std::string> out;
    stdfs::recursive_directory_iterator it(to_path(root), ec), end;
    if (ec) return Error::ReadFailed;
    while (it != end) {
        const bool regular = it->is_regular_file(ec);
        if (ec) return Error::ReadFailed;
        if (regular) {
            out.push_back(to_utf8(it->path()));
        }
        it.increment(ec);
        if (ec) return Error::ReadFailed;
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string extension_of(const std::string& path) {
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = path.substr(dot);
    for (char& c : ext) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return ext;
}

}  // namespace openusm::fs
