// NATIVE. Photograph each legal outfit at two points of its
// walk cycle, plus the same views of an empty street. The mask comparison is
// outside the game. Print per-piece vertex bounds before rasterization.
template <typename Shot>
void probe_il_pedestrians(const Shot& shot, std::size_t count) {
    auto& walk = *city;
    const auto ground = traffic_floor({-832.55f,1,-173});
    if (!ground) fail("No IL floor for pedestrian close-ups");
    const Vec at{-832.55f,*ground,-173};
    for (const int side : {1,-1}) {
        const std::string angle = side > 0 ? "front" : "back";
        const Vec eye{at[0],at[1]+1.0f,at[2]+static_cast<float>(side)*1.95f};
        probe_camera = std::array<Vec,2>{eye,Vec{0,0,-static_cast<float>(side)}};
        pose_city_pedestrians();
        shot("il-ped-"+angle+"-empty");
        for (std::size_t slot = 0; slot < count; ++slot) {
            const auto& person = walk.people[slot];
            auto& actor = walk.population.at(slot);
            actor.active = true;
            actor.female = person.sex != 0;
            actor.position = at;
            actor.facing = 0;
            actor.clip = person.sex ? openusm::world::peds::Clip::walk_f1 : openusm::world::peds::Clip::walk;
            actor.clip_time = side > 0 ? 0.18f : 0.56f;
            pose_city_pedestrians();
            const auto& part = scene.parts.at(person.part);
            const auto& model = walk.pedestrian_models.at(person.model);
            if (!part.visible || !part.vertex_count || model.parts.empty()) fail("Missing pedestrian geometry");
            std::printf("IL_PED view=%s slot=%zu model=%zu sex=%zu pieces=%zu verts=%zu ifl=",
                        angle.c_str(),slot,person.model,person.sex,model.parts.size(),part.vertex_count);
            for (const auto frame : person.section_frames) std::printf("%u,",static_cast<unsigned>(frame));
            std::size_t total = 0;
            for (const auto& slice : model.parts) {
                Vec lo{100,100,100}, hi{-100,-100,-100};
                if (!slice.vertex_count || slice.first_vertex+slice.vertex_count > part.vertex_count)
                    fail("IL pedestrian slice outside its part");
                total += slice.vertex_count;
                for (std::size_t i = 0; i < slice.vertex_count; ++i) {
                    const auto& v = scene.vertices.at(part.first_vertex+slice.first_vertex+i);
                    const Vec p{v.x-at[0],v.y-at[1],v.z-at[2]};
                    for (std::size_t j = 0; j < 3; ++j) {
                        if (!std::isfinite(p[j])) fail("Invalid pedestrian pose");
                        lo[j] = std::min(lo[j],p[j]);
                        hi[j] = std::max(hi[j],p[j]);
                    }
                }
                std::printf(" %zu[X%.3f..%.3f Y%.3f..%.3f Z%.3f..%.3f]",slice.vertex_count,
                            static_cast<double>(lo[0]),static_cast<double>(hi[0]),static_cast<double>(lo[1]),
                            static_cast<double>(hi[1]),static_cast<double>(lo[2]),static_cast<double>(hi[2]));
            }
            std::puts("");
            if (total != part.vertex_count) fail("Incomplete pedestrian geometry");
            shot("il-ped-"+angle+"-"+std::to_string(person.model));
            actor.active = false;
        }
        probe_camera.reset();
    }
}

// NATIVE. Hidden --event-probe traffic with OPENUSM_TEST_IL.
// Stage an empty junction from the authored graph. Advance the viewer's
// normal driver, then photograph the measured pose. No gameplay override.
template <typename Tick, typename Place, typename Shot>
void probe_street_il(const Tick& tick, const Place& place, const Shot& shot) {
    namespace ow = openusm::world;
    auto& walk = *city;
    walk.roam->only_event = "none";
    constexpr std::size_t source = 1330;
    const auto& graph = walk.traffic_graph;
    const auto& lane = graph.lanes.at(source);
    const auto weights = ow::traffic_junction_weights(graph,source);
    if (lane.nodes.size() < 2 || lane.end_intersection != 326 || weights.plus_one <= 0 || weights.plus_two <= 0 ||
        ow::traffic_next_lane(graph,source,ow::TrafficTurn::plus_one) != 1368 ||
        ow::traffic_next_lane(graph,source,ow::TrafficTurn::plus_two) != 1372) fail("Unexpected IL traffic graph");
    const auto start = lane.nodes.back();
    const auto before = lane.nodes[lane.nodes.size()-2];
    const Vec above{start[0]+5,start[1]+9,start[2]+7};
    place(above);
    for (int i = 0; i < 120; ++i) {
        walk.hero.body.position = above;
        walk.hero.body.vertical_speed = 0;
        tick();
    }
    if (walk.roam->city->mission()) fail("IL probe needs the free city");
    const auto old_people = walk.people;
    const auto old_population = walk.population;
    const auto old_traffic = walk.traffic;
    for (auto& car : walk.traffic) car.active = false;
    for (std::size_t slot = 0; slot < walk.people.size(); ++slot) walk.population.at(slot).active = false;
    for (std::size_t model = 0; model < 2; ++model) walk.traffic[model].model = model;
    // One legal combination per serialized model, including models absent
    // from this run's normal 10-person pool. Prefer the actual pool's IFL.
    std::size_t count = 0;
    std::set<std::size_t> seen;
    for (std::size_t sex = 0; sex < walk.pedestrian_variants.size(); ++sex) {
        const auto& variants = walk.pedestrian_variants[sex];
        for (const auto& variant : variants.table.variants) {
            const auto pick = openusm::format::apply_entity_variant(variant,[] { return 0u; });
            const auto model = variants.model_by_meshes.at(pick.meshes);
            if (!seen.insert(model).second) continue;
            auto& person = walk.people.at(count++);
            person.model = model;
            person.sex = sex;
            person.dressed = true;
            person.section_frames = pick.section_frames;
            for (const auto& existing : old_people)
                if (existing.model == model && existing.dressed) { person.section_frames = existing.section_frames; break; }
        }
    }
    if (count != walk.pedestrian_models.size()) fail("Missing IL pedestrian combinations");
    apply_scene(stream_city(walk,options.texture_mode));
    pose_city_pedestrians();
    const auto take_photo = [&](const std::string& label, const Vec& eye, const Vec& target) {
        probe_camera = std::array<Vec,2>{eye,unit(Vec{target[0]-eye[0],target[1]-eye[1],target[2]-eye[2]})};
        shot(label);
        probe_camera.reset();
    };
    const auto road = traffic_floor(start);
    if (!road) fail("IL lane has no floor");
    const auto pivot_at = [&](const CityTrafficCar& car, std::size_t wheel) {
        const auto local = traffic_rotate(walk.traffic_models[car.model].wheel_pivots[wheel],car.yaw);
        return Vec{car.position[0]+local[0],car.position[1]+local[1],car.position[2]+local[2]};
    };
    for (std::size_t model = 0; model < 2; ++model) {
        auto& car = walk.traffic[model];
        const auto instance_part = car.part;
        for (const auto turn : {ow::TrafficTurn::plus_one,ow::TrafficTurn::plus_two}) {
            const auto next = *ow::traffic_next_lane(graph,source,turn);
            car = {};
            car.part = instance_part;
            car.model = model;
            car.active = car.planned = true;
            car.lane = source;
            car.segment = lane.nodes.size()-1;
            car.planned_turn = turn;
            car.planned_lane = car.junction_target = next;
            car.yaw = std::atan2(start[0]-before[0],start[2]-before[2]);
            car.position = {start[0],*road,start[2]};
            car.ground_offset = *road-start[1];
            car.speed = 5;
            CityTrafficCar best = car;
            float depth = -100;
            int best_step = -1, over = 0;
            std::size_t wheel = 0;
            // ILR066 / ILR067: str_sidewalk_curb reaches x=-835,z=-175,
            // the sidewalk starts 0.4 m inside. The depth is a projection,
            // not a wheel mesh contact. The offline checker uses triangles.
            for (int i = 0; i < 120*20 && !car.crossings; ++i) {
                advance_city_traffic(car,1.0f/120);
                for (std::size_t w = 0; w < 4; ++w) {
                    const auto pos = pivot_at(car,w);
                    if (pos[0] < -840 || pos[2] > -170) continue;
                    const float inside = std::min(-835-pos[0],pos[2]+175);
                    if (inside > 0.4f) ++over;
                    if (inside > depth) { depth = inside; best_step = i; best = car; wheel = w; }
                }
            }
            if (!car.crossings || car.lane != next || best_step < 0) fail("IL traffic fixture did not cross");
            car = best;
            pose_city_traffic();
            const auto p = pivot_at(car,wheel);
            const auto support = traffic_floor({p[0],start[1],p[2]});
            const auto& offsets = walk.traffic_models[model].wheel_offsets;
            const auto begin = scene.parts.at(car.part).first_vertex;
            float lowest = 1000;
            for (auto k = offsets[wheel]; k < offsets[wheel+1]; ++k)
                lowest = std::min(lowest,scene.vertices.at(begin+k).y);
            const auto& view_pose = walk.camera.rig.view();
            const Vec center{car.position[0],car.position[1]+walk.traffic_models[model].origin_height,car.position[2]};
            const auto mode = ow::traffic_motion_mode(center,view_pose.eye,view_pose.forward,walk.traffic_physics_radius);
            const auto f = [](float x) { return static_cast<double>(x); };
            std::printf("IL_WHEEL lane=%zu to=%zu turn=%d model=%zu wheel=%zu step=%d mode=%d yaw=%.6f pos=%.6f,%.6f,%.6f "
                        "pivot=%.6f,%.6f,%.6f low=%.6f support=%.6f depth=%.6f over=%d\n",
                        source,next,static_cast<int>(turn),model,wheel,best_step,static_cast<int>(mode),f(car.yaw),
                        f(car.position[0]),f(car.position[1]),f(car.position[2]),f(p[0]),f(p[1]),f(p[2]),
                        f(lowest),f(support.value_or(-1000)),f(depth),over);
            const auto label = "il-"+std::to_string(next)+"-"+std::to_string(model);
            const auto eye = traffic_rotate({walk.traffic_models[model].wheel_pivots[wheel][0] < 0 ? -2.2f : 2.2f,1.1f,-0.6f},car.yaw);
            take_photo(label+"-wheel",{p[0]+eye[0],p[1]+eye[1],p[2]+eye[2]},p);
            take_photo(label+"-lane",{center[0]-1,center[1]+6,center[2]-1},center);
            car.active = false;
        }
    }
    pose_city_traffic();
    probe_il_pedestrians(shot,count);
    walk.traffic = old_traffic;
    walk.people = old_people;
    walk.population = old_population;
    apply_scene(stream_city(walk,options.texture_mode));
    pose_city_traffic();
    pose_city_pedestrians();
}
