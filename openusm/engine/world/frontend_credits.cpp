#include "world/frontend_credits.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace openusm::world::credits {

std::string unescape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (c == '\\' && i + 1 < raw.size()) {
            const char next = raw[i + 1];
            if (next == '2') { out += '\x02'; ++i; continue; }
            if (next == 'f') { out += '\x0c'; ++i; continue; }
            // 0x633F25: any other "\x" pair is dropped whole.
            ++i;
            continue;
        }
        out += c;
    }
    return out;
}

std::vector<Line> parse(std::string_view text) {
    std::vector<Line> lines;
    std::size_t at = 0;
    while (at <= text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view row = text.substr(at, end - at);
        at = end + 1;
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1);
        if (const auto nul = row.find('\0'); nul != std::string_view::npos) row = row.substr(0, nul);
        Line line;
        while (row.size() > 2 && (row[0] == '\x0c' || row[0] == '\x02') && row[1] == '[') {
            const auto close = row.find(']', 2);
            if (close == std::string_view::npos) break;
            const std::string value(row.substr(2, close - 2));
            if (row[0] == '\x0c') line.font = static_cast<unsigned>(std::strtoul(value.c_str(), nullptr, 10));
            else line.scale = std::strtof(value.c_str(), nullptr);
            row.remove_prefix(close + 1);
        }
        line.text = std::string(row);
        lines.push_back(std::move(line));
        if (end == text.size()) break;
    }
    // A file ending in a line break has no line after it.
    if (!lines.empty() && lines.back().text.empty() && !text.empty() && text.back() == '\n') lines.pop_back();
    return lines;
}

float rate(float primary_axis, float secondary_axis) noexcept {
    float axis = primary_axis;
    if (std::fabs(axis) < kPrimaryAxisDeadzone) axis = secondary_axis;
    if (axis > kStickThreshold) return kFastForward;
    if (axis < -kStickThreshold) return kRewind;
    return kRate;
}

void Scroll::advance(float delta) noexcept {
    offset_ += delta;
    if (offset_ > kWindow) offset_ = kWindow;
    const float lowest = -(total_ + 2.0f * kWindow);  // 0x60A1E8: lines*height + 2*480
    if (offset_ < lowest) offset_ = lowest;
}

float Scroll::progress() const noexcept {
    if (total_ <= 0) return 1.0f;
    return std::clamp(-offset_ / total_, 0.0f, 1.0f);
}

}  // namespace openusm::world::credits
