        // V07 pursuit test. Read-only observations of Electro's PC path
        // and Venom's movement. Only simulated controller input is changed.
        struct ElectroPadAudit {
            enum class Plan { Off, Trace, Tower, Lane, Boost, Crawl, Late };
            static Plan policy() {
                const auto* value=std::getenv("OPENUSM_TEST_ELECTRO");
                if (!value) return Plan::Off;
                const std::string_view key=value;
                if (key=="trace") return Plan::Trace;
                if (key=="tower") return Plan::Tower;
                if (key=="lane") return Plan::Lane;
                if (key=="boost") return Plan::Boost;
                if (key=="crawl") return Plan::Crawl;
                if (key=="late") return Plan::Late;
                return Plan::Off;
            }
            Plan plan=policy();
            std::size_t node=0, pulse=0, aligned=0;
            bool steering=false, wall=false, edge=false, winding=false;
            bool flight=false, landed=false, held=false;
            Vec normal{};
            float lead=0;
            void observe(const CityWalk& walk,const CampaignView& story,std::size_t tick) {
                if (plan==Plan::Off || !story.rival_entity) return;
                const auto* enemy=story.world->entity(story.rival_entity);
                if (!enemy || enemy->path_graph!="v07_electro_path01") return;
                const auto* route=story.actors.path_of(story.rival_entity);
                if (!route || route->done()) return;
                const auto before=node;
                node=route->node().value_or(0);
                const auto& body=walk.hero.body;
                const auto& at=body.position;
                const auto& goal=walk.rival.body.position;
                lead=at[1]-goal[1];
                normal=body.wall_normal.value_or(Vec{});
                wall=body.wall_normal.has_value() && std::abs(normal[1])<0.25f;
                edge=body.ledge.has_value();
                const bool flying_before=flight;
                flight=body.wall_flight();
                winding=body.wind_up && (body.wind_up->type==17 || body.wind_up->type==18);
                landed=body.grounded;
                held=body.ability_held;
                const float up=walk.hero.world_stick ? (*walk.hero.world_stick)[1] : 0.0f;
                if (wall && !edge && !winding && up>0.85f) ++aligned;
                else aligned=0;
                // PC nodes 52..62 approach and ascend MH. Hand back control
                // at the crest, before the dive through the next blocks.
                const bool early=plan==Plan::Lane || plan==Plan::Boost;
                const bool in_zone=early ? at[2]<736.0f : at[2]<691.0f;
                steering=plan!=Plan::Trace && node>=52 && node<=62 &&
                         (plan!=Plan::Late || node>=58) && in_zone;
                if (flying_before!=flight || before!=node || (node>=52 && node<=65 && tick%120u==0)) {
                    std::printf("CONTROLS_ELECTRO tick=%zu plan=%u node=%zu drive=%d "
                                "at=%.2f,%.2f,%.2f target=%.2f,%.2f,%.2f dist3=%.2f "
                                "wall=%d up=%.2f ledge=%d wind=%d flight=%d jump=%u vy=%.2f hp=%d\n",
                                tick,static_cast<unsigned>(plan),node,int(steering),
                                double(at[0]),double(at[1]),double(at[2]),
                                double(goal[0]),double(goal[1]),double(goal[2]),
                                double(std::hypot(at[0]-goal[0],lead,at[2]-goal[2])),
                                int(wall),double(up),int(edge),int(winding),int(flight),
                                unsigned(body.jump_type),double(body.vertical_speed),int(walk.hero.health));
                }
            }
        };
        ElectroPadAudit electro;
        void electro_drive(XINPUT_GAMEPAD& input,const Vec& feet,float heading,std::size_t tick) {
            using Plan=ElectroPadAudit::Plan;
            auto& e=electro;
            // The SCN has a setback at y=40.2 and another at y=115.2.
            // Both upper sections have the same front face near x=-125.55.
            const bool central=e.plan==Plan::Boost || e.plan==Plan::Lane;
            const float lane=central ? -125.55f : -134.5f;
            input.wButtons=0;
            input.sThumbLX=input.sThumbLY=0;
            input.bRightTrigger=input.bLeftTrigger=0;
            const bool ready=!e.held && (!e.pulse || tick-e.pulse>=96u);
            if (e.edge || e.wall || e.winding || e.flight) {
                input.bLeftTrigger=e.flight ? 0 : 255;
                if (e.wall && !e.edge && !e.winding && (feet[1]>167.0f || e.lead>56.0f)) return;
                input.sThumbLY=32767;
                if (e.wall && !e.edge && !e.winding) {
                    const float sideways=(feet[0]-lane)*e.normal[2]+(664.0f-feet[2])*e.normal[0];
                    input.sThumbLX=static_cast<SHORT>(32767.0f*std::clamp(sideways/15.0f,-0.28f,0.28f));
                    if (e.plan!=Plan::Crawl && ready && e.aligned>=8 && feet[1]<149.0f &&
                        e.lead<24.0f && feet[2]<691.0f) e.pulse=tick;
                }
            } else {
                turn_stick(input,feet,Vec{lane,feet[1],664.0f},heading,0.1f);
                if (feet[2]<691.0f) input.bLeftTrigger=255;
                if (e.landed && feet[2]>697.0f && e.plan==Plan::Boost && ready) e.pulse=tick;
                if (e.landed && e.plan==Plan::Lane && feet[2]>697.0f && tick%80u<20u)
                    input.wButtons=XINPUT_GAMEPAD_A;
            }
            if (e.pulse && tick-e.pulse<42u) input.bRightTrigger=255;
            if (e.pulse && e.pulse==tick)
                std::printf("CONTROLS_ELECTRO_RT tick=%zu node=%zu wall=%d at=%.2f,%.2f,%.2f\n",
                            tick,e.node,int(e.wall),double(feet[0]),double(feet[1]),double(feet[2]));
        }
