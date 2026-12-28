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
        if (ui.outfits.size()!=2) fail("Both active mods must append to Costumes");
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
        const auto at=city->hero.body.position;
        const auto health=city->hero.health;
        const auto stock=city->hero.model.vertices.size();
        for (std::size_t i=0;i<=2;++i) {
            const auto choice=i<2?unlock_ui::kCostumeCount+i:3u;
            const auto wanted=i<2?ui.outfits[i].id:std::string{};
            ui.costume_wheel.at.selected=choice;
            unlock_sync_model();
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
        ui->costume_wheel.at.selected=4;
        unlock_sync_model();
        front_key(VK_RETURN);
        frame(L"-menu");
        if (options.hero_costume!=4) fail("The main menu did not keep the suit: "+ui->notice);
        front_key(VK_ESCAPE);
        play();
        const auto black=worn_pack();
        const auto black_batches=city->hero.model.batches.size();
        frame(L"-black");
        // From the pause.
        front_pause();
        settle_pause();
        for (int i=0;i<12 && frontend->pause_menu.selected()!=5;++i) front_key(VK_DOWN);
        front_key(VK_RETURN);
        settle_pause();
        if (!frontend->unlock || frontend->pause_menu.active()!=Menu::Unlockables) fail("The collection did not open from the pause");
        front_key('E');
        ui=&*frontend->unlock;
        std::set<std::pair<std::size_t,std::size_t>> shapes;
        for (const std::size_t suit : {0u,1u,2u,5u,4u,3u}) {
            ui->costume_wheel.at.selected=suit;
            unlock_sync_model();
            front_key(VK_RETURN);
            if (options.hero_costume!=suit || costume_due) fail("The pause did not put on suit "+std::to_string(suit)+": "+ui->notice);
            shapes.insert({worn_pack(),city->hero.model.batches.size()});
            std::printf("SUIT index=%zu vertices=%zu batches=%zu notice=%s\n",suit,worn_pack(),city->hero.model.batches.size(),ui->notice.c_str());
            if (suit==4 && (worn_pack()!=black || city->hero.model.batches.size()!=black_batches)) fail("The suit of the main menu was another one");
            frame(L"-pause-"+std::to_wstring(suit));
        }
        if (shapes.size()<4) fail("The suits did not change the hero");
        front_key(VK_ESCAPE);
        settle_pause();
        front_key(VK_ESCAPE);
        for (int i=0;i<60;++i) { render({}); Sleep(5); }
        frame(L"-play");
        std::printf("SUITS_TEST menu=1 pause=6 shapes=%zu\n",shapes.size());
    }
