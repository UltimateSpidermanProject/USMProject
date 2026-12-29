// token_def_list (engine/format/token_def), CITY_ARENA "city_arena" type 44.

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/token_def.h"
#include "core/retail_string_hash.h"
#include "test_harness.h"

namespace fmt = openusm::format;

namespace {
std::vector<std::uint8_t> synthetic() {
    std::vector<std::uint32_t> words{0, 2, 0, 2, 0};
    for (int type = 0; type < 9; ++type) words.push_back(type == 4 || type == 2 ? 1 : 0);
    words.insert(words.end(), {0, 0});  // pointer slots
    const auto token = [&](std::uint32_t length, float x, std::uint32_t type, std::uint32_t id) {
        words.insert(words.end(), {0, length, 0x15BADBAD, 0});
        for (const float v : {x, 2.0f, 3.0f}) {
            std::uint32_t bits;
            std::memcpy(&bits, &v, 4);
            words.push_back(bits);
        }
        words.insert(words.end(), {type, 7, id, 0, 0});
    };
    token(4, 10.0f, 2, 5);
    words.insert(words.end(), {0x44434241, 0});  // "ABCD" and its NUL
    token(0, 20.0f, 4, 0xCDCD0006);
    std::vector<std::uint8_t> out(words.size() * 4);
    std::memcpy(out.data(), words.data(), out.size());
    return out;
}
}  // namespace

OPENUSM_TEST(TokenDef, records_with_and_without_a_name) {
    auto data = synthetic();
    const auto tokens = fmt::parse_token_defs(data.data(), data.size());
    CHECK_EQ(tokens.size(), std::size_t{2});
    if (tokens.size() != 2) return;
    CHECK_TRUE(tokens[0].name == "ABCD" && tokens[0].type == 2 && tokens[0].id == 5);
    CHECK_TRUE(tokens[1].name.empty() && tokens[1].type == 4 && tokens[1].number == 7 && tokens[1].id == 6);
    CHECK_EQ(tokens[1].position[0], 20.0f);
    data[0x14 + 4 * 4] = 2;  // the per-type counts must agree
    CHECK_TRUE(fmt::parse_token_defs(data.data(), data.size()).empty());
    CHECK_TRUE(fmt::parse_token_defs(nullptr, 0).empty());
}

OPENUSM_TEST(TokenDefCorpus, city_arena_lists_281_tokens) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA.PCPACK");
    std::ifstream in(std::filesystem::path(root) / "CITY_ARENA.PCPACK", std::ios::binary);
    const std::vector<std::uint8_t> pack(std::istreambuf_iterator<char>(in), {});
    const auto directory = fmt::parse_pcpack_directory(pack.data(), pack.size());
    CHECK_TRUE(static_cast<bool>(directory));
    if (!directory) return;
    std::vector<fmt::TokenDef> tokens;
    for (const auto& row : directory->generic_entries)
        if (row.key_type == fmt::kTokenDefResource && row.name_hash == openusm::retail_hash("city_arena"))
            if (const auto view = fmt::pcpack_payload_view(pack.data(), pack.size(), row))
                tokens = fmt::parse_token_defs(view->data, view->size);
    CHECK_EQ(tokens.size(), std::size_t{281});
    const auto count = [&](int type) {
        std::size_t n = 0;
        for (const auto& token : tokens) n += token.type == type;
        return n;
    };
    CHECK_EQ(count(4), std::size_t{55});
    CHECK_EQ(count(5), std::size_t{19});
    CHECK_EQ(count(6), std::size_t{16});
    CHECK_EQ(count(8), std::size_t{1});
    for (std::size_t i = 0; i < tokens.size(); ++i) CHECK_EQ(tokens[i].id, static_cast<std::int16_t>(i));
}
