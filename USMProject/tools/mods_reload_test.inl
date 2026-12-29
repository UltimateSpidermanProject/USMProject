// NATIVE: exercise the real upload and release path, with two replacement
// models/textures from the example folder. Never edits the example directory.
    void verify_mods_reload(const std::wstring& capture) {
        if (!options.hidden || options.pack.empty() || city || frontend) fail("Expected hidden pack viewer");
        for (auto& e : mods.draft.entries)
            e.requested=e.mod.id=="example.modelo_huesos" || e.mod.id=="example.skin";
        mods.draft.editing=false;
        for (int i=0; i<=100; ++i) {
            std::weak_ptr<const openusm::mods::Bundle> before=openusm::mods::snapshot();
            const bool model=i%2==0;
            for (auto& e : mods.draft.entries) e.equipped=e.mod.id==(model?"example.modelo_huesos":"example.skin");
            mods_apply(true);
            const auto data=openusm::mods::snapshot();
            if (!before.expired() || data->packs.size()!=(model?2u:0u) || scene.textures.empty() ||
                (data->image("texture",openusm::retail_hash("US_BODY_HIGH"),"ultimate_spiderman")!=nullptr)==model)
                fail("Invalid or retained replacement data on reload "+std::to_string(i));
            bool found=false;
            for (const auto& tex : scene.textures) if (tex.has_pixels() && mods_rows.pixels(tex)!=tex.image.get()) found=true;
            if ((!model && !found) || !render(i==100?capture:L"")) fail("Modded frame missing during reload");
            DWORD handles=0;
            if (!GetProcessHandleCount(GetCurrentProcess(),&handles)) fail("Process handle count unavailable");
            std::printf("MODS_RELOAD step=%d handles=%lu bytes=%zu\n",i,static_cast<unsigned long>(handles),data->bytes);
            std::fflush(stdout);
        }
    }
