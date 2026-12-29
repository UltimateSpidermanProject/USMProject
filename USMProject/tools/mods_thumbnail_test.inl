// Hidden Vulkan regression test. The isolated library supplies two different
// body textures, a third with preview.png and a skinned model without artwork.
// Exercise browsing before equipping anything, then repeat with a live hero.
    void mods_test_thumbnails(const std::wstring& capture) {
        if (!options.hidden || !frontend || !remaster()) fail("Expected hidden Remaster gallery");
        using Menu=openusm::world::pause::Menu;
        namespace mod=openusm::mods;
        const std::array<std::string,4> ids{"qa.cyan","qa.lime","qa.picture","example.modelo_huesos"};
        const auto frame=[&](const std::wstring& tag) {
            auto file=std::filesystem::path(capture);
            if (!file.empty()) file.replace_filename(file.stem().wstring()+L"-"+tag+file.extension().wstring());
            frontend->dirty=true;
            if (!render(file.wstring())) fail("No costume preview frame");
        };
        const auto costumes=[&]() -> UnlockablesUi& {
            if (!frontend->unlock) fail("Missing collection");
            front_key('E');
            auto& ui=*frontend->unlock;
            if (ui.screen!=unlock_ui::UnlockScreen::Costumes || ui.outfits.size()!=ids.size()+2)
                fail("Expected three skin mods and a skinned model in Costumes");
            for (std::size_t i=0;i<ids.size();++i)
                if (ui.outfits[i].id!=ids[i]) fail("Unexpected costume order");
            return ui;
        };
        const auto hover=[&](UnlockablesUi& ui,std::size_t slot,const std::wstring& tag) {
            const auto before=mod::snapshot();
            const auto suit=options.hero_costume;
            ui.costume_wheel.at.selected=unlock_ui::kCostumeCount+slot;
            unlock_sync_model();
            frame(tag);
            const auto& row=ui.outfits[slot];
            if (slot==2) {
                const auto it=before->previews.find(ids[slot]);
                if (!row.preview || it==before->previews.end() || row.preview->rgba!=it->second->rgba)
                    fail("The gallery replaced the custom preview");
            } else if (row.preview || !row.thumbnail || row.thumbnail->rgba.empty()) {
                fail("Missing generated thumbnail for "+ids[slot]);
            }
            if (before!=mod::snapshot() || options.hero_costume!=suit)
                fail("Looking at a costume changed the active mod set or equipped suit");
            const auto& image=slot==2 ? row.preview : row.thumbnail;
            std::printf("THUMBNAIL id=%s custom=%d size=%ux%u worn=%d\n",ids[slot].c_str(),
                        slot==2,image->width,image->height,row.equipped);
        };
        options.unlock_all=true;
        front_show(FrontPage::Main);
        front_action({{},FrontAction::Unlockables});
        auto& menu_ui=costumes();
        if (!mod::snapshot()->library.state().worn.empty()) fail("Use an unequipped test profile");
        for (std::size_t i=0;i<ids.size();++i) hover(menu_ui,i,L"hover-"+std::to_wstring(i));
        const auto cyan=menu_ui.outfits[0].thumbnail;
        if (cyan->rgba==menu_ui.outfits[1].thumbnail->rgba || cyan->rgba==menu_ui.outfits[3].thumbnail->rgba)
            fail("Different outfits shared the same generated preview");
        hover(menu_ui,0,L"again");
        if (cyan!=menu_ui.outfits[0].thumbnail) fail("The same thumbnail was generated twice");
        front_key(VK_ESCAPE);
        front_show(FrontPage::Main);
        front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
        const auto deadline=GetTickCount64()+90000;
        while (GetTickCount64()<deadline && !frontend->in_game) { render({}); Sleep(5); }
        if (!city || !frontend->in_game || city->venom) fail("Free roam did not start");
        for (int i=0;i<400 && (i<10 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
        front_pause();
        settle_pause();
        for (int i=0;i<12 && frontend->pause_menu.selected()!=5;++i) front_key(VK_DOWN);
        front_key(VK_RETURN);
        settle_pause();
        if (frontend->pause_menu.active()!=Menu::Unlockables) fail("Collection did not open from pause");
        auto& pause_ui_state=costumes();
        const auto at=city->hero.body.position;
        const auto health=city->hero.health;
        const auto vertices=city->hero.model.vertices.size();
        hover(pause_ui_state,0,L"pause");
        front_key(VK_RETURN);
        frame(L"equipped");
        hover(pause_ui_state,1,L"other");
        hover(pause_ui_state,3,L"other-model");
        const auto worn=mod::snapshot()->library.state().worn;
        if (worn.size()!=1 || worn.front()!=ids[0] || !pause_ui_state.outfits[0].equipped ||
            pause_ui_state.outfits[1].equipped || pause_ui_state.outfits[3].equipped ||
            !(city->hero.body.position==at) || city->hero.health!=health || city->hero.model.vertices.size()!=vertices)
            fail("Previewing another costume modified the hero");
        std::puts("THUMBNAIL_TEST generated=3 custom=1 cached=1 main=1 pause=1 worn=qa.cyan");
    }
