    // The mod changes the avatar, not the mission's hero entity. The latter
    // keeps ownership of progression, collision and the selected base controls.
    bool gameplay_set_avatar(const std::optional<openusm::mods::GameplayModel>& model, bool native) {
        auto& walk=*city;
        const bool next_native=model.has_value() && native;
        const bool same=model==walk.sdk_model && (!model ||
            (walk.sdk_avatar && walk.sdk_avatar_native==next_native));
        if (same && next_native==walk.hero.sdk_native_moves) return true;
        std::optional<CityFighter> avatar;
        if (!same && model) {
            try {
                auto pack=model->pack;
                for (auto& ch : pack) ch=openusm::retail_ascii_lower(ch);
                const bool venom_costume=pack=="venom_spider";
                const bool player_costume=venom_costume || std::any_of(unlock_ui::kCostumeHeroPacks.begin(),
                    unlock_ui::kCostumeHeroPacks.end(),[&](const char* candidate) { return pack==candidate; });
                if (player_costume && !next_native &&
                    openusm::retail_hash(model->actor)==openusm::retail_hash(pack) &&
                    openusm::retail_hash(model->entity)==openusm::retail_hash(pack)) {
                    const auto root=std::filesystem::path(options.city_root);
                    const auto game=read_pack_image((root/L"GAME.PCPACK").wstring());
                    avatar=load_city_fighter(root,game,options.texture_mode,venom_costume,false,false,wide(pack)+L".PCPACK");
                    avatar->als.reset(); // use its own decoded clips with the live player's motion clock
                    avatar->venom_als.reset();
                } else {
                    Scene mesh=build_campaign_actor(model->pack,model->actor,model->entity,[] { return 0u; });
                    if (mesh.vertices.empty()) return false;
                    avatar.emplace();
                    avatar->static_pose=true;
                    avatar->model=std::move(mesh);
                    avatar->actor_hostile=true;  // draw its own down pose when the player is defeated
                    avatar->origin_y=std::numeric_limits<float>::infinity();
                    for (const auto& vertex : avatar->model.vertices)
                        avatar->origin_y=std::min(avatar->origin_y,
                            static_cast<float>(static_cast<double>(vertex.y)*avatar->model.scale+avatar->model.center[1]));
                    if (const auto& clips=avatar->model.actor_clips)
                        if (const auto* idle=clips->get(ActorClipSet::Idle))
                            if (const auto offset=openusm::format::clip_floor_offset(*idle,0); offset && *offset>0)
                                avatar->origin_y=-*offset;
                }
            } catch (const std::exception& error) {
                std::printf("MOD_PLAYER model=%s unavailable=%s\n",model->actor.c_str(),error.what());
                return false;
            }
        }
        auto& hero=walk.hero;
        if (hero.sdk_native_moves || next_native) {
            hero.attack=0;
            hero.sdk_native_attack=hero.sdk_feeding=hero.sdk_feed_pulse=false;
            hero.sdk_attack_clip.reset();
            hero.combo_move.reset();
            drop_combo_next(hero);
            hero.mocomp.reset();
            hero.venom_entry.reset();
            finish_city_feed(hero);
            release_city_food();
            if (walk.rival_interaction==CityRivalInteraction::Feeding)
                walk.rival_interaction=CityRivalInteraction::None;
            walk.web_strands={};
            hero.body.swing={};
            hero.body.web_anchor.reset();
            hero.body.zip.reset();
            hero.body.wall_normal.reset();
            hero.body.wind_up.reset();
            hero.body.ledge.reset();
        }
        walk.sdk_avatar_native=hero.sdk_native_moves=next_native;
        if (!same) {
            walk.sdk_avatar=std::move(avatar);
            walk.sdk_model=model;
            apply_scene(recompose_city());
        }
        if (model) std::printf("MOD_PLAYER model=%s native=%d\n",model->actor.c_str(),hero.sdk_native_moves);
#ifdef OPENUSM_HAS_VULKAN
        if (vulkan_view) vulkan_view->invalidate_frozen_world();
#endif
        return true;
    }

    CityFighter::SdkClip gameplay_decode_attack(const std::string& name) const {
        const auto& avatar=*city->sdk_avatar;
        try {
            if (auto decoded=avatar.model.actor_clips->decode_named(name,avatar.model)) {
                std::printf("MOD_ATTACK clip=%s loaded=1\n",name.c_str());
                return std::make_shared<const openusm::format::PcanimPreview>(std::move(*decoded));
            }
        } catch (const std::exception& error) {
            std::fprintf(stderr,"MOD_ATTACK clip=%s error=%s\n",name.c_str(),error.what());
        }
        std::fprintf(stderr,"MOD_ATTACK clip=%s unavailable\n",name.c_str());
        return {};
    }

    using AttackBindOverrides = std::array<std::optional<openusm::world::input::Binding>,openusm::world::input::kSlotCount>;
    std::map<std::string,AttackBindOverrides> gameplay_bind_overrides;

    static std::string gameplay_bind_id(std::size_t slot, const openusm::mods::GameplayAttackBind& attack) {
        return std::to_string(slot)+":"+attack.owner+":"+attack.id;
    }

    openusm::world::input::Binding gameplay_attack_slot(std::size_t hero_slot,
            const openusm::mods::GameplayAttackBind& attack, std::size_t column) const {
        const auto found=gameplay_bind_overrides.find(gameplay_bind_id(hero_slot,attack));
        return found==gameplay_bind_overrides.end() ? attack.defaults[column] : found->second[column].value_or(attack.defaults[column]);
    }

    openusm::world::input::Binding gameplay_control_slot(std::size_t row, std::size_t column) const {
        namespace in = openusm::world::input;
        if (row < in::kActionCount) return bindings.slot(static_cast<in::Action>(row),column);
        const auto number=row-in::kActionCount;
        const auto slot=number/openusm::mods::kGameplayAttackBindLimit;
        const auto index=number%openusm::mods::kGameplayAttackBindLimit;
        const auto bundle=openusm::mods::snapshot();
        if (slot>=bundle->players.size() || index>=bundle->players[slot].attack_binds.size()) return {};
        const auto& attacks=bundle->players[slot].attack_binds;
        const auto assigned=gameplay_attack_slot(slot,attacks[index],column);
        if (assigned.empty() || gameplay_binding_in_use(assigned)) return {};
        for (std::size_t before=0; before<index; ++before)
            for (std::size_t c=0; c<openusm::world::input::kSlotCount; ++c)
                if (gameplay_attack_slot(slot,attacks[before],c)==assigned) return {};
        return assigned;
    }

    bool gameplay_binding_in_use(openusm::world::input::Binding candidate) const {
        namespace in = openusm::world::input;
        for (std::size_t i=0; i<in::kActionCount; ++i) {
            const auto action=static_cast<in::Action>(i);
            if (candidate.device==3 ? bindings.pad_button(action)==candidate.code :
                bindings.bound(action,candidate.device,candidate.code)) return true;
        }
        return false;
    }

    bool gameplay_assign_attack_bind(std::size_t row, std::size_t column, openusm::world::input::Binding candidate) {
        const auto number=row-openusm::world::input::kActionCount;
        const auto slot=number/openusm::mods::kGameplayAttackBindLimit;
        const auto index=number%openusm::mods::kGameplayAttackBindLimit;
        const auto bundle=openusm::mods::snapshot();
        if (slot>=bundle->players.size() || column>=openusm::world::input::kSlotCount) return false;
        const auto& attacks=bundle->players[slot].attack_binds;
        if (index>=attacks.size()) return false;
        if (candidate.empty()) {
            gameplay_bind_overrides[gameplay_bind_id(slot,attacks[index])][column]=candidate;
            return true;
        }
        if (!openusm::mods::gameplay_attack_binding_allowed(candidate) || gameplay_binding_in_use(candidate)) return false;
        for (std::size_t i=0; i<attacks.size(); ++i) {
            if (i==index) continue;
            for (std::size_t c=0; c<openusm::world::input::kSlotCount; ++c)
                if (gameplay_attack_slot(slot,attacks[i],c)==candidate) return false;
        }
        auto& overrides=gameplay_bind_overrides[gameplay_bind_id(slot,attacks[index])];
        for (std::size_t c=0; c<overrides.size(); ++c)
            if (c!=column && gameplay_attack_slot(slot,attacks[index],c)==candidate) overrides[c]=openusm::world::input::Binding{};
        overrides[column]=candidate;
        return true;
    }

    bool gameplay_bound_attacks_ready() const {
        if (!city || options.no_mods || !city->sdk_model || !(city->sdk_model==city->hero.sdk_rules.model) ||
            city->igc || mission_movie || city->death || city->feeding || city->zoom_map.active() || city->hero.body.swing.attached)
            return false;
        if (city->campaign && city->campaign->punch_locked) return false;
        const auto* state=script_state();
        return !city->roam || (!city->roam->punch_locked && (!state || (state->controls_enabled && !state->hero_frozen && !state->dialog)));
    }

    bool gameplay_press_bound_attack(openusm::world::input::Binding pressed) {
        if (!gameplay_bound_attacks_ready() || gameplay_binding_in_use(pressed)) return false;
        const auto& hero=city->hero;
        for (std::size_t i=0; i<hero.sdk_bound_clips.size(); ++i) {
            if (!hero.sdk_bound_clips[i]) continue;
            const auto& attack=hero.sdk_rules.attack_binds[i];
            for (std::size_t c=0; c<openusm::world::input::kSlotCount; ++c)
                if (gameplay_attack_slot(city->venom,attack,c)==pressed) {
                    city->sdk_bound_attack=i;
                    return true;
                }
        }
        return false;
    }

    void gameplay_load_attacks() {
        auto& walk=*city;
        const auto clips=walk.sdk_avatar ? walk.sdk_avatar->model.actor_clips.get() : nullptr;
        const auto& moves=walk.hero.sdk_rules.attacks;
        walk.hero.sdk_clips={};
        walk.hero.sdk_bound_clips.clear();
        walk.sdk_bound_attack.reset();
        if (!clips || !clips->decode_named) return;
        for (std::size_t i=0; i<moves.size(); ++i)
            if (moves[i]) walk.hero.sdk_clips[i]=gameplay_decode_attack(*moves[i]);
        for (const auto& bind : walk.hero.sdk_rules.attack_binds)
            walk.hero.sdk_bound_clips.push_back(gameplay_decode_attack(bind.clip));
    }

    void gameplay_sync_player(const std::shared_ptr<const openusm::mods::Bundle>& bundle) {
        if (!city || options.no_mods || city->igc || mission_movie || city->credits)
            return;
        auto& walk=*city;
        auto& hero=walk.hero;
        if (walk.sdk_bundle==bundle && hero.sdk_configured) return;
        const auto& profile=bundle->players[walk.venom];
        if (hero.sdk_rules.hunger!=profile.hunger || hero.sdk_rules.max_health!=profile.max_health) {
            walk.hunger.reset();
            walk.hunger_had_food=false;
            walk.hunger_hint_start=0;
        }
        hero.sdk_rules=profile;
        if (profile.can_super_jump==true && !walk.jump_profile.allow_super_jump && !walk.sdk_charge_profile) {
            try {
                const auto path=std::filesystem::path(options.city_root)/L"VENOM.PCPACK";
                walk.sdk_charge_profile=load_jump_profile(read_pack_image(path.wstring()),"VENOM",options.swing_speed);
            } catch (const std::exception& error) {
                std::fprintf(stderr,"MOD_CHARGE_PROFILE %s\n",error.what());
            }
        }
        hero.sdk_configured=true;
        walk.sdk_bundle=bundle;
        const auto prior_native_max=hero.sdk_base_max.value_or(hero.max_health);
        if (profile.max_health || hero.sdk_base_max) {
            const float lost=std::max(0.0f,static_cast<float>(hero.max_health)-city_hp(hero));
            hero.sdk_base_max=profile.max_health ? std::optional<int>(prior_native_max) : std::nullopt;
            hero.max_health=profile.max_health ? static_cast<int>(*profile.max_health) : prior_native_max;
            if (hero.health) write_feed_hp(hero,std::clamp(static_cast<float>(hero.max_health)-lost,1.0f,static_cast<float>(hero.max_health)));
        }
        hero.sdk_damage=profile.damage ? std::optional<float>(static_cast<float>(*profile.damage)) : std::nullopt;
        hero.sdk_jump_height=profile.jump_height.value_or(openusm::mods::kJumpHeightDefault);
        hero.sdk_rule_invulnerable=profile.invincible.value_or(false);
        hero.sdk_invulnerable=hero.sdk_rule_invulnerable || !gameplay_mods.god_owner.empty();
        if (hero.sdk_invulnerable) walk.hero_poison={};
        if (walk.sdk_manual_avatar) gameplay_set_avatar(walk.sdk_model,walk.sdk_avatar_native);
        else if (!gameplay_set_avatar(profile.model,profile.native_moves))
            gameplay_set_avatar(std::nullopt,false);
        gameplay_load_attacks();
    }

    void gameplay_pose_avatar() {
        if (!city || !city->sdk_avatar) return;
        auto& avatar=*city->sdk_avatar;
        const auto& hero=city->hero;
        if (avatar.part>=scene.parts.size() || hero.part>=scene.parts.size()) return;
        auto& part=scene.parts[avatar.part];
        part.visible=scene.parts[hero.part].visible && !city->igc && !opening_active();
        if (!part.visible) return;
        const auto location=hero.body.position;
        const auto previous=avatar.body.position;
        avatar.actor_moving=hero.motion==CityMotion::Run ||
            (traffic_distance(previous,location)>0.004f && hero.body.grounded);
        avatar.body=hero.body;
        if (!avatar.static_pose) {
            const auto has_clip=[&](CityMotion motion) {
                return avatar.clips[static_cast<std::size_t>(motion)].frames!=0;
            };
            avatar.motion=has_clip(hero.motion) ? hero.motion : CityMotion::Idle;
            avatar.previous=has_clip(hero.previous) ? hero.previous : avatar.motion;
            avatar.previous_time=hero.previous_time;
            avatar.blend=hero.blend;
        }
        avatar.facing=hero.facing;
        avatar.health=hero.health;
        avatar.action=hero.action;
        avatar.hurt=hero.hurt;
        avatar.sdk_native_attack=hero.sdk_native_attack;
        avatar.sdk_attack_length=hero.sdk_attack_length;
        avatar.actor_attack_index=hero.sdk_native_attack ? hero.actor_attack_index : 0;
        avatar.sdk_attack_clip=hero.sdk_attack_clip;
        avatar.attack=hero.attack;
        const auto advance=std::clamp(hero.time-avatar.time,0.0f,0.1f);
        avatar.actor_elapsed+=advance;
        avatar.actor_defeat_seconds+=avatar.health ? 0 : advance;
        avatar.time=hero.time;
        pose_city_fighter(avatar);
    }
