    // Keep the same action indices used by keyboard, mouse and the save code.
    // Contiguous subsections give each settings page a fixed, short list.
    static bool remaster_is_settings(FrontPage page) {
        return page == FrontPage::Options || page == FrontPage::Audio || page == FrontPage::Controls ||
            page == FrontPage::Graphics || page == FrontPage::Interfaces || page == FrontPage::Game ||
            page == FrontPage::Resolution || page == FrontPage::Language;
    }

    static std::size_t remaster_section_of(std::size_t group,const FrontRow& row) {
        using Action = openusm::world::input::Action;
        switch (group) {
        case 2:
            if (row.action != FrontAction::Binding) return 0;
            if (row.value <= static_cast<std::size_t>(Action::StickToWalls)) return 1;
            if (row.value <= static_cast<std::size_t>(Action::BlackButton)) return 2;
            if (row.value <= static_cast<std::size_t>(Action::CameraCenter)) return 3;
            return 4;
        case 3:
            switch (row.action) {
            case FrontAction::PictureTime: case FrontAction::Shadows: case FrontAction::Effects:
            case FrontAction::Lighting: case FrontAction::DrawDistance: return 1;
            case FrontAction::ResourceImage: return row.value == resource_settings::AutoHeight ? 0 : 1;
            case FrontAction::Reach: case FrontAction::Outlines: case FrontAction::TrafficDensity:
            case FrontAction::PedestrianDensity: case FrontAction::HudMargin: return 2;
            case FrontAction::FacadeHd: case FrontAction::TextureQuality: case FrontAction::UiArtHd: case FrontAction::HdText: return 3;
            case FrontAction::RenderStageOption: return 4;
            default: return 0;
            }
        case 4:
            switch (row.action) {
            case FrontAction::Vsync: case FrontAction::FpsLimit: case FrontAction::ShowFps: return 1;
            case FrontAction::ResourceDisplay:
                return row.value == resource_settings::MenuCity || row.value == resource_settings::ReleaseOnMenu ? 2 : 1;
            case FrontAction::ResourceImage: return 2;
            default: return 0;
            }
        case kInterfacesGroup:
            if (row.action == FrontAction::RemasterUi || row.action == FrontAction::InterfacesDefault) return 1;
            if (row.action == FrontAction::InterfacePart)
                return row.value < static_cast<std::size_t>(Part::Hero) ? 1 : 2;
            return 0;
        default: return 0;
        }
    }

    static std::vector<FrontRow> remaster_group_rows(std::size_t group,std::vector<FrontRow> rows) {
        rows.erase(std::remove_if(rows.begin(),rows.end(),[&](const FrontRow& row) {
            return row.action == FrontAction::Back || remaster_group_of(row) != group;
        }),rows.end());
        std::stable_sort(rows.begin(),rows.end(),[&](const FrontRow& a,const FrontRow& b) {
            return remaster_section_of(group,a) < remaster_section_of(group,b);
        });
        return rows;
    }

    static std::vector<openusm::remaster::OptionSection> remaster_sections(std::size_t group,const std::vector<FrontRow>& rows) {
        static constexpr const wchar_t* titles[][5]{
            {L"Volumen"}, {L"C\u00e1mara y vibraci\u00f3n"},
            {L"General",L"Movimiento",L"Combate",L"C\u00e1mara",L"Atajos"},
            {L"Calidad",L"Luces y clima",L"Ciudad",L"Texturas",L"Avanzado"},
            {L"Monitor",L"Fluidez",L"Recursos"}, {L"HUD",L"Estilo de men\u00fas",L"Estilo del HUD"}, {L"General"}
        };
        std::vector<openusm::remaster::OptionSection> out;
        for (std::size_t first = 0; first < rows.size();) {
            const auto section = remaster_section_of(group,rows[first]);
            auto end = first+1;
            while (end < rows.size() && remaster_section_of(group,rows[end]) == section) ++end;
            out.push_back({titles[group][section],first,end-first});
            first = end;
        }
        return out;
    }

    static std::size_t remaster_section_at(const std::vector<openusm::remaster::OptionSection>& sections,std::size_t row) {
        for (std::size_t i = 0; i < sections.size(); ++i)
            if (row < sections[i].first+sections[i].count) return i;
        return sections.empty() ? 0 : sections.size()-1;
    }

    void remaster_focus_section(std::size_t section) {
        const auto rows = front_rows();
        const auto sections = remaster_sections(remaster_group,rows);
        if (section >= sections.size()) return;
        const auto& range = sections[section];
        auto row = range.first;
        while (row+1 < range.first+range.count && !rows[row].enabled) ++row;
        frontend->selected = row;
        frontend->first = range.first;
        frontend->binding_column = 0;
        frontend->dirty = true;
    }

    void remaster_step_section(bool next) {
        const auto sections = remaster_sections(remaster_group,front_rows());
        const auto section = remaster_section_at(sections,frontend->selected);
        if (next && section+1 < sections.size()) { remaster_focus_section(section+1); return; }
        if (!next && section > 0) { remaster_focus_section(section-1); return; }
        const auto count = kRemasterGroups.size();
        auto group = remaster_group;
        for (std::size_t i = 0; i < count; ++i) {
            group = (group+(next ? 1 : count-1))%count;
            const auto target = remaster_sections(group,remaster_group_rows(group,retail_front_rows(kRemasterGroups[group].page)));
            if (target.empty()) continue;
            remaster_open_group(group);
            remaster_focus_section(next ? 0 : target.size()-1);
            return;
        }
    }

    using SettingSample = openusm::remaster::OptionSample;
    using SettingExample = openusm::remaster::OptionExample;
    using SettingComparison = openusm::remaster::OptionComparison;
    std::map<std::pair<FrontAction,std::size_t>,SettingSample> remaster_settings_before;

    SettingComparison remaster_setting(const FrontRow& row,const openusm::remaster::Row& shown) const {
        using E = SettingExample;
        using A = FrontAction;
        const auto pair = [&](E example,float current,float reference,const wchar_t* name,unsigned mode = 0,unsigned other = 0) {
            SettingComparison out;
            out.example = example;
            out.before = {name,reference,other};
            out.after = {shown.value,current,mode,shown.keys};
            return out;
        };
        const auto toggle = [&](E example,bool on) {
            return pair(example,on ? 1.0f : 0.0f,on ? 0.0f : 1.0f,on ? L"No" : L"S\u00ed");
        };
        const auto amount = [&](E example,float current,const wchar_t* low,const wchar_t* high,
                                float low_level = 0,float high_level = 1) {
            const bool low_sample = current > (low_level+high_level)*0.5f;
            return pair(example,current,low_sample ? low_level : high_level,low_sample ? low : high);
        };
        const auto style = [&](E example,bool modern) {
            return pair(example,modern ? 1.0f : 0.0f,modern ? 0.0f : 1.0f,modern ? L"Original" : L"Remaster",1u,1u);
        };
        switch (row.action) {
        case A::MouseSensitivity: {
            auto out = pair(E::Sensitivity,shown.level,shown.level > 0.4f ? 0.25f : 0.75f,
                            shown.level > 0.4f ? L"25 %" : L"75 %");
            out.after.value = shown.value+L" %";
            return out;
        }
        case A::Vibration: return toggle(E::Vibration,rumble.enabled());
        case A::InvertX: return toggle(E::TurnX,options.invert_x);
        case A::InvertY: return toggle(E::TurnY,options.invert_y);
        case A::Binding: {
            if (row.value >= openusm::world::input::kActionCount) {
                auto out=pair(E::Keys,1,0,L"MOD");
                out.after.keys=shown.keys;
                return out;
            }
            auto out = pair(E::Keys,1,0,L"Sin asignar");
            auto defaults = bindings;
            defaults.apply(openusm::world::input::Preset::Retail);
            for (std::size_t c = 0; c < out.before.keys.size(); ++c)
                out.before.keys[c] = remaster_key_label(binding_label(defaults.slot(static_cast<openusm::world::input::Action>(row.value),c)));
            out.before.value = L"Original";
            out.after.value = L"Actual";
            return out;
        }
        case A::ControlsDefault: case A::ControlsUSMProject: {
            const bool original = row.action == A::ControlsDefault;
            using In = openusm::world::input::Action;
            auto out = pair(E::Keys,1,0,L"Actual");
            out.after.value = original ? L"Original" : L"USMProject";
            auto defaults = bindings;
            defaults.apply(original ? openusm::world::input::Preset::Retail : openusm::world::input::Preset::USMProject);
            constexpr std::array actions{In::Forward,In::Jump,In::Punch};
            for (std::size_t c = 0; c < actions.size(); ++c) {
                out.before.keys[c] = remaster_key_label(binding_label(bindings.slot(actions[c],0)));
                out.after.keys[c] = remaster_key_label(binding_label(defaults.slot(actions[c],0)));
            }
            return out;
        }
        case A::Edition: {
            auto out = pair(E::City,1,0,L"Original");
            out.after.value = L"Remaster";
            return out;
        }
        case A::Picture: return amount(E::Light,static_cast<float>(picture_level())/3,L"Original",L"Ultra",0,2.0f/3);
        case A::Preset: {
            const float detail = static_cast<float>(options.shadow_detail+options.outline_detail+options.effects_detail)/6;
            return amount(E::City,detail,L"Baja",L"Alta");
        }
        case A::PictureScale: {
            const auto value = options.picture_scale;
            const auto reference = value > 77 ? 58u : 100u;
            return pair(E::Detail,picture_scale(),reference/100.0f,reference == 58 ? L"58 %" : L"100 %",value,reference);
        }
        case A::PictureHdr: return toggle(E::Glow,options.picture_hdr);
        case A::PictureTime: {
            const auto hour = std::min(options.picture_time,5u);
            return pair(E::Sky,1,1,hour == 4 ? L"D\u00eda" : L"Noche",hour,hour == 4 ? 2u : 4u);
        }
        case A::Shadows: return amount(E::Shadow,static_cast<float>(options.shadow_detail)/3,L"No",L"Ultra");
        case A::Outlines: return amount(E::Outline,static_cast<float>(options.outline_detail)/2,L"No",L"Lejanos");
        case A::Reach: return amount(E::Distance,static_cast<float>(options.draw_far.value_or(openusm::world::draw_reach::kDrawFarDefault)) /
                                           static_cast<float>(openusm::world::draw_reach::kDrawFar.size()-1),L"Cerca",L"Lejos");
        case A::DrawDistance: return amount(E::Fog,static_cast<float>(options.draw_distance)/100,L"No",L"100");
        case A::Effects: return toggle(E::Rain,options.effects_detail != 0);
        case A::Shaders: return toggle(E::Detail,options.shaders);
        case A::Lighting: return toggle(E::Light,options.level_lighting);
        case A::Msaa: return amount(E::Smooth,options.msaa == 1 ? 0.0f : static_cast<float>(options.msaa)/8,L"No",L"8x");
        case A::Vsync: return toggle(E::Sync,!row.enabled || options.vsync);
        case A::FpsLimit: return amount(E::Frames,options.fps_limit ? static_cast<float>(options.fps_limit)/144 : 1.0f,L"30 FPS",L"144 FPS",30.0f/144);
        case A::ShowFps: return toggle(E::Timer,options.show_fps);
        case A::Resolution: return amount(E::Screen,std::min(1.0f,static_cast<float>(height)/2160),L"800 x 600",L"3840 x 2160",600.0f/2160);
        case A::WindowMode: return pair(E::Screen,1,1,borderless_window() ? L"Con marco" : L"Pantalla completa",borderless_window() ? 2u : 1u,borderless_window() ? 1u : 2u);
        case A::TrafficDensity: return amount(E::Traffic,static_cast<float>(options.traffic_density_override.value_or(options.traffic_density))/100,L"25 %",L"100 %",0.25f);
        case A::PedestrianDensity: return amount(E::Pedestrians,static_cast<float>(options.pedestrian_density_override.value_or(options.pedestrian_density))/100,L"25 %",L"100 %",0.25f);
        case A::HudMargin: return amount(E::Margin,static_cast<float>(hud_margin_percent())/10,L"0 %",L"10 %");
        case A::MinimapSide: return pair(E::MapSide,minimap_left() ? 1.0f : 0.0f,minimap_left() ? 0.0f : 1.0f,minimap_left() ? L"Derecha" : L"Izquierda");
        case A::ShowGameplayHud: return toggle(E::Hud,options.show_gameplay_hud);
        case A::Subtitles: return toggle(E::Caption,options.subtitles);
        case A::EnemyMarks: return toggle(E::Enemy,options.enemy_marks);
        case A::FacadeHd: return toggle(E::Detail,options.facade_textures());
        case A::TextureQuality: {
            static constexpr std::array names{L"BAJA",L"MEDIA",L"ALTA"};
            const auto current=options.texture_quality;
            const auto reference=current==2 ? 0u : 2u;
            return pair(E::Detail,current*0.5f,reference*0.5f,openusm::ui::tr(names[reference]).c_str(),current,reference);
        }
        case A::HdText: return toggle(E::FineText,options.hd_text);
        case A::UiArtHd: return toggle(E::FineArt,options.ui_textures_hd());
        case A::RemasterUi: case A::InterfacesDefault: {
            auto out = style(E::Menus,interfaces().all());
            if (row.action == A::InterfacesDefault) {
                out.before = {L"Actual",interfaces().all() ? 1.0f : 0.0f,1};
                out.after = {L"Remaster",1,1};
            }
            return out;
        }
        case A::InterfacePart: {
            constexpr E examples[]{E::Menus,E::Menus,E::Gallery,E::Loading,E::Hero,E::Boss,E::Map,E::Map,E::Dialog,E::Timer,E::Caption};
            return style(examples[row.value],interfaces().on(static_cast<Part>(row.value)));
        }
        case A::ResourceDisplay: case A::ResourceImage: {
            using namespace resource_settings;
            const auto value = options.resources[row.value];
            switch (row.value) {
            case MenuCity: return toggle(E::City,value != 0);
            case MenuFps: case PauseFps: case BackgroundFps: return amount(E::Frames,static_cast<float>(value)/144,L"30 FPS",L"144 FPS",30.0f/144);
            case AutoHeight: return amount(E::Screen,static_cast<float>(value ? value : 1080)/1440,L"540p",L"1440p",540.0f/1440);
            case VolumetricFog: return pair(E::Fog,static_cast<float>(value),value ? 0.0f : 1.0f,value ? L"No" : L"S\u00ed",1,1);
            case ShadowBlur: return pair(E::Shadow,static_cast<float>(value),value ? 0.0f : 1.0f,value ? L"No" : L"S\u00ed",1,1);
            case FullBloom: return toggle(E::Glow,value != 0);
            case SceneryMb: return amount(E::Memory,static_cast<float>(value ? value : 768)/1536,L"128 MiB",L"1536 MiB",128.0f/1536);
            case UploadMb: return amount(E::Memory,static_cast<float>(value)/8,L"1 MiB",L"8 MiB",1.0f/8);
            case ReleaseOnMenu: return pair(E::Memory,value ? 0.15f : 1.0f,value ? 1.0f : 0.15f,value ? L"No" : L"S\u00ed");
            default: break;
            }
            break;
        }
        case A::RenderStageOption: {
            using namespace render_stages;
            const auto kind = row.value == Panels || row.value == Lamps ? E::Light : row.value == Ink ? E::Outline :
                row.value == Tones ? E::Shadow : row.value == Distance ? E::Detail : E::Frames;
            return toggle(kind,on(static_cast<unsigned>(row.value)));
        }
        case A::Language: {
            const auto lang = static_cast<unsigned>(options.language);
            return pair(E::Language,1,1,lang == 0 ? L"Espa\u00f1ol" : L"English",lang,lang == 0 ? 3u : 0u);
        }
        case A::UnlockAll: return toggle(E::Unlocks,options.unlock_all);
        case A::SwingLimit:
            return amount(E::Speed,options.swing_limit_kmh ? static_cast<float>(options.swing_limit_kmh)/180 : 1.0f,L"70 km/h",L"Original",70.0f/180);
        default: break;
        }
        return pair(E::City,1,0,L"Referencia");
    }

    SettingComparison remaster_comparison(const FrontRow& row,const openusm::remaster::Row& shown) const {
        auto comparison = remaster_setting(row,shown);
        const auto it = remaster_settings_before.find({row.action,row.value});
        if (it != remaster_settings_before.end() && !(it->second == comparison.after)) {
            comparison.before = it->second;
            comparison.changed = true;
        }
        return comparison;
    }

    void remaster_remember_settings() {
        remaster_settings_before.clear();
        for (const auto page : {FrontPage::Controls,FrontPage::Graphics,FrontPage::Interfaces,FrontPage::Game})
            for (const auto& row : retail_front_rows(page))
                if (row.action != FrontAction::Back)
                    remaster_settings_before.emplace(std::make_pair(row.action,row.value),remaster_setting(row,remaster_row(row,0)).after);
    }
