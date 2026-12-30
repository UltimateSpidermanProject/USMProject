// Members of App: real lamps in place of the light the retail districts paint
// (cones over bollards and marquees, splashes in front of shops), and the lights
// of cars and patrols. NATIVE: only the remastered picture; remaster_light.inl
// asks for them and vulkan_enhanced.inl draws them.

    using Lamp = openusm::render::PointLight;
    // `color` is what the lamp leaves on the spot it was painted for at full night.
    std::vector<Lamp> beam_lamps;
    struct BeamCar { float speed = 0, brake = 0; };
    std::vector<BeamCar> beam_cars;  // by car in the street
    float beam_seconds = 0, beam_dark = 1;
    float beam_far = 115, beam_far_at = -1;  // how far painted lamps are real ones, and when that was
    Vec beam_eye{};

    static Vec beam_unit(const Vec& v) {
        const float l = std::sqrt(std::max(dot(v,v),1e-12f));
        return {v[0]/l,v[1]/l,v[2]/l};
    }
    static Vec beam_add(const Vec& a, const Vec& b, float t) { return {a[0]+b[0]*t,a[1]+b[1]*t,a[2]+b[2]*t}; }
    static Vec beam_from(const Vec& a, const Vec& b) { return {b[0]-a[0],b[1]-a[1],b[2]-a[2]}; }
    // A lamp whose glass has radius `glass`, lighting `target` at `length` metres.
    static Lamp beam_make(const Vec& glass_at, const Vec& axis, float half_angle, float glass, float length, float reach, const Vec& tint, float target) {
        Lamp lamp;
        lamp.axis = {axis[0],axis[1],axis[2]};
        lamp.edge = std::cos(half_angle);
        lamp.lens = std::min(glass/std::tan(half_angle),12.0f);
        const auto apex = beam_add(glass_at,axis,-lamp.lens);
        lamp.place = {apex[0],apex[1],apex[2]};
        lamp.reach = lamp.lens+reach;
        const float left = 1-(lamp.lens+length)/lamp.reach, scale = target/std::max(left*left,0.05f);
        for (std::size_t i = 0; i < 3; ++i) lamp.color[i] = tint[i]*scale;
        lamp.beam = 0.10f/(std::max(glass,0.05f)*scale);
        return lamp;
    }
    static bool beam_paint(const Batch& batch) {
        return light_has(batch.diffuse_name,{"streetlamp_cone","ltc_lightspot","ltc_lightflare"}) ||
               light_has(batch.material_name,{"generic_white_add","streetlamp_cone"});
    }
    struct BeamShape {  // one connected piece of painted light
        std::vector<Vertex> corners;
        std::array<Vertex,3> first{};
    };
    static std::vector<BeamShape> beam_pieces(const Scene& scene, const Batch& batch) {
        std::vector<std::size_t> group(batch.count/3);
        for (std::size_t i = 0; i < group.size(); ++i) group[i] = i;
        const auto root = [&](std::size_t i) { while (group[i] != i) i = group[i] = group[group[i]]; return i; };
        std::map<std::array<long,3>,std::size_t> seen;
        for (std::size_t i = 0; i < group.size()*3; ++i) {
            const auto& v = scene.vertices[scene.indices[batch.first+i]];
            const auto [at, fresh] = seen.emplace(std::array<long,3>{std::lround(v.x*50),std::lround(v.y*50),std::lround(v.z*50)},i/3);
            if (!fresh) group[root(i/3)] = root(at->second);
        }
        std::map<std::size_t,BeamShape> shapes;
        for (std::size_t t = 0; t < group.size(); ++t) {
            auto& shape = shapes[root(t)];
            for (std::size_t k = 0; k < 3; ++k) {
                const auto& v = scene.vertices[scene.indices[batch.first+t*3+k]];
                if (shape.corners.size() < 3) shape.first[shape.corners.size()] = v;
                shape.corners.push_back(v);
            }
        }
        std::vector<BeamShape> out;
        for (auto& [id, shape] : shapes) out.push_back(std::move(shape));
        return out;
    }
    struct BeamShop { Vec edge{}, out{}, tint{}; float width = 0, depth = 0; };
    // Shape by shape: a cone, a wall lamp's fan, a shop's splash or a neon's wash.
    static void beam_read(std::vector<Lamp>& beam_lamps, const BeamShape& shape, const Vec& tint, bool fan, bool flare, std::vector<BeamShop>& shops) {
        const auto place = [](const Vertex& v) { return Vec{v.x,v.y,v.z}; };
        const auto strength = [](const Vertex& v) { return static_cast<float>(v.color>>24)/255; };
        Vec low{FLT_MAX,FLT_MAX,FLT_MAX}, high{-FLT_MAX,-FLT_MAX,-FLT_MAX}, normal{};
        float most = 0, least = 1;
        for (const auto& v : shape.corners) {
            const auto p = place(v);
            for (std::size_t i = 0; i < 3; ++i) { low[i] = std::min(low[i],p[i]); high[i] = std::max(high[i],p[i]); }
            most = std::max(most,strength(v));
            least = std::min(least,strength(v));
        }
        if (most < 0.04f) return;
        const auto a = place(shape.first[0]), ab = beam_from(a,place(shape.first[1])), ac = beam_from(a,place(shape.first[2]));
        normal = beam_unit({ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]});
        if (const Vec given{shape.first[0].normal[0],shape.first[0].normal[1],shape.first[0].normal[2]}; dot(given,normal) < 0)
            normal = {-normal[0],-normal[1],-normal[2]};
        float thick = 0;
        for (const auto& v : shape.corners) thick = std::max(thick,std::abs(dot(beam_from(a,place(v)),normal)));
        const Vec size = beam_from(low,high);
        const float span = std::sqrt(dot(size,size));
        const bool plane = thick < 0.06f+span*0.01f, floor = plane && std::abs(normal[1]) > 0.9f;
        if (floor) normal = {0,1,0};
        if (flare) {  // the drawn glow of a globe on a wall
            Lamp lamp;
            const auto at = beam_add(beam_add(low,size,0.5f),normal,0.45f);
            lamp.place = {at[0],at[1],at[2]};
            lamp.reach = 3+span;
            for (std::size_t i = 0; i < 3; ++i) lamp.color[i] = tint[i]*1.8f;
            lamp.mist = 1;
            lamp.glow = 0.3f;
            beam_lamps.push_back(lamp);
            return;
        }
        if (fan) {  // a drawn fan of light: its corner is at the top of the picture
            const float u1 = shape.first[1].u-shape.first[0].u, v1 = shape.first[1].v-shape.first[0].v;
            const float u2 = shape.first[2].u-shape.first[0].u, v2 = shape.first[2].v-shape.first[0].v, det = u1*v2-u2*v1;
            if (std::abs(det) < 1e-6f) return;
            Vec along_u{}, along_v{};
            for (std::size_t i = 0; i < 3; ++i) {
                along_u[i] = (ab[i]*v2-ac[i]*v1)/det;
                along_v[i] = (ac[i]*u1-ab[i]*u2)/det;
            }
            const auto corner = beam_add(beam_add(a,along_u,0.5f-shape.first[0].u),along_v,0.05f-shape.first[0].v);
            const float length = std::sqrt(dot(along_v,along_v))*0.85f;
            if (length < 0.5f || length > 60) return;
            const float out = std::clamp(length*0.10f,0.25f,1.2f);
            beam_lamps.push_back(beam_make(beam_add(corner,normal,out),beam_unit(beam_add(beam_unit(along_v),normal,-0.10f)),
                                           0.62f,std::clamp(length*0.03f,0.08f,0.4f),length*0.7f,length*1.6f,tint,3.0f));
            beam_lamps.back().glow = 0.5f;
            return;
        }
        Vec bright{}, dim{};
        float brights = 0, dims = 0;
        for (const auto& v : shape.corners) {
            const bool top = strength(v) >= most*0.85f, end = strength(v) <= least+(most-least)*0.15f;
            if (top) { bright = beam_add(bright,place(v),1); ++brights; }
            if (end) { dim = beam_add(dim,place(v),1); ++dims; }
        }
        const Vec centre = beam_add(low,size,0.5f);
        if (most-least < 0.03f) return;
        bright = {bright[0]/brights,bright[1]/brights,bright[2]/brights};
        dim = {dim[0]/dims,dim[1]/dims,dim[2]/dims};
        auto axis = beam_from(bright,dim);
        const float length = std::sqrt(dot(axis,axis));
        if (floor && length > 0.4f) {  // a shop lights the pavement in front of it
            shops.push_back({bright,beam_unit({axis[0],0,axis[2]}),tint,0,length});
            const Vec side{axis[2]/length,0,-axis[0]/length};
            shops.back().width = std::abs(side[0])*size[0]+std::abs(side[2])*size[2];
            return;
        }
        if (length < span*0.14f) {  // bright in the middle: the wash of a sign
            Lamp lamp;
            const auto at = beam_add(centre,normal,floor ? 2.2f : 0.9f);
            lamp.place = {at[0],at[1],at[2]};
            lamp.reach = std::clamp(span*0.7f,3.0f,14.0f)+1.5f;
            for (std::size_t i = 0; i < 3; ++i) lamp.color[i] = tint[i]*1.5f;
            lamp.mist = 0.5f;
            beam_lamps.push_back(lamp);
            return;
        }
        axis = beam_unit(axis);
        float glass = 0, rim = 0;
        for (const auto& v : shape.corners) {
            const auto spread = [&](const Vec& from) {
                const auto d = beam_from(from,place(v));
                const float h = dot(d,axis);
                return std::sqrt(std::max(dot(d,d)-h*h,0.0f));
            };
            if (strength(v) >= most*0.85f) glass += spread(bright)/brights;
            if (strength(v) <= least+(most-least)*0.15f) rim += spread(dim)/dims;
        }
        const bool small = length < 1.3f;  // a bollard: its hood throws the light wide
        float angle = std::atan2(std::max(rim-glass,0.02f),length);
        angle = small ? 1.05f : std::clamp(angle,0.10f,1.0f);
        glass = std::clamp(glass,0.05f,3.0f);
        auto at = bright;
        if (plane) {
            at = beam_add(at,normal,0.30f);
            axis = beam_unit(beam_add(axis,normal,-0.12f));
        }
        beam_lamps.push_back(beam_make(at,axis,angle,glass,length,small ? length+3.6f : length*1.7f,tint,small ? 2.4f : 2.0f));
        beam_lamps.back().glow = small ? 0.25f : 0.4f;
        if (small) beam_lamps.back().beam *= 0.5f;
    }
    static void beam_index_scene(const Scene& scene, std::vector<Lamp>& beam_lamps,
                                 std::vector<openusm::render::Surface>& light_surfaces, bool trace) {
        beam_lamps.clear();
        std::vector<BeamShop> shops;
        for (std::size_t i = 0; i < scene.batches.size(); ++i) {
            const auto& batch = scene.batches[i];
            if (!batch.count || !beam_paint(batch) || (!scene.parts.empty() && !scene.parts[batch.part].static_vertices)) continue;
            light_surfaces[i] = openusm::render::Surface::LampSprite;
            // Keep the distant painted overlay, but a lit receiver is not
            // a second lamp at the foot of the post.
            if (openusm::render::city_lamps::receiver(batch.material_name)) continue;
            const auto night = batch.time_colors ? static_cast<std::uint32_t>((*batch.time_colors)[1]) : 0xffffffffu;
            Vec tint{};
            for (std::size_t k = 0; k < 3; ++k) tint[k] = std::pow(static_cast<float>((night>>(16-8*k))&255u)/255,2.4f);  // the paint barely hints at it
            if (tint[2] < tint[0]) tint[1] *= 0.66f+0.34f*tint[2]/tint[0];  // its yellows are lamp yellows, not lemon
            const bool fan = batch.diffuse_name.find("ltc_lightspot") != std::string::npos;
            const bool flare = batch.diffuse_name.find("ltc_lightflare") != std::string::npos;
            if (fan) tint = {tint[0],tint[1]*0.74f,tint[2]*0.42f};  // the picture itself is amber
            for (const auto& shape : beam_pieces(scene,batch)) beam_read(beam_lamps,shape,tint,fan,flare,shops);
        }
        // Neighbouring panes of one front are one lamp.
        std::vector<BeamShop> fronts;
        fronts.reserve(shops.size());
        LightGrid grid;
        for (const auto& shop : shops) {
            const auto index = grid.first(shop.edge[0],shop.edge[2],5,fronts.size(),[&](std::size_t i) {
                const auto& f = fronts[i];
                const auto apart = beam_from(f.edge,shop.edge);
                return dot(f.out,shop.out) > 0.95f && std::abs(dot(apart,f.out)) < 0.8f && std::abs(apart[1]) < 1 &&
                       std::sqrt(dot(apart,apart)) < 5.0f && f.width+shop.width < 9.5f; });
            if (index == fronts.size()) {
                grid.buckets[LightGrid::bucket(shop.edge[0],shop.edge[2])].push_back(index);
                fronts.push_back(shop);
                continue;
            }
            auto& front = fronts[index];
            const auto old = LightGrid::bucket(front.edge[0],front.edge[2]);
            const float share = shop.width/std::max(front.width+shop.width,0.01f);
            for (std::size_t i = 0; i < 3; ++i) front.edge[i] += (shop.edge[i]-front.edge[i])*share;
            grid.move(index,old,LightGrid::bucket(front.edge[0],front.edge[2]));
            front.width += shop.width;
            front.depth = std::max(front.depth,shop.depth);
        }
        for (const auto& front : fronts) {
            const int many = std::clamp(static_cast<int>(std::ceil(front.width/9)),1,4);  // a long front has a row of them
            const float each = front.width/static_cast<float>(many), up = std::clamp(front.depth*0.55f,2.7f,5.0f);
            for (int i = 0; i < many; ++i) {
                const float along = (static_cast<float>(i)-static_cast<float>(many-1)*0.5f)*each;
                const Vec at{front.edge[0]+front.out[0]*0.30f+front.out[2]*along,front.edge[1]+up,front.edge[2]+front.out[2]*0.30f-front.out[0]*along};
                auto lamp = beam_make(at,beam_unit({front.out[0]*0.62f,-1,front.out[2]*0.62f}),1.08f,0.4f,up+0.2f,up*1.5f+2.5f+each*0.25f,front.tint,
                                      (2.1f+0.18f*std::min(each,8.0f))*(1+(up-2.7f)*0.75f));
                lamp.beam = 0;
                beam_lamps.push_back(lamp);
            }
        }
        if (trace) std::printf("REMASTER_BEAMS lamps=%zu shops=%zu/%zu\n",beam_lamps.size(),fronts.size(),shops.size());
    }
    // Where a car paints its lights: metres from the model's middle line, height and depth.
    struct BeamFace { Vec head{}, tail{}; std::size_t vertices = 0; Vec center{}; };
    std::vector<BeamFace> beam_faces;  // by model: missions add their own cars
    const BeamFace& beam_face(std::size_t index) {
        const auto& model = city->traffic_models[index];
        if (beam_faces.size() <= index) beam_faces.resize(index+1);
        auto& face = beam_faces[index];
        if (face.vertices == model.mesh.vertices.size()+1 && face.center == model.center) return face;
        face.vertices = model.mesh.vertices.size()+1;
        face.center = model.center;
        const float side = model.half_extents[0]*0.68f;
        face.head = {side,0.72f,model.center[2]+model.half_extents[2]};
        face.tail = {side,0.95f,model.center[2]-model.half_extents[2]};
        openusm::render::city_lamps::Lens front, back;
        for (const auto& batch : model.mesh.batches) {
            if (!light_has(batch.material_name,{"car_light","headlight","cab_light"})) continue;
            const auto corner = [&](std::size_t i) {
                const auto& v = model.mesh.vertices[model.mesh.indices[batch.first+i]];
                return Vec{std::abs(v.x-model.center[0]),v.y,v.z};
            };
            for (std::size_t i = 0; i+2 < batch.count; i += 3) {
                const auto a = corner(i), b = corner(i+1), c = corner(i+2);
                const float z = (a[2]+b[2]+c[2])/3-model.center[2], y = (a[1]+b[1]+c[1])/3;
                if (z > 1.5f && y < 1.2f) front.add(a,b,c);
                else if (z < -1.5f && y < 1.5f) back.add(a,b,c);
            }
        }
        face.head = front.center_or(face.head);
        face.tail = back.center_or(face.tail);
        return face;
    }
    // Head and tail lights of the traffic.
    void beam_traffic(std::vector<Lamp>& out, const Vec& eye, float on) {
        namespace lamps = openusm::render::city_lamps;
        if (city->interior_return || on < 0.05f) return;
        beam_cars.resize(city->traffic.size());
        for (std::size_t i = 0; i < city->traffic.size(); ++i) {
            const auto& car = city->traffic[i];
            auto& state = beam_cars[i];
            const bool braking = car.speed < state.speed-0.004f || car.speed < 0.3f;
            state.speed = car.speed;
            state.brake += ((braking ? 1.0f : 0.0f)-state.brake)*0.25f;
            const auto to = beam_from(eye,car.position);
            const float away = std::sqrt(dot(to,to));
            if (!car.active || car.parked || car.part >= light_body.size() || car.model >= city->traffic_models.size()) continue;
            const auto body = light_body[car.part];
            if (body >= scene.batches.size() || !visible(scene.batches[body])) continue;
            const float dim = lamps::vehicle_strength(on,away,drawn_opacity(scene.batches[body]));
            if (dim <= 0) continue;  // beam_make divides by the target brightness
            const auto& face = beam_face(car.model);
            const auto& model = city->traffic_models[car.model];
            const float middle = model.center[0];
            const lamps::VehiclePose pose(car.position,car.yaw,car.axes,model.origin_height,car.tumble,model.center);
            const auto aim = beam_unit(beam_add(pose.forward,pose.up,-0.085f));
            const auto rear = beam_unit({-pose.forward[0],-pose.forward[1],-pose.forward[2]});
            const bool pair = away < 45;
            for (int n = 0; n < (pair ? 2 : 1); ++n) {
                const float side = pair ? (n == 0 ? -1.0f : 1.0f) : 0.0f;
                const float many = pair ? 1.0f : 1.7f;
                // Shorter, narrower shafts leave the two lenses distinct.
                auto head = beam_make(pose.point(middle+face.head[0]*side,face.head[1],face.head[2]+0.03f),aim,pair ? 0.17f : 0.25f,0.09f,1,18,
                                      {1.0f,0.88f,0.68f},3.0f*dim*many);
                head.beam *= dim*0.23f;
                head.glow = 0.33f;
                out.push_back(head);
                auto tail = beam_make(pose.point(middle+face.tail[0]*side,face.tail[1],face.tail[2]-0.05f),rear,1.40f,0.02f,0.5f,2.4f+2.6f*state.brake,
                                      {1.0f,0.045f,0.03f},dim*many*(0.35f+1.0f*state.brake));
                tail.beam = 0;
                tail.glow = 0.7f+0.5f*state.brake;
                out.push_back(tail);
            }
        }
    }
    // A turning beacon, red or blue, sweeps what is around it.
    void beam_beacon(std::vector<Lamp>& out, const Vec& at, bool blue) const {
        const Vec tint = blue ? Vec{0.05f,0.16f,1.0f} : Vec{1.0f,0.05f,0.03f};
        const float turn = beam_seconds*7.0f+(blue ? 3.14159265f : 0.0f);
        // By day it is a flash on the bar, not a red street.
        auto lamp = beam_make(at,beam_unit({std::sin(turn),-0.10f,std::cos(turn)}),0.42f,0.10f,4,24,tint,(blue ? 5.5f : 4.5f)*(0.35f+0.65f*beam_dark));
        lamp.beam *= 0.10f+1.20f*beam_dark;
        lamp.glow = 1.0f;
        out.push_back(lamp);
        Lamp bulb;  // the glass itself, whichever way the mirror looks
        bulb.place = {at[0],at[1],at[2]};
        bulb.reach = 5;
        for (std::size_t i = 0; i < 3; ++i) bulb.color[i] = tint[i]*0.8f;
        bulb.mist = 1;
        bulb.glow = 0.35f;
        out.push_back(bulb);
    }
    // The missions' own siren sprites (fx_red_coplight_left ...).
    static bool beam_siren(const std::string& effect) {
        std::string name = effect;
        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name.find("coplight") != std::string::npos;
    }
    // The bar on a patrol's roof.
    void beam_patrol(std::vector<Lamp>& out, std::size_t part) const {
        if (part >= scene.parts.size() || !scene.parts[part].visible) return;
        std::vector<Vec> bar;  // vcl_lightbar also paints the bumper: only its top counts
        float top = -FLT_MAX;
        for (const auto& batch : scene.batches) {
            if (batch.part != part || !light_has(batch.diffuse_name,{"lightbar"})) continue;
            for (std::size_t i = 0; i < batch.count; ++i) {
                const auto& v = scene.vertices[scene.indices[batch.first+i]];
                bar.push_back({v.x,v.y,v.z});
                top = std::max(top,v.y);
            }
        }
        Vec low{FLT_MAX,FLT_MAX,FLT_MAX}, high{-FLT_MAX,-FLT_MAX,-FLT_MAX}, side{};
        for (const auto& v : bar) if (v[1] > top-0.3f)
            for (std::size_t i = 0; i < 3; ++i) { low[i] = std::min(low[i],v[i]); high[i] = std::max(high[i],v[i]); }
        const Vec middle{(low[0]+high[0])*0.5f,top-0.06f,(low[2]+high[2])*0.5f};
        for (const auto& v : bar)  // the first of the far corners, so it is always the same end
            if (const Vec d{v[0]-middle[0],0,v[2]-middle[2]}; v[1] > top-0.3f && dot(d,d) > dot(side,side)*1.05f) side = d;
        if (bar.empty()) return;
        beam_beacon(out,beam_add(middle,side,-0.62f),false);
        beam_beacon(out,beam_add(middle,side,0.62f),true);
    }
    void beam_patrols(std::vector<Lamp>& out) const {
        if (city->igc)
            for (const auto& object : city->igc->objects)
                if (object.drawn && object.entry && openusm::world::cut_cast::spawn_setup(object.entry->spawn_flags) ==
                        openusm::world::cut_cast::SpawnSetup::PoliceVehicle)
                    beam_patrol(out,object.prop.part);
        // One siren is several systems in the same place.
        for (const auto& [index, live] : city->aeps_live) {
            const auto& name = city->aeps_effects[index].name;
            if (!beam_siren(name)) continue;
            const Vec at{live.origin.x,live.origin.y,live.origin.z};
            const bool blue = name.find("blue") != std::string::npos || name.find("BLUE") != std::string::npos;
            const auto same = [&](const Lamp& lamp) {
                return lamp.edge < -1.5f && (lamp.color[2] > lamp.color[0]) == blue && lamp.place[0] == at[0] && lamp.place[1] == at[1] && lamp.place[2] == at[2];
            };
            if (std::none_of(out.begin(),out.end(),same)) beam_beacon(out,at,blue);
        }
    }
    // The lamps near the camera, after the ones light_nearby found.
    void beam_nearby(openusm::render::Enhanced& out, const Vec& eye, float strength, bool one_camera) {
        beam_seconds = out.seconds;
        beam_dark = out.interior ? 1.0f : std::clamp(std::max(out.night,out.wetness*0.5f),0.0f,1.0f);
        std::vector<Lamp> moving;
        beam_patrols(moving);
        if (!out.interior) beam_traffic(moving,eye,std::clamp(std::max(out.night*1.15f,out.wetness*0.9f),0.0f,1.0f));
        const Vec ahead{view._13,view._23,view._33};
        const auto unseen = [&](const Lamp& lamp) {
            return one_camera && dot(beam_from(eye,{lamp.place[0],lamp.place[1],lamp.place[2]}),ahead) < -lamp.reach-1; };
        const auto near_first = [&](const Lamp& a, const Lamp& b) {
            const auto to_a = beam_from(eye,{a.place[0],a.place[1],a.place[2]}), to_b = beam_from(eye,{b.place[0],b.place[1],b.place[2]});
            return dot(to_a,to_a) < dot(to_b,to_b); };
        std::stable_sort(moving.begin(),moving.end(),near_first);
        for (const auto& lamp : moving) if (!unseen(lamp) && out.lights.size() < 128) out.lights.push_back(lamp);
        if (out.interior || strength <= 0) return;
        std::vector<std::pair<float,const Lamp*>> found;
        for (const auto& lamp : beam_lamps) {
            const auto to = beam_from(eye,{lamp.place[0],lamp.place[1],lamp.place[2]});
            const float away = std::sqrt(dot(to,to))-lamp.reach*0.5f;
            if (away < 115 && !unseen(lamp)) found.emplace_back(away,&lamp);
        }
        std::sort(found.begin(),found.end(),[](const auto& a, const auto& b) { return a.first < b.first; });
        float last = 115;
        if (const auto room = 128-out.lights.size(); found.size() > room) {
            last = std::max(room ? found[room].first : 0.0f,20.0f);
            found.resize(room);
        }
        // Traffic and the way the camera looks move that limit: it glides, so no lamp jumps.
        const float since = out.seconds-beam_far_at;
        const auto moved = beam_from(beam_eye,eye);
        beam_far = since >= 0 && since < 0.5f && dot(moved,moved) < 400 ? beam_far+(last-beam_far)*(1-std::exp(-3*since)) : last;
        beam_far_at = out.seconds;
        beam_eye = eye;
        last = beam_far;
        out.lamp_far = {last*0.65f,last};
        for (const auto& [away, source] : found) {
            auto lamp = *source;
            const float left = std::clamp((last-away)/(last*0.35f),0.0f,1.0f)*strength/1.5f;
            for (auto& c : lamp.color) c *= left;
            out.lights.push_back(lamp);
        }
    }
