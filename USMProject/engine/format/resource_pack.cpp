#include "format/resource_pack.h"

namespace openusm::format {
namespace {

// Every read below goes through a bounded accessor. The point is that a short or
// hostile file produces an Error, never a read past the end and never a
// wrapped offset: the format layer must not be able to be talked into an
// out-of-bounds access by malformed input.
Result<std::uint32_t> read_u32_at(const std::uint8_t* data, std::size_t size,
                                  std::size_t at) noexcept {
    if (data == nullptr || at > size || size - at < 4) {
        return Error::TruncatedInput;
    }
    return static_cast<std::uint32_t>(data[at]) |
           (static_cast<std::uint32_t>(data[at + 1]) << 8) |
           (static_cast<std::uint32_t>(data[at + 2]) << 16) |
           (static_cast<std::uint32_t>(data[at + 3]) << 24);
}

Result<std::uint16_t> read_u16_at(const std::uint8_t* data, std::size_t size,
                                  std::size_t at) noexcept {
    if (data == nullptr || at > size || size - at < 2) {
        return Error::TruncatedInput;
    }
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[at]) |
                                      (static_cast<std::uint16_t>(data[at + 1]) << 8));
}

}  // namespace

Result<ResourcePackHeader> parse_resource_pack_header(const std::uint8_t* data,
                                                      std::size_t size) noexcept {
    // SIZE is checked before the null pointer, deliberately. An empty
    // std::vector may or may not hand back a non-null data() pointer, so
    // checking the pointer first would make the error code for an empty file
    // depend on the standard library's mood. Checking the size first makes it
    // deterministically BadSize, and every read below is still bounds-checked
    // anyway, so a null pointer with a large declared size cannot get through.
    if (size < kResourcePackHeaderSize) {
        return Error::BadSize;
    }
    if (data == nullptr) {
        return Error::TruncatedInput;
    }
    ResourcePackHeader h;
    for (int i = 0; i < 5; ++i) {
        auto v = read_u32_at(data, size, static_cast<std::size_t>(i) * 4u);
        if (!v) {
            return v.error();
        }
        h.versions[i] = *v;
    }
    auto f14 = read_u32_at(data, size, 0x14);
    if (!f14) {
        return f14.error();
    }
    h.field_14 = *f14;
    auto d_off = read_u32_at(data, size, 0x18);
    if (!d_off) {
        return d_off.error();
    }
    h.directory_offset = *d_off;
    auto rdm = read_u32_at(data, size, 0x1C);
    if (!rdm) {
        return rdm.error();
    }
    h.res_dir_mash_size = *rdm;
    auto f20 = read_u32_at(data, size, 0x20);
    if (!f20) {
        return f20.error();
    }
    h.field_20 = *f20;
    auto f24 = read_u32_at(data, size, 0x24);
    if (!f24) {
        return f24.error();
    }
    h.field_24 = *f24;
    auto f28 = read_u32_at(data, size, 0x28);
    if (!f28) {
        return f28.error();
    }
    h.field_28 = *f28;
    return h;
}

Result<ResourceMashHeader> parse_resource_mash_header(const std::uint8_t* data,
                                                      std::size_t size,
                                                      std::size_t at) noexcept {
    if (data == nullptr) {
        return Error::TruncatedInput;
    }
    // at > size is checked before the subtraction, so a huge `at` cannot wrap.
    if (at > size || size - at < kGenericMashHeaderSize) {
        return Error::TruncatedInput;
    }
    ResourceMashHeader m;
    auto key = read_u32_at(data, size, at);
    if (!key) {
        return key.error();
    }
    m.safety_key = *key;
    auto f4 = read_u32_at(data, size, at + 4);
    if (!f4) {
        return f4.error();
    }
    m.field_4 = *f4;
    auto f8 = read_u32_at(data, size, at + 8);
    if (!f8) {
        return f8.error();
    }
    m.field_8 = *f8;
    auto cid = read_u16_at(data, size, at + 12);
    if (!cid) {
        return cid.error();
    }
    m.class_id = *cid;
    auto fe = read_u16_at(data, size, at + 14);
    if (!fe) {
        return fe.error();
    }
    m.field_e = *fe;
    return m;
}

Result<ResourceDirectoryEntry> parse_resource_directory_entry(
    const std::uint8_t* data, std::size_t size, std::size_t at,
    std::uint32_t entry_offset) noexcept {
    if (data == nullptr) {
        return Error::TruncatedInput;
    }
    if (at > size || size - at < kResourceEntrySize) {
        return Error::TruncatedInput;
    }
    ResourceDirectoryEntry e;
    e.entry_offset = entry_offset;
    auto n = read_u32_at(data, size, at);
    if (!n) {
        return n.error();
    }
    e.name_hash = *n;
    auto w1 = read_u32_at(data, size, at + 4);
    if (!w1) {
        return w1.error();
    }
    e.type_and_size = *w1;
    auto r = read_u32_at(data, size, at + 8);
    if (!r) {
        return r.error();
    }
    e.rel_offset = *r;
    return e;
}

}  // namespace openusm::format
