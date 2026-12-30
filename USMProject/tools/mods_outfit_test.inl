// NATIVE: hidden integration check using two real costume selections and the stock row.
    void mods_test_outfits(const std::wstring& capture) {
        if (!options.hidden || !frontend) fail("Expected a hidden frontend");
        using Menu=openusm::world::pause::Menu;
        const auto frame=[&](const wchar_t* tag) {
            auto file=std::filesystem::path(capture);
            if (!file.empty()) file.replace_filename(file.stem().wstring()+tag+file.extension().wstring());
            frontend->dirty=true;
            if (!render(file.wstring())) fail("Collection was not presented");
        };
        front_show(FrontPage::Main);
        front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
        frame(L"-loading");
        for (int i=0;i<4000 && !frontend->in_game;++i) { render({}); Sleep(5); }
        if (!city || !frontend->in_game || city->venom) fail("Free Spider-Man did not start");
        for (int i=0;i<400 && (i<10 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
        front_pause();
        settle_pause();
        for (int i=0;i<12 && frontend->pause_menu.selected()!=5;++i) front_key(VK_DOWN);
        frontend->pause_menu.input(openusm::world::pause::Button::Cross,pause_context());
        pause_drain();
        if (!frontend->unlock || frontend->pause_menu.active()!=Menu::Unlockables) fail("Collection did not open");
        auto& ui=*frontend->unlock;
        if (ui.outfits.size()!=4) fail("Both active mods must append to Costumes");
        if (remaster()) {
            front_key('Q');
            if (ui.screen!=unlock_ui::UnlockScreen::LimitedEdition) fail("Bonus tab missing");
            frame(L"-extras");
            front_key('E'); front_key('E');
        } else {
            ui.root_wheel.at.selected=6;
            front_key(VK_RETURN);
            frame(L"-extras");
            front_key(VK_ESCAPE);
            ui.root_wheel.at.selected=3;
            front_key(VK_RETURN);
        }
        if (ui.screen!=unlock_ui::UnlockScreen::Costumes) fail("No Costumes page");
        if (remaster()) frame(L"-available");
        const auto at=city->hero.body.position;
        const auto health=city->hero.health;
        const auto stock=city->hero.model.vertices.size();
        for (std::size_t i=0;i<=2;++i) {
            const auto choice=i<2?unlock_ui::kCostumeCount+i:3u;
            const auto wanted=i<2?ui.outfits[i].id:std::string{};
            if (remaster() && i==1) {
                front_key(VK_RIGHT);
                if (ui.costume_wheel.at.selected!=choice) fail("Could not browse to the next mod");
            } else {
                ui.costume_wheel.at.selected=choice;
                unlock_sync_model();
            }
            if (remaster() && i<2) {
                if (!ui.model) fail("Missing 3D mod preview");
                frame(i==0?L"-preview":L"-compare");
                const auto current=openusm::mods::snapshot()->library.state().worn;
                if (i==0 ? !current.empty() : current.size()!=1 || current.front()!=ui.outfits[0].id)
                    fail("Previewing a mod changed the equipped suit");
            }
            front_key(VK_RETURN);
            const auto bundle=openusm::mods::snapshot();
            const auto worn=bundle->library.state().worn;
            const auto count=city->hero.model.vertices.size();
            const bool same=city->hero.health==health && city->hero.body.position==at;
            std::printf("MODS_CHOICE id=%s vertices=%zu base=%zu same=%d notice=%s\n",wanted.c_str(),count,stock,same,ui.notice.c_str());
            if (!same || (i<2?(worn.size()!=1 || worn.front()!=wanted):!worn.empty()) ||
                (wanted=="example.modelo_huesos"?count==stock:count!=stock))
                fail("The equipped costume did not reach the player");
            frame(i==2?L"-stock":wanted=="example.skin"?L"-skin":L"-model");
        }
        std::puts("MODS_CHOICE_TEST equipped=2 stock=1");
    }
    // Every suit of the collection, from the main menu and from the pause: he
    // wears it now, after the next load, and the usual one comes back.
    void verify_suits(const std::wstring& capture) {
        if (!options.hidden || !frontend || !remaster()) fail("The suits test needs the hidden remastered menu");
        using Menu=openusm::world::pause::Menu;
        const auto frame=[&](const std::wstring& tag) {
            auto file=std::filesystem::path(capture);
            if (!file.empty()) file.replace_filename(file.stem().wstring()+tag+file.extension().wstring());
            frontend->dirty=true;
            if (!render(file.wstring())) fail("The suits page was not presented");
        };
        options.unlock_all=true;
        const auto worn_pack=[&] { return city->hero.model.vertices.size(); };
        const auto play=[&] {
            front_show(FrontPage::Main);
            front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
            const auto deadline=GetTickCount64()+90000;
            while (GetTickCount64()<deadline && !frontend->in_game) { render({}); Sleep(5); }
            if (!city || !frontend->in_game || city->venom) fail("Free Spider-Man did not start");
            for (int i=0;i<400 && (i<10 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
        };
        // From the main menu.
        front_show(FrontPage::Main);
        front_action({{},FrontAction::Unlockables});
        front_key('E');
        auto* ui=&*frontend->unlock;
        if (ui->screen!=unlock_ui::UnlockScreen::Costumes) fail("The suits page did not open from the main menu");
#if OPENUSM_REMASTER
        if (ui->costume_wheel.at.selected != remaster_worn(options.hero_costume,ui->outfits).spider)
            fail("Costumes did not open on the worn suit");
        frame(L"-start");
        if (ui->costume_wheel.at.count>12) {
            const auto previous=ui->costume_wheel.at.selected;
            front_key(VK_DOWN);
            if (ui->costume_wheel.at.selected!=previous+5) fail("Expanded suit grid moved to the wrong column");
            front_key(VK_UP);
            if (ui->costume_wheel.at.selected!=previous) fail("Expanded suit grid lost its selection");
        }
        const auto click_suit_zone = [&](int id) {
            const auto z=std::find_if(remaster_zones.begin(),remaster_zones.end(),[&](const auto& zone){return zone.id==id;});
            if (z==remaster_zones.end()) fail("Missing suit control "+std::to_string(id));
            front_mouse(static_cast<int>((z->left+z->right)/2),static_cast<int>((z->top+z->bottom)/2),true);
        };
        using SuitView=UnlockablesUi::SuitView;
        show_prompts(PromptLayout::Xbox);
        front_gamepad(XINPUT_GAMEPAD_X);
        if (ui->suit_view!=SuitView::Back) fail("X did not turn the suit around");
        frame(L"-back");
        show_prompts(PromptLayout::Keyboard);
        click_suit_zone(openusm::remaster::kTurnSuitZone);
        if (ui->suit_view!=SuitView::Front) fail("Mouse did not show the front of the suit");
        front_key('R');
        if (ui->suit_view!=SuitView::Spin) fail("R did not restore the turntable");
        const auto flags=ui->state.costumes;
        ui->state.costumes.fill(0);
        click_suit_zone(4);
        frame(L"-locked");
        if (ui->model || ui->state.costume(4)) fail("The locked suit was revealed");
        front_key(VK_RETURN);
        if (ui->state.costume(4) || ui->wear) fail("The locked suit was equipped");
        ui->state.costumes=flags;
        click_suit_zone(openusm::remaster::kWornSuitZone);
        if (ui->costume_wheel.at.selected!=options.hero_costume) fail("Worn suit shortcut failed");
        for (std::size_t i=0;i<ui->outfits.size();++i) {
            const auto& outfit=ui->outfits[i];
            if (outfit.hero!="venom" || !outfit.id.empty()) continue;
            ui->costume_wheel.at.selected=unlock_ui::kCostumeCount+i;
            unlock_sync_model();
            frame(outfit.emblem?L"-emblem":L"-venom");
            if (!ui->model) fail("No model in the Venom gallery");
        }
#endif
        ui->costume_wheel.at.selected=4;
        unlock_sync_model();
#if OPENUSM_REMASTER
        frame(L"-preview");
        show_prompts(PromptLayout::Xbox);
        frame(L"-controller");
        show_prompts(PromptLayout::Keyboard);
        click_suit_zone(openusm::remaster::kWearSuitZone);
#else
        front_key(VK_RETURN);
#endif
        frame(L"-menu");
        if (options.hero_costume!=4) fail("The main menu did not keep the suit: "+ui->notice);
        front_key(VK_ESCAPE);
        play();
        const auto black=worn_pack();
        const auto black_batches=city->hero.model.batches.size();
        frame(L"-black");
#if OPENUSM_REMASTER
        const auto* initial=remaster_portrait(city->hero_gauge,false);
        if (!initial) fail("No Black Suit HUD portrait from the main menu");
        const auto black_pixels=initial->rgba;
        std::set<std::vector<std::uint8_t>> portraits;
#endif
        // From the pause.
        std::set<std::pair<std::size_t,std::size_t>> shapes;
        for (const std::size_t suit : {0u,1u,2u,5u,4u,3u}) {
            front_pause();
            settle_pause();
            for (int i=0;i<12 && frontend->pause_menu.selected()!=5;++i) front_key(VK_DOWN);
            front_key(VK_RETURN);
            settle_pause();
            if (!frontend->unlock || frontend->pause_menu.active()!=Menu::Unlockables) fail("The collection did not open from the pause");
            front_key('E');
            ui=&*frontend->unlock;
            ui->costume_wheel.at.selected=suit;
            unlock_sync_model();
            front_key(VK_RETURN);
            if (options.hero_costume!=suit || costume_due) fail("The pause did not put on suit "+std::to_string(suit)+": "+ui->notice);
            shapes.insert({worn_pack(),city->hero.model.batches.size()});
            std::printf("SUIT index=%zu vertices=%zu batches=%zu notice=%s\n",suit,worn_pack(),city->hero.model.batches.size(),ui->notice.c_str());
            if (suit==4 && (worn_pack()!=black || city->hero.model.batches.size()!=black_batches)) fail("The suit of the main menu was another one");
            frame(L"-pause-"+std::to_wstring(suit));
            front_key(VK_ESCAPE);
            settle_pause();
            front_key(VK_ESCAPE);
            settle_pause();
            for (int i=0;i<120 && (i<12 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
            frame(L"-hud-"+std::to_wstring(suit));
#if OPENUSM_REMASTER
            const auto* icon=remaster_portrait(city->hero_gauge,false);
            if (!icon || !remaster_sink.view.hero || remaster_sink.view.hero->portrait!=icon ||
                !portraits.insert(icon->rgba).second || (suit==4 && icon->rgba!=black_pixels))
                fail("Wrong Remaster health portrait for suit "+std::to_string(suit));
            // Even with the classic life bar, the Remaster chase meter must
            // resolve the same suit without revealing an unknown quarry.
            RemasterSink probe;
            HudCanvas meter_canvas(HudCanvas::width,1.0f);
            meter_canvas.sink=&probe;
            openusm::world::ChaseMeter meter;
            meter.load(openusm::world::ChaseMeter::kQuestionPanel);
            draw_chase_meter(meter_canvas,HudPanel{},meter);
            if (!probe.view.chase || !probe.view.chase->unknown_quarry ||
                probe.view.chase->hero_portrait!=icon || probe.view.chase->target_portrait)
                fail("Wrong Remaster chase portrait for suit "+std::to_string(suit));
            std::printf("SUIT_HUD suit=%zu mesh=%08X health=ok chase=ok\n",suit,city->hero.model.mesh_hash);
#endif
        }
        if (shapes.size()<4) fail("The suits did not change the hero");
        for (int i=0;i<60;++i) { render({}); Sleep(5); }
        frame(L"-play");
        std::printf("SUITS_TEST menu=1 pause=6 shapes=%zu\n",shapes.size());
    }
