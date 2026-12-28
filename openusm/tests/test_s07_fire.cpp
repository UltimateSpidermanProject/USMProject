// S07, PC corpus. Exercise the real table callback and paired fire zones in
// memory. No renderer, city script, combat simulation or damage substitution.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/open_city.h"

namespace {
using namespace openusm;
using namespace openusm::world;

OPENUSM_TEST(S07Fire, s07_table10_entry_exit_and_reentry) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS to the PC pack directory");
    std::map<std::string, OpenCity::Bytes> packs;
    OpenCity::Game game;
    game.resource = [&](const std::string& name, std::uint32_t hash, std::uint32_t kind)
            -> std::optional<OpenCity::Bytes> {
        auto [it, fresh] = packs.try_emplace(name);
        if (fresh) {
            auto bytes = fs::read_file(std::string(root) + "/" + name + ".PCPACK");
            if (!bytes) return std::nullopt;
            it->second = std::move(*bytes);
        }
        const auto& bytes = it->second;
        const auto dir = format::parse_pcpack_directory(bytes.data(), bytes.size());
        if (!dir) return std::nullopt;
        for (const auto& e : dir->generic_entries) {
            if (e.name_hash != hash || e.key_type != kind || !e.payload_size) continue;
            if (const auto view = format::pcpack_payload_view(bytes.data(), bytes.size(), e))
                return OpenCity::Bytes(view->data, view->data + view->size);
        }
        return std::nullopt;
    };

    const auto code = game.resource("PK_S07_GG_VS_SPIDEY", retail_hash("s07_gg_vs_spidey"), 15u);
    CHECK(code);
    auto image = chuck::parse_program_image(code->data(), code->size());
    CHECK(image);
    // OpenCity supplies the normal VM bindings (including apply_damage, 7:33)
    // and the initial game/shared variables. Do not call city.start().
    MissionWorld world;
    OpenCity city(world, std::move(game), {});
    auto& vm = city.vm();
    world.set_hero_hit_points(100.0f, 100.0f);
    world.set_hero_position({0, 0, 0});
    const auto loaded = vm.load(std::move(*image));
    CHECK(loaded);
    auto& exe = **loaded;
    const auto watch = vm.find_function(exe, retail_hash("watch_for_firestarter()"));
    CHECK(watch);
    CHECK_EQ(watch->function().argument_bytes, 0u);
    CHECK_FALSE(exe.objects.empty());
    auto* owner = exe.objects.front()->global_instance;
    CHECK(owner);
    CHECK_EQ(watch->function().owner, owner->object->image->name);

    // As in test_frontend_content, let first_run resolve links without
    // launching the story. Keep the linked hero_damage_over_time constructor.
    constexpr float dt = 1.0f / 30.0f;
    exe.runtime_flags |= 8u;
    vm.run_frame(dt);
    for (const auto& object : exe.objects)
        if (object->image->name != retail_hash("hero_damage_over_time"))
            for (const auto& instance : object->instances)
                vm.massacre_threads(*instance, std::nullopt, nullptr);
    exe.runtime_flags &= ~8u;

    // Named fixtures at the positions logged in KI_INT_A. Only their identity
    // matters here. The six actual zone coordinates live in the mission.
    const auto place = [&](const std::string& name, ScriptVector3 p) {
        return world.map_entity(script_string_hash(name), p, {0, 0, 1});
    };
    const auto podium = place("KI_INT_A_ENT_KI_INTA_PODIUMB", {-265.1f, 3.0f, 151.2f});
    const auto table = place("KI_INT_A_ENT_KI_TABLE10", {-275.5f, 0.9f, 182.2f});
    const auto other = place("KI_INT_A_ENT_KI_TABLE22", {-255.1f, 0.9f, 188.7f});
    const auto callback = [&](EntityHandle source, const char* event, bool once) {
        return std::count_if(world.callbacks().begin(), world.callbacks().end(), [&](const ScriptCallback& c) {
            return c.source == source && c.signal == retail_signal_hash(event) && c.once == once;
        });
    };
    const auto zones = [&] {
        std::vector<EntityHandle> handles;
        for (const auto& [id, e] : world.entities())
            if (e.kind == WorldEntity::Kind::Trigger) handles.push_back(id);
        return handles;
    };
    const auto advance = [&](int frames) {
        std::vector<int> hits;
        for (int f = 0; f < frames; ++f) {
            vm.run_frame(dt);
            world.step(dt);
            if (!vm.faults().empty()) FAIL_AT(vm.faults().front().reason);
            if (!vm.unbound_natives().empty()) {
                const auto& native = vm.unbound_natives().front();
                FAIL_AT("unbound " + std::to_string(native.library_class) + "/" + std::to_string(native.slot));
            }
            for (const auto& hit : world.take_blows()) {
                CHECK_EQ(hit.target, MissionWorld::kHero);
                CHECK_EQ(hit.amount, 3.0f);
                CHECK(hit.category.empty());
                hits.push_back(f);
            }
        }
        return hits;
    };

    CHECK(vm.add_thread(*owner, *watch));
    CHECK(advance(4).empty());
    for (const auto who : {podium, table, other}) CHECK_EQ(callback(who, "DESTROYED", true), 1);
    CHECK(zones().empty());
    // Inject just the external signal. The original @2E37 callback places
    // both fires and calls create_trigger, with a delay(2) between them.
    world.raise("entity::DESTROYED", table);
    CHECK_EQ(callback(table, "DESTROYED", true), 0);
    CHECK(advance(50).empty());
    CHECK_EQ(zones().size(), 1u);
    const auto first = zones().front();
    CHECK(advance(20).empty());
    const auto pair = zones();
    CHECK_EQ(pair.size(), 2u);
    const auto second = pair[0] == first ? pair[1] : pair[0];
    for (const auto zone : {first, second}) {
        const auto* t = world.entity(zone);
        CHECK(t && t->active && !t->hero_inside);
        const float x = zone == first ? -275.465f : -273.465f;
        CHECK(std::abs(t->position.x - x) < 0.001f);
        CHECK(std::abs(t->position.y - 0.888f) < 0.001f);
        CHECK(std::abs(t->position.z - 182.246f) < 0.001f);
        CHECK_EQ(t->trigger_radius, 5.0f);
        CHECK_EQ(callback(zone, "ENTER", false), 1);
        CHECK_EQ(callback(zone, "LEAVE", false), 1);
    }
    // The centers are two metres apart. Probe just one sphere at a time
    // (4 m from its center and 6 m from the other), avoiding the overlap.
    const auto visit = [&](EntityHandle id, float sign) {
        auto p = world.entity(id)->position;
        p.x += sign * 6.0f;
        world.set_hero_position(p);
        CHECK(advance(6).empty());
        p.x -= sign * 2.0f;
        world.set_hero_position(p);
        const auto hits = advance(42);
        CHECK(world.entity(id)->hero_inside);
        CHECK_FALSE(world.entity(id == first ? second : first)->hero_inside);
        CHECK_EQ(hits.size(), 2u);
        CHECK(hits[0] < 8);
        CHECK(hits[1] - hits[0] >= 29 && hits[1] - hits[0] <= 33);
        p.x += sign * 2.0f;
        world.set_hero_position(p);
        CHECK(advance(45).empty());
        CHECK_FALSE(world.entity(id)->hero_inside);
    };
    visit(first, -1.0f);
    visit(first, -1.0f);
    visit(second, 1.0f);
    for (const auto id : {first, second}) {
        const int expected = id == first ? 2 : 1;
        for (const auto* signal : {"ENTER", "LEAVE"}) {
            int count = 0;
            for (const auto& [key, source] : world.raised())
                if (source == id && key == retail_signal_hash(signal)) ++count;
            CHECK_EQ(count, expected);
        }
    }
    CHECK_EQ(zones().size(), 2u);
}
}  // namespace
