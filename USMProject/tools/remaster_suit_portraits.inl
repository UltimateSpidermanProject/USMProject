// Inside App. Keep just the finished portraits in the gallery image cache.
// Mods with their own preview or mesh use the normal ModsOutfit thumbnail path.
    static const std::array<std::uint8_t,256>& suit_exposure() {
        static const auto lift = [] {
            std::array<std::uint8_t,256> curve{};
            for (std::size_t i=0; i<curve.size(); ++i)
                curve[i] = static_cast<std::uint8_t>(std::lround(255*std::pow(static_cast<float>(i)/255,0.72f)));
            return curve;
        }();
        return lift;
    }
    // A stock equip refreshes the HUD. Reuse the eight gallery renders as
    // long as the actual mod bundle and its textures haven't changed.
    std::weak_ptr<const openusm::mods::Bundle> suit_source;
    std::map<std::string,RmImage> suit_portraits;
    const RmImage* remaster_suit_portrait(std::size_t index) {
        if (!frontend || !frontend->unlock) return nullptr;
        auto& ui = *frontend->unlock;
        const auto* extra = ui.outfit(index);
        if (extra) {
            if (extra->hero != "venom" || !extra->id.empty() || extra->preview) return nullptr;
        } else if (index >= unlock_ui::kCostumeCount || (!ui.state.costume(index) && index != 3)) return nullptr;

        const std::string file = extra ? extra->preview_key() : unlock_ui::kCostumeViewerFiles[index];
        const auto source = openusm::mods::snapshot();
        if (suit_source.lock() != source) {
            suit_source = source;
            suit_portraits.clear();
        }
        auto [entry, fresh] = suit_portraits.try_emplace(file);
        auto& image = entry->second;
        if (!fresh) return image.rgba.empty() ? nullptr : &image;

        try {
            auto model = ui.model;
            if (!model || model->file != file) {
                model = extra ? mods_costume_model(ui,*extra) :
                    load_unlock_model(std::filesystem::absolute(options.city_root).lexically_normal(),file,options.texture_mode,ui.spider_mod_worn());
            }
            const auto& body = model->pose();
            if (body.vertices.empty() || body.indices.empty()) return nullptr;
            // Match the turntable's first pose. The back of a crouching Venom
            // can be higher than his face, so measure the crown near the head.
            const auto count = body.parts.empty() ? body.vertices.size() : body.parts.front().vertex_count;
            const auto* idle = body.animation && body.animation->frames && body.animation->duration > 0 &&
                body.animation->positions.size() >= count ? &*body.animation : nullptr;
            const auto& points = idle ? idle->positions : body.bind_positions;
            const auto n = std::min(count,points.size());
            if (!n) return nullptr;
            const float metre = 1.0f/std::max(1e-4f,static_cast<float>(body.scale));
            auto head = points.front();
            if (idle && !idle->head.empty()) {
                head = idle->head.front();
            } else {
                for (std::size_t i = 1; i < n; ++i)
                    if (points[i][1] > head[1]) head = points[i];
                head[1] -= 0.13f*metre;
            }
            float crown = head[1]+0.10f*metre;
            for (std::size_t i = 0; i < n; ++i) {
                const auto& p = points[i];
                if (p[1] > crown && p[1] < head[1]+0.45f*metre &&
                    std::hypot(p[0]-head[0],p[2]-head[2]) < 0.14f*metre) crown = p[1];
            }

            // The two-row shelf has tall tiles. Include the shoulders and
            // chest markings without changing the full-size turntable.
            openusm::render::ModelViewCamera shot;
            const bool emblem = extra && extra->emblem;
            const float half = (emblem ? 0.67f : extra ? 0.57f : 0.287f)*metre;
            shot.fov_y = 0.36f;
            shot.yaw = emblem ? 0.52f : extra ? -0.34f : (index == 1 || index == 2) ? 0.18f : -0.36f;
            shot.target = {head[0],crown-half*(extra ? 0.92f : 0.84f),head[2]};
            shot.distance = half/std::tan(shot.fov_y*0.5f);
            auto portrait = render_unlock_model(*model,0,extra ? 636 : 432,248,&shot);
            const auto coverage = openusm::render::model_view_coverage(portrait);
            if (coverage.covered < coverage.pixels/12 || !coverage.lit) return nullptr;
            // Match the lighter ink of the Remaster HUD, preserving alpha.
            const auto& lift = suit_exposure();
            for (std::size_t i=0; i<portrait.rgba.size(); ++i)
                if (i%4 != 3) portrait.rgba[i] = lift[portrait.rgba[i]];
            image = std::move(portrait);
            return &image;
        } catch (const std::exception& error) {
            std::printf("REMASTER_SUIT_PORTRAIT %s unavailable: %s\n",file.c_str(),error.what());
            return nullptr;
        }
    }
