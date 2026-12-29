        // optional observer in update_scripted_campaign. Only the
        // hidden S07 control probe that explicitly requested rescue tracing.
        const auto test_fall_sample=[&](const char* sample_site) {
            if (!options.hidden || !options.honest_controls || !campaign.chapter ||
                std::string_view(campaign.chapter->script)!="s07_gg_vs_spidey") return;
            static const bool test_trace_fall=[] {
                const char* mode=std::getenv("OPENUSM_TEST_RESCUE");
                return mode && std::string_view(mode)=="trace";
            }();
            if (!test_trace_fall) return;
            const auto cp_at_sample=story_checkpoint().value_or(-1.0f);
            if (cp_at_sample<2.99f) return;
            const auto* subject=world.entity(campaign.rival_entity);
            if (!subject) return;
            const auto& foe=walk.rival;
            const auto& feet_at_sample=foe.body.position;
            const auto& pose_at_sample=subject->position;
            // Cap the log even when a whole fight is played in JH.
            static std::size_t test_trace_rows=0;
            if (test_trace_rows>=900u && campaign.mission_vm_frames%120u!=0u &&
                feet_at_sample[1]>=-0.01f && pose_at_sample.y>=-0.01f) return;
            if (++test_trace_rows>1800u) return;
            const auto* way_at_sample=campaign.actors.path_of(campaign.rival_entity);
            const auto trace_floor=[&](float x,float y,float z) {
                return mw::ground_height(walk.collision(),{x,y,z},-12.0f).value_or(-999.0f);
            };
            const auto as_d=[](float f) { return static_cast<double>(f); };
            const auto hp_at_sample=subject->ifc.find(mw::script_string_hash(std::string("HIT_POINTS")));
            std::printf("CONTROLS_FALL vm=%zu site=%s cp=%.1f owner=%u machine=%s graph=%s "
                        "path=%d node=%zu wait=%d left=%d leap=%d origin_y=%.4f "
                        "entity=%.4f,%.4f,%.4f feet=%.4f,%.4f,%.4f vy=%.4f grounded=%d in_limbo=%d "
                        "body_floor=%.4f path_floor=%.4f street=%.4f hp=%d vm_hp=%.2f\n",
                campaign.mission_vm_frames,sample_site,as_d(cp_at_sample),static_cast<unsigned>(campaign.rival_entity),
                subject->base_machines.empty() ? "-" : subject->base_machines.back().c_str(),
                subject->path_graph.c_str(),way_at_sample && !way_at_sample->done(),
                way_at_sample ? way_at_sample->node().value_or(0) : std::size_t{0},
                way_at_sample && way_at_sample->waiting(),way_at_sample && way_at_sample->left(),
                way_at_sample && way_at_sample->leaping(),as_d(foe.origin_y),
                as_d(pose_at_sample.x),as_d(pose_at_sample.y),as_d(pose_at_sample.z),
                as_d(feet_at_sample[0]),as_d(feet_at_sample[1]),as_d(feet_at_sample[2]),
                as_d(foe.body.vertical_speed),foe.body.grounded,foe.in_limbo,
                as_d(trace_floor(feet_at_sample[0],feet_at_sample[1]+(foe.body.grounded ? 0.25f : 0.002f),feet_at_sample[2])),
                as_d(mw::ground_height(walk.collision(),{pose_at_sample.x,pose_at_sample.y+0.5f,pose_at_sample.z},
                                       pose_at_sample.y-3.0f).value_or(-999.0f)),
                as_d(trace_floor(feet_at_sample[0],3.0f,feet_at_sample[2])),foe.health,
                hp_at_sample==subject->ifc.end() ? -1.0 : as_d(hp_at_sample->second));
        };
