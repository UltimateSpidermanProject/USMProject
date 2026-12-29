    // NATIVE: passive census for --chapter-film with OPENUSM_TEST_RETRY=1.
    // This is an explicitly seeded death test, never the controls-only pilot.
#include "mission_loss_probe.inl" // non-hero defeat cases
    struct RetryWindowProbe {
        MissionLossProbe target;
        bool active = false, death_seen = false, finished = false;
        std::size_t playable_ticks = 0, kill_tick = 0;
    };

    // NATIVE: read-only evidence in the scripted reattempt, independent
    // of the controls-only run. The map lookup does not create a handle.
    static void retry_focus(const CampaignView& story,const char* phase) {
        if (!story.chapter || !story.world) return;
        const std::string_view chapter=story.chapter->script;
        const auto& source_world=*story.world;
        if (chapter=="s10_spidey_vs_sable") {
            // VERIFIED: PK_S10_SPIDEY_VS_SABLE, combat_vo_manager @58ea
            // and tranqulizer_vo @6021 use the global signal, distinct
            // from the cinematic entities in igc1_effects @266f..269f.
            for (const auto* signal:{"S10_HIT_FROM_DARTGUN","SABLE_BLOCKS","SABLE_RETALIATES"}) {
                const auto key=openusm::world::retail_signal_hash(signal);
                std::size_t global=0,local=0,fired=0;
                for (const auto& cb:source_world.callbacks())
                    if (cb.signal==key) ++(cb.source?local:global);
                for (const auto& event:source_world.raised()) if (event.first==key) ++fired;
                std::printf("RETRY_SIGNAL %s name=%s global=%zu local=%zu fired=%zu callbacks=%zu events=%zu\n",
                    phase,signal,global,local,fired,source_world.callbacks().size(),source_world.raised().size());
            }
        } else if (chapter=="v12_venvscar") {
            // VERIFIED: PK_V12_VENVSCAR @3507, @3744 and @3adc. A map
            // placement alone cannot prove a shut door or blocked passage.
            for (const auto* door:{"ZG_INT_A_ZGA_DOOR","ZG_INT_C_ZGC_DOOR_hallway_b","ZG_INT_C_ZGC_DOOR_hallway02"}) {
                const auto placement=source_world.map_place?source_world.map_place(door):std::nullopt;
                const auto key=openusm::world::script_string_hash(std::string(door));
                std::size_t total=0,shown=0,solid=0;
                for (const auto& pair:source_world.entities()) {
                    const auto& item=pair.second;
                    if (item.name.empty() || openusm::world::script_string_hash(item.name)!=key) continue;
                    ++total;
                    if (item.visible) ++shown;
                    if (item.solid) ++solid;
                }
                std::printf("RETRY_DOOR %s name=%s placed=%d default_visible=%d registered=%zu visible=%zu solid=%zu\n",
                    phase,door,placement.has_value(),placement && placement->visible,total,shown,solid);
            }
        }
    }

    void retry_snapshot(const CityWalk& walk, std::size_t tick, const char* phase) {
        if (!walk.campaign) return;
        const auto& story = *walk.campaign;
        const auto& world = story.world;
        retry_focus(story,phase);
        std::map<std::uint32_t, unsigned> actors, markers;
        std::size_t anonymous = 0, doubles = 0, repeated = 0;
        const auto inspect = [&](const CityFighter& f) {
            if (f.in_limbo || f.health <= 0 || f.part >= scene.parts.size() || !scene.parts[f.part].visible) return;
            if (!f.script_entity) ++anonymous;
            else if (++actors[f.script_entity] > 1) ++doubles;
            std::printf("RETRY_ACTOR %s entity=%u hp=%d at=%.2f,%.2f,%.2f\n",phase,f.script_entity,f.health,
                        double(f.body.position[0]),double(f.body.position[1]),double(f.body.position[2]));
        };
        if (rival_slot_filled()) inspect(walk.rival);
        for (const auto& f : walk.extra_fighters) inspect(f);
        for (const auto& marker : story.script_markers) {
            if (marker.key && ++markers[marker.key] > 1) ++repeated;
            std::printf("RETRY_MARK %s key=%08X\n",phase,marker.key);
        }
        std::size_t spawned = 0, visible = 0;
        if (world) for (const auto& [handle,e] : world->entities()) {
            if (e.kind != openusm::world::WorldEntity::Kind::Created) continue;
            ++spawned;
            if (e.visible && e.position.y != -999.0f) ++visible;
            std::printf("RETRY_ENTITY %s id=%u shown=%d solid=%d at=%.2f,%.2f,%.2f type=%s name=%s\n",
                        phase,handle,e.visible,e.solid,double(e.position.x),double(e.position.y),double(e.position.z),
                        e.type_name.c_str(),e.name.c_str());
        }
        const auto& p = walk.hero.body.position;
        std::printf("RETRY_AUDIT %s t=%.3f cp=%.3f hp=%d actors=%zu duplicates=%zu anonymous=%zu marks=%zu repeated=%zu target=%d meters=%zu created=%zu visible=%zu hero=%.2f,%.2f,%.2f\n",
                    phase,double(tick)/120.0,double(story_checkpoint().value_or(-1)),walk.hero.health,actors.size(),doubles,
                    anonymous,story.script_markers.size(),repeated,story.script_target.has_value(),
                    world ? world->threat_meters().size() : std::size_t{0},spawned,visible,double(p[0]),double(p[1]),double(p[2]));
    }

    // A snapshot on the same number of playable ticks on either side of death.
    // No forced resumption when a cut, a frozen script or a dialog blocks play.
    bool retry_window(RetryWindowProbe& window_test, const CityWalk& walk, std::size_t tick, bool killed) {
        if (!window_test.active) return true;
        if (window_test.target.active()) {
            window_test.target.monitor(walk,tick);
            window_test.death_seen=window_test.target.changed;
        } else if (killed && walk.death) window_test.death_seen = true;
        const auto* s = walk.campaign ? walk.campaign->mission_state.get() : nullptr;
        if (!s || walk.igc || mission_movie || walk.death || walk.hero.health <= 0 || s->hero_frozen ||
            !s->controls_enabled || s->dialog || s->cut_playing || s->pending_cut || s->pending_movie ||
            mission_screen_covered() || s->screen.opacity() != 0 || (killed && !window_test.death_seen)) return false;
        if (++window_test.playable_ticks < 180) return false;
        if (!killed) {
            retry_snapshot(walk,tick,"before");
            window_test.kill_tick = tick;
            window_test.playable_ticks = 0;
            return true;
        }
        if (window_test.playable_ticks == 180) retry_snapshot(walk,tick,"after");
        if (window_test.playable_ticks >= 960) {
            retry_snapshot(walk,tick,"later");
            window_test.finished = true;
        }
        return false;
    }
