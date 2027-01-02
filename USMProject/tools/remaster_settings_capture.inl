    // Real world frames captured at the same frozen game-camera position.
    // The selected option is applied to one render at a time and is never saved.
    struct SettingsCapture {
        FrontAction action = FrontAction::Back;
        std::size_t value = 0;
        SettingSample reference, current;
        std::array<RmImage,2> images;
        std::uint64_t revision = 0;
        ULONGLONG settle = 0;
        bool unavailable = false;
        std::optional<std::array<Vec,2>> camera;
        bool matches(const FrontRow& row,const SettingComparison& requested) const {
            return row.action == action && row.value == value &&
                reference.mode == requested.before.mode && reference.amount == requested.before.amount &&
                current.mode == requested.after.mode && current.amount == requested.after.amount;
        }
    } settings_capture;
    std::map<unsigned,RmImage> resolution_comparisons;

    static bool settings_preview_rebuilds(FrontAction action) {
        return action == FrontAction::TextureQuality || action == FrontAction::PictureScale;
    }

    static bool settings_preview_hud(FrontAction action) {
        using A = FrontAction;
        return action == A::ShowGameplayHud || action == A::MinimapSide || action == A::HudMargin;
    }

    static bool settings_preview_supported(const FrontRow& row) {
        if (!row.enabled) return false;
        if (settings_preview_hud(row.action)) return true;
        using A = FrontAction;
        switch (row.action) {
        case A::Picture: case A::TextureQuality: case A::Shadows: case A::Outlines:
        case A::DrawDistance: case A::Lighting: case A::Shaders: case A::PictureTime:
        case A::Effects: case A::PictureScale: case A::Reach: return true;
        case A::ResourceImage:
            return row.value == resource_settings::VolumetricFog || row.value == resource_settings::ShadowBlur ||
                row.value == resource_settings::FullBloom;
        default: return false;
        }
    }

    std::optional<std::array<Vec,2>> settings_street_lamp_camera(const Vec& origin) const {
        const auto& collision=city->collision();
        const auto& lamps=light_street;
        std::optional<std::array<Vec,2>> best;
        float best_distance=250;
        for (const auto& lamp : lamps) {
            const float distance=traffic_distance(origin,lamp);
            if (distance>=best_distance) continue;
            const auto floor=openusm::world::ground_height(collision,{lamp[0],lamp[1]-0.5f,lamp[2]},lamp[1]-15.0f);
            if (!floor || lamp[1]-*floor<2 || lamp[1]-*floor>12) continue;
            const Vec aim{lamp[0],*floor+2.4f,lamp[2]};
            for (const auto& offset : {Vec{10,0,12},Vec{-10,0,12},Vec{10,0,-12},Vec{-10,0,-12}}) {
                const Vec at{lamp[0]+offset[0],lamp[1],lamp[2]+offset[2]};
                const auto street=openusm::world::ground_height(collision,at,*floor-2);
                if (!street || std::abs(*street-*floor)>1.25f) continue;
                const Vec eye{at[0],*street+1.8f,at[2]};
                if (!city_line_clear(eye,aim)) continue;
                best=std::array<Vec,2>{eye,unit(Vec{aim[0]-eye[0],aim[1]-eye[1],aim[2]-eye[2]})};
                best_distance=distance;
                break;
            }
        }
        return best;
    }

    std::optional<std::array<Vec,2>> settings_comparison_camera(FrontAction action,std::size_t value) const {
        using A = FrontAction;
        if (settings_preview_hud(action) || city->igc || city->interior_return || city->zoom_map.active()) return {};
        const auto feet=city->hero.body.position;
        if (action==A::ResourceImage &&
            (value==resource_settings::VolumetricFog || value==resource_settings::FullBloom)) {
            if (auto shot=settings_street_lamp_camera(feet)) return shot;
        }
        const auto route=city_forward(city->hero);
        const Vec target{feet[0],feet[1]+0.8f,feet[2]};
        const bool close=action==A::Shadows || action==A::Outlines;
        const bool skyline=action==A::Reach || action==A::DrawDistance || action==A::PictureTime;
        const bool detail=action==A::TextureQuality || action==A::PictureScale;
        if (close) {
            const Vec requested{target[0]-route[0]*4+route[2]*2,target[1]+2.6f,target[2]-route[2]*4-route[0]*2};
            const auto eye=city_camera_position(target,requested);
            if (traffic_distance(eye,target)>1.1f)
                return std::array<Vec,2>{eye,unit(Vec{target[0]-eye[0],target[1]-eye[1],target[2]-eye[2]})};
        }
        const auto base=camera_eye();
        const Vec raised{base[0],base[1]+(skyline ? 9.0f : 2.5f),base[2]};
        const auto eye=city_line_clear(base,raised) ? raised : base;
        // Favor a nearby facade for texture comparisons and a long line of
        // sight for distance, fog and night lighting.
        Vec best=route;
        float score=-100;
        for (const float angle : {0.0f,0.55f,-0.55f,1.1f,-1.1f,1.57f,-1.57f,3.14f}) {
            const Vec dir{route[0]*std::cos(angle)+route[2]*std::sin(angle),0,
                          route[2]*std::cos(angle)-route[0]*std::sin(angle)};
            float clear=0;
            for (const float distance : {5.0f,14.0f,25.0f,45.0f,90.0f}) {
                if (!city_line_clear(eye,{eye[0]+dir[0]*distance,eye[1],eye[2]+dir[2]*distance})) break;
                clear=distance;
            }
            const auto candidate=detail ? -std::abs(clear-14.0f) : clear;
            if (candidate>score) { score=candidate; best=dir; }
        }
        best[1]=skyline ? -0.055f : detail ? -0.16f : -0.08f;
        return std::array<Vec,2>{eye,unit(best)};
    }

    std::optional<std::size_t> settings_preview_next(ULONGLONG now) {
        if (!frontend || !city || !ui_new(Part::Menus) || !remaster_is_settings(frontend->page)) {
            if (settings_capture.action != FrontAction::Back) {
                const auto revision = settings_capture.revision+1;
                settings_capture = {};
                resolution_comparisons.clear();
                settings_capture.revision = revision;
            }
            return {};
        }
        const auto page = remaster_options_view();
        if (!page.comparison) {
            settings_capture.action = FrontAction::Back;
            resolution_comparisons.clear();
            return {};
        }
        const auto rows = page.choosing_category ?
            remaster_group_rows(page.category,retail_front_rows(kRemasterGroups[page.category].page)) : front_rows();
        if (page.selected >= rows.size()) return {};
        const auto& row = rows[page.selected];
        const auto& info = *page.comparison;
        if (!settings_capture.matches(row,info)) {
            const auto revision = settings_capture.revision+1;
            if (row.action != settings_capture.action) resolution_comparisons.clear();
            const bool rebuild = settings_preview_rebuilds(row.action);
            const auto camera=settings_capture.action==row.action && settings_capture.value==row.value ?
                settings_capture.camera : settings_comparison_camera(row.action,row.value);
            settings_capture = {row.action,row.value,info.before,info.after,{},revision,now+(rebuild ? 350 : 120),false,camera};
            if (rebuild) {
                const std::array modes{info.before.mode,info.after.mode};
                for (std::size_t i = 0; i < modes.size(); ++i) {
                    const auto cached = resolution_comparisons.find(modes[i]);
                    if (cached != resolution_comparisons.end()) settings_capture.images[i] = cached->second;
                }
                frontend->dirty = true;
            }
        }
        if (settings_capture.unavailable || (now < settings_capture.settle && !options.hidden)) return {};
        for (std::size_t i = 0; i < settings_capture.images.size(); ++i)
            if (settings_capture.images[i].rgba.empty()) return i;
        return {};
    }

    struct SettingsPreviewOptions {
        App& app;
        Options& options;
        std::optional<Options> saved;
        std::optional<std::array<Vec,2>> camera;
        SettingsPreviewOptions(App& app,std::optional<std::size_t> side) : app(app),options(app.options) {
            if (!side) return;
            saved = options;
            const auto& request = app.settings_capture;
            camera=app.probe_camera;
            if (request.camera) app.probe_camera=request.camera;
            using A = FrontAction;
            if (!app.city->interior_return && !app.city->igc) {
                if (request.action == A::Shadows) options.picture_time=2;
                if (request.action == A::Effects) options.picture_time=5;
                if (request.action == A::ResourceImage && (request.value == resource_settings::VolumetricFog ||
                    request.value == resource_settings::FullBloom)) options.picture_time=4;
            }
            if (*side == 1) return;
            const auto& sample = request.reference;
            const auto enabled = sample.amount > 0.5f;
            switch (request.action) {
            case A::Picture: options.picture = static_cast<unsigned>(std::lround(sample.amount*3)); break;
            case A::TextureQuality: options.texture_quality = sample.mode; break;
            case A::PictureScale: options.picture_scale = sample.mode; break;
            case A::Reach: options.draw_far = static_cast<unsigned>(std::lround(
                sample.amount*(openusm::world::draw_reach::kDrawFar.size()-1))); break;
            case A::Shadows: options.shadow_detail = static_cast<unsigned>(std::lround(sample.amount*3)); break;
            case A::Outlines: options.outline_detail = static_cast<unsigned>(std::lround(sample.amount*2)); break;
            case A::DrawDistance: options.draw_distance = static_cast<unsigned>(std::lround(sample.amount*100)); break;
            case A::Lighting: options.level_lighting = enabled; break;
            case A::Shaders: options.shaders = enabled; break;
            case A::PictureTime: options.picture_time = sample.mode; break;
            case A::Effects: options.effects_detail = enabled ? 2 : 0; break;
            case A::ShowGameplayHud: options.show_gameplay_hud = enabled; break;
            case A::MinimapSide: options.minimap_left_remaster = enabled; break;
            case A::HudMargin:
                options.hud_margin_override.reset();
                options.hud_margin = static_cast<unsigned>(std::lround(sample.amount*10));
                break;
            case A::ResourceImage: options.resources.values[request.value] = enabled ? 1u : 0u; break;
            default: break;
            }
        }
        ~SettingsPreviewOptions() {
            if (!saved) return;
            options = std::move(*saved);
            app.probe_camera = camera;
        }
    };

    // Paint the live bars and map over the captured world with the same drawing
    // functions used by gameplay. The pause overlay stays on its own texture.
    void settings_paint_hud(RmImage& image) {
        if (!options.show_gameplay_hud) return;
        const float scale = static_cast<float>(image.width)/image.height;
        HudCanvas canvas(std::max(640u,static_cast<unsigned>(std::lround(480*scale))));
        canvas.set_ui_art(ui_art);
        canvas.set_edge_inset(std::min(static_cast<float>(canvas.side_margin),
                                       static_cast<float>(canvas.layout_width())*hud_margin_share()));
        canvas.set_detailed_art_sampling(options.ui_textures_hd());
        RemasterSink sink;
        sink.start(GetTickCount64());
        sink.venom = city->venom;
        sink.view.map_left = minimap_left();
        sink.view.edge_inset = std::max(1920.0f,1080.0f*scale)*hud_margin_share();
        if (ui_new(Part::Hero)) {
            sink.hero_portrait = remaster_portrait(city->hero_gauge,false);
            const auto longest = hud_bar_width(city->longer_gauges.back());
            sink.hero_length = longest > 0 && !city->venom ? hud_bar_width(city->hero_bar())/longest : 1;
            canvas.sink = &sink;
        }
        draw_hud_health(canvas,city->hero_bar(),"HG_hero",hero_life_percent(),false);
        const bool boss = campaign_boss_visible();
        canvas.sink = boss && ui_new(Part::Boss) ? &sink : nullptr;
        if (boss) {
            if (canvas.sink) {
                const auto& gauge = active_boss_gauge();
                sink.boss_portrait = remaster_portrait(gauge,true);
                if (const auto* data = openusm::world::campaign_boss_gauge(city->campaign->chapter->script))
                    sink.boss_theme = remaster_boss_theme(data->actor);
            }
            draw_hud_health(canvas,active_boss_gauge(),"HG_boss",
                            100.0f*city_hp(city->rival)/static_cast<float>(std::max(1,city->rival.max_health)),true);
        }
        canvas.sink = nullptr;
        const auto* script = script_state();
        const auto* track = track_field_meter();
        const bool map = (!script || script->mini_map) && !city->credits && !(track && track->shown);
        if (map && !ui_new(Part::Minimap)) draw_hud_minimap(canvas,*city,yaw,pitch,std::nullopt,minimap_left());
        draw_fps(canvas);
        const auto blend = [&](const RmImage& layer,unsigned inset = 0) {
            if (layer.rgba.empty()) return;
            for (unsigned y = 0; y < image.height; ++y) for (unsigned x = 0; x < image.width; ++x) {
                if (x < inset || x + inset >= image.width) continue;
                const auto source = x < image.width/2 ? x-inset : x+inset;
                const auto* fg = layer.rgba.data()+(y*layer.height/image.height)*layer.row_stride+4*(source*layer.width/image.width);
                auto* bg = image.rgba.data()+y*image.row_stride+4*x;
                const unsigned a = fg[3];
                for (std::size_t c = 0; c < 3; ++c)
                    bg[c] = static_cast<std::uint8_t>((a*fg[c]+(255-a)*bg[c]+127)/255);
            }
        };
        blend(canvas.finish());
        openusm::remaster::Painter paint;
        paint.set_prompt_layout(prompt_layout);
        paint.begin(image.width,image.height);
        paint.hud(sink.view);
        if (map && ui_new(Part::Minimap)) {
            const auto saved_inset = remaster_sink.view.edge_inset;
            remaster_sink.view.edge_inset = sink.view.edge_inset;
            if (remaster_minimap(std::nullopt) && remaster_map_shown)
                paint.minimap(remaster_map,remaster_marks,remaster_spread,remaster_pins,true,true,minimap_left());
            remaster_sink.view.edge_inset = saved_inset;
        }
        blend(paint.finish(),static_cast<unsigned>(std::lround(image.width*hud_margin_share())));
    }

    void settings_preview_finish(std::size_t side,const openusm::render::Capture& pixels) {
        if (pixels.bgra.empty()) {
            settings_capture.unavailable = true;
            return;
        }
        auto& image = settings_capture.images[side];
        const unsigned divisor = std::max(1u,(pixels.width+751)/752);
        const unsigned w = std::max(1u,pixels.width/divisor), h = std::max(1u,pixels.height/divisor);
        image = {w,h,4ull*w,std::vector<std::uint8_t>(4ull*w*h)};
        for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
            const auto* bgra = pixels.bgra.data()+4ull*(static_cast<std::size_t>(y*divisor)*pixels.width+x*divisor);
            auto* rgba = image.rgba.data()+y*image.row_stride+4*x;
            rgba[0] = bgra[2]; rgba[1] = bgra[1]; rgba[2] = bgra[0]; rgba[3] = 255;
        }
        if (pixels.whole_view) settings_paint_hud(image);
        if (settings_preview_rebuilds(settings_capture.action)) {
            const auto mode = side == 0 ? settings_capture.reference.mode : settings_capture.current.mode;
            resolution_comparisons[mode] = image;
        }
        ++settings_capture.revision;
        frontend->dirty = true;
        if (options.hidden && std::getenv("USMPROJECT_TEST_STRUCTURE"))
            std::printf("SETTINGS_INGAME_CAPTURE option=%d side=%zu size=%ux%u\n",
                        static_cast<int>(settings_capture.action),side,pixels.width,pixels.height);
    }
