    // V12, optional pad-only audit. With OPENUSM_TEST_RHINO=1
    // retain style 7 through the hallway. Start the requested letter only
    // when the script acknowledges that Venom went through the third door.
    struct RhinoPadAudit {
        enum class Policy { Off, Trace, Late };
        static Policy policy() {
            const auto* value=std::getenv("OPENUSM_TEST_RHINO");
            if (value && std::string_view(value)=="trace") return Policy::Trace;
            return value && std::string_view(value)=="1" ? Policy::Late : Policy::Off;
        }
        Policy choice=policy();
        char requested=0;
        int last_hp=-2, last_room=-2;
        std::uint32_t last_door=0;
        struct Signals {
            std::uint32_t actor=0;
            int through=-1;  // unknown unless we read the actual script object
        };
        static Signals read(const CampaignView& story) {
            if (!story.mission_vm) return {};
            auto& vm=*story.mission_vm;
            // VERIFIED: PK_V12_VENVSCAR, setup_hallway @2A6D reads
            // Carnage from SDR(11,68). call_venom_went_through_rhino_door
            // @3B5D stores 1 at SDR(11,88). setup_rhino_lab @2B41 polls it.
            for (const auto& program : vm.executables()) {
                if (!program || program->image.by_name.size()<=11u) continue;
                const auto ordinal=program->image.by_name[11];
                if (ordinal>=program->objects.size()) continue;
                const auto& obj=program->objects[ordinal];
                if (!obj || !obj->image || obj->image->name!=openusm::retail_hash("_v12_venvscar") ||
                    obj->image->static_data.size()<92u || !obj->static_data) continue;
                std::uint32_t actor=0, flag=0;
                if (vm.memory().read_u32(obj->static_data+68u,actor) &&
                    vm.memory().read_u32(obj->static_data+88u,flag)) {
                    float crossed=0;
                    std::memcpy(&crossed,&flag,sizeof crossed);
                    return {actor,crossed==1.0f ? 1 : 0};
                }
            }
            return {};
        }
        void report(std::size_t tick,const CityWalk& walk,const Signals& observed,
                    std::uint32_t actor,const CityFighter* main_enemy,std::uint32_t door,char active) {
            const int hp=main_enemy ? main_enemy->health : -1;
            if (hp!=last_hp || observed.through!=last_room || door!=last_door || tick%300u==0u) {
                std::printf("CONTROLS_RHINO tick=%zu hero_hp=%d boss_entity=%u boss_id=%u boss_hp=%d "
                            "rival_id=%u rival_hp=%d door=%08X through=%d request=%c active=%c late=%d\n",
                            tick,walk.hero.health,static_cast<unsigned>(actor),
                            main_enemy ? static_cast<unsigned>(main_enemy->enemy_id) : 0u,hp,
                            static_cast<unsigned>(walk.rival.enemy_id),walk.rival.health,
                            static_cast<unsigned>(door),observed.through,requested ? requested : '-',
                            active ? active : '-',choice==Policy::Late);
                last_hp=hp;
                last_room=observed.through;
                last_door=door;
            }
        }
    };
