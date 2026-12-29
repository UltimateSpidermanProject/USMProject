    // optional observation of the Venom pad probe. No changes to the
    // game, the machine, the traffic, the actors or the victory conditions.
    struct MercPadAudit {
        enum class Policy { Off, Trace, Route, Grenade, GrenadeFeed, GrenadeClose };
        static Policy policy() {
            const auto* value=std::getenv("OPENUSM_TEST_MERCS");
            if (value && std::string_view(value)=="trace") return Policy::Trace;
            if (value && std::string_view(value)=="grenade") return Policy::Grenade;
            if (value && std::string_view(value)=="grenade-feed") return Policy::GrenadeFeed;
            if (value && std::string_view(value)=="grenade-close") return Policy::GrenadeClose;
            return value && std::string_view(value)=="1" ? Policy::Route : Policy::Off;
        }
        const Policy choice=policy();
        int stage=-1;
        std::optional<float> counter;
        std::set<std::pair<openusm::world::EntityHandle,openusm::world::EntityHandle>> riders;
        bool passenger=false;

        // NATIVE. Keep route 1 until the last street ambush.
        bool grenade_trial() const { return choice==Policy::Grenade || choice==Policy::GrenadeFeed || choice==Policy::GrenadeClose; }
        bool route() const { return choice==Policy::Route || grenade_trial(); }
        bool early_feed() const { return choice==Policy::GrenadeFeed || choice==Policy::GrenadeClose; }
        bool close_feed() const { return stage==7 && choice==Policy::GrenadeClose; }
        static bool nearby_grenadier(const openusm::world::WorldEntity* e,const Vec& from,const Vec& to) {
            // Use the actor type, never a fixed enemy id or a VM counter.
            return e && !e->invulnerable && !e->suspended &&
                   e->type_name=="characters\\gmu_sable_merc\\gmu_sable_merc_grenade" &&
                   std::abs(from[1]-to[1])<2.8f && traffic_distance(from,to)<13.0f;
        }

        // VERIFIED SDR operands: V03 object 10, V09 object 8, both global,
        // name order. Validate the object's hash AND the mapped byte range.
        // The values are diagnostic only, never an input to the controller.
        static std::optional<std::uint32_t> cell(const CampaignView& story,bool escape,std::uint32_t offset) {
            if (!story.mission_vm) return std::nullopt;
            auto& vm=*story.mission_vm;
            const auto expected=escape ? openusm::retail_hash("_v09_great_escape") : openusm::retail_hash("_v03_throw_down");
            const std::size_t index=escape ? 8u : 10u;
            for (const auto& program : vm.executables()) {
                if (!program || index>=program->image.by_name.size()) continue;
                const auto ordinal=program->image.by_name[index];
                if (ordinal>=program->objects.size()) continue;
                const auto& obj=program->objects[ordinal];
                if (!obj || !obj->image || obj->image->name!=expected ||
                    obj->image->static_data.size()<offset+4u || !obj->static_data) continue;
                std::uint32_t bits=0;
                if (vm.memory().read_u32(obj->static_data+offset,bits)) return bits;
            }
            return std::nullopt;
        }

        bool observe(const CampaignView& story,bool escape,float cp,std::size_t tick) {
            passenger=false;
            if (!(cp>=0 && cp<8) || std::floor(cp)!=cp) return false;
            const int phase=static_cast<int>(cp);
            if (escape && phase<2) return false;
            // V03's subdue_checker[0..7] watch eight different counters.
            // V09's show_waypoint_one..four all reset and wait on the same one.
            constexpr std::array<std::uint32_t,8> offsets{{96,184,228,256,280,296,332,356}};
            const auto offset=escape ? 20u : offsets[static_cast<std::size_t>(phase)];
            std::optional<float> current;
            if (const auto raw=cell(story,escape,offset)) {
                float number=0;
                std::memcpy(&number,&*raw,sizeof number);
                if (std::isfinite(number)) current=number;
            }
            if (stage!=phase || counter!=current || tick%600u==0u) {
                std::printf("CONTROLS_MERCS tick=%zu chapter=%s cp=%d offset=%u read=%d count=%.0f poi=%d beacon=%d route=%d\n",
                            tick,escape ? "V09" : "V03",phase,static_cast<unsigned>(offset),current.has_value(),
                            static_cast<double>(current.value_or(-1)),story.script_target.has_value(),
                            story.script_beacon.has_value(),route());
                stage=phase;
                counter=current;
            }
            return escape || phase>=3;
        }

        bool aboard(const CampaignView& story,const CityWalk& walk,const CityFighter& f,bool escape,std::size_t tick) {
            const auto handle=&f==&walk.rival ? story.rival_entity : f.script_entity;
            const auto vehicle=handle ? story.actors.car_of(handle) : 0u;
            if (!vehicle) return false;
            passenger=true;
            if (riders.emplace(handle,vehicle).second) {
                const bool chaser=!escape && cell(story,false,220)==handle && cell(story,false,216)==vehicle;
                std::printf("CONTROLS_MERC_CAR tick=%zu enemy=%u entity=%u vehicle=%u v03_chaser=%d skipped=%d\n",
                            tick,static_cast<unsigned>(f.enemy_id),static_cast<unsigned>(handle),
                            static_cast<unsigned>(vehicle),chaser,route());
            }
            return route();
        }
    };
