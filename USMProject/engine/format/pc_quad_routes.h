#pragma once

// Optional diagnostic reader for the PC RGNPTHS records. No AI or scene side
// effects. The ordinary cell reader remains the authority for accepted data.
#include "format/pc_scene.h"

#include <cstddef>
#include <cstring>
#include <cstdint>
#include <map>
#include <iterator>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace openusm::format::quad {

struct Exit {
    std::uint16_t region = 0;
    std::uint16_t path = 0;
    std::uint16_t cell = 0; // relative to the source path, unlike cell neighbors
    std::uint16_t edge = 0;
    std::uint32_t flags = 0; // +8, only bits 0 and 1 have a known use
};

struct Path {
    std::size_t first = 0;
    std::size_t count = 0;
    PcWorldPoint low{},high{};
    std::vector<Exit> exits;

    [[nodiscard]] bool contains(std::size_t cell) const noexcept {
        return cell >= first && cell - first < count;
    }
};

struct Graph {
    std::uint32_t region = 0; // the QP id, NOT the index into the DSG
    std::vector<PcQuadPathCell> cells;
    std::vector<std::uint8_t> planes;
    std::map<std::uint16_t,Path> paths;
    std::size_t skipped_paths = 0;
    std::size_t skipped_exits = 0;
};

// The helpers below run only after parse_pc_quad_paths has checked the
// entire byte layout. No unaligned reads or serialized pointer dereferences.
namespace detail {
inline std::uint16_t le16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}
inline std::uint32_t le32(const std::uint8_t* p) noexcept {
    return le16(p) | (static_cast<std::uint32_t>(le16(p+2)) << 16);
}
inline float real(const std::uint8_t* p) noexcept {
    const auto bits=le32(p);
    float out=0.0f;
    static_assert(sizeof(out)==sizeof(bits));
    std::memcpy(&out,&bits,sizeof(out));
    return out;
}
inline bool in_range(std::size_t start, std::size_t count, std::size_t total) noexcept {
    return start <= total && count <= total - start;
}
} // namespace detail

[[nodiscard]] inline Result<Graph> read(const std::uint8_t* bytes, std::size_t size) noexcept {
    if (!bytes) return Error::TruncatedInput;
    auto parsed = parse_pc_quad_paths(bytes,size);
    if (!parsed) return parsed.error();
    try {
        Graph graph;
        graph.cells = std::move(*parsed);
        if (size == 4) return graph; // empty payload with tag 18
        if (size < 0x44) return Error::TruncatedInput;
        const auto* const header = bytes + 4;
        graph.region = detail::le32(header+0x0c);
        const std::size_t paths = detail::le32(header+0x14);
        const std::size_t cells = graph.cells.size();
        const std::size_t exits = detail::le32(header+0x34);
        // PC 0x46F08A/0x46EF47. The base parser checked each total before
        // multiplying by the stride, including the 12-byte section it skips.
        const auto* const raw_paths = header + 0x40;
        const auto* const raw_cells = raw_paths + paths * 0x34;
        const auto* const raw_exits = raw_cells + cells * 0x50;
        graph.planes.reserve(cells);
        for (std::size_t i=0; i<cells; ++i)
            graph.planes.push_back(raw_cells[i*0x50+0x4c]);

        // Ambiguous local ids or overlapping ranges cannot be used safely.
        // Reject those metadata rows only. Never drop cells or break ordinary
        // paths just because some destinations are currently unloaded.
        std::map<std::uint16_t,std::size_t> occurrences;
        for (std::size_t i=0; i<paths; ++i) {
            const auto* row = raw_paths + i*0x34;
            if (detail::le16(row+0x1c)==graph.region)
                ++occurrences[detail::le16(row+0x1e)];
        }
        using Ranges = std::map<std::size_t,std::size_t>;
        Ranges occupied_cells,occupied_exits;
        const auto overlaps = [](const Ranges& ranges, std::size_t first, std::size_t count) {
            if (!count) return false;
            // Both bounds were checked before addition. Test both tables
            // before committing either span, without scanning overlaps.
            const auto next = ranges.lower_bound(first);
            return (next!=ranges.end() && next->first<first+count) ||
                   (next!=ranges.begin() && std::prev(next)->second>first);
        };
        for (std::size_t i=0; i<paths; ++i) {
            const auto* row = raw_paths + i*0x34;
            const auto id = detail::le16(row+0x1e);
            const std::size_t x = detail::le32(row+0x20);
            const std::size_t c = detail::le32(row+0x24);
            const std::size_t nx = detail::le16(row+0x28);
            const std::size_t nc = detail::le16(row+0x2a);
            const std::size_t first = c/0x50;
            if (detail::le16(row+0x1c)!=graph.region || occurrences[id]!=1 ||
                c%0x50 || !detail::in_range(first,nc,cells) ||
                (nx && (x%12 || !detail::in_range(x/12,nx,exits))) ||
                overlaps(occupied_cells,first,nc) || overlaps(occupied_exits,x/12,nx)) {
                ++graph.skipped_paths;
                graph.skipped_exits += nx;
                continue;
            }
            if (nc) occupied_cells.emplace(first,first+nc);
            if (nx) occupied_exits.emplace(x/12,x/12+nx);
            auto& path = graph.paths[id];
            path.first = first;
            path.count = nc;
            for (std::size_t axis=0; axis<3; ++axis) {
                path.low[axis] = detail::real(row+axis*4);
                path.high[axis] = detail::real(row+12+axis*4);
            }
            path.exits.reserve(nx);
            for (std::size_t j=0; j<nx; ++j) {
                // PC 0x452470, 0x452600 and 0x4527C0. The first two words
                // identify the destination. The next two locate a source edge.
                const auto* p = raw_exits+x+j*12;
                const Exit candidate{detail::le16(p),detail::le16(p+2),detail::le16(p+4),
                                     detail::le16(p+6),detail::le32(p+8)};
                if (candidate.cell >= nc || candidate.edge >= 4) {
                    ++graph.skipped_exits;
                    continue;
                }
                path.exits.push_back(candidate);
            }
        }
        return graph;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    } catch (const std::length_error&) {
        return Error::BadSize;
    }
}

} // namespace openusm::format::quad

