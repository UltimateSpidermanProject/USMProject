#include "world/als_zip_physics.h"

#include "test_harness.h"

#include <cstdint>
#include <optional>

namespace {

namespace als = ::openusm::world::als;

constexpr std::uint32_t fields[8]{0u, 4u, 0x200u, 0x204u, 0x800u, 0x804u, 0xA00u, 0xA04u};
constexpr std::uint32_t others = ~0xA04u;
constexpr std::uint32_t sentinel = 0x7FC0ABCDu;  // preserve arbitrary raw payloads

OPENUSM_TEST(ZipPhysics, activation_saves_and_sets_only_three_bits) {
    for (const auto bits : fields) {
        const als::ZipPhysicsWords before{others | bits, sentinel};
        const auto activation = als::activate_zip_physics(before);
        CHECK(activation);
        CHECK_EQ(activation->physics.flags_0c, others | 0x800u);
        CHECK_EQ(activation->physics.word_a4, (bits & 4u) ? 0u : sentinel);
        CHECK_EQ(activation->saved.bit_200, (bits & 0x200u) != 0u);
        CHECK_EQ(activation->saved.bit_004, (bits & 4u) != 0u);
        CHECK_EQ(activation->saved.bit_800, (bits & 0x800u) != 0u);
        CHECK_EQ(before.flags_0c, others | bits);
        CHECK_EQ(before.word_a4, sentinel);

        const auto restored = als::deactivate_zip_physics(activation->physics, activation->saved);
        CHECK(restored);
        CHECK_EQ(restored->flags_0c, before.flags_0c);
        CHECK_EQ(restored->word_a4, (bits & 4u) ? 0u : sentinel);
    }
}

OPENUSM_TEST(ZipPhysics, deactivation_preserves_changes_made_by_owner) {
    // All 8 entry combinations x 8 live combinations. For each unrelated bit
    // check that the new value survives in both directions. In particular a
    // changed 0x200 or 0x800 alone must never clear +0xA4.
    for (const auto start : fields) {
        for (const auto live : fields) {
            for (std::uint32_t one = 1u; one != 0u; one <<= 1u) {
                if ((others & one) == 0u) continue;
                const auto activation = als::activate_zip_physics(als::ZipPhysicsWords{start | one, 0u});
                CHECK(activation);
                CHECK_EQ(activation->physics.flags_0c, one | 0x800u);
                const auto changed = others ^ one;
                const als::ZipPhysicsWords current{live | changed, sentinel};
                const auto result = als::deactivate_zip_physics(current, activation->saved);
                CHECK(result);
                CHECK_EQ(result->flags_0c, start | changed);
                CHECK_EQ(result->word_a4, ((start ^ live) & 4u) ? 0u : sentinel);
                CHECK_EQ(current.flags_0c, live | changed);
                CHECK_EQ(current.word_a4, sentinel);
            }
        }
    }
}

OPENUSM_TEST(ZipPhysics, missing_physics_and_owners_keep_separate_state) {
    CHECK_EQ(als::kZipDeactivatePlaybackSpeed, 1.0f);
    CHECK(!als::activate_zip_physics(std::nullopt));
    CHECK(!als::deactivate_zip_physics(std::nullopt, std::nullopt));
    const auto a = als::activate_zip_physics(als::ZipPhysicsWords{0x204u, 1u});
    const auto b = als::activate_zip_physics(als::ZipPhysicsWords{0x8800u, 2u});
    CHECK(a);
    CHECK(b);
    CHECK(!als::deactivate_zip_physics(std::nullopt, a->saved));
    CHECK(!als::deactivate_zip_physics(a->physics, std::nullopt));
    const auto first = als::deactivate_zip_physics(a->physics, a->saved);
    const auto second = als::deactivate_zip_physics(b->physics, b->saved);
    CHECK(first);
    CHECK(second);
    CHECK_EQ(first->flags_0c, 0x204u);
    CHECK_EQ(first->word_a4, 0u);
    CHECK_EQ(second->flags_0c, 0x8800u);
    CHECK_EQ(second->word_a4, 2u);
}

}  // namespace
