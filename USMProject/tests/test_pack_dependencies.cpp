// Synthetic graph cases check software, not retail traversal/selection order.
// The Corpus case compares all starts against an independent Python BFS.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "core/file_system.h"
#include "resource/pack_dependencies.h"
#include "test_harness.h"

using openusm::resource::enumerate_pack_dependencies;

namespace {
openusm::format::Amalgapak graph_fixture() {
    openusm::format::Amalgapak graph;
    graph.locations.resize(6);
    // Same hash and same low type byte, distinct complete generic identities.
    for (std::size_t i = 0; i < graph.locations.size(); ++i) {
        auto& row = graph.locations[i];
        row.key_hash = 0x12345678u;
        row.key_type = 0x01000001u + (static_cast<std::uint32_t>(i) << 16);
        row.raw_words[0] = row.key_hash;
        row.raw_words[1] = row.key_type;
    }
    constexpr std::array<std::uint32_t, 6> first{{0, 3, 5, 7, 8, 8}};
    constexpr std::array<std::uint32_t, 6> count{{3, 2, 2, 1, 0, 1}};
    for (std::size_t i = 0; i < first.size(); ++i) {
        graph.locations[i].raw_words[8] = first[i];
        graph.locations[i].raw_words[9] = count[i];
    }
    // Diamond, repeated edge, a back edge to root, and unreachable self-cycle.
    constexpr std::array<std::size_t, 9> targets{{2, 1, 2, 3, 4, 4, 1, 0, 5}};
    for (const auto target : targets) {
        const auto& row = graph.locations[target];
        graph.prerequisites.push_back({row.key_hash, row.key_type});
        graph.prerequisite_indices.push_back(target);
    }
    return graph;
}

void check_edge(const openusm::resource::PackDependencyEdge& edge,
                std::size_t source, std::size_t target,
                std::size_t raw_index, std::size_t ordinal) {
    CHECK_EQ(edge.source_location, source);
    CHECK_EQ(edge.target_location, target);
    CHECK_EQ(edge.prerequisite_index, raw_index);
    CHECK_EQ(edge.source_ordinal, ordinal);
}

void hash_byte(std::uint64_t& hash, std::uint8_t byte) {
    hash = (hash ^ byte) * 1099511628211ull;
}

void hash_word(std::uint64_t& hash, std::size_t word) {
    // The corpus's location/count/index values are all <2^32. Canonical stream
    // uses explicit u32 little-endian so host size_t/endian cannot change it.
    for (std::size_t i = 0; i < 4; ++i)
        hash_byte(hash, static_cast<std::uint8_t>((word >> (i * 8u)) & 0xFFu));
}
}  // namespace

OPENUSM_TEST(PackDependencies, bfs_discovery_and_edges_have_explicit_independent_orders) {
    const auto graph = graph_fixture();
    const auto r = enumerate_pack_dependencies(graph, 0);
    CHECK_TRUE(r.has_value());
    CHECK_TRUE((r->locations == std::vector<std::size_t>{0, 2, 1, 4, 3}));
    CHECK_EQ(r->edges.size(), std::size_t{8});
    check_edge(r->edges[0], 0, 2, 0, 0);
    check_edge(r->edges[1], 0, 1, 1, 1);
    check_edge(r->edges[2], 0, 2, 2, 2);
    check_edge(r->edges[3], 2, 4, 5, 0);
    check_edge(r->edges[4], 2, 1, 6, 1);
    check_edge(r->edges[5], 1, 3, 3, 0);
    check_edge(r->edges[6], 1, 4, 4, 1);
    check_edge(r->edges[7], 3, 0, 7, 0);
}

OPENUSM_TEST(PackDependencies, isolated_start_and_self_cycle_are_distinct_results) {
    const auto graph = graph_fixture();
    const auto leaf = enumerate_pack_dependencies(graph, 4);
    CHECK_TRUE(leaf.has_value());
    CHECK_TRUE((leaf->locations == std::vector<std::size_t>{4}));
    CHECK_TRUE(leaf->edges.empty());
    const auto self = enumerate_pack_dependencies(graph, 5);
    CHECK_TRUE(self.has_value());
    CHECK_TRUE((self->locations == std::vector<std::size_t>{5}));
    CHECK_EQ(self->edges.size(), std::size_t{1});
    check_edge(self->edges[0], 5, 5, 8, 0);
}

OPENUSM_TEST(PackDependencies, shared_slices_keep_each_sources_stored_edges) {
    auto graph = graph_fixture();
    graph.locations[1].raw_words[8] = 0;
    graph.locations[1].raw_words[9] = 3;
    const auto r = enumerate_pack_dependencies(graph, 0);
    CHECK_TRUE(r.has_value());
    CHECK_TRUE((r->locations == std::vector<std::size_t>{0, 2, 1, 4}));
    CHECK_EQ(r->edges.size(), std::size_t{8});
    check_edge(r->edges[5], 1, 2, 0, 0);
    check_edge(r->edges[6], 1, 1, 1, 1);
    check_edge(r->edges[7], 1, 2, 2, 2);
}

OPENUSM_TEST(PackDependencies, empty_model_invalid_start_and_bad_vector_cardinality_fail) {
    const openusm::format::Amalgapak empty;
    CHECK_EQ(enumerate_pack_dependencies(empty, 0).error(), openusm::Error::OffsetOutOfRange);
    auto graph = graph_fixture();
    CHECK_EQ(enumerate_pack_dependencies(graph, graph.locations.size()).error(),
             openusm::Error::OffsetOutOfRange);
    graph.prerequisite_indices.pop_back();
    CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(), openusm::Error::ValidationFailed);
}

OPENUSM_TEST(PackDependencies, invalid_reachable_slices_are_checked_before_dereference) {
    for (const auto word : {std::size_t{8}, std::size_t{9}}) {
        for (const auto invalid : {std::uint32_t{0xFFFFFFFFu}, std::uint32_t{0x7FFFFFFFu}}) {
            auto graph = graph_fixture();
            graph.locations[0].raw_words[word] = invalid;
            CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(),
                     openusm::Error::OffsetOutOfRange);
        }
    }
    auto graph = graph_fixture();
    graph.locations[4].raw_words[8] = static_cast<std::uint32_t>(graph.prerequisites.size());
    CHECK_TRUE(enumerate_pack_dependencies(graph, 4).has_value());
    ++graph.locations[4].raw_words[8];
    CHECK_EQ(enumerate_pack_dependencies(graph, 4).error(), openusm::Error::OffsetOutOfRange);
}

OPENUSM_TEST(PackDependencies, unresolved_out_of_range_or_wrong_typed_targets_fail) {
    auto graph = graph_fixture();
    graph.prerequisite_indices[0] = openusm::format::kUnresolvedAmalgapakPrerequisite;
    CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(), openusm::Error::ValidationFailed);
    graph = graph_fixture();
    graph.prerequisite_indices[0] = graph.locations.size();
    CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(), openusm::Error::OffsetOutOfRange);
    graph = graph_fixture();
    graph.prerequisite_indices[0] = 1;  // Hash and low type byte match; full type differs.
    CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(), openusm::Error::ValidationFailed);
    graph = graph_fixture();
    graph.prerequisites[0].name_hash ^= 1u;
    CHECK_EQ(enumerate_pack_dependencies(graph, 0).error(), openusm::Error::ValidationFailed);
}

OPENUSM_TEST(PackDependencies, unused_rows_and_unreachable_bad_slices_are_not_interpreted) {
    auto graph = graph_fixture();
    graph.locations[5].raw_words[8] = 0xFFFFFFFFu;
    graph.prerequisite_indices[8] = openusm::format::kUnresolvedAmalgapakPrerequisite;
    graph.prerequisites[8].key_type = 0xFFFFFFFFu;
    const auto r = enumerate_pack_dependencies(graph, 0);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->locations.size(), std::size_t{5});
    CHECK_EQ(r->edges.size(), std::size_t{8});
    CHECK_EQ(enumerate_pack_dependencies(graph, 5).error(), openusm::Error::OffsetOutOfRange);
}

OPENUSM_TEST(PackDependencies, repeated_queries_are_stable_and_return_owned_positions) {
    auto graph = graph_fixture();
    const auto first = enumerate_pack_dependencies(graph, 0);
    const auto second = enumerate_pack_dependencies(graph, 0);
    CHECK_TRUE(first.has_value());
    CHECK_TRUE(second.has_value());
    CHECK_TRUE(first->locations == second->locations);
    CHECK_EQ(first->edges.size(), second->edges.size());
    for (std::size_t i = 0; i < first->edges.size(); ++i) {
        const auto& edge = second->edges[i];
        check_edge(first->edges[i], edge.source_location, edge.target_location,
                   edge.prerequisite_index, edge.source_ordinal);
    }
    graph = {};
    CHECK_EQ(first->locations[1], std::size_t{2});
    check_edge(first->edges[7], 3, 0, 7, 0);
}

OPENUSM_TEST(PackDependencies, a_long_chain_is_enumerated_without_recursion) {
    constexpr std::size_t count = 8192;
    openusm::format::Amalgapak graph;
    graph.locations.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto& row = graph.locations[i];
        row.key_hash = static_cast<std::uint32_t>(i);
        row.key_type = 25;
        row.raw_words[8] = static_cast<std::uint32_t>(i);
        row.raw_words[9] = i + 1 < count ? 1u : 0u;
        if (i + 1 < count) {
            graph.prerequisites.push_back({static_cast<std::uint32_t>(i + 1), 25});
            graph.prerequisite_indices.push_back(i + 1);
        }
    }
    const auto r = enumerate_pack_dependencies(graph, 0);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->locations.size(), count);
    CHECK_EQ(r->edges.size(), count - 1);
    CHECK_EQ(r->locations.back(), count - 1);
    check_edge(r->edges.back(), count - 2, count - 1, count - 2, 0);
}

OPENUSM_TEST(PackDependenciesCorpus, all_starts_match_an_independent_bfs_population_and_order) {
    const char* path = std::getenv("OPENUSM_AMALGAPAK");
    if (path == nullptr || *path == '\0')
        SKIP_AT("set OPENUSM_AMALGAPAK for the complete retail prerequisite graph");
    const auto image = openusm::fs::read_file(path);
    CHECK_TRUE(image.has_value());
    const auto graph = openusm::format::parse_amalgapak(image->data(), image->size());
    CHECK_TRUE(graph.has_value());
    std::size_t succeeded = 0, nodes = 0, edges = 0, failures = 0;
    std::array<std::size_t, 5> node_hist{};
    std::array<std::size_t, 4> edge_hist{};
    std::uint64_t hash = 14695981039346656037ull;
    constexpr char domain[] = "AMALGAPAK_BFS_V1";
    for (const char byte : domain) hash_byte(hash, static_cast<std::uint8_t>(byte));
    for (std::size_t start = 0; start < graph->locations.size(); ++start) {
        const auto r = enumerate_pack_dependencies(*graph, start);
        if (!r) { ++failures; continue; }
        ++succeeded;
        nodes += r->locations.size();
        edges += r->edges.size();
        if (r->locations.size() < node_hist.size()) ++node_hist[r->locations.size()];
        else ++failures;
        if (r->edges.size() < edge_hist.size()) ++edge_hist[r->edges.size()];
        else ++failures;
        hash_word(hash, start);
        hash_word(hash, r->locations.size());
        for (const auto node : r->locations) hash_word(hash, node);
        hash_word(hash, r->edges.size());
        for (const auto& edge : r->edges) {
            hash_word(hash, edge.source_location);
            hash_word(hash, edge.target_location);
        }
    }
    std::printf("pack dependency corpus: locations=%zu prerequisite_rows=%zu starts=%zu "
                "succeeded=%zu visited_nodes=%zu preserved_edges=%zu failures=%zu "
                "fnv1a64=%08x%08x\n", graph->locations.size(), graph->prerequisites.size(),
                graph->locations.size(), succeeded, nodes, edges, failures,
                static_cast<unsigned>(hash >> 32), static_cast<unsigned>(hash & 0xFFFFFFFFu));
    CHECK_EQ(graph->locations.size(), std::size_t{618});
    CHECK_EQ(graph->prerequisites.size(), std::size_t{617});
    CHECK_EQ(succeeded, std::size_t{618});
    CHECK_EQ(failures, std::size_t{0});
    CHECK_EQ(nodes, std::size_t{2049});
    CHECK_EQ(edges, std::size_t{1431});
    CHECK_TRUE((node_hist == std::array<std::size_t, 5>{{0, 1, 48, 324, 245}}));
    CHECK_TRUE((edge_hist == std::array<std::size_t, 4>{{1, 48, 324, 245}}));
    CHECK_EQ(hash, std::uint64_t{0x1503B87CFC822AE6ull});
}
