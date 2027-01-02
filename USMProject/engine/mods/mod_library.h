// NATIVE: platform-independent mod discovery, preferences and resolved order.
#pragma once
#include "mod_manifest.h"
#include <filesystem>
#include <functional>
#include <optional>

namespace openusm::mods {
enum class Level { warning, conflict, error };
struct Issue {
    Level level;
    std::string message;
};
struct Entry {
    Manifest mod;
    std::filesystem::path dir;
    bool requested = false;
    bool equipped = false;
    bool applied() const { return active() && (mod.mode!="add" || equipped); }
    std::vector<Issue> findings;
    std::vector<Issue> fixed;
    bool broken() const;
    bool active() const { return requested && !broken(); }
    void issue(Level level, const std::string& text);
};
struct State {
    std::vector<std::string> order, enabled;
    bool editing = false;
    std::vector<std::string> worn{};
};
using Known = std::function<std::optional<bool>(const Change&)>;
struct Library {
    std::vector<Entry> entries;
    std::vector<std::string> notices;
    std::string edition;
    bool editing = false;
    void resolve(const Known& known = {});
    void move(std::size_t index, int direction);
    State state() const;
    const Change* lookup(std::string_view kind, std::uint32_t hash, std::string_view pack,
                         const Entry** owner = nullptr) const;
};
std::size_t file_limit(const std::string& kind);
std::filesystem::path checked_file(const std::filesystem::path& dir, const std::string& name, std::size_t limit);
std::string read_data(const std::filesystem::path& dir, const std::string& name, std::size_t limit);
Library discover(const std::filesystem::path& root, const std::string& edition,
                 const State& state = {}, bool disabled = false, const Known& known = {},
                 const std::vector<std::string_view>& excluded = {});
State load_state(const std::filesystem::path& storage);
void save_state(const std::filesystem::path& storage, const State& state, bool hidden);
bool previous_crash(const std::filesystem::path& storage);
void mark_running(const std::filesystem::path& storage, bool active, bool hidden);
} // namespace openusm::mods
