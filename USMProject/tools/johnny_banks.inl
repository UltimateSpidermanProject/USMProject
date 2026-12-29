// presentation only, for the single roaming race actor. Movement,
// script and outcome stay with ScriptActors. No state forced during a race.
struct JohnnyFlightPose {
    // bind_internal_params retains this address: keep the clock and machine
    // together at a stable address even when moving the containing RoamView.
    struct Controller {
        openusm::world::als_params::InternalInputs input;
        openusm::world::als::AnimationLogicSystem logic;

        explicit Controller(const VictimAls& data) : logic(&data.resource) {
            openusm::world::als_params::bind_internal_params(logic,&input);
            // PK_LM_STORM_RACES / JOHNNY_STORM (3): Fly's default is 0,
            // its only incoming rule at +0x16D8 is unconditional -> Fly_Idle.
            logic.set_active(openusm::retail_hash("Fly_Idle"));
        }
    };

    // Keep the old samples alive as long as the fighter can blend from them.
    // An alternate set is private to the Move role of the flying actor.
    std::shared_ptr<const ActorClipSet> original;
    std::map<std::uint32_t,std::shared_ptr<const ActorClipSet>> alternates;
    std::unique_ptr<Controller> controller;

    void stop(CityFighter& torch) {
        if (original) torch.model.actor_clips = original;
        torch.actor_step_time.reset();
        controller.reset();
    }

    void step(CityFighter& torch, const openusm::world::PathFollower* path, float dt) {
        namespace ap = openusm::world::als_params;
        if (!path || !path->flight_request()) return stop(torch);
        if (!original) original = torch.model.actor_clips;
        if (!original || !original->victim || !original->victim->resource.base) return;
        const auto& data = *original->victim;
        const auto* forward = original->get(ActorClipSet::Move);
        if (!forward || !data.decode) return;
        if (!controller) controller = std::make_unique<Controller>(data);
        auto& input = controller->input;
        auto& logic = controller->logic;
        auto& base = logic.base();
        const auto& clip = base.clip();
        const auto loop = data.loops.find(clip.anim);
        input.clip = {clip.valid,clip.time,data.length(clip.anim),loop!=data.loops.end() && loop->second};
        // INFERENCE: the preceding upright pose supplies the local axes. Use
        // the order issued by the route, before the motion controller turns.
        const float s = std::sin(torch.facing), c = std::cos(torch.facing);
        input.x_axis = {c,0,-s};
        input.z_axis = {s,0,c};
        const auto& request = *path->flight_request();
        base.set_desired_param(ap::kSpeed,request.speed);
        for (std::uint32_t i=0; i<3; ++i)
            base.set_desired_param(ap::kDesiredDir+i,request.direction[i]);
        // VERIFIED: the filters on elapsed time, speed, pitch and turn are
        // in the actor's own 0x212 records. No secondary table of thresholds.
        logic.frame_advance(dt);
        const auto* state = base.current_state();
        if (!state || state->base_layer_field_54!=0x1FE || !clip.valid) return stop(torch);
        torch.actor_step_time = clip.time;
        torch.model.actor_clips = original;
        if (openusm::retail_hash(forward->clip_name)==clip.anim) return;
        auto [it,fresh] = alternates.try_emplace(clip.anim);
        if (fresh) {
            // Decode each of the seven possible alternatives at most once.
            // Keep the verified forward clip if the bank or mesh differs.
            const auto at = data.index.find(clip.anim);
            if (at!=data.index.end()) {
                try {
                    auto pose = data.decode(at->second,torch.model);
                    if (pose && pose->frames && openusm::retail_hash(pose->clip_name)==clip.anim &&
                        pose->positions.size()==pose->frames*(forward->positions.size()/forward->frames)) {
                        auto set = std::make_shared<ActorClipSet>();
                        set->clips[ActorClipSet::Move] = std::move(*pose);
                        it->second = std::move(set);
                    }
                } catch (const std::exception&) {}
            }
        }
        if (it->second) torch.model.actor_clips = it->second;
    }
};
