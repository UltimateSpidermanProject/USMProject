#include "rhino_probe.inl"  // optional, probe only
    // NATIVE: optional input policy for the hidden control audit. The policy
    // reads synchronised actors and script prompts. It can only output a goal
    // for the stick and buttons, never mutate an actor or VM state.
#include "merc_probe.inl"  // optional, probe only
#include "escape_probe.inl"  // optional V09 controller
    struct VenomPadPilot {
        EscapePadAudit escape_pad;
        MercPadAudit mercs;
#include "electro_probe.inl"  // optional V07 test driver
        enum class Mode { Off, Follow, Fight, Feed, Search, Door, Lift, Beacon, Hydrant };
        Mode mode=Mode::Off;
        int style=0;
        char trial=0;
        RhinoPadAudit rhino;  // optional late trial
        bool final_room=false;
        bool clear_lab_guards=false;
        bool clear_bar_thugs=false;
        bool evade_lab_zip=false, zip_approaching=false;
        // NATIVE: the lettered policies share the same opening. Only the
        // choice of pad input changes, never a script condition or timer.
        void configure(const char* value) {
            if (!value || !*value || value[1]) return;
            if (*value>='1' && *value<='9') style=*value-'0';
            if (*value=='I') { style=7; clear_lab_guards=true; }
            if (*value=='J') { style=7; clear_bar_thugs=true; }
            if (*value=='K') { style=7; evade_lab_zip=true; rhino.requested='A'; }
            if (*value>='A' && *value<='H') {
                trial=*value;
                rhino.requested=trial;  // retain the letter while it is deferred
                style=7;
            }
        }
        std::size_t since=0,first_door=0;
        std::uint32_t door_id=0;
        openusm::world::combat::EnemyId enemy_id=0;
        Vec origin{};
        bool holds=false, lab_floor=false, holding_feed=false;
        std::size_t approach_since=0;
        // NATIVE: these fields only remember the test player's route. A
        // script position is a destination, never an instruction to move.
        std::size_t flank_begin=0,hydrant_begin=0;
        Vec flank{},flank_past{};
        std::uint32_t hydrant=0;
        float lightning_gap=0;
        bool corner=false,escape_run=false;
        int rhythm() const {
            if (escape_pad.beat && escape_pad.choice==EscapePadAudit::Policy::Reach) return 6;
            if (style<7) return style;
            if (final_room && (trial=='B' || trial=='E' || trial=='G')) return 6;
            if (final_room && (trial=='C' || trial=='H')) return 3;
            return style==7 ? 5 : style==8 ? 4 : 6;
        }
        void turn_stick(XINPUT_GAMEPAD& input,const Vec& feet,const Vec& dest,float heading,float stop) const {
            const float dx=dest[0]-feet[0],dz=dest[2]-feet[2],gap=std::hypot(dx,dz);
            const auto axis=[](float v){return static_cast<SHORT>(32767.0f*std::clamp(v,-1.0f,1.0f));};
            if (gap>stop) {
                input.sThumbLX=axis((-dx*std::cos(heading)+dz*std::sin(heading))/gap);
                input.sThumbLY=axis((-dx*std::sin(heading)-dz*std::cos(heading))/gap);
            } else input.sThumbLX=input.sThumbLY=0;
        }
        // NATIVE: commit to going around one end of the obstruction. The
        // normal approach can flicker from side to side at a parked truck.
        bool detour(XINPUT_GAMEPAD& input,const Vec& feet,const Vec& dest,float heading,
                    std::size_t tick,bool sight) {
            corner=false;
            if (holding_feed || (!flank_begin && sight) || (mode!=Mode::Feed && mode!=Mode::Fight)) {
                flank_begin=0;
                return false;
            }
            const float x=dest[0]-feet[0],z=dest[2]-feet[2],d=std::hypot(x,z);
            if (!flank_begin) {
                if (d>=4.95f || d<0.4f || std::abs(dest[1]-feet[1])>2.1f) return false;
                const float len=(style==8 ? 7.0f : 5.5f)*(((tick/360u+static_cast<std::size_t>(style))%2u) ? 1.0f : -1.0f);
                flank={feet[0]+len*z/d,feet[1],feet[2]-len*x/d};
                flank_past={flank[0]+(d+1.5f)*x/d,feet[1],flank[2]+(d+1.5f)*z/d};
                flank_begin=tick;
            }
            const auto age=tick-flank_begin;
            if (age>266u || (sight && age>45u) || d>12.0f) {
                flank_begin=0;
                return false;
            }
            input={};
            const bool past=age>=125u || traffic_distance(feet,flank)<0.6f;
            turn_stick(input,feet,past ? flank_past : flank,heading,0.3f);
            if (style==9 && age<22u) input.wButtons=XINPUT_GAMEPAD_A;
            corner=true;
            return true;
        }
        // NATIVE: apply a stick vector in the current view. In the lab do
        // not chase an enemy onto the ceiling and get stranded above him.
        void approach(XINPUT_GAMEPAD& input,const Vec& feet,const Vec& dest,float heading,
                      std::size_t tick,bool sight) {
            corner=false;
            // only the pad is affected. Keep the normal sight and
            // attack checks. The three optional trials share the same grab.
            if (electro.steering) { // V07 test driver only
                electro_drive(input,feet,heading,tick);
                corner=true; // preserve pad input in press()
                return;
            }
            if (zip_approaching && !holding_feed && mode==Mode::Fight) {
                const float dx=dest[0]-feet[0], dz=dest[2]-feet[2];
                input.wButtons=XINPUT_GAMEPAD_A;
                input.bLeftTrigger=input.bRightTrigger=0;
                turn_stick(input,feet,Vec{feet[0]+dz,feet[1],feet[2]-dx},heading,0.1f);
                corner=true;
                return;
            }
            tick=escape_pad.clock_for(tick);
            if (escape_pad.vaulting() && !holding_feed && (mode==Mode::Fight || mode==Mode::Feed)) {
                // A and the ordinary stick, no trajectory override.
                input={};
                turn_stick(input,feet,dest,heading,0.3f);
                input.wButtons=XINPUT_GAMEPAD_A;
                corner=true; // do not replace the jump with a strike
                flank_begin=0;
                return;
            }
            if (escape_pad.alternate() && (mode==Mode::Fight || mode==Mode::Feed)) {
                input={};
                if (holding_feed) { input.wButtons=XINPUT_GAMEPAD_B; return; }
                if (detour(input,feet,dest,heading,tick,sight)) return;
                const auto course=escape_pad.route(feet,dest);
                turn_stick(input,feet,course,heading,mode==Mode::Feed ? 0.35f : 0.85f);
                return;
            }
            if ((trial || mercs.close_feed() || escape_pad.second()) && mode==Mode::Feed && !holding_feed &&
                traffic_distance(feet,dest)<5.0f && std::abs(feet[1]-dest[1])<2.8f && sight) {
                input={};
                turn_stick(input,feet,dest,heading,0.35f);
                return;
            }
            if (style>=7 && mode==Mode::Hydrant) {
                input={};
                turn_stick(input,feet,dest,heading,1.12f);
                return;
            }
            if (style>=7 && detour(input,feet,dest,heading,tick,sight)) return;
            if (style<3 || (mode!=Mode::Fight && mode!=Mode::Feed)) return;
            const float dx=dest[0]-feet[0],dz=dest[2]-feet[2],gap=std::hypot(dx,dz);
            if (holding_feed) {
                input={};
                input.wButtons=XINPUT_GAMEPAD_B;
                return;
            }
            if (!lab_floor && (gap>=13.0f || std::abs(dest[1]-feet[1])>2.8f)) return;
            const auto axis=[](float x) { return static_cast<SHORT>(32767.0f*std::clamp(x,-1.0f,1.0f)); };
            if (gap>0.9f) {
                input.sThumbLX=axis((-dx*std::cos(heading)+dz*std::sin(heading))/gap);
                input.sThumbLY=axis((-dx*std::sin(heading)-dz*std::cos(heading))/gap);
            } else input.sThumbLX=input.sThumbLY=0;
            if (lab_floor || gap<5.0f) {
                input.bLeftTrigger=input.bRightTrigger=0;
                input.wButtons=static_cast<WORD>(input.wButtons&~XINPUT_GAMEPAD_A);
            }
            // Sidestep after a failed approach. The pilot has no collision
            // overrides. It can get caught on a barrier like a real player.
            if (gap>3.4f && tick>=approach_since && (tick-approach_since)%480u>394u) {
                input.sThumbLX=(tick/480u)%2u?32767:-32767;
                if (!lab_floor && tick%90u<10u) input.wButtons=XINPUT_GAMEPAD_A;
            }
        }
        const char* name() const {
            switch (mode) {
            case Mode::Hydrant: return "hydrant";
            case Mode::Follow: return "follow";
            case Mode::Fight: return "fight";
            case Mode::Feed: return "feed";
            case Mode::Search: return "search";
            case Mode::Door: return "door";
            case Mode::Lift: return "lift";
            case Mode::Beacon: return "beacon";
            default: return "base";
            }
        }
        // V01 watch_for_hero @2E4C. The neighbourhood trigger can be
        // offset from the marker by 13 m. Search outward by walking.
        void search(const Vec& feet,Vec& dest,std::size_t tick) {
            if (mode!=Mode::Search || traffic_distance(origin,dest)>0.8f) {
                since=tick;
                origin=dest;
            }
            mode=Mode::Search;
            if (traffic_distance(feet,dest)>20.0f) { since=tick; return; }
            const auto elapsed=tick-since;
            if (elapsed<=180u) return;
            constexpr Vec points[]={{0,0,13},{0,0,-13},{13,0,0},{-13,0,0}};
            const auto index=(elapsed-180u)/360u;
            if (index<4u) {
                dest[0]+=points[index][0];
                dest[2]+=points[index][2];
            } else {
                const float angle=static_cast<float>(elapsed-180u)/150.0f;
                dest[0]+=14.0f*std::cos(angle);
                dest[2]+=14.0f*std::sin(angle);
            }
        }
        void press(XINPUT_GAMEPAD& input,std::size_t tick,float gap,float height,bool line,bool on_ground) const {
            if (holding_feed || corner) return;
            tick=escape_pad.clock_for(tick); // V09 pad-only phase
            const int pace=rhythm();
            const auto period=pace==6 ? 9u : pace==5 ? 13u : pace==4 ? 11u : pace==3 ? 15u : pace==2 ? 17u : 22u;
            switch(mode) {
            case Mode::Hydrant:
                if (gap<2.5f && (lightning_gap<=(style==7 ? 8.0f : 10.0f) || style==9 ||
                                  (trial && lightning_gap<(trial=='A' || trial=='B' ? 9.0f : 12.0f))) && tick%period==0u)
                    input.wButtons=style==8 || trial=='B' || trial=='D' ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                return;
            case Mode::Door:
                if (holds) {
                    input={};
                    if (tick-first_door>(style>=7 ? 90u : 1800u) && tick%28u<3u) {
                        input.wButtons=XINPUT_GAMEPAD_B;
                        input.bRightTrigger=255;
                    }
                }
                return;
            case Mode::Lift:
                if (on_ground && gap<2.6f && tick%30u<3u) input.wButtons=XINPUT_GAMEPAD_RIGHT_SHOULDER;
                return;
            case Mode::Feed:
                if (gap<3.6f && std::abs(height)<2.6f) {
                    if (mercs.close_feed() && !line) return; // no blind grab
                    const auto retry=escape_pad.alternate() || escape_pad.second() || mercs.close_feed() ? 48u :
                        trial ? (trial=='C' || trial=='D' ? 48u : 93u) : 240u;
                    input.wButtons=tick%retry>(trial || mercs.close_feed() ? 3u : 8u) ? XINPUT_GAMEPAD_B : 0;
                    input.bRightTrigger=input.bLeftTrigger=0;
                }
                return;
            case Mode::Fight:
                if (std::abs(height)>3.5f || gap>7.0f) return;
                // Sidestep along a blocked view instead of attacking the wall.
                if (gap<3.0f && !line) {
                    input.sThumbLX=(tick/135u)%2u ? 32767 : -32767;
                    input.sThumbLY=0;
                    if (tick%90u<16u) input.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (!line || gap>4.8f) return;
                input.bLeftTrigger=input.bRightTrigger=0;
                if (gap<1.2f) input.sThumbLX=input.sThumbLY=0;
                if (pace>=5) {
                    // NATIVE: alternate short and long strikes. Avoid holding an
                    // attack from the prior frame through the next button edge.
                    input.wButtons=0;
                    if (tick%period==0u) {
                        const bool reach=gap>2.2f || (pace==5 ? (tick/period)%4u==3u : (tick/period)%4u!=3u);
                        input.wButtons=reach ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                    }
                    return;
                }
                if (tick%period==0u)
                    input.wButtons=gap>1.8f || pace==4 || (tick/period)%3u==0u ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                return;
            case Mode::Beacon:
            case Mode::Search:
            case Mode::Follow:
            case Mode::Off: return;
            }
        }
    };
    void test_venom_goal(VenomPadPilot& pilot,const CityWalk& walk,const CampaignView& story,
                          Vec& dest,bool& hostile,std::size_t tick) {
        if (!pilot.style || !walk.venom || !story.world) return;
        using Mode=VenomPadPilot::Mode;
        namespace ow=openusm::world;
        const std::string_view chapter=story.chapter->script;
        // inspect the real path. The pursuit objective stays unchanged.
        pilot.electro.steering=false;
        if (chapter=="v07_electro_chase") {
            pilot.electro.observe(walk,story,tick);
            return;
        }
        const bool feeding=chapter=="v01_feeding_time",escape=chapter=="v09_great_escape";
        const bool lab=chapter=="v12_venvscar";
        const bool bar=chapter=="v02_wolverine" && pilot.clear_bar_thugs;
        // never change a mission clock. Only phase the controller.
        if (escape && pilot.escape_pad.choice!=EscapePadAudit::Policy::Off &&
            pilot.escape_pad.advance(story_checkpoint().value_or(-1),walk,tick)) {
            pilot.flank_begin=0;
            pilot.approach_since=pilot.escape_pad.beat;
        }
        const auto pad_tick=pilot.escape_pad.clock_for(tick);
        if (!feeding && !escape && !lab && !bar && chapter!="v03_throw_down" && chapter!="v08_electro_finale" &&
            !(pilot.style>=2 && chapter=="v10_beetle_battle")) return;
        pilot.lab_floor=lab && pilot.style>=3;
        pilot.holding_feed=pilot.style>=3 && walk.rival_interaction==CityRivalInteraction::Feeding;
        const auto& feet=walk.hero.body.position;
        const auto& brain=walk.rival.brain;
        // First V12 zip kick observed in both reference and current traces.
        // React during its windup with an ordinary jump and lateral stick.
        pilot.zip_approaching=pilot.evade_lab_zip && lab && brain && brain->attack_anim()==0xDBFC63BCu &&
            brain->attack_time()<0.32f && traffic_distance(feet,walk.rival.body.position)<9.5f;
        // This optional trace identifies the guard group beyond the
        // last prompt. It reads the same mission state as the HUD.
        pilot.final_room=lab && pilot.door_id==0x64271137u;
        // read-only observation. With the late option, keep the same
        // opening as 7 until the real interaction callback has run.
        if (lab && pilot.rhino.choice!=RhinoPadAudit::Policy::Off) {
            const auto observed=RhinoPadAudit::read(story);
            if (pilot.rhino.choice==RhinoPadAudit::Policy::Late)
                pilot.trial=observed.through==1 ? pilot.rhino.requested : char{};
            const auto main_handle=observed.actor ? observed.actor : story.world->boss_health_entity();
            pilot.rhino.report(tick,walk,observed,main_handle,main_handle ? fighter_of(main_handle) : nullptr,
                               pilot.door_id,pilot.trial);
        }
        const auto old=pilot.mode;
        const auto old_enemy=pilot.enemy_id;
        // leave the existing input policies unchanged without the explicit option.
        const bool merc_probe=pilot.mercs.choice!=MercPadAudit::Policy::Off &&
            (escape || chapter=="v03_throw_down") &&
            pilot.mercs.observe(story,escape,story_checkpoint().value_or(-1),tick);
        const auto goal=[&] {
            if (story.interaction || walk.hero_lift.running()) { pilot.mode=Mode::Follow; return; }
            // NATIVE: V08's second phase. The mission listens for broken
            // hydrants. Walk to one still present in the real district,
            // then strike with normal pad input as the shield approaches.
            if (pilot.style>=7 && chapter=="v08_electro_finale" && story.rival_entity &&
                walk.rival.actor_hostile && walk.rival.unhurt && walk.rival.brain &&
                walk.rival.brain->graph()==openusm::retail_hash("electro_unsuited")) {
                const auto& enemy=walk.rival.body.position;
                float cost=1e9f;
                std::uint32_t pick=0;
                const bool expired=pilot.hydrant && tick-pilot.hydrant_begin>1250u;
                std::size_t available=0;
                for (const auto& item : story.world->entities()) {
                    const auto& e=item.second;
                    if (!e.visible || e.name.rfind("KG_HYDRANTA_N",0)!=0) continue;
                    const Vec p={e.position.x,e.position.y,e.position.z};
                    if (traffic_distance(feet,p)>57.0f) continue;
                    bool intact=false;
                    for (const auto& sector : walk.sectors) {
                        for (const auto& obj : sector.second.breakables) {
                            if (obj.name!=e.name_hash) continue;
                            intact=!obj.broken;
                            break;
                        }
                        if (intact) break;
                    }
                    if (!intact) continue;
                    ++available;
                    const float d=std::hypot(p[0]-enemy[0],p[2]-enemy[2]);
                    const float rating=d+traffic_distance(feet,p)*(pilot.style==9 ? 1.2f : 0.42f)+
                        (pilot.hydrant==e.name_hash ? (expired ? 80.0f : -13.0f) : 0.0f);
                    if (rating>=cost) continue;
                    cost=rating;
                    pick=e.name_hash;
                    pilot.lightning_gap=d;
                    dest=p;
                }
                if (tick%240u==0u || pilot.hydrant!=pick)
                    std::printf("CONTROLS_HYDRANT tick=%zu available=%zu target=%08X gap=%.2f boss=%d at=%.1f,%.1f,%.1f\n",
                        tick,available,static_cast<unsigned>(pick),static_cast<double>(pilot.lightning_gap),walk.rival.health,
                        static_cast<double>(enemy[0]),static_cast<double>(enemy[1]),static_cast<double>(enemy[2]));
                if (pilot.hydrant!=pick || expired) pilot.hydrant_begin=tick;
                pilot.hydrant=pick;
                // V08: avoid waiting at a hydrant when he has broken off
                // to attack the ally. Return towards the fighter, then turn
                // back to the hydrant when he is close again.
                if (pilot.trial && pick && (walk.rival.brain->electro().at_ally ||
                    pilot.lightning_gap>(pilot.trial=='C' || pilot.trial=='D' ? 19.0f : 15.0f))) {
                    dest=enemy;
                    dest[1]=feet[1];
                    pilot.mode=Mode::Beacon;
                    hostile=false;
                    return;
                }
                if (pick) {
                    pilot.mode=Mode::Hydrant;
                    hostile=false;
                    return;
                }
            }
            if (escape && pilot.style>=7) {
                const auto point=story.script_beacon ? story.script_beacon : story.script_target;
                const bool run=point && story_checkpoint().value_or(0)>=2 &&
                    (pilot.style!=8 || walk.hero.health>60 || pad_tick%960u<720u);
                if (pilot.escape_run!=run || tick%600u==0u)
                    std::printf("CONTROLS_ESCAPE tick=%zu run=%d beacon=%d poi=%d dest=%.2f,%.2f,%.2f hp=%d\n",
                        tick,run,story.script_beacon.has_value(),story.script_target.has_value(),
                        point ? static_cast<double>((*point)[0]) : 0.0,point ? static_cast<double>((*point)[1]) : 0.0,
                        point ? static_cast<double>((*point)[2]) : 0.0,walk.hero.health);
                pilot.escape_run=run;
                if (run) {
                    dest=*point;
                    hostile=false;
                    pilot.mode=Mode::Beacon;
                    return;
                }
            }
            if (lab) {
                // The original script enables an interaction at the next door
                // during the boss's recovery. Approach it and wait for the prompt.
                for (const auto& [handle,ifc] : story.interfaces) {
                    const auto* e=story.world->entity(handle);
                    if (!e || fighter_of(handle)) continue;
                    ow::interaction::Pose pose;
                    pose.position={e->position.x,e->position.y,e->position.z};
                    pose.forward={e->facing.x,e->facing.y,e->facing.z};
                    pose.right={pose.forward[2],0,-pose.forward[0]};
                    for (const auto& offer : ifc.interactions) {
                        if (!offer.enabled || offer.button==4 || offer.rest>0 || !offer.data || offer.triggers.empty() ||
                            (offer.exclusive && offer.exclusive!=ow::MissionWorld::kHero)) continue;
                        const auto& zone=offer.triggers.front();
                        dest=zone.offset;
                        if (zone.relative) for (std::size_t k=0;k<3;++k)
                            dest[k]=pose.position[k]+zone.offset[0]*pose.right[k]+zone.offset[1]*pose.up[k]+zone.offset[2]*pose.forward[k];
                        if (pilot.door_id!=offer.name_hash) { pilot.door_id=offer.name_hash; pilot.first_door=tick; }
                        pilot.holds=offer.holds(pose,feet);
                        pilot.mode=Mode::Door;
                        hostile=false;
                        return;
                    }
                }
            }
            if (feeding) for (const auto& item : story.world->entities()) {
                const auto& e=item.second;
                if (!e.throwable || !e.visible) continue;
                dest={e.position.x,e.position.y,e.position.z};
                pilot.mode=Mode::Lift;
                hostile=false;
                return;
            }
            const auto* boss=fighter_of(story.world->boss_health_entity());
            const CityFighter* next=nullptr;
            bool food=false;
            float best=std::numeric_limits<float>::max();
            // opt-in V03 controller test. No actor, timer or counter writes.
            const bool last_wave=merc_probe && !escape && pilot.mercs.stage==7 && pilot.mercs.grenade_trial();
            const bool clear_guards=(lab && pilot.clear_lab_guards && pilot.door_id) || bar;
            const auto consider=[&](const CityFighter& f) {
                if (f.health<=0 || f.in_limbo) return;
                const auto* ent=script_entity_of(f);
                if (merc_probe && pilot.mercs.aboard(story,walk,f,escape,tick)) return;
                const bool fed=feeding && story.script_target && ent && ent->team==static_cast<int>(ow::ai_team::Team::Civilian) &&
                    traffic_distance(f.body.position,*story.script_target)<4.0f;
                // NATIVE: the pilot can try feeding in the corridor. The
                // game decides whether it can grab the chosen actor.
                const bool guard=pilot.trial && (pilot.final_room || pilot.trial=='D' || pilot.trial=='E' || pilot.trial=='H');
                const int refuel_at=pilot.trial ? (pilot.trial=='A' || pilot.trial=='B' || pilot.trial=='C' ? 105 :
                    pilot.trial=='H' ? 175 : 135) : (pilot.style==7 ? 105 : 145);
                const bool refuel=lab && pilot.style>=7 && pilot.door_id && ent && !ent->invulnerable &&
                    f.max_health<=(guard ? 100 : 80) && boss!=&f && walk.hero.health<refuel_at &&
                    (!f.victim.source || !f.victim.source->feed_reject) &&
                    std::abs(f.body.position[1]-feet[1])<2.5f && traffic_distance(feet,f.body.position)<(guard ? 24.0f : 16.0f) &&
                    (!clear_guards || !f.actor_hostile) &&
                    (tick%1200u<850u || (pilot.trial && (guard || pilot.trial=='F')));
                if (!fed && !refuel && !f.actor_hostile) return;
                const float gap=traffic_distance(feet,f.body.position);
                float cost=gap+0.45f*std::abs(feet[1]-f.body.position[1]);
                // Controller-only tactic. Clear nearby guards while Carnage
                // is still present so the gunfire cannot interrupt feeding.
                const bool nearby_guard=clear_guards && f.actor_hostile && boss!=&f && ent &&
                    !ent->invulnerable && f.max_health>=75 && f.max_health<=100 && gap<22.0f &&
                    city_line_clear(city_chest(feet),city_chest(f.body.position));
                if (fed) cost=-5;
                else if (nearby_guard) cost=gap-38.0f;
                else if (refuel) cost=cost*0.1f-6.0f;
                else if (boss==&f) cost=-3;
                else if (pilot.enemy_id==f.enemy_id) cost-=1.5f;
                const bool can_grab=pilot.style>=3 && ent && f.actor_hostile && f.max_health<=45 &&
                    (escape || chapter=="v03_throw_down") && !ent->invulnerable &&
                    (!f.victim.source || !f.victim.source->feed_reject);
                const bool hungry=walk.hero.health<(pilot.trial || pilot.rhythm()==4 ||
                    (last_wave && pilot.mercs.early_feed()) ? 165 : 115);
                // danger at close range is worth crossing a short
                // distance. Keep the normal stick, button and sight checks.
                if (last_wave && MercPadAudit::nearby_grenadier(ent,feet,f.body.position)) cost-=13.0f;
                // optional V03 controller. Take an immediate, visible
                // grab before leaving for a more distant grenadier.
                const bool in_reach=last_wave && pilot.mercs.close_feed() && can_grab && hungry &&
                    traffic_distance(feet,f.body.position)<3.6f && std::abs(f.body.position[1]-feet[1])<2.6f &&
                    city_line_clear(city_chest(feet),city_chest(f.body.position));
                if (in_reach) cost-=16.0f;
                // V09 CP2 Focus. Prefer a visible opponent near
                // street level. A blocked one remains available as fallback.
                if (escape && pilot.escape_pad.second() && pilot.escape_pad.choice==EscapePadAudit::Policy::Focus) {
                    const auto& point=f.body.position;
                    if (std::abs(feet[1]-point[1])>2.8f || !city_line_clear(city_chest(feet),city_chest(point)))
                        cost+=15.0f;
                    else if (can_grab && traffic_distance(feet,point)<3.6f) cost-=5.0f;
                }
                const bool prefer_feed=in_reach || (escape && can_grab &&
                    ((pilot.trial && hungry) || (pilot.escape_pad.alternate() && walk.hero.health<165)));
                if (prefer_feed && cost>0 && pilot.enemy_id==f.enemy_id) cost-=5;
                if (pilot.trial && (escape || lab) && tick%960u==0 && (can_grab || refuel || (lab && guard)))
                    std::printf("CONTROLS_FOOD tick=%zu enemy=%u hp=%d max=%d meters=%.1f allowed=%d\n",
                                tick,static_cast<unsigned>(f.enemy_id),f.health,f.max_health,
                                static_cast<double>(traffic_distance(feet,f.body.position)),refuel || can_grab);
                if (cost<best) { best=cost; next=&f; food=fed || refuel ||
                    (can_grab && (hungry || prefer_feed) &&
                     (pad_tick%900u<660u || (prefer_feed && (pilot.trial!='B' || pad_tick%300u<200u)))); }
            };
            if (story.rival_entity) consider(walk.rival);
            for (const auto& f : walk.extra_fighters) if (f.shown) consider(f);
            // test pilot only. Prefer the active V03 marker when
            // the next street fight is still far away. Use the same near
            // distances as the existing escape and street route policies.
            if (merc_probe && pilot.mercs.route() && !escape && story.script_target &&
                (!next || (best>18.0f && traffic_distance(feet,*story.script_target)>20.0f))) {
                pilot.mode=Mode::Beacon;
                dest=*story.script_target;
                hostile=false;
                return;
            }
            if (merc_probe && pilot.mercs.route() && pilot.mercs.passenger && !next &&
                !story.script_target && !story.script_beacon) {
                // No mark and no fighter on foot yet. The default rival
                // could still be the gunner sitting in the pursuit vehicle.
                pilot.mode=Mode::Follow;
                dest=feet;
                hostile=false;
                return;
            }
            if (escape && story.script_beacon && (!next || best>18.0f || pad_tick%2400u<1200u)) {
                pilot.mode=Mode::Beacon;
                dest=*story.script_beacon;
                hostile=false;
                return;
            }
            if (next) {
                if (last_wave && (pilot.enemy_id!=next->enemy_id || tick%600u==0u))
                    std::printf("CONTROLS_MERC_PRIORITY tick=%zu enemy=%u nearby_grenade=%d early=%d feed=%d hp=%d\n",
                        tick,static_cast<unsigned>(next->enemy_id),
                        MercPadAudit::nearby_grenadier(script_entity_of(*next),feet,next->body.position),
                        pilot.mercs.early_feed(),food,walk.hero.health);
                // optional V09 trials. Verify a clear line before
                // a close grab. Use the existing attack cadence on approach.
                if (escape && pilot.escape_pad.second() && !pilot.holding_feed) {
                    const auto& point=next->body.position;
                    const auto* target=script_entity_of(*next);
                    const float gap=traffic_distance(feet,point);
                    const bool grab=target && next->actor_hostile && next->max_health<=45 &&
                        !target->invulnerable && (!next->victim.source || !next->victim.source->feed_reject);
                    food=grab && walk.hero.health<165 && gap<3.6f && std::abs(point[1]-feet[1])<2.6f &&
                         city_line_clear(city_chest(feet),city_chest(point));
                    auto& test_pad=pilot.escape_pad;
                    if (test_pad.choice==EscapePadAudit::Policy::Vault && !food && gap>2.5f &&
                        walk.hero.body.grounded && test_pad.beat%6u==0u &&
                        (!test_pad.last_jump || test_pad.beat-test_pad.last_jump>=120u)) {
                        const auto lane=[&](float above) {
                            const Vec begin{feet[0],feet[1]+above,feet[2]};
                            const Vec end{feet[0]+(point[0]-feet[0])*1.4f/gap,feet[1]+above,
                                          feet[2]+(point[2]-feet[2])*1.4f/gap};
                            return city_line_clear(begin,end);
                        };
                        if (!lane(0.35f) && lane(1.6f)) {
                            test_pad.last_jump=test_pad.beat;
                            std::printf("CONTROLS_ESCAPE_VAULT tick=%zu gap=%.2f at=%.2f,%.2f,%.2f\n",
                                tick,static_cast<double>(gap),static_cast<double>(feet[0]),
                                static_cast<double>(feet[1]),static_cast<double>(feet[2]));
                        }
                    }
                }
                pilot.enemy_id=next->enemy_id;
                pilot.mode=food ? Mode::Feed : Mode::Fight;
                dest=next->body.position;
                hostile=true;
                return;
            }
            if (story.script_beacon) dest=*story.script_beacon;
            if (feeding) {
                hostile=false;
                pilot.search(feet,dest,tick);
            } else pilot.mode=Mode::Follow;
        };
        goal();
        if (pilot.mode!=old || pilot.enemy_id!=old_enemy) {
            pilot.approach_since=pad_tick;
            if (pilot.enemy_id!=old_enemy) pilot.flank_begin=0;
        }
        if (pilot.mode!=old || pilot.enemy_id!=old_enemy || tick%600u==0u)
            std::printf("CONTROLS_VENOM tick=%zu goal=%s enemy=%u door=%08X holds=%d at=%.2f,%.2f,%.2f dest=%.2f,%.2f,%.2f hp=%d\n",
                tick,pilot.name(),static_cast<unsigned>(pilot.enemy_id),static_cast<unsigned>(pilot.door_id),pilot.holds,
                static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                static_cast<double>(dest[0]),static_cast<double>(dest[1]),static_cast<double>(dest[2]),walk.hero.health);
    }
