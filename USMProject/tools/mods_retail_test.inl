// MODS: hidden tour of the Original edition's pages (OPENUSM_TEST_MODS_MENU=1
// with --mods-test). Every page is presented at three shapes and in the five
// languages; the caller supplies a temporary library with the examples.
    void mods_test_menu(const std::wstring& capture) {
        namespace fs=std::filesystem;
        namespace mod=openusm::mods;
        if (!options.hidden || !frontend || remaster()) fail("Expected the hidden Original edition");
        const auto many=mods.folder;
        std::size_t frames=0;
        const auto frame=[&](const std::string& tag) {
            auto out=fs::path(capture);
            if (!out.empty()) out.replace_filename(out.stem().wstring()+L"-"+std::wstring(tag.begin(),tag.end())+out.extension().wstring());
            mods_spill.clear();
            frontend->dirty=true;
            if (!render(out.wstring())) fail("Mods page not presented");
            for (const auto& text : mods_spill) std::printf("MODS_SPILL %s: %s\n",tag.c_str(),text.c_str());
            if (!mods_spill.empty()) fail("A text of the mods menu leaves the page");
            ++frames;
        };
        const auto fixture=[&](const fs::path& root,const std::string& name,const std::string& fields) {
            fs::create_directories(root/name);
            std::ofstream out(root/name/"mod.json",std::ios::binary);
            out<<"{\"format\":1,\"id\":\"prueba."<<name<<"\","<<(fields.find("\"author\"")==std::string::npos?R"("author":"Taller","version":"1.0",)":"")<<fields<<"}";
            if (!out) fail("Could not write a mods fixture");
        };
        const auto pick=[&](const std::string& id) {
            const auto ids=mods_list();
            for (std::size_t i=0;i<ids.size();++i) if (mods.draft.entries[ids[i]].mod.id==id) {
                mods_selected=i;
                return;
            }
            fail("The mods list lacks "+id);
        };
        const auto shape=[&](int w,int h) { if (!set_display_size(w,h,false)) fail("Could not size the mods test"); };
        const auto speak=[&](openusm::world::GameLanguage language) {
            options.language=language;
            openusm::ui::set_language(language);
        };
        using L=openusm::world::GameLanguage;
        static constexpr std::pair<L,const char*> tongues[]={{L::Spanish,"es"},{L::English,"en"},{L::French,"fr"},
                                                            {L::German,"de"},{L::Italian,"it"},{L::PortugueseBrazil,"pt-br"}};
        const auto spoken=options.language;
        const auto across=[&](const std::string& tag) {
            shape(1024,768); frame(tag+"-4x3");
            shape(1680,720); frame(tag+"-21x9");
            shape(1280,720); frame(tag+"-16x9");
            for (const auto& [language,name] : tongues) if (language!=L::Spanish) { speak(language); frame(tag+"-"+name); }
            speak(L::Spanish);
        };
        shape(1280,720);
        front_show(FrontPage::Main);
        speak(L::Spanish);

        mods.folder=many/"_vacio";
        const auto preview=mods.folder/"installed-in-an-older-release"/"mod.json";
        fs::create_directories(preview.parent_path());
        std::ofstream(preview,std::ios::binary)
            <<R"({"format":1,"id":"example_mod_menu","name":"Preview","author":"Test","version":"1.0","type":"texture","changes":[]})";
        mods.draft={};
        mods_enter();
        if (!mods_list().empty() || !fs::is_regular_file(preview)) fail("The Mods menu exposed a development example");
        across("vacio");
        mods_key(VK_DOWN);
        if (mods_ui.empty!=1) fail("The empty page did not move");
        mods_key(VK_ESCAPE);
        if (mods_open) fail("Escape did not leave the empty page");

        mods.folder=many/"_uno";
        fs::create_directories(mods.folder);
        fs::copy(many/"example.skin",mods.folder/"example.skin",fs::copy_options::recursive);
        mods_enter();
        frame("uno");
        mods_key(VK_ESCAPE);

        fixture(many,"largo",R"("type":"texture","name":"La gran remasterización completa de todos los edificios, calles y carteles de Manhattan","author":"Equipo de restauración fotográfica del barrio de Queens y amigos","version":"12.34.56-beta.7","description":{"es":"Cambia las fachadas de la ciudad entera por fotos nuevas, retocadas a mano. Incluye los carteles de neón de Times Square, los puentes, el agua del río y los taxis. Conviene usarlo con el paquete de cielos y dejarlo arriba de los mods de trajes para que no se pisen.","en":"Replaces the facades of the whole city with new, hand-made pictures.","de":"Ersetzt die Fassaden der ganzen Stadt durch neue, handgemachte Bilder."},"changes":[])");
        fixture(many,"falta",R"("type":"model","name":"Autos de los setenta","description":"Necesita el paquete base de autos.","requires":["taller.base_de_autos"],"changes":[])");
        fixture(many,"apagado",R"("type":"music","name":"Banda sonora","description":"Usa el tema del menú.","requires":["example.musica"],"changes":[])");
        fixture(many,"choca",R"("type":"skin","name":"Traje negro","description":"No se lleva con Medianoche.","incompatible":["example.skin"],"changes":[])");
        fs::create_directories(many/"roto");
        std::ofstream(many/"roto"/"mod.json",std::ios::binary)<<"{\"format\":1,\n\"id\": }";
        mods.folder=many;
        mods_enter();
        if (mods_list().size()<=12) fail("Expected more than twelve mods");
        across("lista");
        mods_key(VK_END);
        frame("lista-final");
        mods_key(VK_HOME);
        mods_key(VK_LEFT);
        if (mods_filter!=6) fail("The type did not go back from the first");
        frame("lista-otros");
        for (int i=0;i<5;++i) mods_key(VK_RIGHT);
        if (mods_filter!=4) fail("The type did not advance");
        frame("lista-fuentes");
        mods_filter=0;
        mods_key('C');
        frame("sin-conflictos");
        mods_key('C');
        pick("prueba.largo");
        frame("largo");
        mods_key(VK_RETURN);
        if (mods_ui.page!=ModsView::Card) fail("The card did not open");
        across("ficha-largo");
        mods_key(VK_NEXT);
        frame("ficha-largo-abajo");
        mods_key(VK_ESCAPE);
        for (const auto* id : {"prueba.falta","prueba.apagado","prueba.choca","example.skin"}) { pick(id); mods_key(VK_SPACE); }
        pick("prueba.falta");
        frame("falta");
        mods_key(VK_RETURN);
        across("ficha-falta");
        mods_key(VK_ESCAPE);
        pick("prueba.apagado");
        frame("apagado");
        pick("prueba.choca");
        frame("choca");
        mods_key(VK_SPACE);
        pick("prueba.falta"); mods_key(VK_SPACE);
        pick("prueba.apagado"); mods_key(VK_SPACE);
        mods_filter=0;
        for (std::size_t i=0;i<mods.draft.entries.size();++i) if (mods.draft.entries[i].broken()) mods_selected=i;
        frame("roto");
        pick("example.conflicto_a"); mods_key(VK_SPACE);
        pick("example.conflicto_b"); mods_key(VK_SPACE);
        frame("conflicto");
        mods_key(VK_RETURN);
        across("ficha-conflicto");
        mods_ui.device=ModsDevice::Pad;
        frame("ficha-mando");
        mods_ui.device=ModsDevice::Mouse;
        frame("ficha-mouse");
        mods_key(VK_ESCAPE);
        mods_key('C');
        if (mods_list().size()!=2) fail("The conflicts are two");
        frame("conflictos");
        mods_key('C');
        mods_ui.device=ModsDevice::Pad;
        frame("lista-mando");
        mods_ui.device=ModsDevice::Mouse;
        frame("lista-mouse");
        mods_key(VK_TAB);
        across("opciones");
        mods_key(VK_UP);
        frame("opciones-final");
        mods_key(VK_ESCAPE);
        mods_key(VK_ESCAPE);
        if (!mods_ui.box || !mods_ui.box->ask) fail("Leaving did not ask about the changes");
        shape(1024,768); frame("pregunta-4x3"); shape(1680,720); frame("pregunta-21x9"); shape(1280,720);
        for (const auto& [language,name] : tongues) {  // asked again in each one
            speak(language);
            mods_key(VK_ESCAPE);
            mods_key(VK_ESCAPE);
            frame(std::string("pregunta-")+name);
        }
        speak(L::Spanish);
        mods_key(VK_ESCAPE);
        if (mods_ui.box || !mods_open || !mods_pending()) fail("Escape did not stay with the changes");
        mods_key('R');
        if (mods_ui.box || mods_pending()) fail("The changes were not applied");
        frame("aplicado");

        // The mouse: hover a row, open it, use the switch and the column.
        const auto point=[&](const ModsHot& spot,bool click,bool right=false) {
            const auto size=front_display_size();
            const auto to=[](float at,float span,float full,float layout) { return static_cast<int>((full-span)*0.5f+at*span/layout+0.5f); };
            mods_ui.mouse={-1,-1};
            mods_retail_mouse(to((spot.box.left+spot.box.right)*0.5f,size[0],static_cast<float>(width),640),
                              to((spot.box.top+spot.box.bottom)*0.5f,size[1],static_cast<float>(height),480),click,right);
        };
        const auto spot=[&](const auto& wanted) {
            const auto found=std::find_if(mods_ui.hot.begin(),mods_ui.hot.end(),wanted);
            if (found==mods_ui.hot.end()) fail("The mouse has nowhere to go");
            return *found;
        };
        mods_key(VK_HOME);
        frame("mouse");
        const auto third=[](const ModsHot& h){return h.key==VK_RETURN && h.row==2;};
        point(spot(third),false);
        if (mods_selected!=2) fail("The mouse did not choose the row");
        const bool was=mods_chosen()->requested;
        point(spot(third),false,true);
        if (mods_chosen()->requested==was) fail("The right button did not switch the mod");
        point(spot([](const ModsHot& h){return h.key==VK_SPACE && h.row==2;}),true);
        if (mods_chosen()->requested!=was) fail("The state did not switch the mod back");
        point(spot(third),true);
        if (mods_ui.page!=ModsView::Card) fail("The mouse did not open the card");
        frame("mouse-ficha");
        point(spot([](const ModsHot& h){return h.mod==3;}),true);
        if (mods_selected!=3) fail("The column did not change the mod");
        point(spot([](const ModsHot& h){return h.key==VK_ESCAPE;}),true);
        point(spot([](const ModsHot& h){return h.key==VK_ESCAPE;}),true);
        frame("mouse-sale");
        if (mods_open) point(spot([](const ModsHot& h){return h.key==VK_ESCAPE;}),true);
        if (mods_open) fail("The mouse could not leave");
        shape(1280,720);
        frame("menu-principal");

        // Over the game, with its animation.
        front_launch(std::nullopt,FrontLaunch::FreeSpiderMan);
        for (int i=0;i<4000 && !frontend->in_game;++i) { render({}); Sleep(5); }
        if (!city || !frontend->in_game || city->venom) fail("Free Spider-Man did not start");
        for (int i=0;i<400 && (i<10 || city->stream_job.job || city_fade());++i) { render({}); Sleep(6); }
        // An interface mod is composed at the display's size without the HD options, and only while it is on.
        const auto wear_icon=[&](bool on) {
            for (auto& e : mods.draft.entries) if (e.mod.id=="example.interfaz") e.requested=on;
            if (!mods_apply(true)) fail("The interface mod was not applied");
            for (int i=0;i<4;++i) { render({}); Sleep(60); }
            if (mods_ui_art!=on || (!options.hd_text && !options.ui_textures_hd() && (hud_scale()>1.4f)!=on))
                fail("The interface mod did not set the HUD's size");
            frame(on?"hud-mod":"hud-original");
        };
        wear_icon(true);
        wear_icon(false);
        front_pause();
        settle_pause();
        mods_slides=true;
        mods_key('M');
        if (!mods_open || !mods_sliding()) fail("The pause did not slide to the mods");
        const auto part=[&](int steps) {
            for (int i=0;i<steps;++i) mods_ui.slide.update(1.0f/30.0f,pause_context());
            mods_ui.tick=0;
        };
        part(7); frame("pausa-entra-1");
        part(8); frame("pausa-entra-2");
        mods_settle();
        across("pausa");
        pick("example.skin");
        mods_key(VK_RETURN);
        frame("pausa-ficha");
        mods_ui.action=1;
        mods_key(VK_RETURN);
        if (mod::snapshot()->library.state().worn!=std::vector<std::string>{"example.skin"}) fail("The suit was not put on");
        frame("pausa-traje");
        mods_key(VK_RETURN);
        if (!mod::snapshot()->library.state().worn.empty()) fail("The suit was not taken off");
        frame("pausa-sin-traje");
        mods_key(VK_ESCAPE);
        mods_key(VK_TAB);
        frame("pausa-opciones");
        mods_key(VK_ESCAPE);
        mods_key(VK_ESCAPE);
        if (!mods_ui.closing) fail("The mods did not slide away");
        part(8); frame("pausa-sale");
        mods_settle();
        frame("pausa-raiz");
        if (mods_open || frontend->pause_menu.active()!=pause_ui::Menu::Root) fail("The pause menu did not come back");
        mods_slides=false;
        speak(spoken);
        std::printf("MODS_MENU_TEST frames=%zu shapes=3 languages=%zu mouse=1 pause=1 suit=1\n",frames,std::size(tongues));
    }
