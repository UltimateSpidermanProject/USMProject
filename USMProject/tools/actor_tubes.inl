// Members of App: Venom's and Carnage's tubes (tongue, tentacles, the small
// ones Carnage's script hangs from his bones) as the original draws them.
// Both editions use this file; the remastered look is remaster_symbiote.inl.

    enum class TubeKind { None, Venom, Carnage };
    static TubeKind tube_kind(const CityFighter& fighter) {
        if (fighter.venom || fighter.model.mesh_hash == openusm::retail_hash("venom")) return TubeKind::Venom;
        return fighter.model.mesh_hash == openusm::retail_hash("carnage") ? TubeKind::Carnage : TubeKind::None;
    }
    static Vec tube_mix(const Vec& a, const Vec& b, float t) {
        return {a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,a[2]+(b[2]-a[2])*t};
    }
    // Tube radius over the diameter the clip gives (render 0x5A5B10): the
    // record's radius (CH_VWR_CARNAGE +0x122A8: 0.2, his tongue 0.15) * 4.5
    // (0x9363FC) * profile 6 of the table at 0x870F34 (0x4037D0).
    static float carnage_tube_radius(bool tongue, float along) {
        static constexpr std::array<std::array<float,2>,8> profile{{{0,0.21f},{2.2f,0.2f},{2.4f,0.11f},{2.6f,0.19f},{3.8f,0.18f},
                                                                   {4.0f,0.09f},{4.25f,0.16f},{5,0}}};
        const float at = std::clamp(along,0.0f,1.0f)*profile.back()[0];
        std::size_t i = 0;
        while (i+2 < profile.size() && at > profile[i+1][0]) ++i;
        const float t = (at-profile[i][0])/(profile[i+1][0]-profile[i][0]);
        return (tongue ? 0.15f : 0.2f)*4.5f*(profile[i][1]+(profile[i+1][1]-profile[i][1])*t);
    }
    // Script CARNAGE, setup_tenticles(entity): one row per make_tenticle call
    // (bone, offset from the actor, length, 1 = fx_carn_tentacles, 2 = the other list).
    struct ScriptTube { openusm::format::CarnageTubeBone bone; Vec offset; float length; int list; };
    using TubeBone = openusm::format::CarnageTubeBone;
    static constexpr std::array<ScriptTube,20> kScriptTubes{{
        {TubeBone::RCalf,{0.75f,2,-1.4f},0.5f,1},{TubeBone::LCalf,{-2,1,-1.4f},0.5f,2},
        {TubeBone::RCalf,{0.75f,1.5f,-1.4f},0.25f,2},{TubeBone::LCalf,{-3,1.5f,-1.4f},0.25f,1},
        {TubeBone::RHand,{0.75f,2.5f,-1.4f},0.3f,1},{TubeBone::LHand,{-2,1.5f,-1.4f},0.4f,2},
        {TubeBone::RClavicle,{0.6f,1.5f,-0.5f},0.6f,1},{TubeBone::LClavicle,{-0.75f,2,-0.5f},0.75f,2},
        {TubeBone::Spine2,{0.5f,1.8f,-1},0.5f,1},{TubeBone::Spine2,{-0.75f,2,-1},0.4f,2},
        {TubeBone::Spine1,{0.4f,1.5f,-0.6f},0.4f,1},{TubeBone::Spine1,{-0.75f,2,-0.4f},0.35f,2},
        {TubeBone::Spine,{0.3f,1.5f,-0.2f},0.3f,1},{TubeBone::Spine,{-0.75f,2,-0.4f},0.3f,2},
        {TubeBone::RUpperArm,{0.6f,1.5f,-0.3f},0.5f,1},{TubeBone::LUpperArm,{-0.75f,2,-0.5f},0.4f,2},
        {TubeBone::RUpperArm,{0.6f,1.5f,0},0.3f,2},{TubeBone::LUpperArm,{-0.75f,2,0},0.2f,1},
        {TubeBone::Head,{0,1.5f,0},0.4f,1},{TubeBone::Head,{-0.5f,2,0},0.3f,2}}};
    // NATIVE: the spikes an attack raises. Root and direction in the actor's
    // space at rest, from the bone.
    struct Spike { TubeBone bone; Vec root, toward; };
    static constexpr std::array<Spike,18> kSpikes{{
        {TubeBone::RHand,{0.02f,0.05f,-0.02f},{0.8f,0.6f,-0.5f}},{TubeBone::RHand,{0.02f,0.13f,-0.02f},{0.9f,0.5f,-0.2f}},
        {TubeBone::RHand,{0.02f,0.21f,-0.02f},{0.8f,0.6f,-0.7f}},{TubeBone::LHand,{-0.02f,0.05f,-0.02f},{-0.8f,0.6f,-0.5f}},
        {TubeBone::LHand,{-0.02f,0.13f,-0.02f},{-0.9f,0.5f,-0.2f}},{TubeBone::LHand,{-0.02f,0.21f,-0.02f},{-0.8f,0.6f,-0.7f}},
        {TubeBone::RUpperArm,{0.04f,0.02f,0},{0.8f,0.8f,-0.2f}},{TubeBone::RUpperArm,{0.04f,-0.08f,-0.02f},{0.9f,0.5f,-0.5f}},
        {TubeBone::LUpperArm,{-0.04f,0.02f,0},{-0.8f,0.8f,-0.2f}},{TubeBone::LUpperArm,{-0.04f,-0.08f,-0.02f},{-0.9f,0.5f,-0.5f}},
        {TubeBone::RClavicle,{0.08f,0.04f,-0.06f},{0.4f,0.9f,-0.6f}},{TubeBone::LClavicle,{-0.08f,0.04f,-0.06f},{-0.4f,0.9f,-0.6f}},
        {TubeBone::Spine2,{0.06f,0.06f,-0.10f},{0.3f,0.5f,-0.9f}},{TubeBone::Spine2,{-0.06f,0.06f,-0.10f},{-0.3f,0.5f,-0.9f}},
        {TubeBone::Spine1,{0.05f,0.04f,-0.10f},{0.2f,0.3f,-1}},{TubeBone::Spine1,{-0.05f,0.04f,-0.10f},{-0.2f,0.3f,-1}},
        {TubeBone::RCalf,{0.02f,-0.05f,-0.03f},{0.6f,0.5f,-0.8f}},{TubeBone::LCalf,{-0.02f,-0.05f,-0.03f},{-0.6f,0.5f,-0.8f}}}};
    // make_tenticle fixes both ends once, in world space, when the actor
    // appears: D = unit(actor + offset - bone), from bone + D*length/8 to
    // bone + D*length*9/8, then set_parent(bone). INFERENCE: the actor stands
    // unrotated in the first frame of his idle clip.
    static std::vector<Vec> script_tube_ends(const openusm::format::PcanimPreview& rest) {
        std::vector<Vec> out;
        if (rest.script_tube_bones.empty()) return out;
        const auto add = [&](TubeBone bone, const Vec& from_bone) {
            const auto& m = rest.script_tube_bones.front()[static_cast<std::size_t>(bone)];
            Vec local{};
            for (std::size_t i = 0; i < 3; ++i)
                local[i] = from_bone[0]*m[i*4]+from_bone[1]*m[i*4+1]+from_bone[2]*m[i*4+2];
            out.push_back(local);
        };
        for (const auto& tube : kScriptTubes) {
            const auto& m = rest.script_tube_bones.front()[static_cast<std::size_t>(tube.bone)];
            const auto d = unit(Vec{tube.offset[0]-m[12],tube.offset[1]-m[13],tube.offset[2]-m[14]});
            for (const float reach : {tube.length*0.125f,tube.length*1.125f})
                add(tube.bone,{d[0]*reach,d[1]*reach,d[2]*reach});
        }
        for (const auto& spike : kSpikes) {
            const auto d = unit(spike.toward);
            add(spike.bone,spike.root);
            add(spike.bone,{spike.root[0]+d[0],spike.root[1]+d[1],spike.root[2]+d[2]});
        }
        return out;
    }
    static std::vector<Vec> script_tubes_at(const openusm::format::PcanimPreview& clip, const std::vector<Vec>& local, float cursor) {
        std::vector<Vec> out;
        if (clip.script_tube_bones.empty()) return out;
        const auto a = std::min(static_cast<std::size_t>(std::max(0.0f,cursor)),clip.script_tube_bones.size()-1);
        const auto b = std::min(a+1,clip.script_tube_bones.size()-1);
        const float t = std::clamp(cursor-static_cast<float>(a),0.0f,1.0f);
        for (std::size_t i = 0; i < local.size(); ++i) {
            const auto bone = static_cast<std::size_t>(i/2 < kScriptTubes.size() ? kScriptTubes[i/2].bone : kSpikes[i/2-kScriptTubes.size()].bone);
            Vec p{};
            for (const auto& [frame, weight] : {std::pair{a,1-t},std::pair{b,t}}) {
                const auto& m = clip.script_tube_bones[frame][bone];
                for (std::size_t k = 0; k < 3; ++k)
                    p[k] += weight*(local[i][0]*m[k]+local[i][1]*m[4+k]+local[i][2]*m[8+k]+m[12+k]);
            }
            out.push_back(p);
        }
        return out;
    }
    template<class World>
    static void pose_script_tubes(CityFighter& fighter, const openusm::format::PcanimPreview& current, float cursor,
                                  const openusm::format::PcanimPreview* prior, float prior_cursor, float blend, const World& world) {
        if (fighter.script_tubes_local.empty()) {
            const auto* idle = fighter.model.actor_clips ? fighter.model.actor_clips->get(ActorClipSet::Idle) : nullptr;
            fighter.script_tubes_local = script_tube_ends(idle && !idle->script_tube_bones.empty() ? *idle : current);
        }
        auto points = script_tubes_at(current,fighter.script_tubes_local,cursor);
        if (points.empty()) return;  // the last pose stays
        if (prior && blend < 1)
            if (const auto before = script_tubes_at(*prior,fighter.script_tubes_local,prior_cursor); before.size() == points.size())
                for (std::size_t i = 0; i < points.size(); ++i) points[i] = tube_mix(before[i],points[i],blend);
        for (auto& p : points) p = world(p);
        fighter.script_tubes = std::move(points);
    }
    // Venom and Carnage as campaign actors: the clip carries their tubes too.
    template<class World>
    static void pose_actor_tubes(CityFighter& fighter, const openusm::format::PcanimPreview* current, float cursor, float blend,
                                 const World& world) {
        if (tube_kind(fighter) == TubeKind::None || !current) return;
        const auto* prior = blend < 1 ? fighter.actor_previous : nullptr;
        const auto sample = [](const openusm::format::PcanimPreview* clip, float at) {
            openusm::format::PcanimTentacleFrame out{};
            if (!clip || clip->tentacles.empty()) return out;
            const auto a = std::min(static_cast<std::size_t>(std::max(0.0f,at)),clip->tentacles.size()-1);
            const auto b = std::min(a+1,clip->tentacles.size()-1);
            const float t = std::clamp(at-static_cast<float>(a),0.0f,1.0f);
            out = clip->tentacles[a];
            for (std::size_t i = 0; i < out.size(); ++i) {
                out[i].diameter += (clip->tentacles[b][i].diameter-out[i].diameter)*t;
                for (std::size_t j = 0; j < out[i].points.size(); ++j)
                    out[i].points[j] = tube_mix(out[i].points[j],clip->tentacles[b][i].points[j],t);
            }
            return out;
        };
        auto pose = sample(current,cursor);
        if (prior) {
            const auto before = sample(prior,fighter.actor_previous_frame);
            for (std::size_t i = 0; i < pose.size(); ++i) {
                for (std::size_t j = 0; j < pose[i].points.size(); ++j)
                    pose[i].points[j] = current->tentacles.empty() ? before[i].points[j] : prior->tentacles.empty() ? pose[i].points[j] :
                        tube_mix(before[i].points[j],pose[i].points[j],blend);
                pose[i].diameter = before[i].diameter+(pose[i].diameter-before[i].diameter)*blend;
            }
        }
        for (auto& tube : pose)
            for (auto& p : tube.points) p = world(p);
        fighter.tentacles = pose;
        if (tube_kind(fighter) == TubeKind::Carnage)
            pose_script_tubes(fighter,*current,cursor,prior,fighter.actor_previous_frame,blend,world);
    }
    // Everyone on screen who has tubes.
    template<class Use>
    void each_tube_fighter(const Use& use) const {
        if (!city) return;
        const auto one = [&](const CityFighter& fighter, bool parked = false) {
            const auto kind = tube_kind(fighter);
            if (kind != TubeKind::None && fighter.part < scene.parts.size() &&
                (scene.parts[fighter.part].visible || parked)) use(fighter,kind);
        };
        one(city->hero);
        one(city->rival);
        for (const auto& fighter : city->extra_fighters) if (fighter.shown) one(fighter);
        if (city->igc) {
            const auto& cut = *city->igc;
            for (std::size_t i=0; i<cut.cast.size() && i<cut.poses.size(); ++i)
                if (cut.poses[i]) one(cut.cast[i].fighter,cut.parked[i]);
        }
    }
    std::uint8_t tube_cast_list(const CityFighter& fighter, const std::vector<std::uint8_t>& cast) const {
        // Detached cutscene tentacles appear in the environment panel.
        // For visible actors, honor the same panel mask as their body.
        return fighter.part < cast.size() && scene.parts[fighter.part].visible ? cast[fighter.part] : 0;
    }
#ifdef OPENUSM_HAS_VULKAN
    // The model viewer's small tubes, as retail draws them: num_sides 2 (a flat strip), radius
    // length/4, 0.96 tiles along, the list played from a random frame (random_frame).
    // INFERENCE: 30 frames a second, and the strip's own turn about its axis.
    template<class Blended>
    void script_tube_geometry(const Blended& blended) const {
        if (wire || !textured) return;
        const auto strips = [&](const std::vector<Vec>& ends) {
            for (std::size_t i = 0; i < kScriptTubes.size() && i*2+1 < ends.size(); ++i) {
                const auto& frames = scene.carnage_tube_frames[static_cast<std::size_t>(kScriptTubes[i].list-1)];
                if (frames.empty()) continue;
                const auto &root = ends[i*2], &tip = ends[i*2+1];
                const auto d = unit(Vec{tip[0]-root[0],tip[1]-root[1],tip[2]-root[2]});
                const auto side = unit(cross(d,std::abs(d[1]) < 0.95f ? Vec{0,1,0} : Vec{1,0,0}));
                const float half = kScriptTubes[i].length*0.25f*std::sqrt(dot(Vec{tip[0]-root[0],tip[1]-root[1],tip[2]-root[2]},
                    Vec{tip[0]-root[0],tip[1]-root[1],tip[2]-root[2]}))/kScriptTubes[i].length;
                const auto slot = frames[static_cast<std::size_t>(GetTickCount64()*30/1000+i*7)%frames.size()];
                const auto corner = [&](const Vec& p, float s, float v) {
                    return Vertex{p[0]+side[0]*half*s,p[1]+side[1]*half*s,p[2]+side[2]*half*s,0xffffffffu,s*0.5f+0.5f,v}; };
                const std::array quad{corner(tip,-1,0),corner(tip,1,0),corner(root,-1,0.96f),corner(root,1,0.96f)};
                blended(quad.data(),quad.size(),std::optional<std::size_t>{slot},true,true);
            }
        };
        if (city) {
            each_tube_fighter([&](const CityFighter& fighter, TubeKind kind) {
                if (kind == TubeKind::Carnage) strips(fighter.script_tubes);
            });
        } else if (scene.animation && animation_frame < scene.animation->script_tube_bones.size() && !scene.parts.empty() &&
                   scene.parts.front().visible) {
            auto ends = script_tubes_at(*scene.animation,script_tube_ends(*scene.animation),static_cast<float>(animation_frame));
            for (auto& p : ends)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    p[axis] = static_cast<float>((static_cast<double>(p[axis])-scene.center[axis])/scene.scale);
            strips(ends);
        }
    }
#endif
