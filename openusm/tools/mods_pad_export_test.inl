// MODS: simulated XInput events. The caller supplies a fresh --mods-test library.
    std::filesystem::path mods_pad_temp;
    bool mods_pad_folder=false;
    bool mods_pad_isolated() const {
        return options.hidden && options.game_menu && options.mods_test &&
               !mods_pad_temp.empty() && mods.folder==mods_pad_temp;
    }
    void mods_test_pad_export(const std::wstring& capture) {
        namespace fs=std::filesystem;
        namespace mod=openusm::mods;
        if (!frontend || !fs::equivalent(mods.folder.parent_path(),fs::temp_directory_path()) ||
            fs::canonical(mods.folder)!=mods.folder || mods.folder.filename().wstring().rfind(L"mods-test-",0)!=0)
            fail("Expected a temporary Mods library");
        mods_pad_temp=mods.folder;
        if (!mods_pad_isolated() || !mod::snapshot()->library.state().enabled.empty())
            fail("Expected --game --hidden --mods-test with a clean profile");
        const auto frame=[&](const wchar_t* suffix) {
            auto path=fs::path(capture);
            if (!path.empty()) path.replace_filename(path.stem().wstring()+suffix+path.extension().wstring());
            frontend->dirty=true;
            if (!render(path.wstring())) fail("Mods test frame not presented");
        };
        const auto fixture=[&](const std::string& name,const std::string& changes) {
            const auto dir=mods.folder/name;
            if (!fs::create_directory(dir)) fail("Duplicate Mods fixture");
            std::ofstream out(dir/"mod.json",std::ios::binary);
            out.exceptions(std::ios::failbit|std::ios::badbit);
            out<<R"({"format":1,"name":"Probe","author":"Test","version":"1","type":"texture","id":"test.)"
               <<name<<R"(","description":")"<<std::string(500,'a')<<R"(","changes":[)"<<changes<<"]}";
            out.close();
            return dir;
        };
        fixture("detail",{});
        unsigned actions=0;
        const auto press=[&](WORD bit) { front_gamepad(bit); };
        // The Original has pages instead of the twelve buttons: the same action by its own route.
        const auto invoke_page=[&](std::size_t tool) {
            const auto down=[&](std::size_t& cursor,std::size_t wanted) {
                for (int i=0;i<12 && cursor!=wanted;++i) press(XINPUT_GAMEPAD_DPAD_DOWN);
                if (cursor!=wanted) fail("Pad did not reach the row "+std::to_string(wanted));
            };
            const auto option=[&](std::size_t row) {
                press(XINPUT_GAMEPAD_Y);
                if (mods_ui.page!=ModsView::Tools) fail("Y did not open the options");
                down(mods_ui.tool,row);
                press(XINPUT_GAMEPAD_A);
            };
            if (!mods_open || mods_ui.page!=ModsView::List || mods_ui.box) fail("Pad is not on the mods list");
            switch (tool) {
            case 0: press(XINPUT_GAMEPAD_X); break;
            case 1: case 2: {
                press(XINPUT_GAMEPAD_A);
                const auto acts=mods_acts(*mods_chosen());
                const auto wanted=tool==1?ModsAct::Up:ModsAct::Down;
                down(mods_ui.action,static_cast<std::size_t>(std::find(acts.begin(),acts.end(),wanted)-acts.begin()));
                press(XINPUT_GAMEPAD_A);
                press(XINPUT_GAMEPAD_B);
                break;
            }
            case 3: press(XINPUT_GAMEPAD_DPAD_RIGHT); break;
            case 4: option(2); press(XINPUT_GAMEPAD_B); break;
            case 5: press(XINPUT_GAMEPAD_START); break;
            case 6: option(7); press(XINPUT_GAMEPAD_B); break;
            case 7: option(3); press(XINPUT_GAMEPAD_B); break;
            case 8: option(5); press(XINPUT_GAMEPAD_B); break;
            case 9: option(4); press(XINPUT_GAMEPAD_B); break;
            case 10: option(6); press(XINPUT_GAMEPAD_B); break;
            default:
                press(XINPUT_GAMEPAD_A);
                press(XINPUT_GAMEPAD_RIGHT_SHOULDER);
                if (!mods_ui.line) fail("The card did not scroll");
                press(XINPUT_GAMEPAD_LEFT_SHOULDER);
                if (mods_ui.line) fail("The card did not scroll back");
                press(XINPUT_GAMEPAD_B);
            }
            if (mods_ui.page!=ModsView::List) fail("Pad did not come back to the list");
            actions|=1u<<tool;
        };
        const auto invoke=[&](std::size_t tool) {
            if (!remaster()) { invoke_page(tool); return; }
            const auto chosen=mods_selected;
            if (!mods_on_tools) press(XINPUT_GAMEPAD_DPAD_RIGHT);
            if (mods_tool/6!=tool/6) press(tool<6?XINPUT_GAMEPAD_DPAD_UP:XINPUT_GAMEPAD_DPAD_DOWN);
            for (int i=0;i<6 && mods_tool!=tool;++i) press(XINPUT_GAMEPAD_DPAD_RIGHT);
            if (!mods_open || !mods_on_tools || mods_tool!=tool || mods_selected!=chosen)
                fail("Pad did not reach Mods tool "+std::to_string(tool));
            press(XINPUT_GAMEPAD_A);
            actions|=1u<<tool;
        };
        const auto select_mod=[&](const std::string& id) {
            const auto ids=mods_list();
            if (remaster()) {
                if (mods_on_tools) press(mods_tool<6?XINPUT_GAMEPAD_DPAD_UP:XINPUT_GAMEPAD_DPAD_DOWN);
                if (mods_on_tools) fail("Pad did not return to the mod list");
                const auto found=std::find_if(ids.begin(),ids.end(),[&](std::size_t i){return mods.draft.entries[i].mod.id==id;});
                if (found==ids.end()) fail("Missing test mod "+id);
                const auto target=static_cast<std::size_t>(found-ids.begin());
                for (std::size_t i=0;i<ids.size() && mods_selected!=target;++i)
                    press(mods_selected<target?XINPUT_GAMEPAD_DPAD_DOWN:XINPUT_GAMEPAD_DPAD_UP);
                if (mods_selected!=target || mods_on_tools) fail("Pad did not select "+id);
                return;
            }
            for (std::size_t i=0;i<ids.size();++i) {
                if (mods.draft.entries.at(ids.at(mods_selected)).mod.id==id) return;
                press(XINPUT_GAMEPAD_DPAD_DOWN);
            }
            fail("Pad did not find "+id);
        };
        const auto winner=[&](const mod::Library& lib,const char* id) {
            const mod::Entry* owner=nullptr;
            if (!lib.lookup("texture",openusm::retail_hash("NAT_SKY_DAY"),"city_arena",&owner) ||
                !owner || owner->mod.id!=id) fail("Wrong conflict priority");
        };
        front_show(FrontPage::Main);
        const auto rows=front_rows();
        for (std::size_t i=0;i<rows.size() && rows.at(frontend->selected).action!=FrontAction::Mods;++i)
            press(XINPUT_GAMEPAD_DPAD_DOWN);
        if (rows.at(frontend->selected).action!=FrontAction::Mods) fail("Mods not reachable from Main");
        press(XINPUT_GAMEPAD_A);
        if (!mods_open || mods_list().empty()) fail("Mods did not open with test examples");
        if (remaster()) {
            // Cross the boundaries with both input paths. A button must not
            // change rows on a horizontal move or move the selected mod.
            const auto check=[&](bool grid,std::size_t tool) {
                if (mods_on_tools!=grid || (grid && mods_tool!=tool) || mods_selected!=0)
                    fail("Wrong Mods focus at button "+std::to_string(tool));
            };
            check(false,0);
            press(XINPUT_GAMEPAD_DPAD_UP); check(true,6);
            press(XINPUT_GAMEPAD_DPAD_LEFT); check(true,11);
            press(XINPUT_GAMEPAD_DPAD_UP); check(true,5);
            press(XINPUT_GAMEPAD_DPAD_RIGHT); check(true,0);
            press(XINPUT_GAMEPAD_DPAD_UP); check(false,0);
            front_key(VK_RIGHT); check(true,0);
            front_key(VK_LEFT); check(true,5);
            front_key(VK_DOWN); check(true,11);
            front_key(VK_DOWN); check(false,0);
            front_key('C');
            if (!mods_list().empty()) fail("Expected no active conflicts before enabling mods");
            frame(L"-empty");
            check(true,11);
            press(XINPUT_GAMEPAD_DPAD_DOWN); check(true,5);
            press(XINPUT_GAMEPAD_DPAD_UP); check(true,11);
            front_key('C');
            press(XINPUT_GAMEPAD_DPAD_DOWN); check(false,0);
            const auto last=mods_list().size()-1;
            for (std::size_t i=0;i<=last;++i) press(XINPUT_GAMEPAD_DPAD_DOWN);
            if (!mods_on_tools || mods_tool!=5 || mods_selected!=last) fail("List did not enter the top row");
            press(XINPUT_GAMEPAD_DPAD_UP);
            if (mods_on_tools || mods_selected!=last) fail("Lost mod at bottom of list");
            std::puts("MODS_GRID_TEST rows=2 columns=6 keyboard=1 pad=1 empty=1");
        } else {
            press(XINPUT_GAMEPAD_DPAD_UP);
            if (mods_selected+1!=mods_list().size()) fail("Pad did not wrap to last row");
            press(XINPUT_GAMEPAD_DPAD_DOWN);
            if (mods_selected!=0) fail("Pad did not return to first row");
        }
        select_mod("test.detail");
        invoke(11);
        frame(L"-detail");
        if (remaster() && mods_detail!=1) fail("Detail page two missing");
        invoke(11);
        frame(L"-first");
        if (mods_detail!=0) fail("Detail pages did not wrap");
        std::set<std::size_t> filters;
        std::set<std::size_t> visible;
        do {
            invoke(3);
            if (!filters.insert(mods_filter).second || filters.size()>16) fail("Pad filter cycle stalled");
            if (mods_filter) for (const auto index : mods_list())
                if (!visible.insert(index).second) fail("Mod in multiple filters");
        } while (mods_filter);
        if (filters.size()!=7 || visible.size()!=mods_list().size()) fail("Filter coverage incomplete");
        select_mod("example.conflicto_a"); invoke(0);
        select_mod("example.conflicto_b"); invoke(0);
        winner(mods.draft,"example.conflicto_b");
        invoke(1); winner(mods.draft,"example.conflicto_a");
        invoke(2); winner(mods.draft,"example.conflicto_b");
        invoke(4);
        if (!mods_conflicts || mods_list().size()!=2) fail("Conflict view missing");
        frame(L"-conflicts");
        invoke(4);
        if (mods_conflicts) fail("Could not leave conflict view");
        invoke(5); winner(mod::snapshot()->library,"example.conflicto_b");
        invoke(7);
        if (!mods.draft.state().enabled.empty()) fail("Pad did not clear draft");
        press(XINPUT_GAMEPAD_B);
        if (!remaster()) {  // the Original asks first: the second answer is no
            if (!mods_ui.box || !mods_ui.box->ask) fail("B did not ask about the pending changes");
            press(XINPUT_GAMEPAD_DPAD_RIGHT);
            press(XINPUT_GAMEPAD_A);
        }
        if (mods_open || frontend->page!=FrontPage::Main) fail("B did not return to Main");
        press(XINPUT_GAMEPAD_A);
        if (!mods_open || mods.draft.state().enabled.size()!=2) fail("B did not discard pending changes");
        invoke(7); invoke(5);
        if (!mod::snapshot()->library.state().enabled.empty()) fail("Mods still enabled");
        invoke(6);
        if (!mods_pad_folder) fail("Folder request missing");
        invoke(8);
        if (!fs::is_regular_file(mods.folder/"mi_mod_1"/"mod.json")) fail("No mod created");
        select_mod("local.mi_mod_1");
        invoke(9);
        if (!mods.draft.editing) fail("Editing not enabled");
        invoke(9);
        if (mods.draft.editing) fail("Editing not disabled");
        press(XINPUT_GAMEPAD_B);

        front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
        frame(L"-loading");
        for (int i=0;i<4000 && !frontend->in_game;++i) { render({}); Sleep(5); }
        if (!city || !frontend->in_game || city->venom) fail("Free Spider-Man did not start");
        for (int i=0;i<400 && (i<10 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
        front_pause();
        settle_pause();
        const auto at=city->hero.body.position;
        const auto hp=city->hero.health;
        press(XINPUT_GAMEPAD_Y);
        if (!mods_open || frontend->page!=FrontPage::Pause) fail("Y did not open Mods from Pause");
        invoke(10);
        frame(L"-export");
        std::printf("MODS_EXPORT notice=%s\n",mods.message.c_str());
        // Independent directory read: never infer a target from the exporter's return value.
        const auto exported=mods.folder/"_exportado";
        std::map<std::uint32_t,SceneTexture> expected;
        for (const auto& tex : city->hero.model.textures) {
            if (!tex.has_pixels() || tex.source.pack.empty()) continue;
            std::ifstream input(fs::path(tex.source.pack),std::ios::binary|std::ios::ate);
            const auto directory=read_pack_rows(input);
            if (!directory) fail("Could not read hero pack");
            for (const auto& row : directory->tl_entries) if (row.tl_type==1 && row.vector_index==tex.source.row) {
                expected.emplace(row.name_hash,tex);
                break;
            }
        }
        const auto filename=[](std::uint32_t hash) {
            char leaf[24]{};
            std::snprintf(leaf,sizeof leaf,"0x%08X.png",static_cast<unsigned>(hash));
            return std::string(leaf);
        };
        const auto matches=[](const mod::Image& a,const mod::Image& b) {
            return a.width==b.width && a.height==b.height && a.row_stride==b.row_stride && a.rgba==b.rgba;
        };
        if (expected.empty() || !fs::is_directory(exported)) fail("No in-game exports");
        std::size_t files=0;
        for (const auto& file : fs::directory_iterator(exported)) {
            if (!file.is_regular_file()) fail("Unexpected export directory");
            ++files;
        }
        if (files!=expected.size()) fail("Wrong number of exported files");
        for (const auto& item : expected) {
            const auto leaf=filename(item.first);
            const auto data=mod::read_data(exported,leaf,mod::file_limit("texture"));
            const auto decoded=mod::decode_image(data,false,64u<<20);
            if (mod::resource_hash(fs::path(leaf).stem().string())!=item.first ||
                !matches(decoded,*item.second.image)) fail("PNG mismatch for "+leaf);
        }
        const auto id=openusm::retail_hash("US_BODY_HIGH");
        if (!expected.count(id)) fail("Missing US_BODY_HIGH on Spider-Man");
        const auto& body=expected.at(id);
        const auto pack=mod::pack_key(fs::path(body.source.pack).filename().u8string());
        const auto png=filename(id);
        const auto target=fs::path(png).stem().string();
        const auto original=mod::read_data(exported,png,mod::file_limit("texture"));
        invoke(10);
        if (mods.message.find("Ya existe")==std::string::npos ||
            original!=mod::read_data(exported,png,mod::file_limit("texture")))
            fail("Export did not refuse an existing file");
        const auto dir=fixture("roundtrip",R"({"kind":"texture","target":")"+target+R"(","file":")"+png+R"("})");
        fs::copy_file(exported/png,dir/png);
        press(XINPUT_GAMEPAD_B);
        press(XINPUT_GAMEPAD_Y);
        select_mod("test.roundtrip");
        invoke(0);
        const auto verify=[&](const mod::Image& wanted) {
            invoke(5);
            const auto bundle=mod::snapshot();
            const auto* loaded=bundle->image("texture",id,pack);
            if (!loaded || loaded==body.image.get() || !matches(*loaded,wanted) ||
                mods_rows.pixels(body)!=loaded) fail("Round-trip PNG did not reach hero texture lookup");
            if (std::none_of(scene.textures.begin(),scene.textures.end(),
                [&](const auto& tex){return tex.has_pixels() && mods_rows.pixels(tex)==loaded;}))
                fail("Round-trip PNG not bound to the live scene");
        };
        verify(*body.image);
        frame(L"-roundtrip");
        auto edited=*body.image;
        for (std::size_t i=0;i<edited.rgba.size();i+=4) edited.rgba[i]^=0xff;
        mod::export_image(dir,id,edited);
        // Use the same save-in-place pattern as an image editor. This path
        // belongs exclusively to our temporary test fixture.
        {
            const auto bytes=mod::read_data(dir/"_exportado",png,mod::file_limit("texture"));
            std::ofstream replace(dir/png,std::ios::binary|std::ios::trunc);
            replace.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
            replace.close();
            if (!replace) fail("Could not save the test edit");
        }
        verify(edited);
        frame(L"-edited");
        invoke(7); invoke(5);
        if (mod::snapshot()->image("texture",id,pack) || mods_rows.pixels(body)!=body.image.get())
            fail("Original texture was not restored");
        press(XINPUT_GAMEPAD_B);
        if (mods_open || frontend->page!=FrontPage::Pause || !(city->hero.body.position==at) ||
            city->hero.health!=hp || actions!=0xfffu) fail("Pad coverage or paused state changed");
        frame(L"-restored");
        std::printf("MODS_EXPORT_TEST files=%zu target=%s roundtrip=1 edited=1 restored=1\n",files,png.c_str());
        std::puts("MODS_PAD_TEST actions=12 filters=7 main=1 pause=1 folder_intercepted=1 hardware=0");
        mods_pad_temp.clear();
    }
