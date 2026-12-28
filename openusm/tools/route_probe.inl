    // NATIVE: optional stick-and-buttons policy for --play-probe-honest.
    // Read only. No writes to actors, scripts, camera, timing or transforms.
    struct TestRoutePilot {
        enum class Job { Off, Offer, Drop, Gate, Trail, Roof, Tunnel, Fight };
        Job job=Job::Off;
        int style=0;
        char ascent=0;
        bool window_entry=false;
        Vec room_goal{};
        // G-J approach the same rescue as F, then leave through B or A.
        char outbound=0;
        Vec window_mark{};
        std::uint32_t window_civilian=0;
        int exit_leg=0;
        bool escaping=false;
        std::size_t jump_end=0;
        char pursuit=0,beetle_route=0;
        int beetle_leg=0,corner_phase=0;
        char street_rescue=0,sky_policy=0;
        int sable_route=0;
        char roof_style=0;
        bool sable_alone=false,sable_threat=false;
        std::size_t sable_open=0,sable_finish=0;
        int sky_leg=0;
        char tower_policy=0;
        std::size_t tower_press=0,tower_jump=0;
        std::size_t rail_jump_end=0;
        std::size_t chase_node=0,chase_turn_index=0;

        void set_policy(std::string_view value) {
            // Single letters A-Z build on policy 9. Reject partial matches
            // so a mistyped "10" cannot silently run the first policy.
            if (value.size()!=1) return;
            const char key=value.front();
            if (key=='8') if (const auto* trial=std::getenv("OPENUSM_TEST_SABLE"); trial &&
                trial[0]>='A' && trial[0]<='N' && !trial[1]) roof_style=trial[0];
            if (key>='1' && key<='9') sable_route=style=key-'0';
            else if (key>='A' && key<='F') { style=9; ascent=key; }
            else if (key>='G' && key<='J') { style=9; ascent='F'; outbound=key; }
            else if (key>='K' && key<='N') { style=9; pursuit=key; }
            else if (key>='O' && key<='R') { style=9; ascent='F'; outbound='H'; beetle_route=key; }
            else if (key>='a' && key<='d') {
                style=9; ascent='F'; outbound='H'; sky_policy='T'; tower_policy=key;
                street_rescue='Z'; beetle_route='P';
            }
            else if (key>='S' && key<='V') {
                style=9; ascent='F'; outbound='H'; sky_policy=key;
                street_rescue=key=='S' || key=='U' ? 'W' : 'Z';
                beetle_route=street_rescue=='W' ? 'O' : 'P';
            }
            else if (key>='W' && key<='Z') { style=9; ascent='F'; outbound='H'; beetle_route=key<'Y' ? 'O' : 'P'; street_rescue=key; }
        }

        Vec point{},sample{},previous{},road{};
        bool returning=false,final_leg=false,other_lane=false;
        std::size_t lane_until=0;
        std::size_t last_seen=0;
        std::size_t since=0,still=0,next_press=0,release_until=0;
        std::uint32_t owner=0,action=0,button=0;
        float radius=0;
        bool ready=false,safe=false;

        const char* name() const {
            switch (job) {
            case Job::Offer: return "offer";
            case Job::Drop: return escaping ? "exit" : "ambulance";
            case Job::Gate: return "rescue-gate";
            case Job::Trail: return "trail";
            case Job::Tunnel: return "tunnel";
            case Job::Fight: return "fight";
            case Job::Roof: return "roof";
            default: return "off";
            }
        }

        // Mirror the owner transform used in step_interaction. The location of
        // a threatened person need not be the switch (S03: stv.interact).
        bool offer(const CityWalk& walk,const CampaignView& story) {
            namespace mw=openusm::world;
            const auto& body=walk.hero.body;
            const auto& feet=body.position;
            float best=1e9f;
            for (const auto& [handle,ifc]:story.interfaces) {
                const auto* entity=story.world->entity(handle);
                if (!entity) continue;
                const CityFighter* actor=nullptr;
                if (story.rival_entity==handle || walk.rival.script_entity==handle) actor=&walk.rival;
                else for (const auto& other:walk.extra_fighters)
                    if (other.script_entity==handle) { actor=&other; break; }
                mw::interaction::Pose pose;
                if (actor) {
                    pose.position=actor->body.position;
                    pose.forward={std::sin(actor->facing),0,std::cos(actor->facing)};
                } else {
                    const auto& p=entity->position;
                    pose.position={p.x,p.y,p.z};
                    pose.forward={entity->facing.x,entity->facing.y,entity->facing.z};
                }
                if (pose.position[0]==-999.0f) continue;
                pose.right={pose.forward[2],0,-pose.forward[0]};
                story.retained_objects.orient(handle,pose); // same basis as step_interaction
                for (const auto& use:ifc.interactions) {
                    if (!use.data || use.data->has_attach || !use.enabled || use.rest>0 ||
                        (use.exclusive && use.exclusive!=mw::MissionWorld::kHero) ||
                        (use.button!=0 && use.button!=3 && use.button!=5 && use.button!=6)) continue;
                    for (const auto& zone:use.triggers) {
                        auto center=zone.offset;
                        if (zone.relative) for (std::size_t i=0;i<3;++i)
                            center[i]=pose.position[i]+pose.right[i]*zone.offset[0]+pose.up[i]*zone.offset[1]+pose.forward[i]*zone.offset[2];
                        const float gap=std::hypot(traffic_distance(feet,center),feet[1]-center[1]);
                        if (gap>=best) continue;
                        best=gap;
                        point=center;
                        owner=handle;
                        action=use.name_hash;
                        button=use.button;
                        radius=std::sqrt(zone.radius_sq);
                        // 0x4E0120 checks a sphere. Enter it and face the owner
                        // before spending the edge, even when the meter is near.
                        const bool inside=zone.contains(pose,feet);
                        const float facing=(pose.position[0]-feet[0])*std::sin(walk.hero.facing)+
                                           (pose.position[2]-feet[2])*std::cos(walk.hero.facing);
                        ready=inside && (use.nondirectional || facing>0);
                        if (inside && !ready) point=pose.position;
                    }
                }
            }
            return owner!=0;
        }

        // Only destinations with a live wait for ENTER. S05_TAM1_AMB
        // remains the destination for both civilians, even as Beetle moves on.
        bool delivery(const CityWalk& walk,const CampaignView& story) {
            const auto& world=*story.world;
            const auto& feet=walk.hero.body.position;
            const auto& waits=world.callbacks();
            float best=1e9f;
            for (const auto& [id,zone]:world.entities()) {
                if (zone.kind!=openusm::world::WorldEntity::Kind::Trigger ||
                    (zone.name.find("SAFE")==std::string::npos && zone.name.find("_AMB")==std::string::npos) ||
                    std::none_of(waits.begin(),waits.end(),[&](const auto& cb) { return cb.source==id; })) continue;
                const Vec at{zone.position.x,zone.position.y,zone.position.z};
                const float gap=traffic_distance(at,feet);
                if (gap<best) { point=at; owner=id; best=gap; }
            }
            const auto flag=world.hero_ai_int("safe_to_put_down");
            if (!owner) {
                if (story.script_target) point=*story.script_target;
                else if (story.script_beacon) point=*story.script_beacon;
                else if (flag.value_or(0)==1) point=feet;
                else return false;
            }
            safe=flag ? *flag==1 : traffic_distance(point,feet)<1.4f && std::abs(point[1]-feet[1])<2;
            ready=story.carry.putting_down() || (safe && walk.hero.body.grounded);
            return true;
        }

        // S07. Leave the chase marker on the rival. Aim the sticks around
        // the corners of IF/HE/GF instead of steering into the facades. His
        // path pauses for fire at 6, 19 and 23. It resumes on the same graph.
        // The final column is the first target node for taking that street.
        // A vanishing path during an attack retains the last observed node.
        bool chase_turn(const CityWalk& walk,const CampaignView& story,std::size_t tick,Vec& turn) {
            const auto* boss=story.world->entity(owner);
            if (!boss || boss->path_graph!="s07_gg_path") return false;
            const auto old_node=chase_node;
            if (const auto* path=story.actors.path_of(owner))
                chase_node=path->node().value_or(chase_node);
            if (chase_node<6 || chase_node>35 || (chase_node==6 && point[2]>-56.0f)) return false;
            struct Turn { float x,z; std::size_t first; };
            static constexpr Turn turns[]{
                // Bypass the west loop (nodes 7-11) along the avenue x=295.
                {295,-130,6},{295,-215,7},{364,-215,10},{364,-289,11},{409,-289,12},
                // Turn before the block that extends up to y=147 in HE.
                {409,-415,13},{401,-546,14},{443,-536,18},{488,-420,19},
                // The second fireball pause gives time to regain the street.
                {488,-337,20},{488,-190,22},{486,-65,24},{364,-65,25},{364,24,26},
                // Take the two narrow bends by KF before the board rescues.
                {364,99,27},{334,99,28},{334,126,28},{294,126,29},
                {294,42,30},{183,42,32},{182,-15,33},{105,-15,34}
            };
            const auto& feet=walk.hero.body.position;
            const auto old_turn=chase_turn_index;
            for (;chase_turn_index<std::size(turns);++chase_turn_index) {
                const auto& guide=turns[chase_turn_index];
                turn={guide.x,feet[1],guide.z};
                const float gap=traffic_distance(turn,feet);
                const auto next=chase_turn_index+1;
                if (next<std::size(turns) && turns[next].first>chase_node) break;
                // He dives around the west block. Do not turn east until
                // his return is visible. The second loop ends in GF.
                if ((next==2 && chase_node==10 && point[0]<230.0f) ||
                    (next==7 && chase_node==18 && point[0]<342.0f)) break;
                const bool tight=chase_turn_index>=14 && chase_turn_index<=16;
                if (gap<(tight ? 6.0f : 10.0f)) continue;
                if (!chase_turn_index) {
                    if (feet[2]<guide.z) continue;
                } else {
                    // If momentum took us across the street, turn now.
                    const auto& prev=turns[chase_turn_index-1];
                    const float past=(feet[0]-guide.x)*(guide.x-prev.x)+(feet[2]-guide.z)*(guide.z-prev.z);
                    if (past>0 && gap<25.0f) continue;
                }
                break;
            }
            if (chase_turn_index==std::size(turns)) return false;
            if (old_node!=chase_node || old_turn!=chase_turn_index || tick%120u==0)
                std::printf("CONTROLS_CHASE policy=%c tick=%zu node=%zu turn=%zu rival_gap=%.2f "
                            "rival=%.1f,%.1f,%.1f at=%.1f,%.1f,%.1f street=%.1f,%.1f\n",
                    pursuit,tick,chase_node,chase_turn_index,static_cast<double>(traffic_distance(point,feet)),
                    static_cast<double>(point[0]),static_cast<double>(point[1]),static_cast<double>(point[2]),
                    static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                    static_cast<double>(turn[0]),static_cast<double>(turn[2]));
            return true;
        }

        // Last S05 graph (@5D22), after the Ditko scene. The whole block
        // east of x=305 from z=-205 to -25 stops a diagonal approach. Take
        // the cross street between z=-225 and -205 BEFORE moving north.
        // Stay on the avenue while Beetle loops around the JE rooftop.
        // Only the sticks follow these corners. The target stays on Beetle.
        bool skyscraper_turn(const CityWalk& walk,std::size_t tick,Vec& turn) {
            const auto& feet=walk.hero.body.position;
            const auto prior=sky_leg;
            const bool early=sky_policy=='U' || sky_policy=='V';
            if (!sky_leg) sky_leg=1;
            if (sky_leg==1 && feet[2]>(early ? -222.0f : -219.0f)) sky_leg=2;
            if (sky_leg==2 && feet[0]>(early ? 356.0f : 361.0f)) sky_leg=3;
            if (sky_leg==3 && point[2]>-21.0f && point[0]<405.0f) sky_leg=4;
            if (sky_leg==4 && feet[2]>(early ? 84.0f : 89.0f)) sky_leg=5;
            if (sky_leg==5 && feet[0]>403.0f) sky_leg=6;
            if (sky_leg==6 && feet[2]>114.0f && point[2]>105.0f) sky_leg=7;
            // A shorter look-ahead pulls us back into the street if a
            // swing or a device threw us sideways. At the second bend
            // keep clear of the low lamps and the block at z=105.
            const float ahead=early ? 33.0f : 50.0f;
            if (sky_leg==1) turn={257,feet[1],-215};
            else if (sky_leg==2) turn={std::min(365.0f,feet[0]+ahead),feet[1],-215};
            else if (sky_leg==3) {
                const float corner=point[2]<-143.0f ? -112.0f : early ? -30.0f : -50.0f;
                turn={365,feet[1],std::min(corner,feet[2]+ahead)};
            } else if (sky_leg==4) turn={365,feet[1],std::min(92.0f,feet[2]+ahead)};
            else if (sky_leg==5) turn={410,feet[1],92};
            else if (sky_leg==6) turn={410,feet[1],152};
            else return false;
            if (prior!=sky_leg || tick%120u==0)
                std::printf("CONTROLS_TOWER policy=%c tick=%zu leg=%d rival_gap=%.2f "
                            "rival=%.1f,%.1f,%.1f at=%.1f,%.1f,%.1f street=%.1f,%.1f\n",
                    sky_policy,tick,sky_leg,static_cast<double>(traffic_distance(point,feet)),
                    static_cast<double>(point[0]),static_cast<double>(point[1]),static_cast<double>(point[2]),
                    static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                    static_cast<double>(turn[0]),static_cast<double>(turn[2]));
            return true;
        }

        // S05, after the drop at the second ambulance. His graph turns
        // north at the device and comes back east. From farther behind, a
        // diagonal line to Beetle leads into the GH block at z=-575.
        // O/P take the near street. Q/R use the avenue beside node 18.
        bool beetle_turn(const CityWalk& walk,const CampaignView& story,std::size_t tick,Vec& turn) {
            const auto* actor=story.world->entity(owner);
            if (sky_policy && actor && actor->path_graph=="s05_to_skyscraper")
                return skyscraper_turn(walk,tick,turn);
            if (!actor || actor->path_graph!="s05_to_tam5") return false;
            const auto& feet=walk.hero.body.position;
            const auto old_leg=beetle_leg;
            const bool east=beetle_route=='O' || beetle_route=='P';
            if (!beetle_leg && point[0]<35.0f && point[2]>-648.0f && point[2]<-560.0f &&
                (east || (feet[0]<-4.0f && feet[2]>-602.0f))) beetle_leg=1;
            if (!beetle_leg || beetle_leg>4) return false;
            if (east) {
                // Wait on the east side until he comes away from the device.
                if (beetle_leg==1 && point[2]>-534.0f) beetle_leg=2;
                if (beetle_leg==2 && point[2]>-455.0f && point[0]>-47.0f) beetle_leg=3;
                if (beetle_leg==3 && point[0]>23.0f) beetle_leg=4;
                turn=beetle_leg==1 ? Vec{14,feet[1],-532} : beetle_leg==2 ? Vec{27,feet[1],-462} :
                     beetle_leg==3 ? Vec{69,feet[1],-383} : Vec{170,feet[1],-371};
            } else {
                if (beetle_leg==1 && feet[0]<-94.0f) beetle_leg=2;
                if (beetle_leg==2 && feet[2]>-502.0f) beetle_leg=3;
                if (beetle_leg==3 && feet[0]>-4.0f) beetle_leg=4;
                turn=beetle_leg==1 ? Vec{-100,feet[1],-590} : beetle_leg==2 ? Vec{-100,feet[1],-491} :
                     beetle_leg==3 ? Vec{18,feet[1],-490} : Vec{144,feet[1],-371};
            }
            if (beetle_leg==4 && feet[0]>125.0f) beetle_leg=5;
            if (old_leg!=beetle_leg || tick%120u==0)
                std::printf("CONTROLS_BEETLE policy=%c tick=%zu leg=%d rival_gap=%.2f "
                            "rival=%.1f,%.1f at=%.1f,%.1f,%.1f street=%.1f,%.1f\n",
                    beetle_route,tick,beetle_leg,static_cast<double>(traffic_distance(point,feet)),
                    static_cast<double>(point[0]),static_cast<double>(point[2]),
                    static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                    static_cast<double>(turn[0]),static_cast<double>(turn[2]));
            return beetle_leg<5;
        }

        bool west_exit() const { return outbound=='G' || outbound=='I'; }

        // The ambulance is on the far side of a wall. Steer along the
        // corridor of FG_INT_A before turning towards the street. The
        // offset is from the active WINDOWB POI, on the edge of the pane.
        // Only steer the stick. Retain the real safe-zone check in delivery.
        void window_exit(const CityWalk& walk,std::size_t tick) {
            const auto& body=walk.hero.body;
            const auto& feet=body.position;
            const bool west=west_exit();
            const auto old_leg=exit_leg;
            const float pane=window_mark[0]+(west ? 0.0f : 40.0f);
            const float outside=(feet[0]-pane)*(west ? -1.0f : 1.0f);
            if (exit_leg==0) exit_leg=1;
            if (exit_leg==1 && (outside>5.5f || feet[1]<window_mark[1]-7.0f))
                exit_leg=west ? 2 : 3;
            if (exit_leg==2 && feet[2]<window_mark[2]-31.0f) exit_leg=3;
            if (exit_leg==1) {
                const float lane_z=west ? -4.78f : -5.56f;
                // A short look-ahead centres the stick between the jambs.
                const float lead_x=std::min(4.0f,8.0f-outside);
                point={feet[0]+(west ? -lead_x : lead_x),window_mark[1],window_mark[2]+lane_z};
            } else if (exit_leg==2) {
                // From B, clear the corner at (-50,-900) first.
                point={window_mark[0]-8.5f,feet[1],window_mark[2]-35.0f};
            }
            escaping=exit_leg<3;
            if (exit_leg!=old_leg || (escaping && tick%60u==0))
                std::printf("CONTROLS_EXIT policy=%c tick=%zu stage=%d ground=%d wall=%d "
                            "outside=%.2f at=%.2f,%.2f,%.2f goal=%.2f,%.2f,%.2f\n",
                    outbound,tick,exit_leg,body.grounded,body.wall_normal.has_value(),static_cast<double>(outside),
                    static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                    static_cast<double>(point[0]),static_cast<double>(point[1]),static_cast<double>(point[2]));
        }

        // NATIVE: S05 follows an underwater road. Walk down the ramp
        // after the ambulance. Follow the middle of the dry corridor
        // authored in the loaded HJ and HI sectors, not a straight chord
        // over the water. The look-ahead is only an aim for the left stick.
        void tunnel_aim(const CityWalk& walk,std::size_t tick,bool changed) {
            const auto& feet=walk.hero.body.position;
            const float dx=point[0]-feet[0];
            if (std::abs(dx)<18.0f) return;
            if (style==9) {
                if (changed) { other_lane=false; lane_until=tick+120u; }
                if (tick>=lane_until && tick-still>75u) {
                    other_lane=!other_lane;
                    lane_until=tick+240u;
                }
            }
            if (changed || tick%12u==0) {
                const float x=feet[0]+std::copysign(style%2==0 || style==9 ? 12.0f : 18.0f,dx);
                constexpr float level=openusm::world::kSeaLevel-4.0f;
                float lo=1e9f,hi=-1e9f;
                for (int k=-26;k<=26;++k) {
                    const float z=feet[2]+2.0f*static_cast<float>(k);
                    if (!walk.under_water({x,level,z})) {
                        lo=std::min(lo,z);
                        hi=std::max(hi,z);
                    }
                }
                // The middle of this road is obstructed at the second pickup.
                // Prefer the half used on the way down, leaving a margin for
                // the turn. Change sides only after losing forward progress.
                const float bias=style==9 && hi>lo ? std::min(8.0f,(hi-lo)*0.25f)*(other_lane ? 1.0f : -1.0f) : 0.0f;
                road=hi>lo ? Vec{x,feet[1],(lo+hi)*0.5f+bias} : point;
            }
            point=road;
        }

        // NATIVE. Observe the script's trigger flags in the input-only route.
        // PK_S07_GG_VS_SPIDEY @2D5A creates 5 m triggers via 0x67FA80.
        // Identify the relevant centres from the data, not by radius alone. The
        // host consumes blows independently. An HP change alone says nothing about
        // the source. This probe never raises a signal or edits a character.
        struct RescueTriggerLog {
            bool enabled=[] {
                const char* value=std::getenv("OPENUSM_TEST_RESCUE");
                return value && std::string_view(value)=="trace";
            }();
            std::map<std::uint32_t,int> previous;
            int last_health=-1;

            void observe(const CityWalk& walk,const CampaignView& story,std::size_t tick,double cp) {
                if (!enabled || cp<1.99 || !story.world ||
                    std::string_view(story.chapter->script)!="s07_gg_vs_spidey") return;
                const auto& pos=story.world->hero_position();
                if (last_health!=walk.hero.health || tick%120u==0) {
                    std::printf("CONTROLS_HP tick=%zu hp=%d at=%.3f,%.3f,%.3f\n",tick,walk.hero.health,
                                static_cast<double>(pos.x),static_cast<double>(pos.y),static_cast<double>(pos.z));
                    last_health=walk.hero.health;
                }
                for (const auto& [handle,item] : story.world->entities()) {
                    if (item.kind!=openusm::world::WorldEntity::Kind::Trigger || item.volume ||
                        item.trigger_radius!=5.0f) continue;
                    const int flags=(item.active ? 1 : 0)|(item.occupied ? 2 : 0)|(item.hero_inside ? 4 : 0);
                    const auto entry=previous.find(handle);
                    if (entry!=previous.end() && entry->second==flags) continue;
                    previous[handle]=flags;
                    std::printf("CONTROLS_ZONE tick=%zu id=%u flags=%d center=%.3f,%.3f,%.3f hero=%.3f,%.3f,%.3f hp=%d\n",
                        tick,static_cast<unsigned>(handle),flags,static_cast<double>(item.position.x),
                        static_cast<double>(item.position.y),static_cast<double>(item.position.z),
                        static_cast<double>(pos.x),static_cast<double>(pos.y),static_cast<double>(pos.z),walk.hero.health);
                }
            }
        } rescue_log;

        void plan(const CityWalk& walk,const CampaignView& story,std::size_t tick,double checkpoint,bool fallen,
                  Vec& dest,bool& rescue) {
            if (!style || walk.venom || !story.world) return;
            rescue_log.observe(walk,story,tick,checkpoint);
            const auto old=job;
            const auto who=owner;
            const auto what=action;
            job=Job::Off;
            window_entry=escaping=false;
            owner=action=button=0;
            radius=0;
            ready=safe=final_leg=false;
            if (story.interaction || story.ride || walk.hero_lift.running()) return;
            const std::string_view chapter=story.chapter->script;
            const bool rampage=chapter=="s03_rhino_rampage_enc";
            const bool sky=chapter=="s05_sky_chase";
            const bool goblin=chapter=="s07_gg_vs_spidey";
            const bool roof=chapter=="s06_skyscraper_battle";
            const bool escort=chapter=="s11_defend_sable";
            const bool rooftop=sable_route && chapter=="s10_spidey_vs_sable";
            if (!rampage && !sky && !goblin && !roof && !escort && !rooftop) return;
            if (rooftop) {
                // NATIVE, controls-only. The two riflemen can keep firing while
                // the player is locked onto Sable. Turn and deal with them first.
                // No select-target call, edits to combat state or aim correction.
                if (fallen || rescue || story.carry.target()) return;
                float best=1e9f;
                const CityFighter* chosen=nullptr;
                bool rifleman=false,close_attack=false;
                const auto prefer=[&](const CityFighter& unit,bool guard) {
                    if (!unit.shown || !unit.actor_hostile || unit.in_limbo || unit.health<=0 ||
                        !unit.enemy_id) return;
                    const auto& at=unit.body.position;
                    const auto& feet=walk.hero.body.position;
                    if (std::abs(feet[1]-at[1])>15.0f) return;
                    const float d=traffic_distance(feet,at);
                    if (d>45.0f) return;
                    if (unit.max_health<=20) rifleman=true;
                    if (unit.attack>0 && d<4.0f) close_attack=true;
                    const float score=d+(guard && sable_route!=9 ? -50.0f : 0.0f)-
                        (unit.enemy_id==who ? 5.0f : 0.0f);
                    if (score<best) { chosen=&unit; best=score; }
                };
                // The active slot switches between the three attackers. In
                // E/F distinguish the riflemen even after a slot exchange.
                const bool dedicated=roof_style=='E' || roof_style=='F' || roof_style=='I' || roof_style=='J' ||
                    roof_style=='K' || roof_style=='L' || roof_style=='N';
                for (const auto& unit:walk.extra_fighters) prefer(unit,!dedicated || unit.max_health<=20);
                prefer(walk.rival,dedicated && walk.rival.max_health<=20);
                if (!chosen) return;
                if (roof_style>='G' && roof_style<='N') {
                    const bool alone=!rifleman && chosen->max_health>20;
                    if (alone && (!sable_alone || who!=chosen->enemy_id)) {
                        sable_open=tick+360u;
                        sable_finish=0;
                    }
                    if (alone!=sable_alone || ((alone || roof_style>='K') && tick%120u==0u))
                        std::printf("CONTROLS_SABLE_REST policy=%c tick=%zu solo=%d hp=%d hero=%d "
                                    "open=%zu finish=%zu attack=%.3f hurt=%.3f web=%.3f "
                                    "react=%d drive=%d show=%d graph=%08X\n",
                            roof_style,tick,alone,chosen->health,walk.hero.health,sable_open,sable_finish,
                            static_cast<double>(chosen->attack),static_cast<double>(chosen->hurt),
                            static_cast<double>(chosen->webbed),static_cast<int>(chosen->victim.ai.state()),
                            chosen->victim.driving,chosen->victim.showing,
                            chosen->brain ? static_cast<unsigned>(chosen->brain->graph_state()) : 0u);
                    sable_alone=alone;
                    sable_threat=roof_style>='K' ? close_attack : chosen->attack>0.0f;
                }
                point=chosen->body.position;
                dest=point;
                owner=chosen->enemy_id;
                job=Job::Fight;
                if (who!=owner || job!=old) since=still=tick;
                if (who!=owner || tick%240u==0u)
                    std::printf("CONTROLS_SABLE tick=%zu hero=%d id=%u hp=%d distance=%.2f rival=%d policy=%d\n",
                        tick,walk.hero.health,static_cast<unsigned>(owner),chosen->health,
                        static_cast<double>(traffic_distance(walk.hero.body.position,point)),
                        walk.rival.health,sable_route);
                return;
            }
            if (rampage && checkpoint<1.19) return; // keep the proven first approach
            if (story.carry.target()) {
                if (!delivery(walk,story)) return;
                job=Job::Drop;
                if (sky && outbound && !ready && window_civilian==story.carry.target() && exit_leg<3)
                    window_exit(walk,tick);
            } else if ((rampage || sky || goblin) && offer(walk,story)) {
                job=Job::Offer;
                // In S05 the active POI is the broken FG_WINDOWB (@6496).
                // Follow it until inside the building, then approach the woman.
                if (sky && (style==9 && (ascent=='E' || ascent=='F')) && !ready && action==0x2E029A79u) {
                    const Vec marker=story.script_target ? *story.script_target : story.target;
                    const auto& here=walk.hero.body.position;
                    const float span=traffic_distance(point,marker);
                    if (span>4.0f && span<45.0f && std::abs(point[1]-marker[1])<3.0f) {
                        const float ax=point[0]-marker[0],az=point[2]-marker[2];
                        const float depth=std::abs(ax)>std::abs(az) ?
                            std::copysign(1.0f,ax)*(here[0]-marker[0]) :
                            std::copysign(1.0f,az)*(here[2]-marker[2]);
                        if (depth<1.5f) {
                            if (outbound && window_civilian!=owner) {
                                window_civilian=owner;
                                window_mark=marker;
                                exit_leg=0;
                                jump_end=0;
                            }
                            room_goal=point;
                            point=marker;
                            window_entry=true;
                        }
                    }
                }
            } else if (rampage) {
                // At the closed glass house the thieves are still off limits.
                const auto walls=story.world->glass_houses().active();
                const bool closed=std::any_of(walls.begin(),walls.end(),[](const auto& s){ return s.rfind("s03_pretam",0)==0; });
                // The TV is followed by a new street marker before the next
                // glass house exists. Follow it before engaging the thieves.
                const bool between=style>=3 && checkpoint>=2.19 && !story.rival_entity && !rescue;
                if (!closed && !between) {
                    // Leave the usual web tie to the base pilot. The active
                    // thieves are free targets only after start_tam3 @7406.
                    if (style<5 || fallen || rescue || !story.rival_entity || walk.rival.health<=0) return;
                    job=Job::Fight;
                    owner=story.rival_entity;
                    point=dest;
                    // S03 CP5. Rhino breaks the tunnel at graph node 3 and
                    // calls S03_create_tam5 at 4. Follow him, do not fight him.
                    // At the next stop the police need help with other actors.
                    const auto* runner=style==9 ? story.world->entity(owner) : nullptr;
                    if (runner && ((!runner->base_machines.empty() && runner->base_machines.back()=="rhino_chase") ||
                                   runner->path_graph=="s03_rhino_to_tam5" || runner->path_graph=="s03_rhino_to_thugs")) {
                        job=Job::Trail;
                        point=walk.rival.body.position;
                        if (runner->path_graph=="s03_rhino_to_thugs") {
                            float best=80.0f;
                            for (const auto& other:walk.extra_fighters) {
                                if (!other.shown || other.in_limbo || !other.script_entity ||
                                    !other.actor_hostile || other.health<=0 || other.carried) continue;
                                const float gap=traffic_distance(walk.hero.body.position,other.body.position);
                                if (gap>=best) continue;
                                best=gap;
                                job=Job::Fight;
                                owner=other.script_entity;
                                point=other.body.position;
                            }
                        }
                    }
                } else {
                    if (story.script_target) point=*story.script_target;
                    else if (story.script_beacon) point=*story.script_beacon;
                    else if (between) point=dest;
                    else return;
                    job=Job::Gate;
                }
            } else {
                if (rescue || !story.rival_entity || walk.rival.health<=0) return;
                const auto* boss=story.world->entity(story.rival_entity);
                if (!boss || boss->base_machines.empty()) return;
                const auto& machine=boss->base_machines.back();
                // S07 gg_ai_chase @38D7 changes the machine while the
                // pursuit continues. S11 finished_path_8 @3C6C starts combat.
                const bool battle=style>=5 && escort && machine=="venom_s11_battle";
                const bool fire=style>=5 && goblin && machine=="gg_phase_1_fireball";
                if (!battle && !fire &&
                    (escort ? machine!="venom_chase" : goblin ? machine!="gg_phase_1" : machine!="beetle_chase")) return;
                job=roof ? Job::Roof : battle ? Job::Fight : Job::Trail;
                point=walk.rival.body.position;
                owner=story.rival_entity;
                if (style>=5 && sky && returning && boss->path_graph=="s05_to_enc1") {
                    job=Job::Tunnel;
                    tunnel_aim(walk,tick,old!=job);
                }
                final_leg=style>=5 && escort && job==Job::Trail && boss->path_graph=="s11_venom_chase_8";
            }
            if (job==Job::Offer || job==Job::Drop || job==Job::Gate) rescue=true;
            dest=point;
            const auto& feet=walk.hero.body.position;
            if (old!=job || who!=owner || what!=action) {
                next_press=since=still=tick;
                sample=feet;
                release_until=last_seen=0;
            }
            const bool lane=style==9 && job==Job::Tunnel;
            if (lane ? std::abs(sample[0]-feet[0])>0.65f :
                       traffic_distance(sample,feet)>0.65f || std::abs(sample[1]-feet[1])>0.55f) {
                sample=feet;
                still=tick;
            }
            if (tick==since || tick%120u==0)
                std::printf("CONTROLS_ROUTE tick=%zu aim=%s id=%u interaction=%08X range=%.2f dy=%.2f "
                            "radius=%.2f ready=%d safe=%d wall=%d swing=%d at=%.1f,%.1f,%.1f goal=%.1f,%.1f,%.1f\n",
                    tick,name(),static_cast<unsigned>(owner),static_cast<unsigned>(action),
                    static_cast<double>(traffic_distance(point,feet)),static_cast<double>(point[1]-feet[1]),
                    static_cast<double>(radius),ready,safe,walk.hero.body.wall_normal.has_value(),walk.hero.body.swing.attached,
                    static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                    static_cast<double>(point[0]),static_cast<double>(point[1]),static_cast<double>(point[2]));
        }

        void buttons(const CityWalk& walk,const CampaignView& story,std::size_t tick,float heading,
                     bool orbit,XINPUT_GAMEPAD& pad,const char*& label) {
            if (roof_style>='K' && story.chapter && std::string_view(story.chapter->script)=="s10_spidey_vs_sable") {
                // Drop even the default driver's web request while waiting
                // for an opponent. The ordinary mission prompts still run.
                pad.wButtons &= static_cast<WORD>(~XINPUT_GAMEPAD_B);
                pad.bRightTrigger=0;
            }
            if (job==Job::Off || !style) return;
            label=name();
            const auto& body=walk.hero.body;
            const auto& feet=body.position;
            const float gap=traffic_distance(feet,point);
            const float height=point[1]-feet[1];
            const auto elapsed=tick-since;
            const auto blocked=tick-still;
            const bool roof=job==Job::Roof;
            const bool follow=job==Job::Trail;
            const bool release=job==Job::Drop;
            const bool use=job==Job::Offer;
            const bool wall=body.wall_normal.has_value();
            const bool attached=body.swing.attached;
            const bool extended=style>=3;
            const std::string_view chapter=story.chapter->script;
            const bool sky=chapter=="s05_sky_chase";
            const bool escort=chapter=="s11_defend_sable";
            const bool goblin=style>=5 && chapter=="s07_gg_vs_spidey" && follow;
            const bool duel=job==Job::Fight;
            const bool jump_first=style==2 || (extended && sky) || (final_leg && style==5) ||
                                  (goblin && style==6);
            // In the first S05 rescue retrace the ramp after the first
            // drop. The upper deck above the civilians is not their floor.
            if (extended && sky && release) returning=true;
            const bool ramp=extended && sky && returning && use && height<-1.0f && gap<105;
            const bool approach=extended && sky && release && gap<(style==3 || style>=5 ? 56.0f : 72.0f);
            if (ready && (release || use)) {
                pad={};
                if ((release && story.carry.putting_down()) || button==5 || tick<next_press) return;
                // Fresh edges only. Interaction sessions are driven separately.
                if (button==6) {
                    if (walk.zip_down) return;
                    pad.wButtons=XINPUT_GAMEPAD_B;
                    pad.bRightTrigger=255;
                } else {
                    if (walk.circle_down) return;
                    pad.bLeftTrigger=255;
                }
                next_press=tick+10u;
                return;
            }
            // Keep the existing street route to ordinary street objectives.
            // Replace the hard 2.5 m stop on final approach. In particular
            // start_tam2 @700A..7010 puts a sphere above street level.
            const bool short_walk=gap<=10.0f;
            const bool highway=follow || job==Job::Tunnel || (duel && (escort || style%2==0 || style==9)) || (sky && gap>15) || (extended && job==Job::Gate && gap>9);
            // S03_TAM5_PACK pkupgmnshng is in the air. S05's later
            // 2E029A79 is on the upper floor. Repeated street jumps alone
            // fell short of both. Constrain the experiment to these offers.
            const bool hanging=ascent && use && chapter=="s03_rhino_rampage_enc" &&
                action==0xF40E0314u && gap<(ascent=='B' ? 28.0f : 10.0f) && height>1.8f;
            const bool tower=ascent && use && sky && action==0x2E029A79u &&
                gap<48.0f && (height>3.0f || (wall && height>-1.0f));
            const bool crest=(ascent=='C' || ascent=='D') && use && sky && action==0x2E029A79u &&
                gap>2.5f && gap<48.0f && height<=3.0f;
            const bool wreck=street_rescue && sky && use && (action==0x30072155u || action==0x3411B276u) &&
                point[0]>384.0f && point[0]<450.0f && point[2]>-490.0f && point[2]<-429.0f;
            if (!wreck && !escaping && !window_entry && !crest && !hanging && !tower && !highway && !roof && !short_walk && !wall && !attached && blocked<80u) {
                if (release) pad.bLeftTrigger=0;
                return;
            }
            pad={};
            const auto aim=[&](float dx,float dz,float speed) {
                const auto scale=[](float v) { return static_cast<SHORT>(32767.0f*std::clamp(v,-1.0f,1.0f)); };
                const float len=std::hypot(dx,dz);
                if (len<0.04f) return;
                const float angle=std::atan2(dx,dz)+3.14159265f;
                pad.sThumbRX=scale((orbit ? 3.0f : -3.0f)*std::remainder(angle-heading,6.2831853f));
                pad.sThumbLX=scale(speed*(-dx*std::cos(heading)+dz*std::sin(heading))/len);
                pad.sThumbLY=scale(speed*(-dx*std::sin(heading)-dz*std::cos(heading))/len);
            };
            const float dx=point[0]-feet[0],dz=point[2]-feet[2];
            if (gap>(use ? 0.08f : 0.4f)) aim(dx,dz,gap<1.2f ? 0.45f : 1.0f);
            if (duel && sable_route && chapter=="s10_spidey_vs_sable") {
                // K-N never press web in the rooftop fight. H showed an
                // unbroken web hit reaction before the riflemen were down.
                // K/L keep the pauses between bursts against Sable alone.
                // M/N keep a close attack and dodge a local incoming strike.
                if (roof_style>='K' && (!sable_alone || roof_style>='M')) {
                    const bool leap=roof_style=='L' || roof_style=='N';
                    const auto period=leap ? 18u : 15u;
                    if (gap<1.05f) pad.sThumbLX=pad.sThumbLY=0;
                    if (body.ledge) { pad.sThumbLX=0; pad.sThumbLY=32767; return; }
                    if (walk.hero.attack<=0 && (sable_threat || (wall && tick%30u<6u) ||
                        (body.grounded && elapsed%90u<8u && (height>2.6f ||
                            (leap && gap>4.0f && gap<9.0f))))) {
                        pad.wButtons=XINPUT_GAMEPAD_A;
                    } else if (gap<4.4f && elapsed%period<3u) {
                        const bool kick=elapsed/period%3u==0u || (leap && !body.grounded);
                        pad.wButtons=kick ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                    }
                    return;
                }
                // S10 experiment G/H (B opening), I/J (F opening). After the
                // riflemen, let the 2 s SableInode::blow hold expire. Even a
                // rejected blow refreshes it. Do not keep firing B on retreat.
                // Only the probe's own clocks, sticks and buttons change.
                if (sable_alone) {
                    const bool pair=roof_style=='H' || roof_style=='J' || roof_style=='K' || roof_style=='L';
                    const bool mobile=roof_style=='I' || roof_style=='J' || roof_style=='L';
                    if (tick>=sable_open && gap<2.9f && std::abs(height)<1.8f &&
                        body.grounded && walk.hero.attack<=0 && walk.hero.hurt<=0) {
                        sable_finish=tick+(pair ? 80u : 5u);
                        sable_open=sable_finish+(mobile ? 425u : 360u);
                        std::printf("CONTROLS_SABLE_TRY policy=%c tick=%zu next=%zu gap=%.2f\n",
                            roof_style,tick,sable_open,static_cast<double>(gap));
                    }
                    if (tick<sable_finish) {
                        const auto left=sable_finish-tick;
                        if (gap<1.05f) pad.sThumbLX=pad.sThumbLY=0;
                        if (!pair || left>75u) pad.wButtons=mobile ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                        else if ((left>32u && left<=37u) || (left>6u && left<=11u))
                            pad.wButtons=mobile ? XINPUT_GAMEPAD_X : XINPUT_GAMEPAD_Y;
                        return;
                    }
                    if (wall || body.ledge) {
                        if (body.ledge) { pad.sThumbLX=0; pad.sThumbLY=32767; }
                        else if (tick%30u<5u) pad.wButtons=XINPUT_GAMEPAD_A;
                        return;
                    }
                    if (sable_open>tick+85u && gap<7.0f) {
                        // Give the chase a little room while the combo cools.
                        // I/J also circle so a lunging attack can pass by.
                        const float away=gap<4.2f ? -1.0f : gap>5.8f ? 0.5f : 0.0f;
                        const float slide=mobile ? ((sable_open/500u)%2u ? 1.0f : -1.0f) : 0.0f;
                        if (away!=0 || slide!=0) aim(away*dx-slide*dz,away*dz+slide*dx,1.0f);
                        else pad.sThumbLX=pad.sThumbLY=0;
                    }
                    if (walk.hero.attack<=0 && ((sable_threat && gap<4.0f) ||
                        (mobile && sable_open>tick+100u && gap<4.8f && tick%140u<17u)))
                        pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                // A short retreat lets the opponent finish an evade. The
                // pilot only changes the two sticks and the next button.
                if (roof_style && elapsed>480u && gap<12.0f) {
                    const unsigned period=roof_style=='A' || roof_style=='E' ? 400u : 260u;
                    const auto beat=static_cast<unsigned>(elapsed%period);
                    if (roof_style=='D') {
                        if (beat<10u && body.grounded) pad.wButtons=XINPUT_GAMEPAD_A;
                        else if (beat%20u<2u) pad.wButtons=beat<70u ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                        return;
                    }
                    if (beat<period/3 && gap<6.0f) {
                        aim(-dx,-dz,1.0f);
                        if (roof_style=='B' || roof_style=='F' || roof_style>='G') pad.wButtons=XINPUT_GAMEPAD_B;
                        return;
                    }
                    if (roof_style=='C' && beat<period/2) {
                        pad.wButtons=XINPUT_GAMEPAD_B;
                        return;
                    }
                }
                const bool guard=owner!=walk.rival.enemy_id;
                const unsigned interval=sable_route%3==1 ? 10u : sable_route%3==2 ? 15u : 20u;
                if (gap<1.05f) pad.sThumbLX=pad.sThumbLY=0;
                if (guard && sable_route>=4 && elapsed<22u && gap>2.8f) {
                    if (elapsed==0) pad.wButtons=XINPUT_GAMEPAD_B;
                    return;
                }
                if (height>2.6f && body.grounded && elapsed%80u<9u) pad.wButtons=XINPUT_GAMEPAD_A;
                else if (gap<4.4f && elapsed%interval<2u) {
                    const bool first=elapsed/interval%3u==0u;
                    const bool kick=sable_route<=3 ? gap>1.8f || !first :
                        sable_route<=6 ? !first : first;
                    pad.wButtons=kick ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                } else if (gap>5.0f && sable_route>=7 && elapsed%30u<3u)
                    pad.wButtons=XINPUT_GAMEPAD_B;
                return;
            }
            // S05, @7435 / @75BE / @7740. The three overturned cars have
            // two interaction names. Stay in the alley between the fences
            // at x=350 and the block at x=355, then turn at the cross street.
            // NATIVE: this policy only sends sticks and buttons.
            if (wreck && gap>3.0f) {
                const bool quick=street_rescue=='X' || street_rescue=='Z';
                const auto old_phase=corner_phase;
                if (!corner_phase || (corner_phase>=3 && feet[0]<355.0f))
                    corner_phase=feet[0]>393.0f ? 3 : 1;
                if (corner_phase==1 && feet[2]>-428.0f) corner_phase=2;
                if (corner_phase==2 && feet[0]>394.0f) corner_phase=3;
                if (corner_phase==3 && point[0]>420.0f) corner_phase=4;
                Vec mark=point;
                if (corner_phase==1) mark={352.4f,feet[1],-426};
                else if (corner_phase==2) mark={397.0f,feet[1],-426};
                else if (corner_phase==3 && std::abs(feet[2]-point[2])>5.0f)
                    mark={394.0f,feet[1],point[2]};
                else if (corner_phase==4) {
                    // Rail at x=430..431, y=1.19. Pass west of the lamp at
                    // (440,-462) while moving from car 2 towards car 1.
                    if (point[2]<-469.0f && feet[0]>434.0f && feet[2]>-465.0f)
                        mark={437.0f,feet[1],-466.0f};
                    if (point[2]>-460.0f && feet[2]<-460.0f && feet[0]>434.0f)
                        mark={437.0f,feet[1],-458.0f};
                    if (body.grounded && tick>=rail_jump_end+16u &&
                        feet[0]>(quick ? 425.5f : 427.0f) && feet[0]<431.1f && point[0]>432.0f)
                        rail_jump_end=tick+(quick ? 16u : 8u);
                }
                pad={};
                label="street";
                const float tx=mark[0]-feet[0],tz=mark[2]-feet[2];
                const float left=std::hypot(tx,tz);
                aim(tx,tz,left<5.0f ? 0.75f : 1.0f);
                if (body.ledge) { pad.sThumbLX=0; pad.sThumbLY=32767; return; }
                if ((wall || blocked>65u) && tick%48u<8u) pad.wButtons=XINPUT_GAMEPAD_A;
                if (quick && corner_phase<3 && left>24.0f && !wall && !attached && body.grounded && tick%48u<4u)
                    pad.wButtons=XINPUT_GAMEPAD_A;
                if (tick<rail_jump_end) pad.wButtons=XINPUT_GAMEPAD_A;
                if (tick%120u==0 || old_phase!=corner_phase)
                    std::printf("CONTROLS_TAM5 policy=%c tick=%zu leg=%d at=%.2f,%.2f,%.2f range=%.2f "
                                "aim=%.2f,%.2f action=%08X owner=%u\n",
                        street_rescue,tick,corner_phase,static_cast<double>(feet[0]),static_cast<double>(feet[1]),
                        static_cast<double>(feet[2]),static_cast<double>(gap),static_cast<double>(mark[0]),
                        static_cast<double>(mark[2]),static_cast<unsigned>(action),static_cast<unsigned>(owner));
                return;
            }
            Vec turn{};
            if ((goblin && pursuit && chase_turn(walk,story,tick,turn)) ||
                (sky && follow && beetle_route && beetle_turn(walk,story,tick,turn))) {
                label="chase";
                pad={};
                const float gx=turn[0]-feet[0],gz=turn[2]-feet[2];
                const float left=std::hypot(gx,gz);
                if (body.ledge) { pad.sThumbLY=32767; return; }
                if (left<2.0f) return;
                const bool low=pursuit=='L' || pursuit=='N' || beetle_route=='P' || beetle_route=='R';
                const bool steady=pursuit=='M' || pursuit=='N' || (beetle_route && low);
                // Trim cross-street drift on fast approaches to a corner.
                const float vx=body.momentum[0],vz=body.momentum[2];
                const float along=(vx*gx+vz*gz)/left;
                const float trim=steady ? 0.24f : 0.0f;
                aim(gx-trim*(vx-along*gx/left),gz-trim*(vz-along*gz/left),left<5.0f ? 0.5f : 1.0f);
                if (wall) {
                    if (tick%15u<5u) pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (left<(low ? 16.0f : 11.0f) || tick<release_until) return;
                if (attached) {
                    const float arc=body.swing.swing_time;
                    if (arc>(low ? 1.10f : 1.35f) || (arc>0.38f && along<1.0f) ||
                        (low && arc>0.30f && body.vertical_speed>15.0f)) {
                        release_until=tick+8u;
                        return;
                    }
                    if (!low && feet[1]<25.0f && left>32.0f) pad.wButtons=XINPUT_GAMEPAD_Y;
                    if (elapsed%(steady ? 20u : 35u)==0 && along>0) pad.wButtons|=XINPUT_GAMEPAD_X;
                } else if (body.grounded && (walk.grab_down || blocked>45u)) {
                    if (elapsed%20u<5u) pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                pad.bRightTrigger=255;
                return;
            }
            // S05 player_at_ss @80E7..80F7 waits for the hero inside a
            // 40 m sphere around Beetle, including the difference in height.
            // Stay on T until KE. The west face of the building is at x=428
            // and has a setback at y=135. Two upright columns continue past
            // the roof, at z=192.6 and 212.6. Use fresh crawl zip presses
            // after turning up the face. All writes are to this pad only.
            if (tower_policy && sky && follow && sky_leg==7 && point[2]>165.0f &&
                feet[2]>169.0f && feet[2]<234.0f && feet[0]>390.0f && feet[0]<460.0f) {
                const bool catch_early=tower_policy=='b' || tower_policy=='d';
                const bool guide=tower_policy=='c' || tower_policy=='d';
                const bool latched=wall && std::abs((*body.wall_normal)[1])<0.40f;
                const float upness=walk.hero.als ? walk.hero.als->wall_heading[1] : 1.0f;
                const bool zip_ready=latched && !body.zip && !body.ledge && !walk.zip_down &&
                    !story.web_zip_locked && tick>=tower_press && upness>(guide ? 0.95f : 0.84f);
                if (tick%60u==0 || zip_ready || body.zip_started)
                    std::printf("CONTROLS_CLIMB policy=%c tick=%zu wall=%d zip=%d started=%d push=%d "
                                "locked=%d ledge=%d grounded=%d up=%.2f at=%.2f,%.2f,%.2f gap=%.2f dy=%.2f\n",
                        tower_policy,tick,wall,body.zip.has_value(),body.zip_started,zip_ready,
                        story.web_zip_locked,body.ledge.has_value(),body.grounded,static_cast<double>(upness),
                        static_cast<double>(feet[0]),static_cast<double>(feet[1]),static_cast<double>(feet[2]),
                        static_cast<double>(gap),static_cast<double>(height));
                if (body.zip || body.ledge || latched) {
                    label="tower";
                    pad={};
                    pad.sThumbLY=32767;
                    if (latched && guide && !body.zip && !body.ledge) {
                        const auto& n=*body.wall_normal;
                        const float side=-(429.5f-feet[0])*n[2]+(212.5f-feet[2])*n[0];
                        pad.sThumbLX=static_cast<SHORT>(32767.0f*std::clamp(side/30.0f,-0.29f,0.29f));
                    }
                    if (zip_ready) {
                        pad.wButtons=XINPUT_GAMEPAD_B;
                        pad.bRightTrigger=255;
                        tower_press=tick+(guide ? 16u : 9u);
                    }
                    return;
                }
                if (feet[1]>128.0f && height>21.0f) {
                    // From the first roof a short jump can enter the sphere.
                    if ((body.grounded || wall) && tick>=tower_jump+16u) tower_jump=tick+18u;
                    if (tick<tower_jump || (!wall && !body.grounded && body.air_jump_available &&
                        !body.air_jump_fired && !body.wind_up && body.vertical_speed<4.0f && tick%14u<3u))
                        pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (catch_early && feet[2]>181.0f && feet[1]<124.0f) {
                    label="tower";
                    pad={};
                    const float z=guide ? 212.5f : 202.0f;
                    aim(431.0f-feet[0],z-feet[2],1.0f);
                    pad.bLeftTrigger=255;
                    if (body.grounded && blocked>50u && tick%48u<10u) pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
            }
            // Learn the runner's direction from visible displacement. The
            // s11_venom_chase_3 bends are sharp, aiming at the current
            // position alone can pin the hero against the next facade.
            bool lead=false;
            if (extended && (escort || (goblin && style!=6)) && follow && story.world) {
                const auto* rival=story.world->entity(owner);
                lead=rival && !rival->path_graph.empty() && rival->path_graph!="s11_venom_chase_1" &&
                     (style==4 || rival->path_graph!="s11_venom_chase_2");
            }
            if (lead && !wall && gap>15.0f) {
                if (last_seen && tick>last_seen && tick-last_seen<25u) {
                    const float ax=point[0]-previous[0],az=point[2]-previous[2];
                    const float length=std::hypot(ax,az);
                    const float reach=std::min(gap*0.35f,style==4 || (goblin && style>=7) ? 18.0f : 12.0f);
                    const float ahead=std::min(reach/std::max(0.01f,length),65.0f/static_cast<float>(tick-last_seen));
                    aim(dx+ax*ahead,dz+az*ahead,1.0f);
                }
                previous=point;
                last_seen=tick;
            }
            if (body.ledge) { pad.sThumbLX=0; pad.sThumbLY=32767; return; }
            if (escaping) {
                // Keep running. Once past the interior doorway, jump the long
                // table on the west side or the low sill on the east side.
                // I/J are control runs with an earlier jump and longer hold.
                const bool early=outbound=='I' || outbound=='J';
                const float advance=feet[0]-window_mark[0];
                const bool launch=exit_leg==1 && (west_exit() ?
                    advance<(early ? 8.2f : 6.9f) && advance>0.1f :
                    advance>(early ? 34.2f : 36.2f) && advance<39.9f);
                if (tick>=jump_end && tick-jump_end>=18u && (body.grounded || wall) &&
                    (launch || blocked>34u))
                    jump_end=tick+(early ? 18u : 8u);
                if (tick<jump_end) pad.wButtons=XINPUT_GAMEPAD_A;
                return;
            }
            if (window_entry) {
                label="window";
                const auto n=body.wall_normal.value_or(Vec{0,1,0});
                // As in crawl_stick, the wall's right is up cross -normal.
                const float side=-dx*n[2]+dz*n[0];
                if (tick%60u==0)
                    std::printf("CONTROLS_WINDOW policy=%c tick=%zu wall=%d side=%.2f dy=%.2f gap=%.2f\n",
                        ascent,tick,wall,static_cast<double>(side),static_cast<double>(height),static_cast<double>(gap));
                if (wall && std::abs(n[1])<0.5f) {
                    pad.sThumbRX=0;
                    const bool across=std::abs(side)>0.38f;
                    pad.sThumbLX=across ? (side>0 ? 32767 : -32767) : 0;
                    pad.sThumbLY=across && height<12.0f ? 0 : height<-2.8f ? -32767 : 32767;
                    if (ascent=='F' && !across && height<1.4f && height>-1.0f && tick%12u<3u)
                        pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (std::abs(height)<6.0f && gap<9.0f) {
                    // Aim a little through the opening while leaving the wall.
                    aim(dx+0.17f*(room_goal[0]-point[0]),dz+0.17f*(room_goal[2]-point[2]),1.0f);
                    if (!wall && !attached && !body.grounded && !body.wind_up && body.air_jump_available &&
                        !body.air_jump_fired && body.vertical_speed<5.0f && tick%8u<4u)
                        pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (attached) {
                    pad.bRightTrigger=255;
                    if (height>3.0f) pad.wButtons=XINPUT_GAMEPAD_Y;
                } else {
                    pad.bLeftTrigger=255;
                    if (body.grounded && elapsed%60u<15u) pad.wButtons=XINPUT_GAMEPAD_A;
                }
                return;
            }
            if (crest) {
                // A and B jump away from the facade once the pickup is
                // a metre below. Stay on the wall until the crawl reaches
                // its edge. Then keep the stick pointed across the roof.
                if (tick%120u==0)
                    std::printf("CONTROLS_ROOF tick=%zu policy=%c wall=%d ground=%d air_jump=%d vy=%.2f\n",
                        tick,ascent,wall,body.grounded,body.air_jump_available,static_cast<double>(body.vertical_speed));
                if (wall) {
                    if ((*body.wall_normal)[1]>0.25f) return;
                    pad.sThumbLX=0;
                    pad.sThumbLY=32767;
                    if (blocked>120u && blocked%240u<96u)
                        pad.sThumbLX=(blocked/240u)%2u ? 24576 : -24576;
                } else if (body.grounded) {
                    if (blocked>60u && blocked%90u<18u) pad.wButtons=XINPUT_GAMEPAD_A;
                } else if (ascent=='D' && !attached && !body.wind_up && !body.zip &&
                           body.air_jump_available && !body.air_jump_fired &&
                           body.vertical_speed<6.0f && tick%10u<4u) {
                    // A directional second jump can clear a raised parapet.
                    pad.wButtons=XINPUT_GAMEPAD_A;
                }
                return;
            }
            if (hanging || tower) {
                if (tick%120u==0)
                    std::printf("CONTROLS_ASCENT tick=%zu policy=%c grounded=%d wall=%d swing=%d air_jump=%d vy=%.2f\n",
                        tick,ascent,body.grounded,wall,attached,body.air_jump_available,static_cast<double>(body.vertical_speed));
                if (wall) {
                    pad.sThumbLX=0;
                    pad.sThumbLY=32767;
                    if (blocked>120u && blocked%240u<96u)
                        pad.sThumbLX=(blocked/240u)%2u ? 24576 : -24576;
                    return;
                }
                if (attached) {
                    pad.bRightTrigger=255;
                    if (height>3.0f) pad.wButtons=XINPUT_GAMEPAD_Y;
                    return;
                }
                if (tower) {
                    // The first approach reaches the wall before the rescue
                    // prompt. A tries to latch immediately. B first uses a
                    // swing to regain height. Switch if still on the ground.
                    const bool climb=((elapsed/540u)%2u==0)==(ascent!='B');
                    if (climb) pad.bLeftTrigger=255;
                    else pad.bRightTrigger=255;
                    if (body.grounded && elapsed%60u<15u) pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                // A tries the second jump as the hanging man comes into
                // range. B launches the web earlier. On a missed approach
                // keep requesting a normal swing from below the marker.
                if (gap<0.5f) pad.sThumbLX=pad.sThumbLY=0;
                if (ascent!='B' && !body.grounded && !body.wind_up && body.air_jump_available &&
                    !body.air_jump_fired && body.vertical_speed<2.0f && gap>1.0f) {
                    pad.wButtons=XINPUT_GAMEPAD_A;
                } else if (body.grounded && elapsed%90u<15u) {
                    pad.wButtons=XINPUT_GAMEPAD_A;
                } else {
                    pad.bRightTrigger=255;
                }
                return;
            }
            if (wall) {
                // A wall stays latched with a neutral trigger. Jump off when
                // heading down or when the crawl has stopped making progress.
                if (height<-1 || (height<2 && gap>7) || blocked>65u || (follow && gap>23)) {
                    if (tick%15u<5u) pad.wButtons=XINPUT_GAMEPAD_A;
                } else {
                    pad.sThumbLX=0;
                    pad.sThumbLY=32767;
                }
                return;
            }
            if (job==Job::Tunnel) {
                if (style==9 && blocked>75u) return; // steer across to the other lane

                if (blocked>45u && blocked%60u<15u) pad.wButtons=XINPUT_GAMEPAD_A;
                if (blocked>110u) { pad.sThumbLX=(blocked/90u)%2u ? 32767 : -32767; pad.sThumbLY=0; }
                return;
            }
            if (duel && !attached && gap<3.8f && std::abs(height)<2.2f) {
                if (gap<1.25f) pad.sThumbLX=pad.sThumbLY=0;
                const auto cadence=style%2==0 || (style==9 && !escort) ? 15u : 12u;
                if (elapsed%cadence==0)
                    pad.wButtons=gap>1.6f || (elapsed/cadence)%2u ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                return;
            }
            // A visible gap on the last leg may leave no swing anchor
            // overhead. Try the ordinary two-button web zip from the air.
            if (((final_leg && style==6) || (goblin && style==8)) && !attached && !body.wind_up &&
                !body.grounded && !body.zip && gap>25 && tick%90u==0) {
                pad.wButtons=XINPUT_GAMEPAD_B;
                pad.bRightTrigger=255;
                return;
            }
            if (extended && roof && !attached && walk.rival.attack>0 && walk.hero.attack<=0 &&
                gap>3.8f && !body.wind_up && !body.ledge) {
                // Read the visible gun wind-up. Move across the line of fire.
                const float side=(elapsed/260u)%2u ? 1.0f : -1.0f;
                aim(dx-dz*side,dz+dx*side,1.0f);
                if (body.grounded) pad.wButtons=XINPUT_GAMEPAD_A;
                if (style==3 && gap<12) return;
            }
            if (extended && roof && !attached && gap<6 && height>3 && !body.grounded &&
                body.air_jump_available && !body.air_jump_fired && body.vertical_speed<4.0f) {
                if (tick%12u<3u) pad.wButtons=XINPUT_GAMEPAD_A;
                return;
            }
            if (roof && !attached && gap<3.8f && std::abs(height)<2.2f) {
                if (gap<1.25f) pad.sThumbLX=pad.sThumbLY=0;
                const auto cadence=style==3 ? 15u : style>=4 ? 12u : 20u;
                if (elapsed%cadence==0) pad.wButtons=gap>1.6f || (elapsed/cadence)%2u ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_X;
                return;
            }
            if (roof && body.grounded && gap>1.5f) {
                // S06 is fought above the street. Probe the visible floor
                // ahead and launch across a gap instead of walking off.
                const Vec ledge{feet[0]+1.7f*dx/gap,feet[1]+0.7f,feet[2]+1.7f*dz/gap};
                if (!openusm::world::ground_height(walk.collision(),ledge,feet[1]-3.0f)) {
                    pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
            }
            if (use && gap<1.35f && height>0.4f && height>=radius-0.05f) {
                if (gap<0.45f) pad.sThumbLX=pad.sThumbLY=0;
                if (body.grounded || body.wind_up) pad.wButtons=XINPUT_GAMEPAD_A;
                return;
            }
            if (approach || ramp) {
                // Stop swinging before the overpass, wait for the descent
                // and continue on foot toward the actual ambulance trigger.
                if (blocked>75u && body.grounded && blocked%60u<18u) pad.wButtons=XINPUT_GAMEPAD_A;
                return;
            }
            if (extended && job==Job::Gate && body.grounded && gap>10.0f) {
                // A rooftop parapet is common on the way out of the shop.
                if (height<-3.0f || blocked>32u) {
                    pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                if (style==4 && height<2.0f) return;
            }
            // Escaping a downward approach matters for S05 on the bridge.
            // When coming to rest above a nearby target look for an edge.
            if (height<-5 && short_walk && body.grounded && blocked>32u) {
                const float side=(blocked/90u)%2u==0 ? 1.0f : -1.0f;
                aim(-dz*side+0.2f,dx*side+0.2f,1.0f);
                if (blocked%80u<20u) pad.wButtons=XINPUT_GAMEPAD_A;
                return;
            }
            if (blocked>96u && !attached) {
                if (blocked%240u<65u) { pad.sThumbLX=(blocked/240u)%2u ? 32767 : -32767; pad.sThumbLY=0; }
                if (blocked%50u<16u) pad.wButtons=XINPUT_GAMEPAD_A;
                if (height>2 && !release) pad.bLeftTrigger=255;
                return;
            }
            // S11 checks planar distance, so keep momentum across the roofs.
            // Style 1 uses the ground-to-swing launch and a boost. Style 2
            // jumps first and releases periodically (the earlier web policy).
            const bool low_line=final_leg && (style==7 || style==9);
            const bool swing_goal=highway && gap>(jump_first ? 22.0f : low_line ? 7.0f : 14.0f);
            if (swing_goal || (roof && gap>15 && height>1)) {
                if (jump_first) {
                    if (body.grounded) {
                        if (elapsed%50u<20u) pad.wButtons=XINPUT_GAMEPAD_A;
                    } else if (elapsed%210u<180u) pad.bRightTrigger=255;
                    return;
                }
                if (tick<release_until) return;
                if (attached) {
                    const auto speed=(body.momentum[0]*dx+body.momentum[2]*dz)/gap;
                    const bool rising=final_leg && style==8 && body.vertical_speed>14 && height<0;
                    if (rising || body.swing.swing_time>1.35f || (body.swing.swing_time>0.45f && speed<1.0f)) {
                        release_until=tick+(lead ? 8u : 14u);
                        return;
                    }
                    if (!low_line && (height>8 || (lead && height>-5))) pad.wButtons=XINPUT_GAMEPAD_Y;
                    // S07, above the next roof. Use the boost at useful swing
                    // angles more often while falling behind the fleeing actor.
                    const bool high=goblin && style==9 && height<-60 && gap>70;
                    if (elapsed%(high ? 10u : final_leg && style==8 ? 15u : 35u)==0 && speed>0) pad.wButtons|=XINPUT_GAMEPAD_X;
                } else if (body.grounded && walk.grab_down) {
                    if (elapsed%20u<5u) pad.wButtons=XINPUT_GAMEPAD_A;
                    return;
                }
                pad.bRightTrigger=255;
                return;
            }
            if (height>1.5f && !attached) {
                if (body.grounded || body.wind_up) pad.wButtons=XINPUT_GAMEPAD_A;
                if (!body.grounded && body.vertical_speed<0 && height>2.5f) {
                    if (!body.air_jump_fired && tick%18u<4u) pad.wButtons=XINPUT_GAMEPAD_A;
                    if (height>5 && !release && !use) pad.bLeftTrigger=255;
                }
            }
        }
    };
