#include "format/pc_ifl.h"

#include <algorithm>
#include <charconv>

#include "core/retail_string_hash.h"

namespace openusm::format {

Result<std::vector<std::uint32_t>> parse_pc_ifl(std::string_view text) {
    constexpr std::size_t frame_limit = 1024;
    constexpr std::string_view whitespace = " \t\r";
    std::vector<std::uint32_t> frames;
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = text.substr(0,end);
        text.remove_prefix(end == text.npos ? text.size() : end+1);
        const auto first = line.find_first_not_of(whitespace);
        if (first == line.npos) continue;
        line.remove_prefix(first);
        line = line.substr(0,line.find_last_not_of(whitespace)+1);
        const auto split = line.find_first_of(whitespace);
        const auto filename = line.substr(0,split);
        const auto dot = filename.rfind('.');
        if (dot == filename.npos || !dot || filename.size() > 31) return Error::ValidationFailed;
        const auto basename = filename.substr(0,dot);
        const auto extension = retail_hash(filename.substr(dot));
        if ((extension != retail_hash(".tga") && extension != retail_hash(".dds")) ||
            !std::all_of(basename.begin(),basename.end(),[](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') || c == '_';
            })) return Error::ValidationFailed;
        // PC 0x773497..0x7734B8 reads an optional repeat count (default 1).
        // 0x7734BD and 0x7734FB cap the expanded array and copy the frame pointer.
        int repeat = 1;
        if (split != line.npos) {
            line.remove_prefix(line.find_first_not_of(whitespace,split));
            const auto parsed = std::from_chars(line.data(),line.data()+line.size(),repeat);
            if (parsed.ec != std::errc{} || parsed.ptr != line.data()+line.size()) return Error::ValidationFailed;
        }
        if (repeat <= 0) continue;
        const auto count = static_cast<std::size_t>(repeat);
        if (count > frame_limit-frames.size()) return Error::BadSize;
        frames.insert(frames.end(),count,retail_hash(basename));
    }
    if (frames.empty()) return Error::BadSize;
    return frames;
}

}  // namespace openusm::format
