// NATIVE: shared collection controls for both layouts.
    void mods_sound(const char* action) {
        const std::string_view cue(action);
        const float cue_pitch=cue=="error"?0.62f:cue=="toggle"?1.16f:1.0f;
        const auto* name=(cue=="error" || cue=="back")?"ALIASED_SOUND_FE_MM_BACK":
            (cue=="move" || cue=="toggle")?"ALIASED_SOUND_FE_MM_UDSCROLL":"ALIASED_SOUND_FE_MM_ACCEPT";
        // Over the game, the Original's pause menu has its own (world/pause_menu).
        const auto* paused=cue=="move"?"ALIASED_SOUND_FE_PS_UDSCROLL":cue=="toggle"?"ALIASED_SOUND_FE_WB_LRSCROLL":
            cue=="back"?"ALIASED_SOUND_FE_WB_ACCEPT":"ALIASED_SOUND_FE_PS_ACCEPT";
        const bool own=!remaster() && frontend && frontend->in_game && cue!="error" &&
            audio.play(paused,1,0,1,AudioLayer::Interface);
        const bool played=own || audio.play(name,1,0,cue_pitch,AudioLayer::Interface);
        if (options.hidden) std::printf("MODS_CUE action=%s played=%d\n",action,played);
    }
    void mods_outfits(UnlockablesUi& ui) {
        const auto data=openusm::mods::snapshot();
        ui.outfits.clear();
        ui.spider_pose.reset();
        bool venom_mod=false;
        for (const auto& e : data->library.entries) {
            if (!e.active() || e.mod.mode!="add") continue;
            // NATIVE: provide a route back to the base pack even in a new game.
            // This is only the gallery copy of the flags, never written to a save.
            if (e.mod.character=="spiderman") ui.state.costumes[3]=1.0f;
            venom_mod |= e.mod.character=="venom" && e.equipped;
            const auto pic=data->previews.find(e.mod.id);
            ui.outfits.push_back({e.mod.id,openusm::mods::to_latin(e.mod.name),e.mod.character,e.equipped,
                pic==data->previews.end()?nullptr:pic->second});
        }
        // These are the two playable Venom packs, outside the six story unlocks.
        bool emblem=options.venom_costume==2;
        if (city && city->venom && !city->hero.model.parts.empty())
            emblem=openusm::mods::pack_key(std::filesystem::path(city->hero.model.parts.front().pack).filename().u8string())=="venom_spider";
        ui.outfits.push_back({"","Venom","venom",!venom_mod && !emblem,{}});
        std::error_code ec;
        if (std::filesystem::is_regular_file(mods.game/"VENOM_SPIDER.PCPACK",ec)) {
            ui.outfits.push_back({"","Venom (Spider Emblem)","venom",!venom_mod && emblem,{}});
            ui.outfits.back().emblem=true;
        }
        auto& cur=ui.costume_wheel.at;
        cur.count=unlock_ui::kCostumeCount+ui.outfits.size();
        if (cur.selected>=cur.count) cur.selected=0;
        ui.state.platinum.fill(1.0f);
        ui.root_wheel.at.count=unlock_ui::root_entry_count(true);
        ui.model.reset();
        ui.previews.clear();
    }
    openusm::collector::Session collector;
    void mods_stop_bonus(UnlockablesUi& ui) {
        if (!ui.bonus) return;
        collector.stop(audio);
        remaster_front_key.clear();
        ui.bonus.reset();
        ui.notice.clear();
        frontend->dirty=true;
    }
    void mods_bonus(UnlockablesUi& ui,std::size_t track) {
        if (track>=std::size(kCollectorBonus)) return;
        const auto same=ui.bonus==track && audio.playing(AudioLayer::Collector);
        mods_stop_bonus(ui);
        if (same) { mods_sound("back"); return; }
        const auto& item=kCollectorBonus[track];
        const bool disc=!options.hidden || std::getenv("OPENUSM_TEST_DISC")!=nullptr;
        const auto tag=track==6?"G4":track>=7 && track<=9?"":item.key;
        const bool ok=collector.begin(audio,mods.game,disc?tag:"",item.key);
        if (ok) ui.bonus=track;
        ui.notice=ok?(collector.opening()?"Cargando video":std::string("Audio - ")+item.label):"Audio no disponible";
        if (!ok) mods_sound("error");
        std::printf("TEST_BONUS name=%s played=%d seconds=%.2f\n",item.key,ok,static_cast<double>(audio.duration(AudioLayer::Collector)));
    }
    void mods_bonus_tick() {
        if (!frontend || !frontend->unlock || !frontend->unlock->bonus) return;
        auto& ui=*frontend->unlock;
        if (!unlock_shown() ||
            (ui.screen!=unlock_ui::UnlockScreen::LimitedEdition && ui.screen!=unlock_ui::UnlockScreen::XmenTrailer) ||
            !collector.tick(audio)) mods_stop_bonus(ui);
        else if (!collector.opening() && !collector.picture.width && ui.notice=="Cargando video") {
            ui.notice=std::string("Audio PC - ")+kCollectorBonus[*ui.bonus].label;
            frontend->dirty=true;
        }
    }
    std::shared_ptr<const UnlockModel> mods_costume_model(UnlockablesUi& ui,const ModsOutfit& info) {
        namespace mod=openusm::mods;
        mod::CostumeScope scoped(mods.game,info.hero,info.id);
        auto model=std::make_shared<UnlockModel>();
        model->file=info.preview_key();
        const bool share=info.hero=="spiderman" && !scoped.own_mesh;
        if (share) model->costume_pose=ui.spider_pose;
        if (!model->costume_pose) {
            const auto game=read_pack_image((mods.game/"GAME.PCPACK").wstring());
            const auto pose=fighter_pose_options(mods.game,game,options.texture_mode,info.hero=="venom",false,false,info.emblem?L"VENOM_SPIDER.PCPACK":L"");
            model->costume_pose=std::make_shared<const Scene>(load_scene(pose));
            if (share) ui.spider_pose=model->costume_pose;
        }
        ModsRows rows;
        model->materials=mod::snapshot();
        for (const auto& tx:model->pose().textures) model->costume_pixels.push_back(rows.pixels(tx));
        return model;
    }
    void mods_make_thumbnail(UnlockablesUi& ui,ModsOutfit& info,const UnlockModel* shown=nullptr) {
        if (info.preview || info.thumb_attempted) return;
        info.thumb_attempted=true;
        try {
            const auto own=shown ? nullptr : mods_costume_model(ui,info);
            info.thumbnail=mods_costume_thumbnail(shown?*shown:*own);
        } catch (const std::exception& ex) {
            std::printf("MODS_THUMBNAIL id=%s error=%s\n",info.id.c_str(),ex.what());
        }
    }
    void mods_preview(UnlockablesUi& ui) {
        auto& info=ui.outfits.at(ui.costume_wheel.at.selected-unlock_ui::kCostumeCount);
        if (ui.model && ui.model->file==info.preview_key()) return;
        // Keep the author's artwork on the tile. CostumeScope previews the
        // actual selection without switching the player's active mod.
        try {
            ui.open_model(info.preview_key(),[&] { return mods_costume_model(ui,info); });
            mods_make_thumbnail(ui,info,ui.model.get());
        } catch (const std::exception& ex) {
            ui.model.reset();
            std::printf("MODS_PREVIEW id=%s error=%s\n",info.id.c_str(),ex.what());
        }
    }
    void mods_wear(UnlockablesUi& ui,std::size_t index) {
        namespace mod=openusm::mods;
        const auto* variant=ui.outfit(index);
        const bool venom=variant && variant->hero=="venom";
        // NATIVE, remaster: from the main menu the choice waits for the next game;
        // in the city, for the district that is coming in.
        const bool later=options.remaster_edition && (!frontend->in_game || (city && city->venom==venom && !city->igc && city->stream_job.job && !venom && !variant));
        if (!later && (!city || city->venom!=venom || city->igc || city->stream_job.job)) {
            ui.notice=!city || city->venom!=venom ? (venom?"Elegí a Venom":"Elegí a Spider-Man") : "Esperá a que termine la carga";
            ui.notice=mod::to_latin(ui.notice);
            mods_sound("error"); return;
        }
        const bool emblem=venom && variant->emblem;
        const bool added=variant!=nullptr;
        const auto id=variant?variant->id:std::string{};
        const auto name=variant?variant->name:std::string{};
        const auto before=mod::snapshot();
        mods.restore();
        bool change=false;
        for (auto& entry : mods.draft.entries) {
            if (!entry.active() || entry.mod.mode!="add" || entry.mod.character!=(venom?"venom":"spiderman")) continue;
            const bool wear=entry.mod.id==id;
            if (entry.equipped!=wear) change=true;
            entry.equipped=wear;
        }
        try {
            if (change) {
                if (!mods.apply(true)) throw std::runtime_error(mods.message);
                const auto after=mod::snapshot();
                if (!id.empty() && std::none_of(after->library.entries.begin(),after->library.entries.end(),
                    [&](const auto& e){return e.mod.id==id && e.applied();}))
                    throw std::runtime_error("Traje no disponible");
            }
            if (later) costume_due=frontend->in_game;
            else if (venom) mods_model_refresh(*before,emblem ? 2u : 1u);
            else {
                unlock_wear(variant?3u:index);
                apply_scene(stream_city(*city,options.texture_mode));
            }
            if (venom) {
                options.venom_costume=emblem ? 2u : 1u;
                save_graphics_settings();
            } else if (options.remaster_edition) {
                options.hero_costume=variant?3u:static_cast<unsigned>(index);
                save_graphics_settings();
            }
            mods_refresh();
            unlock_sync_model();
            ui.notice=added?std::string("Equipado - ")+name:"Traje equipado";
            mods_sound("accept");
            std::printf("MODS_WEAR hero=%s mod=%s index=%zu\n",venom?"venom":"spiderman",id.c_str(),index);
        } catch (const std::exception& err) {
            if (mod::snapshot()!=before) mods.rollback(before);
            mods_outfits(ui);
            ui.notice=mod::to_latin(err.what());
            mods_sound("error");
        }
    }
