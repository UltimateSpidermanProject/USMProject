#pragma once

// U22: the pause menu's message log (0x611BD0, vtable 0x8943D8): the hints
// that a big box showed, newest first. The entries are script text ids kept in
// the game variables, so they are saved with the game.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace openusm::world::pause {

inline constexpr std::size_t kLogCapacity = 0x80;       // 0x620270
inline constexpr int kLogVisibleRows = 8;               // +0xC4 .. +0xC8, texts left_01..08
inline constexpr std::string_view kLogNextVariable = "gv_message_log_next";    // 0x8944B4
inline constexpr std::string_view kLogTitleVariable = "gv_message_log_title";  // 0x894488
inline constexpr std::string_view kLogBodyVariable = "gv_message_log_body";    // 0x8944A0

class MessageLog {
public:
    struct Entry {
        std::int32_t title = 0, body = 0;  // script text ids
    };

    // 0x620250: a full log and an already logged body are ignored.
    bool record(std::int32_t title, std::int32_t body);
    [[nodiscard]] int count() const noexcept { return static_cast<int>(entries_.size()); }  // 0x611F90
    // Row 0 is the newest entry (0x631CAB: count - row - 1).
    [[nodiscard]] const Entry* row(int row) const noexcept;

    // The variables are float arrays; `at(name, index)` reads or writes one.
    using Get = std::function<float(std::string_view name, std::size_t index)>;
    using Set = std::function<void(std::string_view name, std::size_t index, float value)>;
    void load(const Get& at);
    void store(const Set& at) const;

private:
    std::vector<Entry> entries_;
};

}  // namespace openusm::world::pause
