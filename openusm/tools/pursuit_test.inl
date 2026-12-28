        // only inside the hidden save test and its temporary storage.
        if (options.hidden && std::getenv("OPENUSM_TEST_PURSUIT_EXIT")) {
            const auto best_field=std::find_if(front.game_variables.symbols.begin(),front.game_variables.symbols.end(),
                [](const auto& s) { return s.name=="gv_hot_pursuit_best_score"; });
            if (best_field==front.game_variables.symbols.end()) fail("C7 missing best score field");
            const auto best_at=best_field->byte_offset;
            constexpr float sentinel=71;
            FrontProfile initial{"VENOM",0};
            progression::GameVars initial_gv(front.profile_game_vars(initial));
            if (!initial_gv.set(best_at,sentinel)) fail("C7 invalid score offset");
            initial.game_vars=initial_gv.bytes();
            if (!front.write_profile(0,initial,true) || !front.load_retail_profile(0,front.profiles[0]) ||
                file_gv(0).get(best_at)!=sentinel) fail("C7 score fixture did not persist");
            const auto advance=[&] {
                city->accumulator=1.0/60;
                city->tick=std::chrono::steady_clock::now();
                XINPUT_GAMEPAD pad{};
                update_city(&pad);
            };
            const auto enter=[&](bool switch_first=false) {
                wait_city("Venom free roam");
                if (front.page==FrontPage::Loading || (!switch_first && !city->venom) || !city->roam || !city->roam->city ||
                    !city->roam->state || !city->roam->world) fail("C7 failed to load free Venom");
                city->roam->only_event="vmg_hot_pursuit";
                for (int i=0;i<240;++i) advance();
                if (switch_first) {
                    // CITY_ARENA starts the checker through toggle_hero as in probe_city_life.
                    if (city->venom || !city->roam->city->toggle_hero()) fail("C7 cannot switch to Venom");
                    for (int i=0;i<3600 && (!city->venom || city->roam->state->screen.opacity()!=0);++i) advance();
                    if (!city->venom) fail("C7 hero did not switch");
                    for (int i=0;i<120;++i) advance();
                }
            };
            const auto awards=[](const FrontProfile& profile) {
                if (!profile.meat) fail("C7 no awards in the profile");
                std::vector<unsigned> values;
                for (const auto& field : pause_ui::kAwardFields) values.push_back(profile.meat->u8(field.offset));
                return values;
            };
            const auto owned=[&] {
                const auto& entities=city->roam->world->entities();
                return std::count_if(entities.begin(),entities.end(),[](const auto& kv) {
                    return kv.second.owner=="VMG_HOT_PURSUIT";
                });
            };
            front_launch(0,FrontLaunch::FreeSpiderMan,false);
            enter(true);
            refresh_status_values();
            const auto original_awards=awards(front.profiles[0]);
            if (pause_context().in_mission || city->roam->city->gv("gv_hot_pursuit_best_score")!=sentinel)
                fail("C7 invalid baseline");
            city->roam->city->car_exploded();
            for (int i=0;i<1200 && !city->roam->city->mission();++i) advance();
            const auto active=[&] {
                const auto& mission=city->roam->city->mission();
                return mission && mission->script=="vmg_hot_pursuit";
            };
            if (!active()) fail("C7 hot pursuit did not start");
            // Event initiation is synthetic. Scoring, menu, reload and saves are real.
            for (int i=0;i<1200 && active();++i) {
                if (i>600 && i%36==0) city->roam->city->car_exploded();
                advance();
                if (city->race_hud && city->race_hud->score.shown()>100 && city->race_hud->pursuit.visible() && owned()>0) break;
            }
            const auto ctx=pause_context();
            if (!active() || !ctx.in_mission || ctx.save_blocked ||
                !city->race_hud || !city->race_hud->score.visible() || city->race_hud->score.shown()<=100 ||
                !city->race_hud->pursuit.visible() || !city->roam->city->vm().faults().empty() || owned()==0)
                fail("C7 no scoring pursuit, missing pause guards or VM fault");
            const int points=city->race_hud->score.score();
            const auto actors=owned();
            front_pause();
            settle_pause();
            for (int i=0;i<10 && front.pause_menu.selected()!=7;++i) front_key(VK_DOWN);
            const auto ask=[&] {
                if (front.page!=FrontPage::Pause || front.pause_menu.selected()!=7) fail("C7 no exit row");
                front_key(VK_RETURN);
                if (!front.pause_menu.dialog() || front.pause_menu.dialog_body()!=267 || front.pause_menu.dialog_okay())
                    fail("C7 exit should ask, with NO preselected");
            };
            ask();
            front_key(VK_RETURN);
            if (front.page!=FrontPage::Pause || front.pause_menu.dialog() || !active() ||
                city->race_hud->score.score()!=points || owned()!=actors) fail("C7 NO changed the pursuit");
            ask();
            front_key(VK_RIGHT);
            if (!front.pause_menu.dialog_okay()) fail("C7 cannot choose YES");
            front_key(VK_RETURN);
            // The city's own script leaves it (progression_mission_aborted).
            if (front.page==FrontPage::Pause || front.page==FrontPage::Loading || !city->venom || front.active_profile!=std::size_t{0})
                fail("C7 YES did not go on with Venom in the city");
            for (int i=0;i<60*60 && (active() || city->roam->state->screen.opacity()!=0 || owned()!=0);++i) advance();
            FrontProfile disk;
            if (!front.load_retail_profile(0,disk) || file_gv(0).get(best_at)!=sentinel ||
                awards(disk)!=original_awards) fail("C7 exit changed saved best or awards");
            refresh_status_values();
            auto& open=*city->roam->city;
            if (open.mission() || owned()!=0 || city->roam->state->dialog || pause_context().in_mission ||
                (city->race_hud && (city->race_hud->pursuit.visible() || city->race_hud->score.visible())) ||
                open.gv("gv_hot_pursuit_best_score")!=sentinel || awards(front.profiles[0])!=original_awards ||
                !open.vm().faults().empty()) fail("C7 stale event, record or award changed, or fault on exit");
            std::printf("C7_EXIT no=1 yes=1 venom=1 score=%d actors=%d after=0 best=71 awards=%zu saved=1 faults=0\n",
                        points,static_cast<int>(actors),original_awards.size());
            return;
        }
