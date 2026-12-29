// ---------------------------------------------------------------------------
// openusm - explicit pack prerequisite graph traversal
//
// SOURCE_CODE provenance: the amalgapak location's prerequisite slice supplies
// outgoing edges to its prerequisite packs. Breadth-first discovery and the
// returned edge order are native presentation choices; they establish no
// retail lookup, loading, resource selection, or execution order.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <vector>

#include "core/result.h"
#include "format/amalgapak.h"

namespace openusm::resource {

struct PackDependencyEdge {
    std::size_t source_location = 0;
    std::size_t target_location = 0;
    std::size_t prerequisite_index = 0;  // Global prerequisite-table index.
    std::size_t source_ordinal = 0;      // Zero-based within the source slice.
};

struct PackDependencyTraversal {
    // Includes the start node; each reachable location appears once in
    // breadth-first first-discovery order.
    std::vector<std::size_t> locations;
    // Sources follow the locations order above, with each source's outgoing
    // edges in serialized prerequisite order. Duplicate, self and cycle edges
    // are all retained, even when their target has already been discovered.
    std::vector<PackDependencyEdge> edges;
};

// Pure reachability over an owning metadata model; input is never modified.
// Each reachable source is processed once, with O(V + E) work and storage
// (V is the total location count, E the number of emitted reachable edges).
// There is no recursion, transitive-edge synthesis, or resource precedence.
//
// Because callers can construct or mutate Amalgapak directly, this validates
// the start index, resolved/raw prerequisite vector cardinality, and every
// reachable slice/target/full typed-key identity before returning a result.
// Unreachable slices and keys are not inspected; unused unresolved rows are
// allowed. Indices/spans fail with OffsetOutOfRange; cardinality, a used
// unresolved sentinel, or key disagreement fail with ValidationFailed.
[[nodiscard]] inline Result<PackDependencyTraversal> enumerate_pack_dependencies(
    const format::Amalgapak& amalgapak, std::size_t start) noexcept {
    const std::size_t location_count = amalgapak.locations.size();
    const std::size_t prerequisite_count = amalgapak.prerequisites.size();
    if (start >= location_count) return Error::OffsetOutOfRange;
    if (amalgapak.prerequisite_indices.size() != prerequisite_count) {
        return Error::ValidationFailed;
    }

    try {
        PackDependencyTraversal result;
        std::vector<std::uint8_t> discovered(location_count, 0);
        discovered[start] = 1;
        result.locations.push_back(start);

        // The discovery list is also the BFS queue. Read the source index by
        // value so appending another discovered node cannot invalidate it.
        for (std::size_t cursor = 0; cursor < result.locations.size(); ++cursor) {
            const std::size_t source = result.locations[cursor];
            const auto& location = amalgapak.locations[source];
            const auto raw_first = location.prerequisite_offset();
            const auto raw_count = location.prerequisite_count();
            // Match the parser's nonnegative signed slice domain without an
            // implementation-defined conversion of a malformed raw word.
            if ((raw_first & 0x80000000u) != 0 ||
                (raw_count & 0x80000000u) != 0) {
                return Error::OffsetOutOfRange;
            }
            const auto first = static_cast<std::size_t>(raw_first);
            const auto count = static_cast<std::size_t>(raw_count);
            if (first > prerequisite_count || count > prerequisite_count - first) {
                return Error::OffsetOutOfRange;
            }

            for (std::size_t ordinal = 0; ordinal < count; ++ordinal) {
                const std::size_t prerequisite_index = first + ordinal;
                const std::size_t target =
                    amalgapak.prerequisite_indices[prerequisite_index];
                if (target == format::kUnresolvedAmalgapakPrerequisite) {
                    return Error::ValidationFailed;
                }
                if (target >= location_count) return Error::OffsetOutOfRange;
                const auto& key = amalgapak.prerequisites[prerequisite_index];
                const auto& target_location = amalgapak.locations[target];
                if (key.name_hash != target_location.key_hash ||
                    key.key_type != target_location.key_type) {
                    return Error::ValidationFailed;
                }

                result.edges.push_back({source, target, prerequisite_index, ordinal});
                if (discovered[target] == 0) {
                    discovered[target] = 1;
                    result.locations.push_back(target);
                }
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    } catch (const std::length_error&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::resource
