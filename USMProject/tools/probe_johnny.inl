#include "probe_johnny_school.inl"  // introductory race
    // hidden viewer only. No direct mission start, winner, trigger,
    // actor, timer, skip or reward writes. A nonzero course preloads its prior
    // wins. Only the winning mode moves Spider-Man after accepting the offer.
    template <typename Tick, typename Place, typename Shot>
    void probe_johnny(const Tick& tick, const Place& place, const Shot& shot, bool check_render) {
        namespace ow = openusm::world;
        namespace st = openusm::world::storm;
        auto& walk = *city;
        auto& roam = *walk.roam;
        auto& open = *roam.city;
        if (!options.hidden || walk.venom || frontend || !options.game_vars.empty())
            fail("Use --city --hidden with Spider-Man and no profile for --event-probe johnny");
        std::string arg = options.event_probe.size() > 7 ? options.event_probe.substr(7) : "";
        const bool idle = arg.rfind("idle",0) == 0;
        if (idle) arg.erase(0,4);
        if (arg.empty()) arg = "00";
        const bool school = arg == "000";
        if (!school && (arg.size() != 2 || arg[0] != '0' || arg[1] < '0' || arg[1] > '3'))
            fail("Use johnny:000 for the school or johnny:00..03 for JH. Prefix the number with idle for a loss.");
        const auto course = static_cast<std::size_t>(arg[1]-'0');
        const std::string label = "johnny-"+arg+(idle ? "-idle" : "-assist");
        constexpr std::array<const char*,4> paths{{
            "TORCHNITS_PATH_00", "TORCHNITS_RACE1", "TORCHNITS_RACE2", "TORCHNITS_FINALEE"}};
        const auto prefix = [&](std::size_t wins) {
            if (school) {
                if (open.gv(st::kIntro)!=static_cast<float>(wins) || open.gv(st::kTotal)!=static_cast<float>(wins)) return false;
                for (const char* flag : st::kDone) if (open.gv(flag)!=0) return false;
                return true;
            }
            if (open.gv(st::kIntro) != 1 || open.gv(st::kTotal) != static_cast<float>(wins+1)) return false;
            for (std::size_t i=0; i<st::kDone.size(); ++i)
                if (open.gv(st::kDone[i]) != (i<wins ? 1.0f : 0.0f)) return false;
            return true;
        };
        if (!prefix(0)) fail("Unexpected starting flags for the selected Johnny race");
        if (course) {  // TEST ONLY: the preceding courses, never the course under test
            for (std::size_t i=0; i<course; ++i) open.set_gv(st::kDone[i],1);
            open.set_gv(st::kTotal,static_cast<float>(course+1));
        }
        roam.only_event = "lm_storm_races";
        const auto faults = open.vm().faults().size();
        bool offered = false;
        int token_id = -1;
        if (school) enter_johnny_school(tick,place,shot,label);
        else {
            const auto& tokens = open.tokens();
            const openusm::format::TokenDef* token = nullptr;
            for (const auto& t : tokens) if (t.type == 8 && t.id == 280) token = &t;
            if (!token || !open.token_available(token->id) || open.mission()) fail("Storm token 280 unavailable");
            place({token->position[0]+4,token->position[1],token->position[2]});
            bool live = false;
            for (int i=0; i<240 && !live; ++i) {
                tick(XINPUT_GAMEPAD{});
                for (const auto& t : open.live_tokens()) if (&tokens[t.index] == token) live = true;
            }
            if (!live) fail("Storm token 280 did not appear");
            token_id = token->id;
            shot(label+"-token");
            for (int i=0; i<1200 && !open.mission(); ++i) {
                if (i%60 == 0) place(token->position);
                XINPUT_GAMEPAD pad{};
                if (offered && i%60 == 40) pad.wButtons = XINPUT_GAMEPAD_X;
                tick(pad);
                if (!offered && roam.state->mission_text) { offered = true; shot(label+"-offer"); }
            }
        }
        if (!open.mission() || open.mission()->script != "lm_storm_races" || !open.mission()->instance)
            fail("Storm race did not start through its offer");
        const auto data = open.mission()->instance->script_data;
        std::printf("JOHNNY_START course=%s prior=%zu mode=%s token=%d offer=%d instance=%s total=%.0f\n",
                    arg.c_str(),course,idle ? "idle" : "assisted",token_id,offered,data.c_str(),
                    static_cast<double>(open.gv(st::kTotal)));
        if ((!school && !offered) || data != "storm_race"+arg || !prefix(course)) fail("Incorrect Storm race instance");

        const auto name = ow::script_string_hash("JOHNNY_STORM");
        std::set<std::size_t> nodes;
        std::set<std::string> poses;  // one live deformation sample per ALS clip
        int hero = 0, rival = 0, cuts = 0, placements = 0, frame = 0, last_node = -1;
        bool finish_shot = false, in_cut = false, pictured = false, dialog = false, metered = false;
        bool faced = false, timed = false, music_stopped = false;
        unsigned digits = 0;
        bool cut_pose_changed = false, cut_fire = false;
        unsigned camera_parents = 0;
        std::set<std::tuple<int,std::uint32_t,std::uint32_t>> photographed;
        bool hero_animated = false, body_fire = false, dialogue_shot = false;
        std::optional<float> first_height;
        std::size_t body_quads = 0;
        float first_cut_frame = -1;
        const openusm::format::PcanimPreview* first_cut_clip = nullptr;
        bool flew = false, visible = false, hero_won = false, rival_won = false;
        std::size_t clip_frames = 0, sampled = 0;  // verify the actual NPC animation presented
        bool varied = false;
        for (; frame<30000 && open.mission(); ++frame) {
            tick(XINPUT_GAMEPAD{});
            const auto& race = roam.johnny;
            faced |= race.faced_route;
            timed |= race.clock.time() > 0 && race.clock.visible();
            music_stopped |= race.finished && city_tune != CityTune::Script;
            if (race.countdown) {
                const auto bit = 1u << (race.countdown-1);
                if (!(digits & bit)) shot(label+"-count-"+std::to_string(race.countdown));
                digits |= bit;
            }
            if (walk.igc && !in_cut) {
                ++cuts;
                pictured = false;
                std::printf("JOHNNY_CUT frame=%d cut=%d name=%s\n",frame,cuts,walk.igc->name.c_str());
            }
            in_cut = walk.igc != nullptr;
            if (in_cut && walk.igc->storm_page()) {
                using Parent = S01CutStream::Camera::Parent;
                if (walk.igc->camera) {
                    for (const auto& track : walk.igc->cameras) {
                        if (track.parent == Parent::Hero) camera_parents |= 1u;
                        if (track.parent == Parent::Johnny) camera_parents |= 2u;
                    }
                }
                if (check_render && std::getenv("OPENUSM_STORM_SHOTS")) {
                    const auto& cut = *walk.igc;
                    const auto sample = static_cast<std::uint32_t>(cut.panel_sample);
                    for (const auto& panel : cut.panels) {
                        if (sample < panel.first_frame || sample >= panel.last_frame ||
                            !photographed.emplace(cuts,panel.name,cut.cameras[panel.camera].name).second) continue;
                        shot(label+"-angle-"+std::to_string(cuts)+"-"+std::to_string(photographed.size()));
                        std::printf("JOHNNY_ANGLE cut=%d time=%.3f panel=%08X camera=%08X\n",cuts,
                                    static_cast<double>(cut.time),panel.name,cut.cameras[panel.camera].name);
                    }
                }
            }
            if (in_cut && cuts == 1 && roam.torch && roam.torch->shown && roam.torch->actor_presented) {
                const auto& torch = *roam.torch;
                if (!first_cut_clip) {
                    first_cut_clip = torch.actor_presented;
                    first_cut_frame = torch.actor_presented_frame;
                }
                cut_pose_changed |= torch.actor_presented != first_cut_clip ||
                    std::abs(torch.actor_presented_frame-first_cut_frame) >= 1;
                // Compare local height, so the initial rooftop teleport cannot count as motion.
                if (walk.igc->time > 0.5f) {
                    const float height = walk.hero.head[1]-walk.hero.body.position[1];
                    if (!first_height) first_height = height;
                    hero_animated |= std::abs(height-*first_height) > 0.001f;
                }
                for (const auto& fire : roam.torch_fire) {
                    if (!ow::aeps::live_particles(fire.live)) continue;
                    cut_fire = true;
                    body_fire |= fire.mode == RoamView::TorchFx::Hover;
                }
                if (!dialogue_shot && walk.igc->time >= 2.25f) {
                    shot(label+"-dialogue");
                    if (check_render) body_quads = storm_aura_drawn;
#if OPENUSM_REMASTER && defined(OPENUSM_HAS_VULKAN)
                    if (check_render && options.shaders && drawn_level()) {
                        std::printf("JOHNNY_LIGHT sources=%zu\n",storm_lights);
                        if (storm_lights != 2) fail("Missing Storm fire lighting in the dialogue");
                    }
#endif
                    dialogue_shot = true;
                }
            }
            if (in_cut && !pictured && walk.igc->time>=0.8f) {
                shot(label+"-cut-"+std::to_string(cuts));
                pictured = true;
            }
            if (!in_cut && !dialog && roam.state->dialog && (hero_won || rival_won)) {
                shot(label+"-result");
                dialog = true;
            }
            const auto handle = roam.world->find_entity_by_name(name);
            if (handle && open.actors().flying().count(handle)) {
                const auto* actor = roam.world->entity(handle);
                if (!actor || openusm::retail_hash(actor->path_graph.c_str()) != openusm::retail_hash(school ? "TORCHNITS_PATH_000" : paths[course]))
                    fail("Johnny did not fly the graph of the selected course");
                if (!flew) std::printf("JOHNNY_PATH frame=%d graph=%s\n",frame,actor->path_graph.c_str());
                flew = true;
                visible |= !in_cut && roam.torch && roam.torch->shown && roam.torch->actor_moving;
                if (!in_cut && roam.torch && roam.torch->shown && roam.torch->actor_moving && roam.torch_pose.controller) {
                    const auto& shown = *roam.torch;
                    const auto& machine = roam.torch_pose.controller->logic.base();
                    const auto* sample = shown.actor_presented;
                    if (sample && shown.actor_slot==ActorClipSet::Move && machine.current_state() &&
                        machine.clip().valid && machine.clip().anim==openusm::retail_hash(sample->clip_name) &&
                        shown.actor_presented_frame>=1 && shown.actor_presented_frame<static_cast<float>(sample->frames) &&
                        !poses.count(sample->clip_name)) {
                        const auto idx = static_cast<std::size_t>(shown.actor_presented_frame);
                        const auto vertex_total = sample->positions.size()/sample->frames;
                        for (std::size_t i=0; i<vertex_total; ++i) {
                            if (sample->positions[i]==sample->positions[idx*vertex_total+i]) continue;
                            poses.insert(sample->clip_name);
                            std::printf("JOHNNY_POSE tick=%d state=%08X clip=%s sample=%zu deforms=1\n",frame,
                                        static_cast<unsigned>(machine.current_state()->id),sample->clip_name.c_str(),idx);
                            break;
                        }
                    }
                }
                if (!varied && !in_cut && roam.torch && roam.torch->shown && roam.torch->actor_moving) {
                    const auto& torch_actor = *roam.torch;
                    const auto& torch_clips = torch_actor.model.actor_clips;
                    const auto* moving = torch_clips ? torch_clips->get(ActorClipSet::Move) : nullptr;
                    if (moving && torch_actor.actor_presented == moving && torch_actor.actor_slot == ActorClipSet::Move &&
                        openusm::retail_hash(moving->clip_name) == openusm::retail_hash("js_flyfd") &&
                        torch_actor.actor_presented_frame >= 0 && torch_actor.actor_presented_frame < static_cast<float>(moving->frames)) {
                        clip_frames = moving->frames;
                        sampled = static_cast<std::size_t>(torch_actor.actor_presented_frame);
                        const auto vertices = moving->positions.size()/clip_frames;
                        for (std::size_t i=0; sampled && i<vertices && !varied; ++i)
                            varied = moving->positions[i] != moving->positions[sampled*vertices+i];
                    }
                }
                if (const auto* route = open.actors().path_of(handle); route && route->node()) {
                    const auto index = *route->node();
                    last_node = static_cast<int>(index);
                    nodes.insert(index);
                }
            }
            const auto& meter = open.state().hud.meter;
            metered |= meter.on() && meter.rival() == ow::RaceMeter::Rival::Torch;
            const int a = static_cast<int>(open.sv("g_total_spiderman_waypoints"));
            const int b = static_cast<int>(open.sv("g_total_torch_waypoints"));
            if (a>hero || b>rival || frame%1200 == 1199) {
                std::printf("JOHNNY_STEP frame=%d hero=%d rival=%d node=%d moves=%d\n",frame,a,b,last_node,placements);
                hero = std::max(hero,a);
                rival = std::max(rival,b);
            }
            // LM_STORM_RACES @2B68 and @2C17 count independently. An ENTER
            // into Johnny's duplicate trigger is not a waypoint for Spider-Man.
            hero_won |= a==16 && open.sv("g_spidey_won")==1;
            rival_won |= b==16 && open.sv("g_torch_won")==1;
            if (idle || hero_won || rival_won || in_cut || race.countdown ||
                !open.mission() || open.pauses_game() ||
                roam.state->hero_frozen || !roam.state->controls_enabled || !meter.on() ||
                open.sv("g_first_trick_marker")!=0 || frame%12 != 0) continue;  // test only, limit free fall between assists

            // @2CF1, @2D75 and @2DFC put fx_tmsphere and the player trigger
            // at exactly the same instance vector. The rival has no such FX.
            std::optional<Vec> at;
            for (const auto& pair : roam.world->entities()) {
                const auto& e = pair.second;
                if (e.kind != ow::WorldEntity::Kind::Created || e.type_name.find("fx_tmsphere")==std::string::npos) continue;
                for (const auto& trigger : roam.world->entities()) {
                    const auto& t = trigger.second;
                    if (t.kind != ow::WorldEntity::Kind::Trigger || !t.active || t.trigger_follows || t.hero_inside) continue;
                    if (e.position.x==t.position.x && e.position.y==t.position.y && e.position.z==t.position.z)
                        at = Vec{t.position.x,t.position.y,t.position.z};
                }
            }
            if (at) {
                if (placements==0 || (hero==15 && !finish_shot)) {
                    finish_shot = hero==15;
                    place({(*at)[0],(*at)[1]-2,(*at)[2]+16});
                    yaw = 0;
                    shot(label+(hero==0 ? "-start" : "-finish"));
                }
                place({(*at)[0],(*at)[1]-0.9f,(*at)[2]});
                ++placements;
            }
        }
        // Only 000 raises MISSION_END here (@3AAD). Give CITY_ARENA @473D time to dispatch 35 -> 36.
        if (school && !idle && !open.mission()) {
            for (int i=0; i<600 && open.gv("gv_num_current_story")==35; ++i) tick(XINPUT_GAMEPAD{});
        }
        if (school) std::printf("JOHNNY_STORY before=35 after=%.0f\n",static_cast<double>(open.gv("gv_num_current_story")));
        const bool credit = prefix(course+(idle ? 0u : 1u)) &&
                            (!school || open.gv("gv_num_current_story")== (idle ? 35.0f : 36.0f));
        const bool outcome = idle ? rival_won && hero==0 && !hero_won : hero_won && !rival_won;
        const auto errors = open.vm().faults().size();
        std::printf("JOHNNY_CLIP js_flyfd=%d frames=%zu sample=%zu deforms=%d\n",
                    clip_frames!=0,clip_frames,sampled,varied);
        std::printf("JOHNNY_CAMERA_PARENTS mask=%u\n",camera_parents);
        if (camera_parents != 3u) fail("Storm dialogue lost a live camera parent");
        std::printf("JOHNNY_CUT_PRESENTATION animated=%d fire=%d hero=%d aura=%d quads=%zu\n",
                    cut_pose_changed,cut_fire,hero_animated,body_fire,body_quads);
        const bool pass = !open.mission() && credit && outcome && flew && !nodes.empty() && visible && varied &&
                          metered && cuts==2 && errors==faults && cut_pose_changed && cut_fire &&
                          hero_animated && body_fire && (!check_render || body_quads != 0);
        std::printf("JOHNNY_END course=%s mode=%s ticks=%d moves=%d hero=%d rival=%d won=%d lost=%d "
                    "cuts=%d dialog=%d meter=%d flew=%d visible=%d nodes=%zu total=%.0f done=%.0f credit=%d "
                    "ended=%d faults=%zu unbound=%zu pass=%d\n",arg.c_str(),idle ? "idle" : "assisted",frame,
                    placements,hero,rival,hero_won,rival_won,cuts,dialog,metered,flew,visible,nodes.size(),
                    static_cast<double>(open.gv(st::kTotal)),static_cast<double>(open.gv(school ? st::kIntro : st::kDone[course])),
                    credit,!open.mission(),errors,open.vm().unbound_natives().size(),pass);
        std::printf("JOHNNY_HUD_TEST countdown=%u facing=%d timer=%d music_stopped=%d\n",digits,faced,timed,music_stopped);
        if (!(digits==7 && faced && timed && music_stopped)) fail("Storm race presentation did not complete");
        if (!pass) fail("Storm race did not reach its expected scripted outcome");
        roam.only_event.clear();
    }
