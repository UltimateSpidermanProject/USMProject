// Members of App: how the remastered picture draws the tubes of Venom and
// Carnage (actor_tubes.inl). Only what is seen: no damage, timing or animation
// is read back.

#ifdef OPENUSM_HAS_VULKAN
    // ---- the remastered picture (NATIVE) --------------------------------------
    struct SymbioteDrop {
        Vec place{}, speed{};
        float size = 0, age = 0, life = 1, floor = -1e9f;
        bool saliva = false, landed = false;
        std::uint32_t color = 0;
    };
    struct SymbioteActor { float hp = -1, spikes = 0, hero_hp = -1; std::array<float,4> thread{}; std::vector<Vec> skin; };
    std::vector<SymbioteDrop> symbiote_drops;
    std::map<const CityFighter*,SymbioteActor> symbiote_actors;
    float symbiote_seconds = 0;
    std::chrono::steady_clock::time_point symbiote_at{};
    std::uint32_t symbiote_seed = 0x5a17u;
    float symbiote_random() {  // its own numbers: the game's stay as they are
        symbiote_seed = symbiote_seed*1664525u+1013904223u;
        return static_cast<float>(symbiote_seed>>8)/16777216.0f;
    }
    // Paint, and in the alpha how wet it is (world.frag).
    static std::uint32_t flesh(const Vec& rgb, float wet) {
        const auto byte = [](float v) { return static_cast<std::uint32_t>(std::clamp(v,0.0f,1.0f)*255.0f+0.5f); };
        return byte(wet)<<24 | byte(rgb[0])<<16 | byte(rgb[1])<<8 | byte(rgb[2]);
    }
    static float smooth01(float a, float b, float v) {
        const float t = std::clamp((v-a)/(b-a),0.0f,1.0f);
        return t*t*(3-2*t);
    }
    static float grain(float x) { x = std::sin(x*127.1f)*43758.547f; return x-std::floor(x); }
    static float grain(float x, float y) {  // smooth noise
        const float ix = std::floor(x), iy = std::floor(y), fx = smooth01(0,1,x-ix), fy = smooth01(0,1,y-iy);
        const auto at = [&](float a, float b) { return grain(a+b*57.31f); };
        const float low = at(ix,iy)+(at(ix+1,iy)-at(ix,iy))*fx, high = at(ix,iy+1)+(at(ix+1,iy+1)-at(ix,iy+1))*fx;
        return low+(high-low)*fy;
    }
    static std::vector<Vec> flesh_curve(const Vec* p, std::size_t count, std::size_t steps) {
        std::vector<Vec> out;
        for (std::size_t j = 0; j+1 < count; ++j)
            for (std::size_t s = 0; s < steps+(j+2 == count ? 1 : 0); ++s) {
                const float t = static_cast<float>(s)/static_cast<float>(steps);
                const auto &a = p[j ? j-1 : 0], &b = p[j], &c = p[j+1], &d = p[std::min(j+2,count-1)];
                Vec v{};
                for (std::size_t k = 0; k < 3; ++k)
                    v[k] = b[k]+0.5f*t*((c[k]-a[k])+t*(2*a[k]-5*b[k]+4*c[k]-d[k]+t*(3*(b[k]-c[k])+d[k]-a[k])));
                out.push_back(v);
            }
        return out;
    }
    struct Ring { float side = 0, up = 0; };                       // where a rim point is, in radii
    // One closed organic tube. `radius(t)`, `rim(t,angle)`, `paint(t,angle)`.
    template<class Radius, class Rim, class Paint>
    static void flesh_tube(std::vector<Vertex>& out, const std::vector<Vec>& curve, std::size_t sides, const Radius& radius,
                           const Rim& rim, const Paint& paint) {
        if (curve.size() < 2) return;
        constexpr float tau = 6.28318530718f;
        const std::size_t rows = curve.size();
        std::vector<Vertex> grid(rows*sides);
        Vec side{};
        float length = 0;
        for (std::size_t j = 0; j < rows; ++j) {
            const auto &a = curve[j ? j-1 : 0], &b = curve[std::min(j+1,rows-1)];
            const Vec along{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
            const auto d = dot(along,along) > 1e-10f ? unit(along) : Vec{0,0,1};
            const float lean = dot(side,d);
            const Vec kept{side[0]-lean*d[0],side[1]-lean*d[1],side[2]-lean*d[2]};
            side = dot(kept,kept) > 1e-8f ? unit(kept) : unit(cross(d,std::abs(d[1]) < 0.9f ? Vec{0,1,0} : Vec{1,0,0}));
            const auto up = cross(d,side);
            if (j) length += 0.5f*std::sqrt(dot(along,along));
            const float t = static_cast<float>(j)/static_cast<float>(rows-1), r = radius(t);
            for (std::size_t k = 0; k < sides; ++k) {
                const float angle = tau*static_cast<float>(k)/static_cast<float>(sides);
                const Ring at = rim(t,angle);
                auto& v = grid[j*sides+k];
                v = {curve[j][0]+r*(at.side*side[0]+at.up*up[0]),curve[j][1]+r*(at.side*side[1]+at.up*up[1]),
                     curve[j][2]+r*(at.side*side[2]+at.up*up[2]),paint(t,angle),static_cast<float>(k)/static_cast<float>(sides),length};
            }
        }
        const auto place = [&](std::size_t j, std::size_t k) { const auto& v = grid[j*sides+k%sides]; return Vec{v.x,v.y,v.z}; };
        for (std::size_t j = 0; j < rows; ++j)
            for (std::size_t k = 0; k < sides; ++k) {
                const auto a = place(j,k+1), b = place(j,k+sides-1), c = place(std::min(j+1,rows-1),k), e = place(j ? j-1 : 0,k);
                auto n = cross(Vec{a[0]-b[0],a[1]-b[1],a[2]-b[2]},Vec{c[0]-e[0],c[1]-e[1],c[2]-e[2]});
                auto& v = grid[j*sides+k];
                const Vec from{v.x-curve[j][0],v.y-curve[j][1],v.z-curve[j][2]};
                const bool point = dot(from,from) < 1e-7f;  // a ring closed on itself: only rounding is left of it
                if (point) n = j ? Vec{c[0]-e[0],c[1]-e[1],c[2]-e[2]} : Vec{e[0]-c[0],e[1]-c[1],e[2]-c[2]};
                else if (dot(n,n) < 1e-16f) n = from;
                if (!point && dot(n,from) < 0) n = {-n[0],-n[1],-n[2]};
                v.normal = unit(n);
            }
        for (std::size_t j = 0; j+1 < rows; ++j)
            for (std::size_t k = 0; k < sides; ++k) {
                const auto next = (k+1)%sides;
                const auto &a = grid[j*sides+k], &b = grid[j*sides+next], &c = grid[(j+1)*sides+k], &d = grid[(j+1)*sides+next];
                out.insert(out.end(),{a,c,b,b,c,d});  // clockwise from outside
            }
    }
    static Ring round_rim(float, float angle) { return {std::cos(angle),std::sin(angle)}; }

    void flesh_tongue(std::vector<Vertex>& skin, std::vector<Vertex>& wet, const openusm::format::PcanimTentaclePose& tube, SymbioteActor& actor,
                      float dt) {
        auto curve = flesh_curve(tube.points.data(),5,9);
        // The record's own girth (0x4E0460) is 0.198 of the diameter, here flattened.
        const float d = tube.diameter*0.72f, time = symbiote_seconds;
        float length = 0;
        for (std::size_t j = 1; j < curve.size(); ++j) {
            const Vec s{curve[j][0]-curve[j-1][0],curve[j][1]-curve[j-1][1],curve[j][2]-curve[j-1][2]};
            length += std::sqrt(dot(s,s));
        }
        if (length < 0.02f) return;
        const auto first = unit(Vec{curve[1][0]-curve[0][0],curve[1][1]-curve[0][1],curve[1][2]-curve[0][2]});
        const auto side = unit(cross(first,std::abs(first[1]) < 0.9f ? Vec{0,1,0} : Vec{1,0,0})), up = cross(first,side);
        const float sway = std::min(0.16f*length,0.05f);
        for (std::size_t j = 0; j < curve.size(); ++j) {  // it licks the air, more towards the tip
            const float t = static_cast<float>(j)/static_cast<float>(curve.size()-1), grow = sway*t*t;
            const float a = grow*std::sin(t*7.0f-time*6.1f), b = grow*0.8f*std::sin(t*9.5f-time*8.3f+1.1f);
            for (std::size_t k = 0; k < 3; ++k) curve[j][k] += a*side[k]+b*up[k];
        }
        const auto radius = [&](float t) {
            const float tip = t > 0.8f ? std::sqrt(std::max(0.0f,1-std::pow((t-0.8f)/0.2f,2.0f))) : 1.0f;
            return 0.5f*d*(1-0.88f*std::pow(t,1.15f))*tip*(1+0.05f*std::sin(t*21.0f-time*5.0f));
        };
        const auto rim = [&](float t, float angle) {
            const float c = std::cos(angle), s = std::sin(angle);
            const float groove = s > 0 ? 0.17f*std::exp(-c*c*26.0f)*(1-smooth01(0.75f,0.98f,t)) : 0.0f;
            return Ring{0.72f*c,0.30f*s-groove+0.05f*(1-c*c)*(s < 0 ? -1.0f : 0.0f)};
        };
        const auto paint = [&](float t, float angle) {
            const float c = std::cos(angle), s = std::sin(angle);
            // The dark red of the game's own map (shaded_tongue).
            Vec rgb{0.52f,0.10f,0.10f};
            const Vec root{0.22f,0.03f,0.04f}, tip{0.62f,0.16f,0.14f}, under{0.30f,0.05f,0.06f};
            const float to_root = 1-smooth01(0.0f,0.35f,t), to_tip = smooth01(0.55f,1.0f,t)*0.75f;
            const float below = smooth01(0.0f,-0.6f,s), groove = s > 0 ? std::exp(-c*c*30.0f)*0.55f : 0.0f;
            const float bumps = 0.88f+0.24f*grain(t*46.0f,angle*4.0f);
            for (std::size_t k = 0; k < 3; ++k) {
                rgb[k] += (tip[k]-rgb[k])*to_tip;
                rgb[k] += (under[k]-rgb[k])*below*0.7f;
                rgb[k] += (root[k]-rgb[k])*std::max(to_root*0.85f,groove);
                rgb[k] *= bumps;
            }
            // Drawn shine: two broken streaks of saliva along the upper side.
            const float streak = std::exp(-std::pow((angle-0.95f)/0.20f,2.0f))*smooth01(0.42f,0.62f,grain(t*9.0f-1.3f,2.0f))+
                                 0.6f*std::exp(-std::pow((angle-2.35f)/0.13f,2.0f))*smooth01(0.50f,0.66f,grain(t*13.0f+4.1f,7.0f));
            constexpr Vec wet_light{0.86f,0.56f,0.54f};
            for (std::size_t k = 0; k < 3; ++k) rgb[k] += (wet_light[k]-rgb[k])*std::min(0.55f,streak);
            return flesh(rgb,0.28f);  // wetter than this it takes the sky's colour
        };
        flesh_tube(skin,curve,24,radius,rim,paint);
        // Saliva: threads that stretch from the edge, thin out and drop a bead.
        constexpr std::array<float,4> spots{0.30f,0.52f,0.74f,0.97f}, periods{1.9f,1.35f,1.6f,1.1f};
        for (std::size_t i = 0; i < spots.size(); ++i) {
            auto& phase = actor.thread[i];
            const float before = phase;
            phase += dt/periods[i];
            const auto at = std::min(curve.size()-1,static_cast<std::size_t>(spots[i]*static_cast<float>(curve.size()-1)));
            const float edge = i%2 ? 0.55f : -0.55f, r = radius(spots[i]);
            const Vec root{curve[at][0]+side[0]*r*edge,curve[at][1]+side[1]*r*edge-0.20f*r,curve[at][2]+side[2]*r*edge};
            const float hang = std::min(phase,1.0f), full = (0.05f+0.10f*grain(static_cast<float>(i)*3.7f+std::floor(time*0.21f)))*hang*hang;
            const float bead = 0.0045f+0.0035f*hang;
            const Vec end{root[0]+side[0]*0.012f*std::sin(time*4+static_cast<float>(i)),root[1]-full,root[2]+side[2]*0.012f*std::sin(time*4+static_cast<float>(i))};
            if (phase >= 1 && before < 1) {
                symbiote_drops.push_back({end,{0,-0.2f,0},bead,0,1.2f,-1e9f,true,false,flesh({0.80f,0.88f,0.90f},0.95f)});
                phase = -0.25f*symbiote_random();
                continue;
            }
            if (phase <= 0.05f) continue;
            const std::array<Vec,3> line{root,{(root[0]+end[0])*0.5f,(root[1]+end[1])*0.5f,(root[2]+end[2])*0.5f},end};
            const float round = std::clamp(bead/std::max(full,1e-3f),0.03f,0.45f);  // the bead's half height along the thread
            flesh_tube(wet,flesh_curve(line.data(),3,14),8,[&](float t) {
                    const float x = (t-1+round)/round, drop = std::sqrt(std::max(0.0f,1-x*x));
                    return t >= 1 ? 0.0f : std::max(t < 1-round ? 0.0036f*(1-0.7f*t*hang) : 0.0f,bead*drop); },round_rim,
                [&](float t, float) { return flesh({0.78f+0.12f*t,0.86f+0.08f*t,0.88f+0.08f*t},0.95f); });
        }
    }
    void flesh_tentacle(std::vector<Vertex>& skin, const openusm::format::PcanimTentaclePose& tube, bool carnage, std::size_t index) const {
        auto curve = flesh_curve(tube.points.data(),tube.points.size(),9);
        const float d = tube.diameter, time = symbiote_seconds, own = static_cast<float>(index)*2.4f;
        // Carnage's Tongue_1..6 leave the top of his head, not his mouth: one more tendril.
        const bool crest = carnage && index == 4;
        const auto radius = [&](float t) {
            const float body = crest ? 0.24f*std::pow(1-t,0.6f) : carnage ? carnage_tube_radius(false,t)*(t < 0.985f ? 1.0f : 0.4f) : 0.43f*(1-0.95f*t);
            const float swell = 1+0.10f*std::sin(t*15.0f-time*4.2f+own)+0.45f*std::exp(-t*22.0f);
            return d*body*swell;
        };
        const auto rim = [&](float t, float angle) {  // strands wound round one another
            const float strand = 1+0.13f*std::cos(3*angle+t*13.0f+own)+0.05f*std::cos(7*angle-t*24.0f);
            return Ring{std::cos(angle)*strand,std::sin(angle)*strand};
        };
        const auto paint = [&](float t, float angle) {
            const float strand = std::cos(3*angle+t*13.0f+own);
            if (!carnage) {
                const float lift = 0.5f+0.5f*strand;
                return flesh({0.055f+0.055f*lift,0.045f+0.045f*lift,0.075f+0.085f*lift},0.24f);
            }
            const float vein = smooth01(0.50f,0.62f,grain(t*17.0f+own,std::cos(angle)*2.2f+5.0f)*0.75f+0.25f*(0.5f-0.5f*strand));
            const float dark = std::max(vein,smooth01(0.90f,1.0f,t));
            return flesh({0.62f-0.56f*dark,0.05f-0.03f*dark,0.06f-0.02f*dark},0.30f);
        };
        flesh_tube(skin,curve,16,radius,rim,paint);
    }
    // Carnage never stands still: the tubes of his script as living tendrils.
    void flesh_tendrils(std::vector<Vertex>& skin, const CityFighter& fighter, float attack) const {
        const auto& ends = fighter.script_tubes;
        const float time = symbiote_seconds;
        for (std::size_t i = 0; i*2+1 < ends.size(); ++i) {
            const bool spike = i >= kScriptTubes.size();
            const float own = static_cast<float>(i)*1.93f;
            auto root = ends[i*2];
            const Vec to{ends[i*2+1][0]-root[0],ends[i*2+1][1]-root[1],ends[i*2+1][2]-root[2]};
            const float whole = std::sqrt(dot(to,to));
            if (whole < 1e-4f) continue;
            // The script starts an eighth away from the bone: from the bone itself no open end shows.
            if (!spike) for (std::size_t k = 0; k < 3; ++k) root[k] -= 0.125f*to[k];
            const auto d = unit(to);
            float reach = 0, thick = 0;
            if (spike) {
                reach = (0.10f+0.16f*grain(own))*attack;
                thick = 0.020f*std::min(1.0f,attack*1.5f);
            } else {
                reach = 0.125f*whole+whole*(0.72f+0.20f*std::sin(time*1.7f+own))*(1+0.55f*attack);
                thick = 0.010f+0.020f*std::min(1.0f,whole/0.6f)*(1+0.35f*attack);
            }
            if (reach < 0.01f) continue;
            const auto side = unit(cross(d,std::abs(d[1]) < 0.9f ? Vec{0,1,0} : Vec{1,0,0})), up = cross(d,side);
            const float loose = spike ? 0.0f : reach*0.20f*(1-0.85f*attack);
            std::vector<Vec> curve;
            const std::size_t steps = spike ? 6 : 14;
            for (std::size_t j = 0; j <= steps; ++j) {
                const float t = static_cast<float>(j)/static_cast<float>(steps), grow = loose*std::pow(t,1.3f);
                const float a = grow*std::sin(t*5.5f-time*3.3f+own), b = grow*std::cos(t*4.2f-time*2.7f+own*1.7f);
                curve.push_back({root[0]+d[0]*reach*t+a*side[0]+b*up[0],root[1]+d[1]*reach*t+a*side[1]+b*up[1],
                                 root[2]+d[2]*reach*t+a*side[2]+b*up[2]});
            }
            flesh_tube(skin,curve,8,[&](float t) {
                    return t >= 1 ? 0.0f : std::max(0.0032f,thick*std::pow(1-t,spike ? 1.0f : 0.75f))*(1+0.5f*std::exp(-t*14.0f)+(spike ? 0.0f : 0.14f*std::sin(t*19.0f-time*4+own))); },
                round_rim,[&](float t, float angle) {
                    const float dark = std::max(smooth01(0.50f,0.60f,grain(t*7.0f+own,std::cos(angle)*1.6f+3.0f)),smooth01(spike ? 0.35f : 0.65f,1.0f,t));
                    return flesh({0.62f-0.56f*dark,0.05f-0.03f*dark,0.06f-0.02f*dark},0.30f); });
        }
    }
    void symbiote_splash(const Vec& from, const Vec& toward, float floor, unsigned count) {
        for (unsigned i = 0; i < count && symbiote_drops.size() < 260; ++i) {
            const float turn = symbiote_random()*6.28318f, wide = 0.2f+1.7f*symbiote_random(), fast = 0.4f+3.2f*symbiote_random();
            SymbioteDrop drop;
            drop.place = {from[0]+0.12f*(symbiote_random()-0.5f),from[1]+0.25f*(symbiote_random()-0.5f),from[2]+0.12f*(symbiote_random()-0.5f)};
            drop.speed = {toward[0]*fast+wide*std::cos(turn),1.2f+2.6f*symbiote_random(),toward[2]*fast+wide*std::sin(turn)};
            drop.size = 0.012f+0.040f*std::pow(symbiote_random(),2.5f);
            drop.life = 0.9f+0.5f*symbiote_random();
            drop.floor = floor;
            drop.color = symbiote_random() < 0.42f ? flesh({0.06f,0.02f,0.03f},0.35f) : flesh({0.60f,0.04f,0.06f},0.40f);
            symbiote_drops.push_back(drop);
        }
    }
    void flesh_drops(std::vector<Vertex>& skin, std::vector<Vertex>& wet, float dt) {
        for (auto& drop : symbiote_drops) {
            drop.age += dt;
            if (!drop.landed) {
                drop.speed[1] -= 9.8f*dt;
                for (std::size_t k = 0; k < 3; ++k) drop.place[k] += drop.speed[k]*dt;
                if (drop.place[1] < drop.floor+0.01f) {
                    drop.landed = true;
                    drop.place[1] = drop.floor+0.012f;
                    drop.age = 0;
                    drop.life = 2.4f;
                }
            }
            const float left = 1-smooth01(0.6f,1.0f,drop.age/drop.life);
            const float fast = std::sqrt(dot(drop.speed,drop.speed));
            const auto d = drop.landed || fast < 0.05f ? Vec{0,1,0} : unit(drop.speed);
            const float size = drop.size*left, half = drop.landed ? size*0.28f : size*(1+std::min(2.6f,fast*0.38f));
            const float girth = drop.landed ? size*(1.7f+0.8f*smooth01(0,0.12f,drop.age)) : size;
            if (size < 0.001f) continue;
            std::vector<Vec> curve;
            for (int j = 0; j <= 5; ++j) {
                const float t = -std::cos(static_cast<float>(j)*0.62831853f);  // rings close up at the ends
                curve.push_back({drop.place[0]+d[0]*half*t,drop.place[1]+d[1]*half*t,drop.place[2]+d[2]*half*t});
            }
            const float skew = drop.landed ? 0.0f : 0.45f;  // a tail behind the bead
            flesh_tube(drop.saliva ? wet : skin,curve,7,[&](float t) {
                    return girth*std::sin(3.14159265f*std::clamp(t,0.0f,1.0f))*(1-skew*(1-t)); },
                [&](float, float angle) {
                    const float lobes = drop.landed ? 1+0.22f*std::cos(3*angle+drop.size*900)+0.12f*std::cos(5*angle) : 1.0f;
                    return Ring{std::cos(angle)*lobes,std::sin(angle)*lobes}; },
                [&](float, float) { return drop.color; });
        }
        symbiote_drops.erase(std::remove_if(symbiote_drops.begin(),symbiote_drops.end(),
            [](const auto& drop) { return drop.age >= drop.life; }),symbiote_drops.end());
    }
    // Everything above for one frame. False: the original picture draws its own.
    bool symbiote_geometry(openusm::render::Frame& frame, const std::vector<std::uint8_t>& cast) {
        using namespace openusm::render;
        if (!picture_level() || !city || !options.shaders || !textured || wire) return false;
        const auto now = std::chrono::steady_clock::now();
        const float dt = pause_over_world() ? 0.0f : std::clamp(std::chrono::duration<float>(now-symbiote_at).count(),0.0f,0.05f);
        symbiote_at = now;
        symbiote_seconds = std::fmod(symbiote_seconds+dt,3600.0f);
        std::map<const CityFighter*,SymbioteActor> seen;
        const auto eye = camera_eye();
        const auto put = [&](const std::vector<Vertex>& skin, float outline, std::vector<Vec>* was = nullptr,
                             std::uint8_t cast_list = 0) {
            if (was) {
                std::vector<Vec> places;
                places.reserve(skin.size());
                for (const auto& v : skin) places.push_back({v.x,v.y,v.z});
                if (was->size() == places.size() && !places.empty()) frame.enhanced.effects_before.emplace_back(frame.effects.size(),std::move(*was));
                *was = std::move(places);
            }
            if (skin.empty()) return;
            Draw draw{static_cast<std::uint32_t>(frame.vertex_count+frame.effects.size()),static_cast<std::uint32_t>(skin.size())};
            draw.indexed = false;
            draw.surface = Surface::Person;  // the comic light of the characters
            draw.cast_list = cast_list;
            if (page_shown) draw.flags = Character | ComicLight;
            draw.texgen = body_rim(kRimRemaster);
            frame.effects.insert(frame.effects.end(),skin.begin(),skin.end());
            frame.draws.push_back(draw);
            frame.enhanced.moving.push_back(draw);  // it throws a shadow and shows in the mirrors
            if (!(outline > 0) || !options.outline_detail) return;
            draw.pass = Pass::Outline;
            draw.flags = Character | Silhouette;
            draw.extrusion = outline;
            frame.draws.push_back(draw);
        };
        const auto away = [&](const Vec& p) { const Vec to{p[0]-eye[0],p[1]-eye[1],p[2]-eye[2]}; return std::sqrt(dot(to,to)); };
        const auto ink = [&](float off_eye) {
            return off_eye > (options.outline_detail >= 2 ? 45.0f : 20.0f) ? 0.0f : 1.0f;  // widths of the pen
        };
        std::vector<Vertex> thin, loose;
        each_tube_fighter([&](const CityFighter& fighter, TubeKind kind) {
            const auto kept = symbiote_actors.find(&fighter);
            auto& actor = seen[&fighter] = kept == symbiote_actors.end() ? SymbioteActor{} : kept->second;
            const bool carnage = kind == TubeKind::Carnage;
            std::vector<Vertex> skin;
            for (std::size_t i = 0; i < fighter.tentacles.size(); ++i) {
                const auto& tube = fighter.tentacles[i];
                if (tube.diameter < 0.005f) continue;
                if (i+1 == fighter.tentacles.size() && !carnage) flesh_tongue(skin,loose,tube,actor,dt);
                else flesh_tentacle(skin,tube,carnage,i);
            }
            if (carnage) {
                float reaching = fighter.attack > 0 ? 1.0f : 0.0f;
                for (std::size_t i = 0; i+1 < fighter.tentacles.size(); ++i) if (fighter.tentacles[i].diameter > 0.225f) reaching = 1;  // 0.2 at rest
                actor.spikes += (reaching-actor.spikes)*(1-std::exp(-dt*(reaching > actor.spikes ? 14.0f : 4.0f)));
                flesh_tendrils(skin,fighter,actor.spikes);
                // A hit on him, or his on the hero, tears some of it off.
                const float hp = city_hp(fighter), hero_hp = city_hp(city->hero);
                const auto &at = fighter.body.position, &hero = city->hero.body.position;
                const Vec gap{at[0]-hero[0],0,at[2]-hero[2]};
                const auto out = dot(gap,gap) > 1e-4f ? unit(gap) : Vec{0,0,1};
                const Vec chest{at[0],at[1]+1.15f,at[2]}, struck{hero[0]+out[0]*0.3f,hero[1]+1.1f,hero[2]+out[2]*0.3f};
                if (actor.hp > hp+0.01f) symbiote_splash(chest,out,at[1],static_cast<unsigned>(std::clamp(26+(actor.hp-hp)*0.8f,30.0f,64.0f)));
                if (&fighter != &city->hero && actor.hero_hp > hero_hp+0.01f && fighter.attack > 0)
                    symbiote_splash(struck,{-out[0]*0.6f,0,-out[2]*0.6f},hero[1],26);
                actor.hp = hp;
                actor.hero_hp = hero_hp;
            }
            float nearest = 1e9f;  // the ink follows the closest tube: a tongue comes right at the lens
            for (const auto& tube : fighter.tentacles)
                if (tube.diameter >= 0.005f) for (std::size_t j = 0; j < (carnage ? 6u : 5u); ++j) nearest = std::min(nearest,away(tube.points[j]));
            for (std::size_t j = 0; j < fighter.script_tubes.size(); j += 2) nearest = std::min(nearest,away(fighter.script_tubes[j]));
            put(skin,ink(nearest < 1e8f ? nearest : away(fighter.body.position)),&actor.skin,tube_cast_list(fighter,cast));
        });
        symbiote_actors = std::move(seen);
        flesh_drops(thin,loose,dt);
        put(thin,thin.empty() ? 0 : 0.6f*ink(symbiote_drops.empty() ? 1.0f : away(symbiote_drops.front().place)));
        put(loose,0);
        return true;
    }
#endif
