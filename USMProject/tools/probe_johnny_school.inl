    // optional FL story fixture. Let CITY_ARENA @4C9E's ENTER
    // callback @4D4D dispatch the school marker to @4DEF. The probe reads
    // the live trigger and only places the hero, never the enabling flag.
    template <typename Tick, typename Place, typename Shot>
    void enter_johnny_school(const Tick& tick, const Place& place, const Shot& shot, const std::string& label) {
        namespace ow = openusm::world;
        auto& roam = *city->roam;
        auto& open = *roam.city;
        // CITY_ARENA @36D4, @30AC, @49BF. The 000 encounter is not a token.
        const Vec school{-985.093f,17.0f,-737.607f};
        bool armed = false;
        for (int i=0; i<720 && !armed && !open.mission(); ++i) {
            if (i%120 == 0) place({school[0]+8,school[1],school[2]});
            tick(XINPUT_GAMEPAD{});
            for (const auto& pair : roam.world->entities()) {
                const auto& e = pair.second;
                if (e.kind == ow::WorldEntity::Kind::Trigger && e.active && !e.trigger_follows &&
                    !e.hero_inside && std::abs(e.trigger_radius-3.5f)<0.01f &&
                    std::abs(e.position.x-school[0])<0.1f && std::abs(e.position.y-school[1])<0.1f &&
                    std::abs(e.position.z-school[2])<0.1f) armed = true;
            }
        }
        std::printf("JOHNNY_SCHOOL story=%.0f master0=%.0f type=%.0f armed=%d enabled=%.0f\n",
                    static_cast<double>(open.gv("gv_num_current_story")),static_cast<double>(open.gv("gv_master_prog")),
                    static_cast<double>(open.sv("g_mission_type")),armed,static_cast<double>(open.sv("g_enable_storm_race")));
        if (!armed || open.mission() || open.gv("gv_num_current_story")!=35 || open.gv("gv_master_prog")!=1 ||
            open.sv("g_enable_storm_race")!=0) fail("Story 35 did not arm the school marker");
        shot(label+"-school");
        for (int i=0; i<1200 && !open.mission(); ++i) {
            if (i%60==0) place(school);
            tick(XINPUT_GAMEPAD{});
        }
        if (!open.mission() || open.mission()->table!="FL") fail("The school marker did not start the FL encounter");
    }
