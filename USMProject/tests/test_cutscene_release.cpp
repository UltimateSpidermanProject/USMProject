#include "test_harness.h"
#include "world/cutscene_release.h"

OPENUSM_TEST(CutsceneState, bound_hero_is_released_without_a_cut_entry) {
    namespace mw=openusm::world;
    namespace cc=openusm::world::cut_cast;
    // Mirror ViewerMissionHost::freeze_hero, including its second flag.
    struct Host final : mw::MissionWorld {
        bool blocked=false;
        void freeze_hero(bool on) override {
            blocked=on;
            mw::MissionWorld::freeze_hero(on);
        }
    } host;
    const auto hero=openusm::retail_hash("hero");
    const auto detached=cc::actor_release(nullptr,false);
    host.freeze_hero(true);
    auto* player=host.entity(mw::MissionWorld::kHero);
    CHECK_TRUE(player!=nullptr);
    player->invulnerable=true;
    CHECK_TRUE(host.blocked && host.hero_frozen());
    CHECK_FALSE(cc::release_cast_hero(host,openusm::retail_hash("green_goblin"),false,detached));
    CHECK_FALSE(cc::release_cast_hero(host,hero,false,{}));
    CHECK_FALSE(cc::release_cast_hero(host,hero,true,cc::actor_release(nullptr,true)));
    openusm::format::CutEntityEntry kept{};
    kept.keep_after_cut=true;
    CHECK_FALSE(cc::release_cast_hero(host,hero,true,cc::actor_release(&kept,true)));
    CHECK_TRUE(host.blocked && host.hero_frozen());
    // S07: bound hero, no entry, segment does not suspend the hero itself.
    CHECK_TRUE(cc::release_cast_hero(host,hero,false,detached));
    CHECK_FALSE(host.blocked || host.hero_frozen());
    CHECK_TRUE(player->invulnerable);
    CHECK_FALSE(cc::release_cast_hero(host,hero,false,detached));
    host.freeze_hero(true);
    CHECK_TRUE(cc::release_cast_hero(host,hero,false,cc::actor_release(&kept,false)));
    CHECK_FALSE(host.blocked || host.hero_frozen());
}
