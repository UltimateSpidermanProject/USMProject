    // NATIVE: B4 negative control (observe) and destructive event (loss).
    // Only in the explicitly scripted film, separate from pad-only playback.
    // Exercise the existing MissionWorld damage and defeat paths separately.
    // Never disable invulnerability, change the hero or call a script by hand.
    struct MissionLossProbe {
        enum class Policy { None, Observe, Loss, Subdue };
        Policy policy=Policy::None;
        std::weak_ptr<ViewerMissionState> prior;
        const char* name=nullptr;
        std::uint32_t id=0;
        std::size_t next=0;
        bool entered=false, changed=false;
        void configure(const CityWalk& walk) {
            const char* value=std::getenv("OPENUSM_TEST_RETRY_TARGET");
            if (!value || !walk.campaign || !walk.campaign->chapter) return;
            const std::string_view chapter=walk.campaign->chapter->script;
            if (chapter=="s13_final_battle") name="TRASK_S13";
            else if (chapter=="v08_electro_finale") name="SPIDERMAN";
            else return;
            if (std::string_view(value)=="loss") policy=Policy::Loss;
            if (std::string_view(value)=="observe") policy=Policy::Observe;
            // VERIFIED: PK_V08_ELECTRO_FINALE starts the protected actor
            // with set_invulnerable(1) @26be. SUBDUED @2700..2703 runs
            // mission_failed(), DAMAGED @2709..270c runs hint_spidey_death().
            if (chapter=="v08_electro_finale" && std::string_view(value)=="subdue") policy=Policy::Subdue;
        }
        bool active() const { return policy!=Policy::None; }
        static float hp(const openusm::world::WorldEntity* e) {
            if (!e) return -1;
            const auto v=e->ifc.find(openusm::world::script_string_hash(std::string("HIT_POINTS")));
            return v==e->ifc.end()?-1.0f:v->second;
        }
        void monitor(const CityWalk& walk,std::size_t tick,bool fire=false) {
            if (!active() || !walk.campaign || !walk.campaign->world) return;
            const auto& story=*walk.campaign;
            auto& sim=*story.world;
            const bool fresh=entered && prior.lock()!=story.mission_state;
            if (fresh && !changed) {
                changed=true;
                std::printf("RETRY_TARGET reset t=%.3f name=%s\n",double(tick)/120.0,name);
                next=tick;
            }
            if (!fire && (!entered || tick<next)) return;
            if (fire) { prior=story.mission_state; entered=true; }
            next=tick+60u;
            id=0;
            for (const auto& item:sim.entities()) if (item.second.name==name) { id=item.first; break; }
            auto* e=sim.entity(id);
            const float before=hp(e);
            const bool immune=e && e->invulnerable;
            const bool eligible=fire && e && id && id!=openusm::world::MissionWorld::kHero && before>0;
            const bool apply=eligible && policy==Policy::Loss;
            if (apply) sim.damage(id,before);
            if (eligible && policy==Policy::Subdue) {
                // NATIVE: simulated defeat only, not evidence of a lethal hit.
                const auto signal=openusm::world::retail_signal_hash("entity::SUBDUED");
                const auto listeners=[&]() {
                    return std::count_if(sim.callbacks().begin(),sim.callbacks().end(),
                        [&](const auto& cb){ return cb.source==id && cb.signal==signal; });
                };
                const auto prior_count=listeners();
                sim.subdue(id);
                std::printf("RETRY_TARGET subdue t=%.3f id=%u registered=%lld remaining=%lld\n",
                    double(tick)/120.0,id,static_cast<long long>(prior_count),static_cast<long long>(listeners()));
            }
            std::printf("RETRY_TARGET sample t=%.3f name=%s id=%u hit=%d immune=%d before=%.2f after=%.2f hero=%d phase=%d dialog=%d\n",
                double(tick)/120.0,name,id,apply,immune,double(before),double(hp(sim.entity(id))),walk.hero.health,
                fresh?1:0,story.mission_state && story.mission_state->dialog);
        }
    };
