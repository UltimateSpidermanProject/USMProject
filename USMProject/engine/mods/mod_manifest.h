// NATIVE: data-only mod format. Independent of the viewer and OS.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::mods {
struct Json {
    enum Type { null_value, boolean, number, string, array, object } type = null_value;
    std::size_t line = 1;
    std::string value;
    std::vector<Json> items;
    std::map<std::string, Json, std::less<>> fields;
    const Json* find(std::string_view key) const;
    const Json& at(std::string_view key) const;
};
// Throws std::runtime_error with file:line and expectation. No partial reads.
Json parse_json(std::string_view bytes, const std::string& file);
struct Change {
    std::string kind, target, file, pack;
    std::uint32_t hash = 0;
};
struct Manifest {
    std::string id, name, version, author, type, mode = "replace", character;
    std::map<std::string,std::string> description;
    std::vector<std::string> tags, editions, requires_ids, incompatible, load_after;
    std::vector<Change> changes;
    std::string describe(const std::string& language) const;
};
std::string lower(std::string_view name);
std::string pack_key(std::string_view pack);
std::uint32_t resource_hash(std::string_view name);
bool valid_id(std::string_view id);
bool safe_relative(std::string_view name);
Manifest parse_manifest(std::string_view bytes, const std::string& file = "mod.json");
} // namespace openusm::mods
