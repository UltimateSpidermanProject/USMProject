struct GameplayModsView {
        std::size_t menu=0, row=0, first=0;
        bool from_game=false, characters=false, interiors=false;
        openusm::mods::GameplayMenu interior_menu;
        bool submenu() const { return characters || interiors; }
        std::string notice, god_owner, debug_owner, jump_owner;
    } gameplay_mods;
    static const openusm::mods::GameplayMenu& gameplay_characters() {
        using namespace openusm::mods;
        static const auto menu=[] {
            GameplayMenu result{GameplayLabel{{{"en","Characters and bosses"},{"es","Personajes y jefes"}}},{}};
            result.items.push_back({GameplayLabel{{{"en","Spider-Man"}}},GameplayAction::SwitchCharacter,0});
            result.items.push_back({GameplayLabel{{{"en","Venom"}}},GameplayAction::SwitchCharacter,1});
            struct Entry { const char* name; const char* model; bool native; };
            static constexpr Entry entries[]{
                {"Spider-Man (Classic)","ULTIMATE_SPIDERMAN:ultimate_spiderman",false},
                {"Arachno-Man","ARACHNO_MAN_COSTUME:arachno_man_costume",false},
                {"Peter Parker","PETER_PARKER_COSTUME:peter_parker_costume",false},
                {"Hooded Peter","PETER_HOODED_COSTUME:peter_hooded_costume",false},
                {"Black Suit","USM_BLACKSUIT_COSTUME:usm_blacksuit_costume",false},
                {"Wrestler","USM_WRESTLING_COSTUME:usm_wrestling_costume",false},
                {"Venom (Spider Emblem)","VENOM_SPIDER:venom_spider",false},
                {"Carnage","PK_V12_VENVSCAR:carnage",true},
                {"Rhino","S04_RHINO_PHASE1:rhino:rhino_phase2",true},
                {"Wolverine","PK_V02_WOLVERINE:wolverine",true},
                {"Shocker","S02_SHOCKER_PACK:shocker:shocker_s02",true},
                {"Electro","ELECTRO_SUIT_PACK:electro_suit",true},
                {"Electro (Unsuited)","ELECTRO_NOSUIT_PACK:electro_nosuit",true},
                {"Green Goblin","PK_S07_GG_VS_SPIDEY:green_goblin",true},
                {"Beetle","PK_V10_BEETLE:beetle",true},
                {"Silver Sable","S10_P4:sable",true},
                {"Human Torch","PK_LM_STORM_RACES:johnny_storm",true},
            };
            for (const auto& entry : entries)
                result.items.push_back({GameplayLabel{{{"en",entry.name}}},GameplayAction::SwitchCharacter,0,
                                        gameplay_model(entry.model),entry.native});
            return result;
        }();
        return menu;
    }

    const openusm::mods::GameplayMenu& gameplay_visible_menu(const openusm::mods::GameplayMenu& list) const {
        if (gameplay_mods.interiors) return gameplay_mods.interior_menu;
        if (gameplay_mods.characters) return gameplay_characters();
        return list;
    }

    void gameplay_list_interiors() {
        using namespace openusm::mods;
        auto& menu=gameplay_mods.interior_menu;
        menu={GameplayLabel{{{"en","Interior teleport"},{"es","Traslado a interiores"}}},{}};
        menu.items.push_back({GameplayLabel{{{"en","Return outside"},{"es","Volver al exterior"}}},GameplayAction::TeleportInterior});
        for (std::size_t i=0; i<city->districts.size(); ++i) {
            if (!(city->district_flags[i]&0x22u) || city->district_packs[i].empty()) continue;
            const auto& name=city->districts[i].name;
            GameplayItem item{GameplayLabel{{{"en",name}}},GameplayAction::TeleportInterior};
            item.destination=name;
            menu.items.push_back(std::move(item));
        }
        std::sort(menu.items.begin()+1,menu.items.end(),[](const auto& a,const auto& b) { return a.destination<b.destination; });
    }

    bool gameplay_can_teleport() const {
        const auto& w=*city;
        return w.roam && !w.campaign && !w.igc && !mission_movie && !w.death &&
            !w.roam->city->loading() && !w.roam->city->mission() && pause_context(true).can_recover();
    }

    static constexpr std::size_t kGameplayVisibleItems = 8;
    static constexpr float kGameplayRowsY = 118, kGameplayRowHeight = 31;

    bool gameplay_menu_active() const {
        return frontend && frontend->page==FrontPage::GameplayMods;
    }

    const char* gameplay_word(const char* english,const char* spanish) const {
        return options.language==openusm::world::GameLanguage::Spanish ? spanish : english;
    }

    bool gameplay_free_roam() const {
        return city && city->roam && !city->campaign && !city->roam->city->loading() &&
            !city->interior_return && pause_context(true).can_recover();
    }

    void gameplay_release_disabled() {
        const auto bundle=openusm::mods::snapshot();
        gameplay_sync_player(bundle);
        if (gameplay_mods.god_owner.empty() && gameplay_mods.debug_owner.empty() &&
            gameplay_mods.jump_owner.empty() && !gameplay_menu_active()) return;
        const auto active=[&](const std::string& id) {
            return std::any_of(bundle->gameplay.begin(),bundle->gameplay.end(),[&](const auto& menu) { return menu.mod_id==id; });
        };
        if (!gameplay_mods.god_owner.empty() && !active(gameplay_mods.god_owner)) {
            if (city) city->hero.sdk_invulnerable=city->hero.sdk_rule_invulnerable;
            gameplay_mods.god_owner.clear();
        }
        if (!gameplay_mods.debug_owner.empty() && !active(gameplay_mods.debug_owner))
            gameplay_mods.debug_owner.clear();
        if (!gameplay_mods.jump_owner.empty() && !active(gameplay_mods.jump_owner)) {
            if (city) city->hero.sdk_jump_override.reset();
            gameplay_mods.jump_owner.clear();
        }
        if (gameplay_menu_active() && bundle->gameplay.empty()) gameplay_close();
    }

    bool gameplay_pause_entry() const {
        return frontend && frontend->in_game && frontend->page==FrontPage::Pause && !mods_open &&
            !frontend->save_menu_open && frontend->pause_menu.active()==openusm::world::pause::Menu::Root && !frontend->pause_menu.dialog_visible() &&
            !openusm::mods::snapshot()->gameplay.empty();
    }

    bool gameplay_open() {
        if (!frontend || !frontend->in_game || !city || options.no_mods || mods_open ||
            frontend->binding_capture || frontend->save_menu_open || city->death || city->credits ||
            city->igc || mission_movie || cut_holds() || accept_box() || city->zoom_map.active() ||
            (city->roam && city->roam->city->pauses_game())) return false;
        const bool from_game=!front_overlay();
        if ((!from_game && !gameplay_pause_entry()) ||
            openusm::mods::snapshot()->gameplay.empty()) return false;
        if (from_game) { front_pause(); settle_pause(); }
        gameplay_mods.menu=gameplay_mods.row=gameplay_mods.first=0;
        gameplay_mods.from_game=from_game;
        gameplay_mods.characters=gameplay_mods.interiors=false;
        gameplay_mods.notice.clear();
        front_show(FrontPage::GameplayMods);
        return true;
    }

    void gameplay_close() {
        gameplay_mods.characters=gameplay_mods.interiors=false;
        front_show(FrontPage::Pause);
        frontend->pause_tick=GetTickCount64();
        if (gameplay_mods.from_game) front_action({{},FrontAction::Resume});
    }

    bool gameplay_shortcut(WPARAM key) {
        if (key!=VK_F7) return false;
        if (gameplay_menu_active()) { gameplay_close(); return true; }
        return gameplay_open();
    }

    bool gameplay_item_enabled(const openusm::mods::GameplayItem& item) const {
        using A=openusm::mods::GameplayAction;
        switch (item.action) {
        case A::BrowseCharacters: return gameplay_free_roam();
        case A::SwitchCharacter:
            if (!gameplay_free_roam()) return false;
            if (item.model) return !(item.model==city->sdk_model) || item.native_moves!=city->hero.sdk_native_moves;
            return (item.value!=0)!=city->venom || city->sdk_model.has_value();
        case A::ReturnToBugle: case A::SetTime: return gameplay_free_roam();
        case A::BrowseInteriors: return gameplay_can_teleport();
        case A::TeleportInterior: return gameplay_can_teleport() && (!item.destination.empty() || city->interior_return.has_value());
        case A::SetHealth: case A::AdjustHealth: return city->hero.health>0;
        case A::SetJumpHeight: case A::AdjustJumpHeight:
        case A::AddHealth: case A::RestoreHealth: case A::ToggleInvincibility:
            return city->hero.health>0 && !city->death;
        default: return true;
        }
    }

    void gameplay_confirm(const openusm::mods::Bundle::Gameplay& entry, const openusm::mods::GameplayItem& item) {
        using A=openusm::mods::GameplayAction;
        if (!gameplay_item_enabled(item)) {
            gameplay_mods.notice=gameplay_word("Unavailable here","No disponible aquí");
            return;
        }
        auto& hero=city->hero;
        switch (item.action) {
        case A::AddHealth:
            write_feed_hp(hero,std::min(city_hp(hero)+static_cast<float>(item.value),static_cast<float>(hero.max_health)));
            break;
        case A::SetHealth:
        case A::AdjustHealth: {
            const float hp=static_cast<float>(item.value)+(item.action==A::AdjustHealth ? city_hp(hero) : 0.0f);
            write_feed_hp(hero,std::clamp(hp,1.0f,static_cast<float>(hero.max_health)));
            break;
        }
        case A::BrowseInteriors:
            gameplay_list_interiors();
            gameplay_mods.interiors=true;
            gameplay_mods.first=gameplay_mods.row=0;
            gameplay_mods.notice.clear();
            return;
        case A::TeleportInterior: {
            bool moved=false;
            try {
                if (item.destination.empty()) moved=toggle_city_interior();
                else {
                    const auto where=std::find_if(city->districts.begin(),city->districts.end(),[&](const auto& district) {
                        return openusm::retail_hash(district.name)==openusm::retail_hash(item.destination);
                    });
                    if (where!=city->districts.end()) moved=toggle_city_interior(where-city->districts.begin());
                }
            } catch (const std::exception& err) {
                std::fprintf(stderr,"MOD_INTERIOR %s: %s\n",item.destination.c_str(),err.what());
            }
            if (moved) gameplay_close();
            else gameplay_mods.notice=gameplay_word("No safe spawn in this interior","Sin punto de entrada en este interior");
            return;
        }
        case A::RestoreHealth:
            write_feed_hp(hero,static_cast<float>(hero.max_health));
            break;
        case A::ToggleInvincibility:
            if (gameplay_mods.god_owner.empty()) gameplay_mods.god_owner=entry.mod_id;
            else gameplay_mods.god_owner.clear();
            hero.sdk_invulnerable=hero.sdk_rule_invulnerable || !gameplay_mods.god_owner.empty();
            if (hero.sdk_invulnerable) city->hero_poison={};
            break;
        case A::SetJumpHeight:
            if (item.value) {
                hero.sdk_jump_override=item.value;
                gameplay_mods.jump_owner=entry.mod_id;
            } else {
                hero.sdk_jump_override.reset();
                gameplay_mods.jump_owner.clear();
            }
            break;
        case A::AdjustJumpHeight:
            hero.sdk_jump_override=std::clamp(hero.jump_height_percent()+item.value,
                openusm::mods::kJumpHeightMin,openusm::mods::kJumpHeightMax);
            gameplay_mods.jump_owner=entry.mod_id;
            break;
        case A::BrowseCharacters:
            gameplay_mods.characters=true;
            gameplay_mods.first=gameplay_mods.row=0;
            gameplay_mods.notice.clear();
            return;
        case A::SwitchCharacter:
            if (item.model) {
                if (!gameplay_set_avatar(item.model,item.native_moves)) {
                    gameplay_mods.notice=gameplay_word("Model unavailable","Modelo no disponible");
                    return;
                }
                city->sdk_manual_avatar=true;
                gameplay_load_attacks();
                gameplay_close();
            } else if ((item.value!=0)==city->venom) {
                gameplay_set_avatar(std::nullopt,false);
                city->sdk_manual_avatar=true;
                gameplay_load_attacks();
                gameplay_close();
            } else {
                gameplay_mods.god_owner.clear();
                gameplay_mods.jump_owner.clear();
                pause_leave_to_city(item.value!=0);
            }
            return;
        case A::ToggleDebug:
            if (gameplay_mods.debug_owner.empty()) gameplay_mods.debug_owner=entry.mod_id;
            else gameplay_mods.debug_owner.clear();
            break;
        case A::SetTime:
            choose_city_time(item.value);
#ifdef OPENUSM_HAS_VULKAN
            if (vulkan_view) vulkan_view->invalidate_frozen_world();
#endif
            break;
        case A::ReturnToBugle:
            return_to_bugle(true);
#ifdef OPENUSM_HAS_VULKAN
            if (vulkan_view) vulkan_view->invalidate_frozen_world();
#endif
            break;
        case A::ResetTools:
            hero.sdk_invulnerable=hero.sdk_rule_invulnerable;
            gameplay_mods.god_owner.clear();
            gameplay_mods.debug_owner.clear();
            hero.sdk_jump_override.reset();
            gameplay_mods.jump_owner.clear();
            break;
        }
        gameplay_mods.notice=gameplay_word("Applied","Aplicado");
    }

    void gameplay_key(WPARAM key) {
        if (key==VK_ESCAPE || key==VK_BACK || key==VK_PAUSE) {
            if (gameplay_mods.submenu()) {
                gameplay_mods.characters=gameplay_mods.interiors=false;
                gameplay_mods.first=gameplay_mods.row=0;
                frontend->dirty=true;
            } else gameplay_close();
            return;
        }
        const auto bundle=openusm::mods::snapshot();
        const auto& menus=bundle->gameplay;
        if (menus.empty()) { gameplay_close(); return; }
        auto& ui=gameplay_mods;
        ui.menu=std::min(ui.menu,menus.size()-1);
        if (!ui.submenu() && (key=='Q' || key=='E' || key==VK_LEFT || key==VK_RIGHT)) {
            const bool next=key=='E' || key==VK_RIGHT;
            ui.menu=(ui.menu+(next ? 1 : menus.size()-1))%menus.size();
            ui.first=ui.row=0;
            ui.notice.clear();
        } else {
            const auto& entry=menus[ui.menu];
            const auto& items=gameplay_visible_menu(entry.menu).items;
            ui.row=std::min(ui.row,items.size()-1);
            if (key==VK_UP) ui.row=(ui.row+items.size()-1)%items.size();
            if (key==VK_DOWN) ui.row=(ui.row+1)%items.size();
            if (ui.row<ui.first) ui.first=ui.row;
            if (ui.row>=ui.first+kGameplayVisibleItems) ui.first=ui.row+1-kGameplayVisibleItems;
            if (key==VK_RETURN || key==VK_SPACE) gameplay_confirm(entry,items[ui.row]);
        }
        frontend->dirty=true;
    }

    void gameplay_pad(WORD pressed) {
        if (pressed & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START)) gameplay_key(VK_ESCAPE);
        else if (pressed & XINPUT_GAMEPAD_A) gameplay_key(VK_RETURN);
        else if (pressed & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT)) gameplay_key('Q');
        else if (pressed & (XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_RIGHT)) gameplay_key('E');
        else if (pressed & XINPUT_GAMEPAD_DPAD_UP) gameplay_key(VK_UP);
        else if (pressed & XINPUT_GAMEPAD_DPAD_DOWN) gameplay_key(VK_DOWN);
    }

    void gameplay_draw(ULONGLONG now) {
        using A=openusm::mods::GameplayAction;
        const auto bundle=openusm::mods::snapshot();
        if (bundle->gameplay.empty()) return;
        auto& ui=gameplay_mods;
        ui.menu=std::min(ui.menu,bundle->gameplay.size()-1);
        const auto& menu=gameplay_visible_menu(bundle->gameplay[ui.menu].menu);
        ui.row=std::min(ui.row,menu.items.size()-1);
        ui.first=std::min(ui.first,ui.row);
        HudCanvas canvas(HudCanvas::width,hud_scale());
        canvas.set_layout_stretch(true);
        const auto rect=[&](float x,float y,float w,float h,std::uint32_t c) {
            canvas.quad({{{x,y,0,0,c},{x,y+h,0,1,c},{x+w,y,1,0,c},{x+w,y+h,1,1,c}}},nullptr);
        };
        const auto label=[&](std::string_view text,float x,float y,float scale,std::uint32_t color=0xfff6f8ffu,float room=480) {
            const auto value=openusm::mods::to_latin(std::string(text));
            auto& entry=frontend->labels.texts.front();
            entry={"label",1,color,16,0,x,y,scale,scale,0,0,0,0,0,0,false};
            const auto layout=hud_text_layout(frontend->labels,frontend->fonts,"label",value);
            if (layout.widths.empty()) return;
            if (layout.widths.front()>room) {
                const float fit=room/layout.widths.front();
                entry.scale_x*=fit;
                entry.scale_y*=fit;
                draw_hud_text(canvas,frontend->labels,frontend->fonts,"label",value,color);
            } else draw_hud_text_layout(canvas,layout,color);
        };
        const std::uint32_t accent=remaster() ? 0xff45d8f1u : 0xffed5565u;
        rect(0,0,640,480,0x57080e1c);
        rect(65,36,510,409,0xf20e1728);
        rect(65,36,510,3,accent);
        label(menu.title.get(mods_language()),87,69,1.02f,accent,370);
        if (!ui.submenu()) label(std::to_string(ui.menu+1)+"/"+std::to_string(bundle->gameplay.size()),518,69,0.62f);
        label((city->sdk_model ? city->sdk_model->actor : city->venom ? "Venom" : "Spider-Man")+std::string("   |   HP ")+
              std::to_string(city->hero.health)+"/"+std::to_string(city->hero.max_health),87,97,0.61f,0xffb5c8deu,310);
        label(gameplay_word("Jump ","Salto ")+std::to_string(city->hero.jump_height_percent())+"%",425,97,0.61f,0xffb5c8deu,125);
        for (std::size_t i=ui.first; i<menu.items.size() && i<ui.first+kGameplayVisibleItems; ++i) {
            const auto& row=menu.items[i];
            const float y=kGameplayRowsY+static_cast<float>(i-ui.first)*kGameplayRowHeight;
            rect(84,y,472,27,i==ui.row ? 0xff294763u : 0xff182538u);
            if (i==ui.row) rect(84,y,3,27,accent);
            label(row.label.get(mods_language()),98,y+17,0.69f,gameplay_item_enabled(row) ? 0xfff6f8ffu : 0xff95a7bbu,345);
            if (row.action==A::ToggleInvincibility || row.action==A::ToggleDebug) {
                const bool on=row.action==A::ToggleInvincibility ? city->hero.sdk_invulnerable : !ui.debug_owner.empty();
                label(on ? "ON" : "OFF",502,y+17,0.61f,on ? accent : 0xffbac8d6u,53);
            }
        }
        if (ui.from_game && !ui.submenu())
            label(gameplay_word("Esc / B Resume","Esc / B Reanudar"),87,415,0.59f,0xffadc0d6u,180);
        else label(gameplay_word("Esc / B Back","Esc / B Volver"),87,415,0.59f,0xffadc0d6u,180);
        label("Enter / A",281,415,0.59f,0xffadc0d6u,86);
        if (menu.items.size()>kGameplayVisibleItems)
            label(std::to_string(ui.row+1)+"/"+std::to_string(menu.items.size()),505,388,0.60f,0xffadc0d6u,48);
        if (!ui.submenu() && bundle->gameplay.size()>1) label("Q/E  |  LB/RB",431,415,0.59f,0xffadc0d6u,125);
        if (!ui.notice.empty()) label(ui.notice,87,388,0.62f,accent);
        upload_overlay(canvas.finish());
        overlay_fit=OverlayFit::Window;
        frontend->dirty=false;
        front_canvas_tick=now;
    }

    bool gameplay_mouse(int x,int y,bool click) {
        if (!gameplay_menu_active()) return false;
        const auto bundle=openusm::mods::snapshot();
        if (!width || !height || gameplay_mods.menu>=bundle->gameplay.size()) return true;
        const float sx=static_cast<float>(x)*640/width;
        const float sy=static_cast<float>(y)*480/height;
        if (sx>=84 && sx<=556 && sy>=kGameplayRowsY && sy<kGameplayRowsY+kGameplayVisibleItems*kGameplayRowHeight) {
            const auto row=gameplay_mods.first+static_cast<std::size_t>((sy-kGameplayRowsY)/kGameplayRowHeight);
            const auto& menu=gameplay_visible_menu(bundle->gameplay[gameplay_mods.menu].menu);
            if (row<menu.items.size()) {
                frontend->dirty|=row!=gameplay_mods.row;
                gameplay_mods.row=row;
                if (click) gameplay_key(VK_RETURN);
            }
        }
        return true;
    }

    bool gameplay_debug_visible() const {
        return !gameplay_mods.debug_owner.empty() && city && frontend && frontend->in_game &&
            !front_overlay() && !city->igc && !mission_movie && options.show_gameplay_hud;
    }

    void gameplay_debug_lines(std::vector<std::string>& lines) const {
        const auto& p=city->hero.body.position;
        char position[96];
        std::snprintf(position,sizeof(position),"XYZ  %.0f  %.0f  %.0f",p[0],p[1],p[2]);
        lines.emplace_back(position);
        lines.push_back(std::string(city->venom ? "Venom" : "Spider-Man")+"  |  HP "+std::to_string(city->hero.health));
        const auto district=city->active_district<city->districts.size() ? city->districts[city->active_district].name : "";
        lines.push_back(city->campaign ? city->campaign->chapter->script : district);
    }

    void verify_gameplay_mods(const std::wstring& capture_file) {
        using A=openusm::mods::GameplayAction;
        namespace m=openusm::mods;
        const auto expect=[&](bool okay,const char* reason) { if (!okay) fail(reason); };
        expect(std::filesystem::is_regular_file(mods.folder/"example_mod_menu"/"menu.json"),
               "The bundled menu was not installed in the mods folder");
        const auto load=[&](std::optional<FrontLaunch> start) {
            if (start) {
                front_show(FrontPage::Main);
                front_launch(std::nullopt,*start,false);
            }
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(90);
            while (frontend->page==FrontPage::Loading && std::chrono::steady_clock::now()<until) {
                render(L"");
                if (frontend->page==FrontPage::Loading) Sleep(2);
            }
            expect(frontend->in_game && city && city->roam && frontend->page!=FrontPage::Loading,
                   "Gameplay test could not load free roam");
        };
        auto bundle=m::snapshot();
        const auto go=[&](const char* id,A action,std::optional<int> value=std::nullopt) {
            const auto menu=std::find_if(bundle->gameplay.begin(),bundle->gameplay.end(),
                [&](const auto& entry) { return entry.mod_id==id; });
            expect(menu!=bundle->gameplay.end(),"Expected gameplay menu is missing");
            gameplay_mods.menu=static_cast<std::size_t>(menu-bundle->gameplay.begin());
            const auto& items=menu->menu.items;
            const auto item=std::find_if(items.begin(),items.end(),[&](const auto& it) {
                return it.action==action && (!value || it.value==*value);
            });
            expect(item!=items.end(),"Expected gameplay action is missing");
            gameplay_mods.row=static_cast<std::size_t>(item-items.begin());
        };

        load(FrontLaunch::FreeSpiderMan);
        expect(gameplay_shortcut(VK_F7) && gameplay_menu_active(),"F7 did not open the mod menu");
        const int initial_jump=city->hero.jump_height_percent();
        go("example_mod_menu",A::AdjustJumpHeight,25);
        front_gamepad(XINPUT_GAMEPAD_A);
        expect(city->hero.jump_height_percent()==std::min(initial_jump+25,m::kJumpHeightMax),
               "Gameplay SDK did not increase jump height");
        go("example_mod_menu",A::AdjustJumpHeight,-25);
        front_key(VK_RETURN);
        expect(city->hero.jump_height_percent()==std::min(initial_jump,m::kJumpHeightMax-25),
               "Gameplay SDK did not decrease jump height");
        go("example_mod_menu",A::SetJumpHeight,0);
        front_key(VK_RETURN);
        expect(!city->hero.sdk_jump_override && city->hero.jump_height_percent()==initial_jump,
               "Gameplay SDK did not restore the profile jump height");
        city->hero.health=10;
        go("example_training",A::AddHealth);
        front_gamepad(XINPUT_GAMEPAD_A);
        expect(city->hero.health==20,"Gameplay SDK did not add health");
        go("example_training",A::RestoreHealth);
        expect(front_key(VK_RETURN) && city->hero.health==city->hero.max_health,"Gameplay SDK did not restore health");
        go("example_training",A::ToggleInvincibility);
        const auto hp=city->hero.health;
        front_key(VK_RETURN);
        expect(city->hero.sdk_invulnerable && damage_hero_hp(city->hero,20).refused && city->hero.health==hp,
               "Gameplay SDK did not prevent damage");
        expect(render(capture_file),"Could not capture the gameplay mod menu");

        if (bundle->gameplay.size()>1) {
            const auto previous=gameplay_mods.menu;
            front_gamepad(XINPUT_GAMEPAD_RIGHT_SHOULDER);
            expect(gameplay_mods.menu!=previous,"The controller did not switch gameplay menus");
        }
        go("example_debug_tools",A::ToggleDebug);
        front_key(VK_RETURN);
        go("example_debug_tools",A::SetTime);
        front_key(VK_RETURN);
        expect(options.city_time==2,"Gameplay SDK did not set rainy weather");
        const auto dot=capture_file.rfind(L'.');
        auto debug=capture_file;
        debug.insert(dot==std::wstring::npos ? debug.size() : dot,L"-debug");
        gameplay_close();
        expect(gameplay_debug_visible(),"Debug HUD did not switch on after resuming");
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        do {
            expect(render(L""),"Could not render gameplay with debug enabled");
            count_frame();
        } while (!display_fps && std::chrono::steady_clock::now()<until);
        expect(display_fps>0 && render(debug),"Could not capture the debug HUD with frame measurements");
        front_pause();
        settle_pause();
        front_gamepad(XINPUT_GAMEPAD_X);
        expect(gameplay_menu_active(),"Controller X could not open the mod menu from pause");
        city->hero.health=15;
        go("example_debug_tools",A::AdjustHealth,25);
        front_key(VK_RETURN);
        expect(city->hero.health==40,"Debug Tools did not change player health");
        go("example_debug_tools",A::BrowseInteriors);
        const int x=static_cast<int>(width/3);
        const int y=static_cast<int>((kGameplayRowsY+kGameplayRowHeight*gameplay_mods.row+10)*height/480);
        expect(front_mouse(x,y,true) && gameplay_mods.interiors && gameplay_mods.interior_menu.items.size()>1,
               "Gameplay SDK did not list the installed interiors");
        const auto destinations=gameplay_mods.interior_menu.items;
        front_key(VK_ESCAPE);
        const auto exterior=city->active_district;
        const auto safe=std::find_if(destinations.begin()+1,destinations.end(),[&](const auto& item) {
            const auto it=std::find_if(city->districts.begin(),city->districts.end(),[&](const auto& district) {
                return district.name==item.destination;
            });
            return it!=city->districts.end() && toggle_city_interior(it-city->districts.begin());
        });
        expect(safe!=destinations.end() && city->interior_return && city->hero.body.grounded,
               "Could not enter any indexed interior");
        expect(toggle_city_interior() && !city->interior_return && city->active_district==exterior,
               "Could not return outside after an interior teleport");
        const auto gallery=[&] {
            go("example_mod_menu",A::BrowseCharacters);
            front_key(VK_RETURN);
            expect(gameplay_mods.characters,"Mod Menu did not open the character browser");
        };
        gallery();
        const auto& choices=gameplay_characters().items;
        std::size_t available=0;
        for (const auto& choice : choices) {
            if (!choice.model) continue;
            const auto& selected=*choice.model;
            try {
                const auto actor=build_campaign_actor(selected.pack,selected.actor,selected.entity,[] { return 0u; });
                expect(!actor.vertices.empty(),"Empty avatar");
                ++available;
                std::printf("GAMEPLAY_CHARACTER model=%s mesh=%08X vertices=%zu\n",
                            selected.actor.c_str(),actor.mesh_hash,actor.vertices.size());
            } catch (const std::exception& ex) {
                std::fprintf(stderr,"GAMEPLAY_CHARACTER failed model=%s %s\n",selected.actor.c_str(),ex.what());
            }
        }
        expect(available+2==choices.size(),"A shipped model in the character browser failed to load");
        auto characters_shot=capture_file;
        characters_shot.insert(dot==std::wstring::npos ? characters_shot.size() : dot,L"-characters");
        expect(render(characters_shot),"Could not capture the character browser");
        const auto suit=std::find_if(choices.begin(),choices.end(),[](const auto& item) {
            return item.model && item.model->actor=="usm_blacksuit_costume";
        });
        expect(suit!=choices.end(),"Black Suit is missing from the character browser");
        gameplay_mods.row=static_cast<std::size_t>(suit-choices.begin());
        front_key(VK_RETURN);
        expect(city->sdk_avatar && !city->hero.sdk_native_moves && !city->venom &&
               city->sdk_model==suit->model && city->sdk_avatar->clips[static_cast<std::size_t>(CityMotion::Idle)].frames,
               "Selecting Black Suit did not keep Spider-Man's moveset");
        expect(gameplay_open(),"Could not reopen the menu as Black Suit");
        gallery();
        const auto boss=std::find_if(choices.begin(),choices.end(),[](const auto& item) {
            return item.model && item.model->actor=="wolverine";
        });
        expect(boss!=choices.end(),"Wolverine is missing from the character browser");
        gameplay_mods.row=static_cast<std::size_t>(boss-choices.begin());
        front_gamepad(XINPUT_GAMEPAD_A);
        expect(city->sdk_avatar && city->hero.sdk_native_moves && !city->venom &&
               city->sdk_avatar->model.mesh_hash==openusm::retail_hash("wolverine"),"Could not play as Wolverine");
        expect(gameplay_open(),"Could not reopen the menu as a boss");
        gallery();
        gameplay_mods.row=1;
        front_key(VK_RETURN);
        load(std::nullopt);
        gameplay_sync_player(bundle);
        expect(city->venom && !city->hero.sdk_invulnerable,"Gameplay SDK did not load the playable Venom");
        const bool loaded_carnage=bundle->players[1].model.has_value();
        if (loaded_carnage) {
            expect(city->sdk_model && city->sdk_model->actor=="carnage" && city->sdk_avatar &&
                   city->hero.max_health==200 && city->hero.sdk_damage==24 && city->hero.sdk_native_moves,
                   "The enabled profile did not start the Venom slot as Carnage");
            expect(city->hero.jump_height_percent()==bundle->players[1].jump_height.value_or(m::kJumpHeightDefault),
                   "The Venom slot did not apply the profile jump height to Carnage");
            if (bundle->players[1].attacks[0])
                expect(city->hero.sdk_clips[0] && city->hero.sdk_clips[1] && city->hero.sdk_clips[2],
                       "Carnage could not decode its authored attacks");
            auto& target=city->rival;
            target.body.position=city->hero.body.position;
            const auto f=city_forward(city->hero);
            target.body.position[0]+=f[0];
            target.body.position[2]+=f[2];
            target.health=target.max_health=100;
            target.health_carry=0;
            target.victim.clear();
            target.unhurt=false;
            city->attack_pressed=CityAttack::Primary;
            step_city_combat(1.0f/120.0f,{});
            expect(city->hero.attack>0,"Carnage's attack button did not start its native move");
            advance_hero_move(0.0f,1.0f,true);
            expect(city_hp(target)==76.0f,"Carnage's configured 24 damage was not applied");
            expect(city->hero.sdk_bound_clips.size()==2 && city->hero.sdk_bound_clips[0] && city->hero.sdk_bound_clips[1],
                   "Carnage's custom attack clips did not load");
            city->hero.attack=0;
            city->attack_pressed=CityAttack::None;
            target.victim.clear();
            const auto attack_key=openusm::world::input::vk_to_dik('K');
            press_bound_action(1,*attack_key);
            expect(city->sdk_bound_attack==0,"Carnage's key did not queue the named attack");
            step_city_combat(1.0f/120.0f,{});
            expect(city->hero.sdk_attack_clip==city->hero.sdk_bound_clips[0],"Carnage's named attack used the wrong clip");
            advance_hero_move(0.0f,1.0f,true);
            expect(city_hp(target)==46.0f,"Carnage's named attack did not apply its own 30 damage");
            gameplay_pose_avatar();
            auto* part=city->sdk_avatar ? &scene.parts[city->sdk_avatar->part] : nullptr;
            expect(part && part->visible && part->vertex_count>0,"The selected avatar was not visible in the composed city");
        }
        expect(gameplay_open(),"Gameplay menu did not reopen as Venom");
        gallery();
        gameplay_mods.row=0;
        front_key(VK_RETURN);
        load(std::nullopt);
        expect(!city->venom,"Gameplay SDK did not return to Spider-Man");
        const auto wolf=std::find_if(mods.draft.entries.begin(),mods.draft.entries.end(),[](const auto& entry) {
            return entry.mod.id=="example_wolverine";
        });
        if (wolf!=mods.draft.entries.end()) {
            wolf->requested=true;
            expect(mods.apply(false),"Could not enable the Wolverine player profile");
            gameplay_sync_player(m::snapshot());
            expect(city->sdk_model && city->sdk_model->actor=="wolverine" && city->hero.sdk_native_moves &&
                   city->hero.sdk_clips[0] && city->hero.sdk_clips[1] && city->hero.sdk_clips[2] && city->hero.sdk_clips[3],
                   "Wolverine did not load its configured controls and animations through the SDK");
            expect(city->hero.sdk_bound_clips.size()==2 && city->hero.sdk_bound_clips[0] && city->hero.sdk_bound_clips[1],
                   "Wolverine's custom attack clips did not load");
            const auto bind_row=openusm::world::input::kActionCount;
            const auto rows=retail_front_rows(FrontPage::Controls);
            expect(std::count_if(rows.begin(),rows.end(),[&](const FrontRow& row) {
                return row.action==FrontAction::Binding && row.value>=bind_row && row.label.find("[MOD] ")==0;
            })==(loaded_carnage ? 4 : 2),"The attack bindings were not marked as mod controls");
            expect(!gameplay_assign_attack_bind(bind_row,0,{1,*openusm::world::input::vk_to_dik('W')}),
                   "A mod attack could take a movement key");
            expect(gameplay_control_slot(bind_row,0)==openusm::world::input::Binding{1,*openusm::world::input::vk_to_dik('K')},
                   "The bind menu did not expose Wolverine's default key");
            const auto new_key=*openusm::world::input::vk_to_dik('J');
            expect(gameplay_assign_attack_bind(bind_row,0,{1,new_key}),"Could not remap Wolverine's custom attack");
            press_bound_action(1,new_key);
            expect(city->sdk_bound_attack==0,"The remapped key did not queue Wolverine's attack");
            city->hero.attack=0;
            step_city_combat(1.0f/120.0f,{});
            expect(city->hero.sdk_attack_clip==city->hero.sdk_bound_clips[0],"Wolverine did not play the remapped attack");
            expect(gameplay_assign_attack_bind(bind_row,0,{}) && gameplay_control_slot(bind_row,0).empty(),
                   "Could not clear Wolverine's remapped key");
            city->sdk_bound_attack.reset();
            CityPadInput pad;
            pad.physical_pressed=XINPUT_GAMEPAD_RIGHT_THUMB;
            apply_city_gamepad(pad,0);
            expect(city->sdk_bound_attack==1,"R3 did not queue Wolverine's second attack");
            city->sdk_bound_attack.reset();
            std::puts("GAMEPLAY_ATTACK_BINDS carnage=2 wolverine=2 key=1 remap=1 gamepad=1 damage=1");
            std::puts("GAMEPLAY_WOLVERINE_PROFILE loaded=1");
            if (loaded_carnage) {
                load(FrontLaunch::FreeVenom);
                gameplay_sync_player(m::snapshot());
                expect(city->venom && city->sdk_model && city->sdk_model->actor=="carnage",
                       "Pause swap check did not start in the modded Venom slot");
                front_pause();
                settle_pause();
                for (unsigned i = 0; i < 10 && frontend->pause_menu.selected() != 8; ++i)
                    front_key(VK_DOWN);
                expect(frontend->pause_menu.selected() == 8,"Free-roam pause did not offer Change Character");
                front_key(VK_RETURN);
                front_key(VK_RETURN);
                expect(frontend->page == FrontPage::Loading,"Confirming the pause switch did not load Spider-Man");
                load(std::nullopt);
                gameplay_sync_player(m::snapshot());
                expect(!city->venom && city->sdk_model && city->sdk_model->actor=="wolverine",
                       "Pause swap did not restore the modded Spider-Man slot");
                std::puts("GAMEPLAY_PAUSE_SWAP carnage_to_wolverine=1");
            }
        }
        if (loaded_carnage) {
            for (auto& entry : mods.draft.entries) if (entry.mod.id=="example_carnage") entry.requested=false;
            expect(mods.apply(false),"Could not disable the active player profile");
            load(FrontLaunch::FreeVenom);
            gameplay_sync_player(m::snapshot());
            expect(!city->sdk_avatar && !city->hero.sdk_damage && !city->hero.sdk_native_moves,
                   "Disabled player profile still affected the default Venom");
        }
        std::printf("GAMEPLAY_PLAYER_TEST models=%zu wolverine=1 inherited=1 carnage_profile=%d\n",available,loaded_carnage);

        expect(gameplay_open(),"Could not test disabling the active gameplay mod");
        go("example_training",A::ToggleInvincibility);
        front_key(VK_RETURN);
        for (auto& entry : mods.draft.entries) if (entry.mod.id=="example_training") entry.requested=false;
        expect(mods.apply(false),"Could not disable the training menu");
        gameplay_release_disabled();
        expect(!city->hero.sdk_invulnerable && !damage_hero_hp(city->hero,10).refused,
               "Disabling the mod did not release invincibility");
        std::printf("GAMEPLAY_MODS_TEST edition=%s menus=%zu heal=1 invincible=1 debug=1 weather=1 interior=1 hero_switch=1 jump=1 disable=1\n",
                    options.remaster_edition ? "remaster" : "original",bundle->gameplay.size());
    }
