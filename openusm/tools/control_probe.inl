// NATIVE: diagnostics only. No references to writable gameplay state.
    // NATIVE: test controller only. The on-screen strength meter teaches
    // alternating web and swing. Use edges so the game can reject each press.
    static void test_prompt_buttons(const CampaignView& campaign,std::size_t tick,XINPUT_GAMEPAD& pad) {
        if (!campaign.interaction) return;
        const auto& session=*campaign.interaction;
        const auto& test=session.strength();
        pad={};
        if (tick%3!=0 || (test.state==3 && test.hero>=session.meter().center)) return;
        if (test.last_button==1) pad.bRightTrigger=255;
        else pad.wButtons=XINPUT_GAMEPAD_B;
    }
    // Optional S04 driver. Read the offered action and the actual map
    // volumes. Only the pilot target, left stick and buttons can change.
    enum class RhinoButton { None, Zip, Hit, Leave, Switch };
    struct RhinoPlan {
        const char* aim = nullptr;
        RhinoButton button = RhinoButton::None;
    };
    // NATIVE: state belongs to one --play-probe-honest session. The first
    // ride can be a distraction. Wait for Rhino's swing before jumping.
    struct RhinoPilot {
        std::size_t mounted=0, since=0;
        std::uint32_t action=0;
    };
    static RhinoPlan test_rhino_plan(const CityWalk& walk,const CampaignView& campaign,Vec& target,
                                      RhinoPilot& pilot,std::size_t tick) {
        namespace mw = openusm::world;
        const char* route=std::getenv("OPENUSM_TEST_RHINO");
        if (!route || !campaign.world || !campaign.rival_entity ||
            std::string_view(campaign.chapter->script)!="s04_rhino_beatdown" || campaign.interaction) return {};
        const auto& boss=walk.rival;
        const auto& world=*campaign.world;
        const auto& player=walk.hero.body.position;
        const bool lure=*route>='A' && *route<='F';
        const bool phase1=boss.brain && boss.brain->graph()==openusm::retail_hash("rhino_phase1");
        if (lure && phase1) {
            const auto now=boss.brain->graph_state();
            if (pilot.action!=now) { pilot.action=now; pilot.since=tick; }
            if (tick%240u==0)
                std::printf("CONTROLS_LURE tick=%zu state=%08X held=%zu tank=%d boss=%.2f,%.2f player=%.2f,%.2f ride=%zu\n",
                            tick,pilot.action,tick-pilot.since,boss.own_interaction ? 1 : 0,
                            static_cast<double>(boss.body.position[0]),static_cast<double>(boss.body.position[2]),
                            static_cast<double>(player[0]),static_cast<double>(player[2]),pilot.mounted);
        }
        if (campaign.ride) {
            if (lure) ++pilot.mounted;
            const auto* ridden=world.entity(campaign.ride->target);
            if (!ridden || !campaign.ride->state.attached()) return {"mount"};
            if (lure && phase1) {
                const std::size_t wait=(*route=='B' || *route=='E') ? 180u : (*route=='C' || *route=='F') ? 0u : 300u;
                if (pilot.mounted<=wait) return {"wait"};
                if (wait && pilot.mounted<wait+60u) return {"drop",RhinoButton::Leave};
            }
            return {"ride",ridden->invulnerable ? RhinoButton::Leave : RhinoButton::Hit};
        }
        const mw::WorldEntity* cement=nullptr;
        if (phase1) {
            // @309b hint 108: press circle at the crane switch.
            const auto& signals=world.raised();
            bool stuck=false;
            for (auto it=signals.rbegin();it!=signals.rend();++it) {
                if (it->first==mw::retail_signal_hash("RHINO_GETTING_UNSTUCK")) break;
                if (it->first==mw::retail_signal_hash("RHINO_GETTING_STUCK")) { stuck=true; break; }
            }
            for (const auto& pair:world.entities()) {
                const auto& zone=pair.second;
                if (zone.kind!=mw::WorldEntity::Kind::Trigger) continue;
                if (zone.name=="S04_CEMENT_00") cement=&zone;
                if (stuck && zone.name=="S04_PHASE_01") {
                    target={zone.position.x,zone.position.y,zone.position.z};
                    return {"crane",zone.hero_inside ? RhinoButton::Switch : RhinoButton::None};
                }
            }
        }
        // @2fb6 and @3a90: rhinoattach, mode 2, button 6 (zip down).
        const auto offer=campaign.interfaces.find(campaign.rival_entity);
        if (offer!=campaign.interfaces.end()) for (const auto& action:offer->second.interactions) {
            if (!action.enabled || action.rest>0 || !action.data || !action.data->has_attach ||
                action.mode!=2 || action.button!=6 || action.triggers.empty() ||
                (action.exclusive && action.exclusive!=mw::MissionWorld::kHero)) continue;
            mw::interaction::Pose pose;
            pose.position=boss.body.position;
            pose.forward={std::sin(boss.facing),0,std::cos(boss.facing)};
            pose.right={pose.forward[2],0,-pose.forward[0]};
            const auto& zone=action.triggers.front();
            target=zone.offset;
            if (zone.relative) for (std::size_t i=0;i<3;++i)
                target[i]=pose.position[i]+pose.right[i]*zone.offset[0]+pose.up[i]*zone.offset[1]+pose.forward[i]*zone.offset[2];
            if (!action.holds(pose,player)) return {"approach"};
            target=pose.position;
            return {"attach",RhinoButton::Zip};
        }
        if (!phase1 || !cement) return {};
        // @3632 and @363d: lure him over wet cement and stand inside it.
        if (boss.own_interaction) { target=boss.body.position; return {"tank"}; }
        const auto& from=boss.body.position;
        if (lure) {
            // INFERENCE: controller waypoints from the assisted S04 trace.
            // Stay ahead of each charge, then draw the attack inside the
            // trigger. The engine tests the actual positions on both sides.
            const Vec bait{-1239.0f,from[1],-639.0f};
            const float left=std::max(0.01f,traffic_distance(from,bait));
            const bool punch=pilot.action==openusm::retail_hash("punch_spidey");
            const float reach=*route>='D' ? 9.0f : 8.0f;
            const float lead=punch && tick-pilot.since>312u ? 4.5f : left<11.0f ? left : reach;
            target={from[0]+(bait[0]-from[0])*lead/left,from[1],from[2]+(bait[2]-from[2])*lead/left};
            if (from[0]>-1246.5f && from[2]>-645.0f)
                target={std::clamp(from[0]+3.0f,-1242.0f,-1233.0f),from[1],std::clamp(from[2]+1.5f,-641.5f,-634.0f)};
            return {"cement"};
        }
        const Vec wet{cement->position.x,from[1],cement->position.z};
        const float share=8.0f/std::max(8.0f,traffic_distance(from,wet));
        target={from[0]+share*(wet[0]-from[0]),wet[1],from[2]+share*(wet[2]-from[2])};
        return {"cement"};
    }
    static void test_rhino_buttons(RhinoPlan plan,std::size_t tick,float gap,XINPUT_GAMEPAD& pad) {
        if (!plan.aim) return;
        if (tick%120==0) std::printf("CONTROLS_RHINO tick=%zu aim=%s gap=%.2f\n",tick,plan.aim,static_cast<double>(gap));
        pad.wButtons &= static_cast<WORD>(~(XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_B));
        if (plan.button==RhinoButton::None && gap>0.6f) return;
        if (plan.button!=RhinoButton::Zip) pad.sThumbLX=pad.sThumbLY=0;
        pad.wButtons=0;
        pad.bLeftTrigger=pad.bRightTrigger=0;
        if (tick%16u>2u) return;
        if (plan.button==RhinoButton::Zip) { pad.wButtons=XINPUT_GAMEPAD_B; pad.bRightTrigger=255; }
        if (plan.button==RhinoButton::Hit) pad.wButtons=XINPUT_GAMEPAD_X;
        if (plan.button==RhinoButton::Leave) pad.wButtons=XINPUT_GAMEPAD_A;
        if (plan.button==RhinoButton::Switch) pad.bLeftTrigger=255;
    }
    // NATIVE: feeding is a hold, with a fresh press after interruption.
    static void test_feeding_buttons(const CampaignView& campaign,std::size_t tick,XINPUT_GAMEPAD& pad) {
        const auto* target=campaign.world->entity(campaign.rival_entity);
        if (!target || target->team!=static_cast<int>(openusm::world::ai_team::Team::Civilian)) return;
        pad.wButtons=tick%240u>10u ? XINPUT_GAMEPAD_B : 0;
    }
    struct ControlAudit {
        RhinoPilot rhino;
        bool failure_open=false, stopped=false;
        std::size_t questions=0, resets=0, quits=0, aim_tick=0;
        const char* aim="initial";
        std::size_t moves=0, buttons=0, camera=0, scenes=0, swings=0, blocked=0;
        double previous=std::numeric_limits<double>::lowest();
        void record(const XINPUT_GAMEPAD& pad,bool cut,bool attached,bool input_blocked) {
            moves+=pad.sThumbLX || pad.sThumbLY;
            camera+=pad.sThumbRX || pad.sThumbRY;
            buttons+=pad.wButtons || pad.bLeftTrigger || pad.bRightTrigger;
            scenes+=cut;
            swings+=attached;
            blocked+=input_blocked;
        }
        void checkpoint(double cp,std::size_t tick,const Vec& position) {
            if (cp==previous) return;
            previous=cp;
            std::printf("CONTROLS_CP cp=%.3f tick=%zu at=%.2f,%.2f,%.2f\n",cp,tick,
                static_cast<double>(position[0]),static_cast<double>(position[1]),static_cast<double>(position[2]));
        }
    };
    // The script can ask for a retry and unload itself without ever
    // setting progress.failed. Observe it before the next update consumes
    // the reset. The authoritative unload record is CAMPAIGN_SCRIPT_UNLOAD.
    bool test_control_defeat(ControlAudit& audit,std::size_t tick,const Vec& objective) {
        const auto& walk=*city;
        const auto& campaign=*walk.campaign;
        const auto& dialog=campaign.mission_state->dialog;
        const bool question=dialog && !dialog->answer && dialog->yes_no &&
            dialog->flavor==openusm::world::mission_text::kFailureDialogFlavor &&
            dialog->title==campaign.failure_title;
        const bool first=question && !audit.failure_open;
        audit.failure_open=question;
        if (!first && !walk.reset_requested && !walk.quit_requested && !campaign.progress.failed) return false;
        audit.questions+=first;
        audit.resets+=walk.reset_requested;
        audit.quits+=walk.quit_requested;
        audit.stopped=campaign.progress.failed || !options.honest_controls_retry;
        const auto& p=walk.hero.body.position;
        const auto& goal=campaign.target;
        const auto at=[](const Vec& v,std::size_t i){return static_cast<double>(v[i]);};
        std::printf("CONTROLS_DEFEAT script=%s tick=%zu cp=%.3f question=%d reset_pending=%d quit_pending=%d progress_failed=%d stop=%d "
            "at=%.2f,%.2f,%.2f aim=%s aim_tick=%zu target=%.2f,%.2f,%.2f goal=%.2f,%.2f,%.2f gap=%.2f delta_y=%.2f hp=%d rival=%d\n",
            campaign.chapter->script,tick,static_cast<double>(story_checkpoint().value_or(-1)),
            static_cast<int>(first),static_cast<int>(walk.reset_requested),static_cast<int>(walk.quit_requested),
            static_cast<int>(campaign.progress.failed),static_cast<int>(audit.stopped),at(p,0),at(p,1),at(p,2),
            audit.aim,audit.aim_tick,at(objective,0),at(objective,1),at(objective,2),at(goal,0),at(goal,1),at(goal,2),
            static_cast<double>(traffic_distance(p,objective)),static_cast<double>(objective[1]-p[1]),walk.hero.health,walk.rival.health);
        std::fflush(stdout);
        return audit.stopped;
    }
    void test_control_report(const ControlAudit& audit,const std::wstring& file,std::size_t ticks,const Vec& objective) {
        const auto& walk=*city;
        const auto& campaign=*walk.campaign;
        const auto& state=*campaign.mission_state;
        const auto where=[](const Vec& v,std::size_t n){return static_cast<double>(v[n]);};
        const auto& p=walk.hero.body.position;
        const auto* kind=mission_movie?"movie":walk.igc?"cut":state.dialog?"dialog":campaign.script_beacon?"beacon":
            (campaign.rival_entity && walk.rival.health>0)?"rival":"target";
        std::printf("CONTROLS_RESULT script=%s complete=%d failed=%d cp=%.3f ticks=%zu moves=%zu buttons=%zu camera=%zu scenes=%zu swings=%zu frozen=%zu "
            "want=%s at=%.2f,%.2f,%.2f target=%.2f,%.2f,%.2f gap=%.2f delta_y=%.2f hp=%d rival=%d hints=%zu hint=%d cuts=%zu movies=%zu\n",
            campaign.chapter->script,static_cast<int>(campaign.progress.complete),static_cast<int>(campaign.progress.failed || audit.stopped),
            static_cast<double>(story_checkpoint().value_or(-1)),ticks,audit.moves,audit.buttons,audit.camera,audit.scenes,audit.swings,audit.blocked,
            kind,where(p,0),where(p,1),where(p,2),where(objective,0),where(objective,1),where(objective,2),
            static_cast<double>(traffic_distance(p,objective)),static_cast<double>(objective[1]-p[1]),walk.hero.health,walk.rival.health,g_logged_hints.size(),
            g_logged_hints.empty()?-1:g_logged_hints.back().second,state.cuts_started,state.movies_started);
        std::printf("CONTROLS_RETRIES opt_in=%d questions=%zu reset_pending=%zu quit_pending=%zu progress_failed=%d stopped=%d\n",
            static_cast<int>(options.honest_controls_retry),audit.questions,audit.resets,audit.quits,
            static_cast<int>(campaign.progress.failed),static_cast<int>(audit.stopped));
        std::fflush(stdout);
        bench_probe_start=std::chrono::steady_clock::now();
        const bool shown=render(file);
        bench_probe_start.reset();
        if (!shown) fail("Control probe did not present its last frame");
    }

    // NATIVE: keep the first defeat and its photograph as the result of
    // the pilot. In the optional follow-up, wait for the same retry dialog
    // a player would see. Never reload the scene, heal the hero, reposition
    // anybody, or skip a cut. Idle after choosing the highlighted link.
    void test_observe_retry(std::size_t end_tick) {
        const auto* flag=std::getenv("OPENUSM_TEST_RETRY");
        if (!flag || flag[0]!='1' || !options.hidden || !city || !city->campaign ||
            !city->campaign->progress.failed || city->hero.health>0) return;
        // update_city starts the death sequence one update after
        // the fatal hit. The ordinary story dialog follows wall time.
        using Death=openusm::world::vitals::HeroDeath;
        const std::weak_ptr<ViewerMissionState> prior=city->campaign->mission_state;
        std::size_t ready=0;
        bool accepted=false,changed=false;
        retry_snapshot(*city,end_tick,"lost");
        for (std::size_t elapsed=1; elapsed<=120u*90u; ++elapsed) {
            if (!city || !city->campaign) break;
            if (!accepted && city->death && city->death->phase()==Death::Phase::Dialog) {
                accepted=campaign_key(VK_RETURN);
                std::printf("RETRY_NATURAL choice=%d step=%zu\n",accepted,end_tick+elapsed);
            }
            if (mission_movie || (city->campaign->progress.failed && !options.city_test &&
                !options.benchmark && options.chapter_film.empty())) Sleep(8);
            XINPUT_GAMEPAD idle{};
            update_city(&idle);
            if (!city || !city->campaign) break;
            const auto& walk=*city;
            const auto& current=walk.campaign->mission_state;
            if (current && prior.lock()!=current) changed=true;
            if (!accepted || !changed || !current || walk.campaign->progress.failed ||
                walk.igc || mission_movie || walk.death || walk.hero.health<=0 ||
                current->hero_frozen || !current->controls_enabled || current->dialog ||
                current->cut_playing || current->pending_cut || current->pending_movie ||
                mission_screen_covered() || current->screen.opacity()!=0) continue;
            if (++ready==180u) retry_snapshot(walk,end_tick+elapsed,"returned");
            if (ready==960u) {
                retry_snapshot(walk,end_tick+elapsed,"stable");
                break;
            }
        }
        std::printf("RETRY_NATURAL accepted=%d changed=%d playable=%zu\n",accepted,changed,ready);
        std::fflush(stdout);
    }

