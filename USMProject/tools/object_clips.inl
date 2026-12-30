// The thing an interaction is done to moves too: V12's door gives way under
// Venom, S07's boards tip, the wrecks of S05 and S10 open their doors. Its clip
// is a rigid one of the chapter's packs, played on its own skeleton and kept at
// its last frame. VERIFIED (data: drgrab, drwin, bdawin, smopenpfdoor...).
// Included inside the viewer class.
    std::optional<ObjectClip> object_clip_in_pack(const PackImage& pack, std::uint32_t anim) const {
        using namespace openusm::format;
        for (const auto& row : pack.directory.tl_entries) {
            if (row.tl_type != 8 || !row.payload_size) continue;
            const auto bytes = pcpack_payload_view(pack.bytes.data(),pack.bytes.size(),row);
            if (!bytes) continue;
            const auto bank = parse_pcanim(bytes->data,bytes->size);
            if (!bank) continue;
            for (const auto& clip : bank->clips) {
                if (clip.name.hash != anim || clip.form != PcanimClipForm::kGeneric || clip.skeleton_index >= bank->skeletons.size()) continue;
                ObjectClip found;
                found.rig = bank->skeletons[clip.skeleton_index].hash;
                std::optional<Payload> rig;
                for (const auto& item : pack.directory.tl_entries)
                    if (item.tl_type == 11 && item.name_hash == found.rig && item.payload_size) rig = selected_payload(pack.path,item.vector_index,11);
                if (!rig) {
                    const auto& all = pack_row_index(object_clip_root()).skeletons;
                    if (const auto it = all.find(found.rig); it != all.end()) rig = selected_payload(it->second.first,it->second.second,11);
                }
                if (!rig) continue;
                const PcmeshBytes skeleton{rig->view().data,rig->view().size};
                auto track = decode_pcanim_rigid_track({bytes->data+clip.range.offset,clip.range.size},skeleton);
                if (!track || !track->bones || track->poses.empty()) continue;
                found.track = std::move(*track);
                if (auto rest = decode_pcanim_rig_rest(skeleton)) found.rest = std::move(*rest);
                return found;
            }
        }
        return std::nullopt;
    }
    // A clip of an object and the skeleton it is for, from the packs the script pushed.
    std::optional<ObjectClip> find_object_clip(const openusm::world::MissionWorld& world, std::uint32_t anim) {
        auto names = world.pushed_packs();
        if (city->campaign) names.insert(std::string("pk_")+city->campaign->chapter->script);
        else if (city->roam && city->roam->city && city->roam->city->mission()) names.insert(city->roam->city->mission()->pack);
        for (auto name : names) {
            for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            const auto file = std::filesystem::path(options.city_root)/(name+".PCPACK");
            std::error_code error;
            if (name.empty() || !std::filesystem::exists(file,error)) continue;
            if (name == "S04_RHINO_PHASE1" && city->opening_tank && city->opening_tank->assets == openusm::mods::snapshot()) {
                if (auto node = city->opening_tank->clips.extract(anim); !node.empty()) {
                    std::printf("S04_TANK_PREFETCH anim=%08X\n",anim);
                    if (city->opening_tank->clips.empty() && !city->opening_tank->prop) city->opening_tank.reset();
                    return std::move(node.mapped());
                }
            }
            if (auto clip = object_clip_in_pack(read_pack_image(file.wstring()),anim)) return clip;
        }
        return std::nullopt;
    }
    S01CutProp read_interaction_model(const PackRowIndex& index, const std::wstring& file,
                                      std::uint32_t model, std::size_t bones) const {
        const auto pack = read_pack_image(file);
        std::optional<PackImage> other;
        if (const auto it = index.entities.find(model); it != index.entities.end() && it->second != file)
            other = read_pack_image(it->second);
        const auto own = city_resource(pack,model,openusm::format::kEntityKeyType,false);
        S01CutProp prop;
        build_cut_object(prop,pack,own.data ? &pack : other ? &*other : nullptr,model,
                         openusm::world::cut_cast::spawn_setup(0),options.texture_mode,bones);
        return prop;
    }
    std::unique_ptr<TankPreview> prepare_opening_tank(const PackImage& stage) const {
        auto out = std::make_unique<TankPreview>();
        out->assets = openusm::mods::snapshot();
        out->texture = options.texture_mode;
        for (auto anim : {0xE9C5A769u,0xE9C85AE0u}) {
            auto clip = object_clip_in_pack(stage,anim);
            if (clip && clip->track.bones == 1 && clip->track.poses.size() <= 180)
                out->clips.emplace(anim,std::move(*clip));
        }
        const auto& index = pack_row_index(object_clip_root());
        if (const auto mesh = index.meshes.find(TankPreview::model); mesh != index.meshes.end()) {
            auto prop = read_interaction_model(index,mesh->second.first,TankPreview::model,1);
            if (prop.model.vertices.size() <= 4096 && prop.model.textures.size() <= 12)
                out->prop = std::make_unique<S01CutProp>(std::move(prop));
        }
        return out;
    }
    std::filesystem::path object_clip_root() const { return std::filesystem::absolute(options.city_root).lexically_normal(); }
    // One that stays as the thing already is asks for nothing (S10's edgecar).
    static bool object_clip_moves(const ObjectClip& clip) {
        const auto& t = clip.track;
        for (std::size_t i = 0; i < t.poses.size(); ++i) {
            const auto bone = i%t.bones;
            const auto& from = bone < clip.rest.size() ? clip.rest[bone] : t.poses[bone];
            for (std::size_t k = 0; k < 16; ++k) if (std::fabs(t.poses[i][k]-from[k]) > 0.01f) return true;
        }
        return false;
    }
    // The axes and the place of the thing: x, up, z and where its root is.
    std::array<Vec,4> object_frame(const openusm::world::WorldEntity& entity) const {
        Vec z{entity.facing.x,entity.facing.y,entity.facing.z};
        z = dot(z,z) > 1e-6f ? unit(z) : Vec{0,0,1};
        Vec over{0,1,0};
        if (const auto kept = city->kept_cut_ups.find(entity.name_hash); kept != city->kept_cut_ups.end()) over = kept->second;
        else if (entity.map_up) over = {entity.map_up->x,entity.map_up->y,entity.map_up->z};
        else if (entity.up) over = {entity.up->x,entity.up->y,entity.up->z};
        auto x = cross(over,z);
        x = dot(x,x) > 1e-6f ? unit(x) : Vec{1,0,0};
        return {x,cross(z,x),z,Vec{entity.position.x,entity.position.y,entity.position.z}};
    }
    // A piece of the map whose mesh is one of its district's (S03's car in the
    // pit): what the district draws of it, seen from its own frame.
    Scene map_piece_model(std::uint32_t name, const std::array<Vec,4>& frame) const {
        Scene out;
        for (const auto& [district,sector] : city->sectors) {
            const Scene& from = sector.scene;
            std::map<std::uint32_t,std::uint32_t> vertices;
            std::map<std::size_t,std::size_t> slots;
            const auto texture = [&](std::size_t slot) {
                const auto [known,fresh] = slots.emplace(slot,out.textures.size());
                if (fresh) out.textures.push_back(from.textures.at(slot));
                return known->second;
            };
            for (auto batch : from.batches) {
                if (batch.piece != name || batch.broken) continue;
                const auto first = out.indices.size();
                for (std::size_t i = 0; i < batch.count; ++i) {
                    const auto index = from.indices.at(batch.first+i);
                    const auto [known,fresh] = vertices.emplace(index,static_cast<std::uint32_t>(out.vertices.size()));
                    if (fresh) {
                        auto v = from.vertices.at(index);
                        const Vec d{v.x-frame[3][0],v.y-frame[3][1],v.z-frame[3][2]}, n = v.normal;
                        v.x = dot(d,frame[0]);
                        v.y = dot(d,frame[1]);
                        v.z = dot(d,frame[2]);
                        v.normal = {dot(n,frame[0]),dot(n,frame[1]),dot(n,frame[2])};
                        out.vertices.push_back(v);
                    }
                    out.indices.push_back(known->second);
                }
                batch.first = first;
                batch.piece = 0;
                batch.part = 0;
                batch.draw_first_vertex = 0;
                batch.draw_vertex_count = 0;
                batch.sort_radius = -1;
                if (batch.texture_index) batch.texture_index = texture(*batch.texture_index);
                for (auto* set : {&batch.time_textures,&batch.window_textures}) for (auto& slot : *set) if (slot) slot = texture(*slot);
                for (auto* frames : {&batch.diffuse_frames,&batch.window_frames,&batch.damage_frames}) for (auto& slot : *frames) slot = texture(slot);
                out.batches.push_back(std::move(batch));
            }
            if (!out.batches.empty()) break;
        }
        out.parts.emplace_back();  // what append_mesh_part places
        out.parts.back().vertex_count = out.vertices.size();
        return out;
    }
    ObjectPlay* object_play(openusm::world::EntityHandle entity) {
        for (auto& play : city->object_plays) if (play.entity == entity) return &play;
        return nullptr;
    }
    // Whether it plays `anim` now.
    bool play_object_clip(openusm::world::MissionWorld& world, const openusm::world::interaction::Session& session, std::uint32_t anim) {
        namespace ia = openusm::world::interaction;
        const auto handle = session.target();
        auto& walk = *city;
        const auto* entity = world.entity(handle);
        if (!entity || !anim) return false;
        const auto started = std::chrono::steady_clock::now();
        const auto spent = [&started] { return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count(); };
        auto clip = find_object_clip(world,anim);
        const auto read_ms = spent();
        if (!clip) {
            std::printf("OBJECT_CLIP entity=%u anim=%08X in no pack\n",handle,anim);
            return false;
        }
        auto* play = object_play(handle);
        if (!play && !object_clip_moves(*clip)) {
            std::printf("OBJECT_CLIP entity=%u anim=%08X still\n",handle,anim);
            return false;
        }
        if (play && play->prop_matrices != clip->track.bones) return false;
        const bool lifting = session.phase() == ia::Phase::Interact && session.has_strength_test();
        if (play && (lifting || play->lifting) && play->clip.rig == clip->rig)
            ia::chain_lift_clip(clip->track,play->clip.track,session.phase());
        if (!play) {
            const auto root = object_clip_root();
            const auto& index = pack_row_index(root);
            ObjectPlay made;
            made.entity = handle;
            made.name = entity->name_hash;
            std::vector<std::uint32_t> models;
            if (const auto kept = walk.kept_cut_models.find(made.name); kept != walk.kept_cut_models.end()) models.push_back(kept->second);
            if (entity->type_name.find_first_of("\\/") != std::string::npos) models.push_back(script_type_model(root,entity->type_name));
            models.push_back(made.name);
            models.push_back(clip->rig);
            for (const auto model : models) {
                const auto mesh = index.meshes.find(model);
                if (mesh == index.meshes.end()) continue;
                try {
                    auto& tank = walk.opening_tank;
                    if (tank && tank->prop && model == TankPreview::model && clip->track.bones == 1 &&
                        tank->texture == options.texture_mode && tank->assets == openusm::mods::snapshot()) {
                        made.prop = std::move(*tank->prop);
                        tank->prop.reset();
                        if (tank->clips.empty()) tank.reset();
                        std::printf("S04_TANK_PREFETCH model=%08X\n",model);
                    } else made.prop = read_interaction_model(index,mesh->second.first,model,clip->track.bones);
                    made.model = model;
                    break;
                } catch (const std::exception& problem) {
                    std::printf("OBJECT_CLIP entity=%u model=%08X error=%s\n",handle,model,problem.what());
                    made.prop = {};
                }
            }
            if (!made.model && clip->track.bones == 1) {
                made.prop.model = map_piece_model(made.name,object_frame(*entity));
                made.prop.bones.assign(made.prop.model.vertices.size(),0);
                if (!made.prop.bones.empty()) made.model = made.name;
            }
            if (!made.model || std::any_of(made.prop.bones.begin(),made.prop.bones.end(),[&](auto bone) { return bone >= clip->track.bones; })) {
                std::printf("OBJECT_CLIP entity=%u anim=%08X rig=%08X no model\n",handle,anim,clip->rig);
                return false;
            }
            made.prop_matrices = clip->track.bones;
            if (entity->type_name == "map") walk.map_moved.insert(made.name);
            walk.object_plays.push_back(std::move(made));
            play = &walk.object_plays.back();
            play->clip = std::move(*clip);
            apply_scene(recompose_city());
            play = object_play(handle);
        } else play->clip = std::move(*clip);
        play->anim = anim;
        play->lifting = lifting;
        play->time = 0;
        std::printf("OBJECT_CLIP entity=%u anim=%08X model=%08X bones=%zu frames=%zu events=%zu read_ms=%.1f ms=%.1f\n",handle,anim,play->model,
                    play->clip.track.bones,play->clip.track.poses.size()/play->clip.track.bones,play->clip.track.events.size(),read_ms,spent());
        return true;
    }
    [[nodiscard]] bool object_clip_over(openusm::world::EntityHandle entity) {
        const auto* play = object_play(entity);
        return !play || play->time >= play->seconds();
    }
    // Gone with its entity, and given back to a cut that moves it itself.
    void step_object_clips(const openusm::world::MissionWorld* world, float seconds) {
        auto& walk = *city;
        if (walk.object_plays.empty()) return;
        bool dropped = false;
        for (auto it = walk.object_plays.begin(); it != walk.object_plays.end();) {
            const bool cut = walk.igc && walk.igc->binds(it->name);
            if (world && world->entity(it->entity) && !cut) {
                const float before = it->time;
                const auto* fight = it->lifting ? script_fight() : nullptr;
                if (fight && fight->interaction && fight->interaction->target() == it->entity)
                    it->time = it->seconds()*fight->interaction->strength().outcome();
                else it->time += seconds;
                picture_object_clip(*it,before);
                ++it;
                continue;
            }
            if (!cut) walk.map_moved.erase(it->name);
            std::printf("OBJECT_CLIP entity=%u dropped cut=%d\n",it->entity,cut ? 1 : 0);
            it = walk.object_plays.erase(it);
            dropped = true;
        }
        if (dropped) apply_scene(recompose_city());
    }
    // OPENUSM_OBJECT_SHOTS=<folder>: a picture as it starts, halfway and at the end.
    void picture_object_clip(const ObjectPlay& play, float before) {
        static const char* folder = std::getenv("OPENUSM_OBJECT_SHOTS");
        if (!folder || play.time <= before) return;
        const std::array<float,3> marks{0.0f,play.seconds()*0.5f,play.seconds()};
        for (std::size_t i = 0; i < marks.size(); ++i) {
            if (!(before <= marks[i] && play.time > marks[i])) continue;
            char name[80];
            std::snprintf(name,sizeof name,"%s-%u-%08X-%zu.bmp",city->campaign && city->campaign->chapter ? city->campaign->chapter->script : "city",
                          static_cast<unsigned>(play.entity),static_cast<unsigned>(play.anim),i);
            pose_object_clips();
            city->accumulator = 0;
            city->tick = std::chrono::steady_clock::now();
            bench_probe_start = std::chrono::steady_clock::now();  // no simulation step
            static_cast<void>(render((std::filesystem::path(folder)/name).wstring()));
            bench_probe_start.reset();
        }
    }
    void pose_object_clips() {
        auto& walk = *city;
        const auto* world = script_world();
        for (const auto& play : walk.object_plays) {
            if (play.prop.part >= scene.parts.size() || scene.parts[play.prop.part].vertex_count != play.prop.bones.size()) continue;
            auto& part = scene.parts[play.prop.part];
            const auto* entity = world ? world->entity(play.entity) : nullptr;
            const auto car = std::find_if(walk.traffic.begin(),walk.traffic.end(),[&](const auto& slot) { return slot.script == play.entity; });
            part.visible = entity && entity->visible && (car == walk.traffic.end() || walk.car_here(*car)) &&
                           !(walk.igc && walk.igc->binds(play.name));
            if (!part.visible) continue;
            const auto& track = play.clip.track;
            const auto last = static_cast<float>(track.poses.size()/track.bones-1);
            pose_s01_prop(scene,play.prop,track,std::clamp(play.time*30.0f,0.0f,last));
            const auto [x,up,z,at] = object_frame(*entity);
            for (std::size_t i = part.first_vertex; i < part.first_vertex+part.vertex_count; ++i) {
                auto& v = scene.vertices[i];
                const Vec p{v.x,v.y,v.z}, n = v.normal;
                v.x = at[0]+x[0]*p[0]+up[0]*p[1]+z[0]*p[2];
                v.y = at[1]+x[1]*p[0]+up[1]*p[1]+z[1]*p[2];
                v.z = at[2]+x[2]*p[0]+up[2]*p[1]+z[2]*p[2];
                v.normal = {x[0]*n[0]+up[0]*n[1]+z[0]*n[2],x[1]*n[0]+up[1]*n[1]+z[1]*n[2],x[2]*n[0]+up[2]*n[1]+z[2]*n[2]};
            }
        }
    }
