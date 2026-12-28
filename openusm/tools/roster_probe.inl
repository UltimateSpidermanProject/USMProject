    // NATIVE: optional observer for the assisted regression. Record actual
    // handles, never the changing slot index or recycled EnemyId.
    struct RosterProbe {
        using Handle = openusm::world::EntityHandle;
        std::map<Handle, unsigned> occupants;
        std::set<Handle> seen,down,exited;
        std::size_t duplicate_slots=0, returns=0, missing=0, prior_tick=0;
        bool active=false;
        void sample(const CityWalk& walk,const CampaignView& story,std::size_t tick) {
            if (!active || !story.world) return;
            std::map<Handle,unsigned> current;
            const auto record=[&](Handle h,const CityFighter& fighter) {
                if (!h) return;
                if (++current[h]>1) {
                    if (++duplicate_slots<=8)
                        std::printf("TEST_SLOT duplicate tick=%zu entity=%u\n",tick,h);
                    return;
                }
                const auto* entity=story.world->entity(h);
                if (!entity && ++missing<=8) std::printf("TEST_SLOT orphan tick=%zu entity=%u\n",tick,h);
                if (!occupants.count(h)) {
                    const bool first=seen.insert(h).second;
                    if (!first) ++returns;
                    std::printf("TEST_SLOT enter tick=%zu entity=%u first=%d type=%s hp=%d\n",
                                tick,h,first,entity?entity->type_name.c_str():"-",fighter.health);
                }
                if (fighter.health<=0 && down.insert(h).second)
                    std::printf("TEST_SLOT down tick=%zu entity=%u\n",tick,h);
            };
            record(story.rival_entity,walk.rival);
            for (const auto& f:walk.extra_fighters) record(f.script_entity,f);
            for (const auto& item:occupants) if (!current.count(item.first)) {
                const auto h=item.first;
                exited.insert(h);
                std::printf("TEST_SLOT exit tick=%zu entity=%u absent=%d down=%d\n",
                            tick,h,story.world->entity(h)==nullptr,down.count(h)!=0);
            }
            occupants.swap(current);
            prior_tick=tick;
        }
        void report() const {
            if (!active) return;
            std::printf("TEST_ROSTER last=%zu unique=%zu down=%zu exited=%zu slots=%zu duplicates=%zu returns=%zu missing=%zu\n",
                        prior_tick,seen.size(),down.size(),exited.size(),occupants.size(),duplicate_slots,returns,missing);
        }
    };
