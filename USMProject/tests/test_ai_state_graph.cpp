// Synthetic cases validate software only. Corpus cases use explicitly selected
// generic type-55 directory rows and independent Python-audit population facts.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::parse_ai_state_graph;

namespace {

void put(std::vector<std::uint8_t>& b, std::size_t off, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i)
        b.at(off + i) = static_cast<std::uint8_t>(value >> (i * 8u));
}

// Two identical states, one base_state and an identical field_1C image.
// Absolute geometry is hand specified, independent of the production walker.
std::vector<std::uint8_t> fixture() {
    // 52-byte header, 8 slots, 2*64 states, 32 base vector, 64 re-image.
    std::vector<std::uint8_t> b(284, 0);
    put(b, 0, 0x12345678); put(b, 4, 55);
    put(b, 8, 0x1C001ACE); put(b, 12, 2); put(b, 20, 2);
    put(b, 0x1C, 0x1C001ACE); put(b, 0x20, 0x1C001ACE);
    put(b, 0x24, 1); put(b, 0x2C, 1);
    // state0@60 = 24-byte image + 24-byte descriptor + 4-byte slot + 12-byte param.
    put(b, 64, 0x1C001ACE); put(b, 68, 0xCDCDCD01);
    put(b, 72, 0xAABBCCDD); put(b, 80, 0x217);
    put(b, 88, 1); put(b, 92, 0x1C001ACE); put(b, 96, 1);
    put(b, 100, 1); put(b, 112, 0xDEADBEEF);
    put(b, 116, 2); put(b, 120, 0xABCDEF);
    std::copy_n(b.begin() + 60, 64, b.begin() + 124);
    put(b, 192, 0x13C); put(b, 196, 0xFEED); put(b, 208, 0xBEEF);
    std::copy_n(b.begin() + 60, 64, b.begin() + 220);
    return b;
}

std::vector<std::uint8_t> typed_fixture() {
    // 52 header + 4 slot + 24 state + 24 PDA + 32 slots + 96 records
    // + 32 fixedstring + 12 vector + 8 variance = 284.
    std::vector<std::uint8_t> b(284, 0);
    put(b, 4, 55); put(b, 12, 1); put(b, 60, 1);
    put(b, 84, 8); put(b, 88, 1); put(b, 92, 8);
    const std::array<std::size_t, 8> offsets{{136, 148, 160, 172, 216, 240, 260, 272}};
    const std::array<std::size_t, 8> ends{{148, 160, 172, 216, 240, 260, 272, 284}};
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        put(b, offsets[i], 0x100u + static_cast<std::uint32_t>(i));
        put(b, offsets[i] + 4, static_cast<std::uint32_t>(i));
        put(b, offsets[i] + 8, 0xAAu + static_cast<std::uint32_t>(i));
        std::fill(b.begin() + static_cast<std::ptrdiff_t>(offsets[i] + 12),
                  b.begin() + static_cast<std::ptrdiff_t>(ends[i]),
                  static_cast<std::uint8_t>(0xA0u + i));
    }
    return b;
}

}  // namespace

OPENUSM_TEST(AiStateGraph, nested_stream_ranges_and_duplicate_reimage_matches) {
    const auto b = fixture();
    const auto graph = parse_ai_state_graph(b.data(), b.size());
    CHECK_OK(graph, "hand specified nested fixture");
    CHECK_EQ(graph->states.size(), std::size_t{2});
    CHECK_EQ(graph->cursor_after_states, std::size_t{188});
    CHECK_EQ(graph->states[0].range.offset, std::size_t{60});
    CHECK_EQ(graph->states[0].range.size, std::size_t{64});
    CHECK_EQ(graph->states[0].params[0].value_bits, 0xDEADBEEFu);
    CHECK_EQ(graph->base_states[0].range.offset, std::size_t{192});
    CHECK_EQ(graph->base_states[0].words[4], 0xBEEFu);
    CHECK_TRUE(graph->field_1c.has_value());
    CHECK_EQ(graph->field_1c->range.offset, std::size_t{220});
    CHECK_EQ(graph->field_1c_matches, (std::vector<std::size_t>{0, 1}));
}

OPENUSM_TEST(AiStateGraph, all_param_types_preserve_raw_tails_and_own_input) {
    auto b = typed_fixture();
    auto graph = parse_ai_state_graph(b.data(), b.size());
    CHECK_OK(graph, "all eight parameter types");
    const std::array<std::size_t, 8> lengths{{0, 0, 0, 32, 12, 8, 0, 0}};
    CHECK_EQ(graph->states[0].params.size(), std::size_t{8});
    std::fill(b.begin(), b.end(), 0);
    for (std::size_t i = 0; i < 8; ++i) {
        const auto& p = graph->states[0].params[i];
        CHECK_EQ(p.type, static_cast<std::uint32_t>(i));
        CHECK_EQ(p.value_bits, 0x100u + static_cast<std::uint32_t>(i));
        CHECK_EQ(p.tail_size, lengths[i]);
        for (std::size_t j = 0; j < p.tail_size; ++j)
            CHECK_EQ(p.tail[j], static_cast<std::uint8_t>(0xA0u + i));
    }
}

OPENUSM_TEST(AiStateGraph, every_truncated_prefix_and_extra_byte_is_refused) {
    for (const auto& b : {fixture(), typed_fixture()}) {
        for (std::size_t size = 0; size < b.size(); ++size)
            CHECK_FALSE(parse_ai_state_graph(b.data(), size).has_value());
        auto extra = b; extra.push_back(0);
        CHECK_ERR(parse_ai_state_graph(extra.data(), extra.size()), Error::BadSize, "exact end");
    }
    CHECK_ERR(parse_ai_state_graph(nullptr, 100), Error::TruncatedInput, "null pointer");
}

OPENUSM_TEST(AiStateGraph, negative_and_excessive_counts_fail_before_allocation) {
    for (const auto offset : {12u, 0x24u, 88u}) {
        auto b = fixture(); put(b, offset, 0xFFFFFFFF);
        CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::NegativeSize, "signed count");
        put(b, offset, 65537);
        CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::BadSize, "reader count limit");
    }
}

OPENUSM_TEST(AiStateGraph, unknown_param_type_and_null_param_data_are_refused) {
    auto b = fixture(); put(b, 116, 8);
    CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::ValidationFailed, "unknown type");
    b = fixture(); put(b, 92, 0);
    CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::ValidationFailed, "nonempty null array");
}

OPENUSM_TEST(AiStateGraph, outer_pointer_slots_and_domain_are_validated) {
    for (const auto off : {52u, 188u}) {
        auto b = fixture(); put(b, off, 1);
        CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::ValidationFailed, "outer slots");
    }
    auto b = fixture(); put(b, 4, 56);
    CHECK_ERR(parse_ai_state_graph(b.data(), b.size()), Error::ValidationFailed, "generic type 55 only");
}

OPENUSM_TEST(AiStateGraph, tokens_are_presence_not_offsets_and_reimage_need_not_match) {
    auto b = fixture(); put(b, 64, 0xFFFFFFFF); put(b, 92, 0xFFFFFFFF);
    put(b, 232, 0x11111111);  // Different field_1C name; structural parse still valid.
    const auto graph = parse_ai_state_graph(b.data(), b.size());
    CHECK_OK(graph, "presence tokens are never followed as addresses");
    CHECK_TRUE(graph->field_1c_matches.empty());
}

OPENUSM_TEST(AiStateGraph, unaligned_input_and_null_optional_fields) {
    auto b = fixture(); b.insert(b.begin(), 0xFF);
    CHECK_OK(parse_ai_state_graph(b.data() + 1, b.size() - 1), "byte reads tolerate unaligned input");
    std::vector<std::uint8_t> empty(52, 0); put(empty, 4, 55);
    const auto graph = parse_ai_state_graph(empty.data(), empty.size());
    CHECK_OK(graph, "empty structural graph");
    CHECK_TRUE(graph->states.empty());
    CHECK_FALSE(graph->field_1c.has_value());
    std::vector<std::uint8_t> one(80, 0); put(one, 4, 55); put(one, 12, 1);
    const auto null_params = parse_ai_state_graph(one.data(), one.size());
    CHECK_OK(null_params, "state with null params and no optional reimage");
    CHECK_TRUE(null_params->states[0].params.empty());
    CHECK_FALSE(null_params->states[0].param_array_words.has_value());
}

OPENUSM_TEST(AiStateGraphCorpus, ch_vwr_exact_end_population_matches_python_audit) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ASG evidence");
    const auto files = openusm::fs::list_directory(root);
    if (!files) std::printf("ASG corpus: packs=0 rows=0 parsed=0 enumeration_failed=1\n");
    CHECK_OK(files, "explicit corpus directory");
    std::size_t packs = 0, rows = 0, parsed = 0, errors = 0, bases = 0;
    std::size_t identical = 0, first_matches = 0, mary_jane = 0;
    bool mary_jane_control = false;
    std::array<std::size_t, 8> param_types{};
    std::array<std::size_t, 4> base_counts{};
    for (const auto& f : *files) {
        const auto filename = f.path.substr(f.path.find_last_of("/\\") + 1);
        if (f.is_directory || filename.rfind("CH_VWR_", 0) != 0 ||
            openusm::fs::extension_of(f.path) != ".PCPACK") continue;
        ++packs;
        const auto bytes = openusm::fs::read_file(f.path);
        if (!bytes) { ++errors; continue; }
        const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) { ++errors; continue; }
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != 55) continue;
            ++rows;
            if (row.payload_offset > bytes->size() || row.payload_size == 0 ||
                row.payload_size > std::uint64_t{bytes->size()} - row.payload_offset) {
                ++errors; continue;
            }
            const auto* data = bytes->data() + static_cast<std::size_t>(row.payload_offset);
            const auto graph = parse_ai_state_graph(data, row.payload_size);
            if (!graph) {
                std::printf("ASG failed: %s generic-row=%zu error=%s\n", filename.c_str(),
                            row.vector_index, openusm::to_string(graph.error()));
                ++errors; continue;
            }
            ++parsed;
            if (graph->header_words[0] != row.name_hash) ++errors;
            bases += graph->base_states.size();
            if (graph->base_states.size() < base_counts.size())
                ++base_counts[graph->base_states.size()];
            else ++errors;
            if (!graph->field_1c_matches.empty()) ++identical;
            if (std::find(graph->field_1c_matches.begin(), graph->field_1c_matches.end(), 0)
                != graph->field_1c_matches.end()) ++first_matches;
            for (const auto& st : graph->states) {
                for (const auto& p : st.params) {
                    ++param_types[p.type];
                    if (std::memcmp(p.tail.data(), data + p.range.offset + 12, p.tail_size) != 0)
                        ++errors;
                }
            }
            if (filename == "CH_VWR_MARY_JANE.PCPACK" && row.name_hash == 4006904058u) {
                ++mary_jane;
                mary_jane_control = row.payload_size == 760 && graph->states.size() == 9 &&
                    graph->cursor_after_states == 664 && graph->base_states.size() == 1 &&
                    graph->base_states[0].range.offset == 668 &&
                    graph->base_states[0].words[0] == 0x13C && graph->field_1c.has_value() &&
                    graph->field_1c->range.offset == 696 && graph->field_1c->range.size == 64 &&
                    graph->states[0].words[3] == 0x220906E7;
            }
        }
    }
    // Positive controls and all denominators precede population assertions.
    std::printf("ASG corpus: packs=%zu rows=%zu parsed=%zu errors=%zu base_states=%zu "
                "reimage_matches=%zu state0_matches=%zu mary_jane=%zu\n", packs, rows, parsed,
                errors, bases, identical, first_matches, mary_jane);
    CHECK_EQ(packs, std::size_t{44});
    CHECK_EQ(rows, std::size_t{313});
    CHECK_EQ(parsed, rows);
    CHECK_EQ(errors, std::size_t{0});
    CHECK_EQ(bases, std::size_t{240});
    CHECK_EQ(identical, rows);
    CHECK_EQ(first_matches, std::size_t{133});
    CHECK_EQ(mary_jane, std::size_t{1});
    CHECK_TRUE(mary_jane_control);
    CHECK_EQ(base_counts, (std::array<std::size_t, 4>{{113, 167, 26, 7}}));
    CHECK_EQ(param_types, (std::array<std::size_t, 8>{{1136, 1199, 5303, 103, 0, 0, 0, 0}}));
}

OPENUSM_TEST(BaseAi, rejects_truncated_tail_and_invalid_vector) {
    using openusm::format::parse_base_ai;
    std::vector<std::uint8_t> bytes(88, 0);
    put(bytes, 72, 4);  // Arena size, then four alignment bytes.
    put(bytes, 80, 0xcafef00d);
    put(bytes, 84, 0x15badbad);
    const auto ai = parse_base_ai(bytes.data(), bytes.size());
    CHECK_OK(ai, "minimal BASE_AI");
    CHECK_FALSE(ai->combo.has_value());
    CHECK_EQ(ai->arena.offset, std::size_t{80});
    CHECK_EQ(ai->arena.size, std::size_t{4});
    for (std::size_t size = 0; size < bytes.size(); ++size)
        CHECK_FALSE(parse_base_ai(bytes.data(), size).has_value());
    auto trailing = bytes;
    trailing.push_back(0);
    CHECK_ERR(parse_base_ai(trailing.data(), trailing.size()), Error::BadSize, "trailing byte");
    put(bytes, 0x18, 0xffffffffu);
    CHECK_ERR(parse_base_ai(bytes.data(), bytes.size()), Error::NegativeSize, "signed vector count");
    put(bytes, 0x18, 1);
    CHECK_ERR(parse_base_ai(bytes.data(), bytes.size()), Error::ValidationFailed, "missing data token");
    put(bytes, 0x18, 0);
    put(bytes, 84, 0);
    CHECK_ERR(parse_base_ai(bytes.data(), bytes.size()), Error::BadMagic, "end sentry");
}

OPENUSM_TEST(BaseAiCorpus, all_type56_payloads_match_independent_walk) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for BASE_AI evidence");
    using namespace openusm::format;
    const auto files = openusm::fs::list_directory(root);
    CHECK_OK(files, "explicit corpus directory");
    std::size_t packs = 0, rows = 0, parsed = 0, errors = 0, combos = 0, keys = 0, params = 0;
    std::size_t moves = 0, chains = 0, weapons = 0, hashes = 0, strings = 0, links = 0;
    std::size_t telegraphs = 0, integers = 0;
    bool boomerang = false, mary_jane = false;
    for (const auto& file : *files) {
        if (file.is_directory || openusm::fs::extension_of(file.path) != ".PCPACK") continue;
        ++packs;
        const auto bytes = openusm::fs::read_file(file.path);
        if (!bytes) { ++errors; continue; }
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) { ++errors; continue; }
        const auto filename = file.path.substr(file.path.find_last_of("/\\") + 1);
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != 56) continue;
            ++rows;
            const auto payload = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!payload) { ++errors; continue; }
            const auto ai = parse_base_ai(payload->data, payload->size);
            if (!ai) {
                ++errors;
                std::printf("BASE_AI failed: %s row=%zu error=%s\n", filename.c_str(), row.vector_index,
                            openusm::to_string(ai.error()));
                continue;
            }
            ++parsed;
            params += ai->params.size();
            for (const auto* graph : {&ai->base_graphs, &ai->locomotion_graphs}) {
                keys += graph->size();
                for (const auto& key : *graph) if (key.key_type != 55) ++errors;
            }
            if (ai->combo) {
                ++combos;
                moves += ai->combo->moves.size();
                chains += ai->combo->chains.size();
                weapons += ai->combo->weapons.size / 0x24;
                hashes += ai->combo->hashes.size();
                for (const auto& move : ai->combo->moves) {
                    if (move.string.size) ++strings;
                    links += move.links.size / 0x14;
                }
                for (const auto& chain : ai->combo->chains) {
                    telegraphs += chain.telegraphs.size / 0xc;
                    integers += chain.integers.size / 4;
                }
            }
            if (filename == "CH_VWR_BOOMERANG.PCPACK" && row.name_hash == 1851067770u) {
                boomerang = ai->combo && ai->combo->image.offset == 396 &&
                    ai->combo->image.size == 1400 && ai->arena.offset == 1808 && ai->arena.size == 3012 &&
                    ai->base_graphs.size() == 3 && ai->locomotion_graphs.size() == 2 &&
                    ai->params.size() == 13 && ai->combo->moves.size() == 4 && ai->combo->chains.size() == 4;
            }
            if (filename == "CH_VWR_MARY_JANE.PCPACK" && row.name_hash == 2257578998u) {
                mary_jane = !ai->combo && ai->base_graphs.size() == 1 &&
                    ai->base_graphs.front().name_hash == 4006904058u &&
                    ai->arena.offset == 96 && ai->arena.size == 288;
            }
        }
    }
    std::printf("BASE_AI corpus: packs=%zu rows=%zu parsed=%zu errors=%zu combos=%zu keys=%zu "
                "boomerang=%d mary_jane=%d\n", packs, rows, parsed, errors, combos, keys,
                boomerang, mary_jane);
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(rows, std::size_t{229});
    CHECK_EQ(parsed, rows);
    CHECK_EQ(errors, std::size_t{0});
    CHECK_TRUE(boomerang && mary_jane);
    CHECK_EQ(combos, std::size_t{163});
    CHECK_EQ(keys, std::size_t{1634});
    CHECK_EQ(params, std::size_t{3189});
    CHECK_EQ(moves, std::size_t{1687});
    CHECK_EQ(chains, std::size_t{814});
    CHECK_EQ(weapons, std::size_t{196});
    CHECK_EQ(hashes, std::size_t{698});
    CHECK_EQ(strings, std::size_t{323});
    CHECK_EQ(links, std::size_t{2328});
    CHECK_EQ(telegraphs, std::size_t{202});
    CHECK_EQ(integers, std::size_t{2025});
}
