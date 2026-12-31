// Members of App: --interfaces-test, the switches of Options > Interfaces.
// Each one alone, all the new ones, all the original ones and two mixes, in the
// menu, the game, a question and the pause. With --capture it leaves the pictures.

    const HudPanel* probe_boss = nullptr;  // a boss bar with no boss, for the test

    static void verify_interface_settings() {
        const auto expect = [](bool ok, const char* what) { if (!ok) fail(std::string("Interface settings: ")+what); };
        const auto read = [](const std::string& text, bool old_switch = true) {
            Interfaces out;
            std::istringstream in(text);
            std::string key;
            unsigned value = 0;
            while (in >> key >> value) static_cast<void>(out.read(key,value,old_switch));
            return out.bits;
        };
        expect(read("version 1\nremaster_ui 0\npicture 3\n") == 0,"an old file without the new interface is not all original");
        expect(read("version 1\nremaster_ui 1\npicture 3\n") == Interfaces::kAll,"an old file with the new interface is not all new");
        expect(read("version 1\npicture 3\n") == Interfaces::kAll,"a file without the switch is not all new");
        expect(read("remaster_ui 0\n",false) == Interfaces::kAll,"--remaster-ui does not pass over the old switch");
        expect(read("ui_hero 1\nremaster_ui 0\n") == 1u << static_cast<unsigned>(Part::Hero),"the old switch hides one of the new ones");
        for (unsigned bits = 0; bits <= Interfaces::kAll; ++bits) {
            Interfaces one;
            one.bits = bits;
            std::ostringstream out;
            one.write(out);
            expect(read(out.str()) == bits && read(out.str(),false) == bits,"a mix does not come back from the file");
        }
        // Every text of the page in the other languages.
        const auto spoken = openusm::ui::language();
        for (const auto language : {openusm::world::GameLanguage::English,openusm::world::GameLanguage::French,
                                    openusm::world::GameLanguage::German,openusm::world::GameLanguage::Italian}) {
            openusm::ui::set_language(language);
            for (const auto& part : openusm::remaster::kParts)
                expect(openusm::ui::tr(part.help) != part.help && openusm::ui::tr_menu(part.hint) != part.hint &&
                       openusm::ui::tr_menu(part.name) != part.name,(std::string("a text is not translated: ")+part.key).c_str());
        }
        openusm::ui::set_language(spoken);
        std::printf("INTERFACES_SETTINGS mixes=%u\n",Interfaces::kAll+1);
    }

    void verify_interfaces(const std::wstring& capture_file) {
        verify_interface_settings();
        const auto expect = [&](bool ok, const std::string& what) {
            char mix[16];
            std::snprintf(mix,sizeof mix,"%03x",options.interfaces.bits);
            if (!ok) fail("Interfaces "+std::string(mix)+": "+what);
        };
        const auto shot = [&](const std::wstring& suffix) {
            auto target = std::filesystem::path(capture_file);
            if (!target.empty()) target.replace_filename(target.stem().wstring()+L"-"+suffix+target.extension().wstring());
            if (!render(target.wstring())) fail("Could not present an interface frame");
        };
        const auto bit = [](Part part) { return 1u << static_cast<unsigned>(part); };
        constexpr unsigned all = Interfaces::kAll;
        const unsigned hud = bit(Part::Hero) | bit(Part::Boss) | bit(Part::Minimap) | bit(Part::Map) | bit(Part::Messages) |
                             bit(Part::Markers) | bit(Part::Subtitles);
        struct Mix { std::wstring name; unsigned bits; bool full; };
        std::vector<Mix> mixes{{L"todas-nuevas",all,true},{L"todas-originales",0,true},{L"mezcla-hud-original",all & ~hud,true},
                               {L"mezcla-menus-originales",hud,true}};
        for (std::size_t i = 0; i < openusm::remaster::kParts.size(); ++i) {
            const std::string key = openusm::remaster::kParts[i].key+3;
            mixes.push_back({L"solo-original-"+std::wstring(key.begin(),key.end()),all & ~(1u << i),false});
        }
        const auto pick = [&](FrontAction action, std::size_t value = 0) {
            front_select([&](const FrontRow& row) { return row.action == action && (action != FrontAction::InterfacePart || row.value == value); });
            const auto rows = front_rows();
            expect(frontend->selected < rows.size() && rows[frontend->selected].action == action,"a row is missing");
        };
        // The middle of a row on screen, in either look.
        const auto click_row = [&](std::size_t row) {
            render({});
            if (remaster()) {
                const auto zone = std::find_if(remaster_zones.begin(),remaster_zones.end(),[&](const auto& z) {
                    return z.id == static_cast<int>(row)+(frontend->page == FrontPage::Options ? 2000 : 0); });
                expect(zone != remaster_zones.end(),"a row has no place for the mouse");
                const auto spot = *zone;
                front_mouse(static_cast<int>(spot.left+(spot.right-spot.left)*0.3f),static_cast<int>((spot.top+spot.bottom)/2),true);
                return;
            }
            const auto size = hud_display_size();
            const float x = 300, y = front_first_y+front_row_height()*(static_cast<float>(row-frontend->first)+0.5f);
            front_mouse(static_cast<int>((static_cast<float>(width)-size[0])*0.5f+x*size[0]/HudCanvas::width),
                        static_cast<int>((static_cast<float>(height)-size[1])*0.5f+y*size[1]/HudCanvas::height),true);
        };
        // From the main menu or the pause, only with what a player has: this is
        // also the way back from every mix.
        const auto open_page = [&](bool mouse) {
            if (frontend->in_game) pause_choose(FrontAction::Options);
            else {
                pick(FrontAction::Options);
                if (mouse) click_row(frontend->selected); else front_key(VK_RETURN);
            }
            expect(frontend->page == FrontPage::Options,"the options did not open");
            pick(FrontAction::Interfaces);
            if (mouse) click_row(frontend->selected); else front_gamepad(XINPUT_GAMEPAD_A);
            expect(frontend->page == FrontPage::Interfaces,"the interfaces did not open");
        };
        const auto leave_page = [&] {
            front_gamepad(XINPUT_GAMEPAD_B);
            expect(frontend->page == FrontPage::Options && front_rows().at(frontend->selected).action == FrontAction::Interfaces,
                   "the page did not return to its row");
            front_key(VK_ESCAPE);
            settle_pause();
            expect(frontend->page == (frontend->in_game ? FrontPage::Pause : FrontPage::Main),"the options did not close");
        };
        const auto set = [&](unsigned bits) {
            for (std::size_t i = 0; i < openusm::remaster::kParts.size(); ++i) {
                const auto part = static_cast<Part>(i);
                const bool wanted = (bits >> i & 1u) != 0;
                if (options.interfaces.on(part) == wanted) continue;
                pick(FrontAction::InterfacePart,i);
                if (i%3 == 0) front_key(VK_RETURN);
                else if (i%3 == 1) front_key(VK_LEFT);
                else front_gamepad(XINPUT_GAMEPAD_DPAD_RIGHT);
                const auto rows = front_rows();
                expect(options.interfaces.on(part) == wanted && frontend->page == FrontPage::Interfaces &&
                       rows.at(frontend->selected).value == i && rows[frontend->selected].action == FrontAction::InterfacePart &&
                       frontend->selected >= frontend->first && frontend->selected < frontend->first+front_page_rows(),
                       "a switch did not stay on its row");
            }
            expect(options.interfaces.bits == bits,"the switches are not where they were put");
        };

        if (!set_display_size(kDisplay1080Width,kDisplay1080Height)) fail("Could not size the interfaces test window");
        front_show(FrontPage::Title);
        render({});
        front_key(VK_RETURN);
        expect(frontend->page == FrontPage::Main,"start did not open the main menu");
        // The row for all of them, and the factory values.
        open_page(false);
        verify_minimap_side(L"",shot);
        const auto everything = [&](WPARAM key, unsigned wanted) {
            pick(FrontAction::RemasterUi);
            front_key(key);
            expect(options.interfaces.bits == wanted && frontend->page == FrontPage::Interfaces && frontend->selected == 0,"the row for all is wrong");
        };
        everything(VK_RIGHT,0);
        shot(L"opciones-originales");
        everything(VK_RETURN,all);
        everything(VK_LEFT,0);
        everything(VK_LEFT,all);
        set(all & ~bit(Part::Boss));
        everything(VK_LEFT,0);
        everything(VK_RIGHT,all);
        set(bit(Part::Menus) | bit(Part::Map));
        shot(L"opciones-personalizado");
        everything(VK_RETURN,all);
        options.subtitles = false;
        set_minimap_left(false);
        set(bit(Part::Hero));
        pick(FrontAction::InterfacesDefault);
        front_key(VK_RETURN);
        expect(options.interfaces.all() && options.subtitles && options.enemy_marks && minimap_left(),"the factory values did not come back");
        const auto spoken = options.language;
        for (std::size_t i = 0; i < kLanguageNames.size(); ++i) {
            choose_language(static_cast<openusm::world::GameLanguage>(i));
            set(all);
            pick(FrontAction::InterfacePart,static_cast<std::size_t>(Part::Messages));
            shot(L"idioma-"+std::to_wstring(i)+L"-nueva");
            set(all & ~bit(Part::Menus));
            pick(FrontAction::InterfacePart,static_cast<std::size_t>(Part::Messages));
            shot(L"idioma-"+std::to_wstring(i)+L"-original");
            set(all);
        }
        choose_language(spoken);
        leave_page();

        for (const auto& mix : mixes) {
            open_page(mix.full);
            set(mix.bits);
            render({});
            if (mix.full) shot(mix.name+L"-1opciones");
            leave_page();
            render({});
            // The backdrop is installed only on Title or Main. Never wait for
            // the city swap in a submenu where it is deliberately deferred.
            if (ui_new(Part::Menus) && menu_city_enabled()) {
                for (int i = 0; i < 6000 && !remaster_world && !remaster_world_failed; ++i) { render({}); Sleep(5); }
                expect(remaster_world,"the city did not come behind the new menu");
            } else expect(!city && !remaster_world,"the city stayed behind the original menu");
            expect(remaster() == ui_new(Part::Menus) && overlay_fit == (ui_new(Part::Menus) ? OverlayFit::Window : OverlayFit::Front),
                   "the main menu has the other look");
            if (mix.full || !options.interfaces.on(Part::Menus)) shot(mix.name+L"-2menu");
            const auto rows = front_rows();
            const bool shown = std::any_of(rows.begin(),rows.end(),[](const auto& row) { return row.action == FrontAction::Unlockables; });
            expect(shown == (ui_new(Part::Menus) || ui_new(Part::Gallery)),"the unlockables row is wrong");
            if (shown && (mix.full || !options.interfaces.on(Part::Gallery) || !options.interfaces.on(Part::Menus))) {
                pick(FrontAction::Unlockables);
                front_key(VK_RETURN);
                expect(frontend->page == FrontPage::Unlockables && unlock_shown(),"the unlockables did not open");
                front_key(VK_DOWN);
                shot(mix.name+L"-3desbloqueables");
                expect(overlay_fit == (ui_new(Part::Gallery) ? OverlayFit::Window : OverlayFit::Front),"the unlockables have the other look");
                for (int i = 0; i < 4 && frontend->page == FrontPage::Unlockables; ++i) front_key(VK_ESCAPE);
                expect(frontend->page == FrontPage::Main,"the unlockables did not close");
            }
        }

        // The loading page, with the shadow (new) and without it.
        const auto start = [&](unsigned bits, const wchar_t* name) {
            open_page(false);
            set(bits);
            leave_page();
            render({});
            wipe_test = !name;
            front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
            if (name) shot(name);  // a hidden run loads within this frame
            int black = 0;
            for (int i = 0; i < 8000 && !(frontend->in_game && !front_overlay() && wipe.step == WipeStep::None); ++i) {
                render({});
                black += wipe.step == WipeStep::Hold;
                Sleep(5);
            }
            render({});
            expect(city && city->roam && frontend->in_game && !remaster_world,"free roam did not start");
            expect((black > 0) == (wipe_test && ui_new(Part::Loading)),"the shadow does not follow its switch");
            wipe_test = false;
        };
        const auto to_menu = [&] {
            front_pause();
            settle_pause();
            pause_choose(FrontAction::ToMain);
            render({});
            expect(!frontend->in_game && frontend->page == FrontPage::Main,"the game did not return to the menu");
        };
        start(all & ~bit(Part::Loading),L"carga-original-menus-nuevos");
        to_menu();
        start(bit(Part::Loading),L"carga-nueva-menus-originales");
        to_menu();
        start(bit(Part::Loading),nullptr);
        to_menu();
        start(all & ~bit(Part::Loading),nullptr);
        to_menu();
        start(0,L"carga-original");

        const auto root = std::filesystem::absolute(options.city_root).lexically_normal();
        const auto* gauge = openusm::world::campaign_boss_gauge("s01_fathers_pride");
        if (!gauge) fail("The first chapter has no boss bar");
        std::wstring pack;
        for (const char c : std::string_view(gauge->pack)) pack += static_cast<wchar_t>(c);
        const auto game = read_pack_image((root/L"GAME.PCPACK").wstring());
        const auto boss = load_hud_panel(read_pack_image((root/(pack+(pack.find(L'.') == pack.npos ? L".PCPACK" : L""))).wstring()),game,gauge->panel);
        const auto play = [&](int frames) { for (int i = 0; i < frames || (i < 900 && city_fade()); ++i) { render({}); Sleep(5); } };
        play(150);
        openusm::world::RaceHud races;
        races.meter.set_types(0,1);
        races.meter.set_hero_pos(0.35f);
        races.meter.set_rival_pos(0.6f);
        races.meter.turn(true);
        races.meter.step(1);
        races.pursuit.show(true);
        races.pursuit.step(1);
        for (int level = 0; level < 3; ++level) races.pursuit.raise();
        races.score.show(true);
        races.score.set(1225);
        races.score.step(1);
        const openusm::world::RaceHud quiet;
        for (const auto& mix : mixes) {
            front_pause();
            settle_pause();
            open_page(false);
            set(mix.bits);
            leave_page();
            render({});
            expect(remaster() == ui_new(Part::Pause) && overlay_fit == (ui_new(Part::Pause) ? OverlayFit::Window : OverlayFit::Front),
                   "the pause has the other look");
            const auto at = frontend->pause_menu.selected();
            front_key(VK_DOWN);
            expect(frontend->pause_menu.selected() != at,"the pause does not move");
            shot(mix.name+L"-7pausa");
            using openusm::world::pause::Menu;
            frontend->pause_menu.start_transition(3);
            settle_pause();
            if (mix.full) shot(mix.name+L"-8objetivos");
            front_key(VK_ESCAPE);
            settle_pause();
            expect(frontend->pause_menu.active() == Menu::Root,"a pause page did not return");
            pause_choose(FrontAction::Resume);
            expect(!front_overlay(),"the game did not resume");
            play(4);

            // The widgets, all at once; the game stands still.
            auto& walk = *city;
            auto& script = *walk.roam->state;
            const auto text = script.mission_text;
            const auto said = script.subtitles;
            const auto still = [&](const std::wstring& name) {
                walk.accumulator = 0;
                walk.tick = std::chrono::steady_clock::now();
                hud_state.reset();
                shot(name);
            };
            script.dialog.reset();
            script.mission_text = "Persigue a Johnny Storm por toda la ciudad";
            walk.hero.health = walk.hero.max_health/2;
            probe_boss = &boss;
            walk.race_hud = &quiet;
            for (std::size_t i = 0; i < walk.subtitle_texts.size(); ++i)
                if (walk.subtitle_texts[i].size() > 40) {
                    script.subtitles.enable();
                    script.subtitles.show({static_cast<std::int32_t>(i),0,30,-1});
                    script.subtitles.advance(0.1f);
                    break;
                }
            remaster_sink.last_objective.clear();
            // The guide must be in the HUD for every mix of interfaces.
            auto objective = walk.hero.body.position;
            objective[0] += 25.0f;
            const auto saved_target = std::exchange(walk.roam->target,objective);
            still(mix.name+L"-4juego");
            if (mix.full || !options.interfaces.on(Part::Minimap) || !options.interfaces.on(Part::Messages)) {
                const bool side = minimap_left();
                set_minimap_left(!side);
                still(mix.name+L"-4opposite");
                if (ui_new(Part::Minimap)) expect((cards[kMapCard].share[0] < 0.5f) != side,"minimap did not change sides");
                else if (ui_hud()) expect(cards[kWidgetCard].want && cards[kWidgetCard].share[2] > 0.99f,
                                          "the classic minimap lost its screen-edge inset");
                set_minimap_left(side);
            }
            expect(s01_arrow_drawn,"the navigation arrow is missing from the HUD");
            walk.roam->target = saved_target;
            const auto& told = remaster_sink.view;
            const auto up = [&](std::size_t card) { return cards[card].want && remaster_hud_up; };
            expect(overlay_fit == (ui_hud() ? OverlayFit::Window : OverlayFit::Hud) && remaster_hud_up == ui_hud(),"the HUD has the other shape");
            expect(up(kHeroCard) == ui_new(Part::Hero) && up(kBossCard) == ui_new(Part::Boss) && up(kMapCard) == ui_new(Part::Minimap),
                   "a bar or the small map does not follow its switch");
            expect(!ui_hud() || (told.objective.has_value() == ui_new(Part::Messages) &&
                                 (told.subtitle.empty() || ui_new(Part::Subtitles))),"a text does not follow its switch");
            expect(!cards[kAskCard].want && remaster_sink.last_objective.empty() == !(ui_new(Part::Pause) || ui_new(Part::Messages)),
                   "the objective was not kept for the pause");
            if (mix.full || !options.interfaces.on(Part::Markers)) {
                walk.race_hud = &races;
                still(mix.name+L"-5marcadores");
                expect(!ui_hud() || told.track.has_value() == ui_new(Part::Markers),"the race does not follow its switch");
            }
            script.mission_text = text;
            script.subtitles = said;
            probe_boss = nullptr;
            walk.race_hud = &quiet;
            // A question: both answers, with the keys.
            script.dialog = ViewerMissionState::Dialog{"CARRERA","\xBFQuieres correr contra Johnny Storm?",true,0,{}};
            still(mix.name+L"-6dialogo");
            expect(cards[kAskCard].want == ui_new(Part::Messages) && (cards[kAskCard].shown > 0) == ui_new(Part::Messages),
                   "the question does not follow its switch");
            expect(campaign_key(VK_RIGHT) && !walk.dialog_left && !script.dialog->answer,"the question does not move");
            expect(campaign_key(VK_RETURN) && script.dialog->answer,"the question does not answer");
            script.dialog.reset();
            play(3);
            // Both message styles wait for Enter on single-action dialogs.
            tips_test = true;
            remaster_forget_tips();
            script.dialog = ViewerMissionState::Dialog{"STREET SMARTS","Mant\xE9n pulsado ~square para golpear.",false,0,{}};
            play(35);
            expect(script.dialog && !script.dialog->answer && remaster_tips.empty(),"a one-button dialog did not wait");
            expect(cards[kAskCard].want == ui_new(Part::Messages),"the confirmation does not follow the interface setting");
            if (mix.full || !options.interfaces.on(Part::Minimap) || !options.interfaces.on(Part::Subtitles))
                shot(mix.name+L"-6aviso");
            SendMessageW(window,WM_KEYDOWN,'N',1);
            expect(script.dialog && !script.dialog->answer,"N closed a one-button dialog");
            SendMessageW(window,WM_KEYDOWN,VK_RETURN,1);
            play(2);
            expect(!script.dialog || script.dialog->answer,"Enter did not acknowledge the dialog");
            script.dialog.reset();
            remaster_forget_tips();
            tips_test = false;
            play(3);
            expect(!cards[kAskCard].want && !cards[kTipCard].want,"a box stayed on screen");
            if (mix.full || !options.interfaces.on(Part::Map)) {
                walk.zoom_input.toggle = true;
                for (int i = 0; i < 900 && !walk.zoom_map.open(); ++i) { render({}); Sleep(5); }
                expect(walk.zoom_map.open(),"the map did not open");
                for (int i = 0; i < 100; ++i) { render({}); Sleep(5); }
                shot(mix.name+L"-9mapa");
                expect(remaster() == ui_new(Part::Map) && !remaster_hud_up,"the map has the other look");
                const bool legend = walk.zoom_map.legend_visible();
                zoom_map_mouse(static_cast<int>(width*275u/640u),static_cast<int>(height*430u/480u));
                dragging = false;
                ReleaseCapture();
                for (int i = 0; i < 40; ++i) { render({}); Sleep(5); }
                expect((walk.zoom_map.legend_visible() != legend) == !ui_new(Part::Map),"the mouse on the map follows the other look");
                walk.zoom_input.toggle = true;
                for (int i = 0; i < 1200 && walk.zoom_map.active(); ++i) { render({}); Sleep(5); }
                expect(!walk.zoom_map.active(),"the map did not close");
                play(3);
                expect(remaster_hud_up == ui_hud() && overlay_fit == (ui_hud() ? OverlayFit::Window : OverlayFit::Hud),"the HUD did not return from the map");
            }
            std::printf("INTERFACES_TEST mix=%ls bits=%03x\n",mix.name.c_str(),options.interfaces.bits);
            std::fflush(stdout);
        }
        // The shadow over looks that differ on each side of it.
        for (const bool on : {true,false}) {
            options.interfaces.bits = on ? bit(Part::Loading) | bit(Part::Hero) : all & ~bit(Part::Loading);
            wipe_test = true;
            render({});
            front_pause();
            int sweeps = 0;
            for (int i = 0; i < 240; ++i) {
                const auto before = wipe.step;
                render({});
                sweeps += before != WipeStep::Cover && wipe.step == WipeStep::Cover;
                Sleep(6);
            }
            expect(sweeps == (on ? 1 : 0) && overlay_fit == (on ? OverlayFit::Front : OverlayFit::Window),"the pause does not follow the shadow's switch");
            wipe_test = false;
            settle_pause();
            pause_choose(FrontAction::Resume);
            play(3);
        }
        std::printf("INTERFACES_TEST ok mixes=%zu\n",mixes.size());
    }
