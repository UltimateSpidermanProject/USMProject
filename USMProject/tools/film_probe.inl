    // Test tools, inside App: a chapter played by its own script with the pad
    // left alone (or moved by a few orders), and the double jump measured.
    //
    // --chapter-film FROM,TO,STEP  pictures every STEP seconds of game time from
    //   FROM to TO, cuts at their own pace. OPENUSM_CHECKPOINT=<n> starts from a
    //   checkpoint; OPENUSM_FILM_PAD="t0-t1:orders;..." holds orders between two
    //   times (letters a b x y l r L R = buttons and bumpers, t T = triggers,
    //   u d q e = the left stick, s = skips a cut, k = the hero dies, f = the
    //   script holds the camera where it is). OPENUSM_FILM_AT="t,x,y,z,yaw;..."
    //   stands the hero somewhere at a time.
#include "retry_probe.inl" // optional, separate from the honest pilot
    void film_chapter(const std::wstring& capture_file) {
        if (!city || !city->campaign) fail("--chapter-film needs --city and --mission");
        float from = 0, to = 0, step = 1;
        if (std::sscanf(options.chapter_film.c_str(),"%f,%f,%f",&from,&to,&step) != 3 || !(step > 0) || !(to >= from))
            fail("--chapter-film expects FROM,TO,STEP");
        struct Order { float from, to; std::string keys; };
        std::vector<Order> orders;
        if (const char* text = std::getenv("OPENUSM_FILM_PAD")) {
            std::stringstream lines(text);
            for (std::string item; std::getline(lines,item,';');) {
                Order order{};
                char keys[32]{};
                if (std::sscanf(item.c_str(),"%f-%f:%31s",&order.from,&order.to,keys) != 3) fail("OPENUSM_FILM_PAD: "+item);
                order.keys = keys;
                orders.push_back(order);
            }
        }
        std::vector<std::array<float,5>> stands;
        if (const char* text = std::getenv("OPENUSM_FILM_AT")) {
            std::stringstream lines(text);
            for (std::string item; std::getline(lines,item,';');) {
                auto& s = stands.emplace_back();
                if (std::sscanf(item.c_str(),"%f,%f,%f,%f,%f",&s[0],&s[1],&s[2],&s[3],&s[4]) != 5) fail("OPENUSM_FILM_AT: "+item);
            }
        }
        auto& walk = *city;
        const auto limit = static_cast<std::size_t>(to*120);
        std::size_t shots = 0, boxes = 0, asked = 0;
        float next = from;
        bool killed = false;
        RetryWindowProbe check_retry{};
        if (const auto* flag = std::getenv("OPENUSM_TEST_RETRY")) check_retry.active = flag[0] == '1';
        if (check_retry.active) check_retry.target.configure(walk);
        std::string shown;
        for (std::size_t tick = 0; tick <= limit; ++tick) {
            const float now = static_cast<float>(tick)/120;
            if (check_retry.finished) break;
            if (check_retry.active && killed && tick > check_retry.kill_tick+120*75) {
                retry_snapshot(walk,tick,"timeout");
                break;
            }
            XINPUT_GAMEPAD pad{};
            bool skip = false;
            for (auto& stand : stands) {
                if (stand[0] < 0 || now < stand[0]) continue;
                walk.hero.body.position = {stand[1],stand[2],stand[3]};
                walk.hero.body.momentum = {};
                walk.hero.facing = stand[4];
                yaw = stand[4]+3.14159265f;
                stand[0] = -1;
            }
            for (const auto& order : orders) {
                if (now < order.from || now >= order.to) continue;
                for (const char key : order.keys) switch (key) {
                    case 'a': pad.wButtons |= XINPUT_GAMEPAD_A; break;
                    case 'b': pad.wButtons |= XINPUT_GAMEPAD_B; break;
                    case 'x': pad.wButtons |= XINPUT_GAMEPAD_X; break;
                    case 'y': pad.wButtons |= XINPUT_GAMEPAD_Y; break;
                    case 'l': pad.wButtons |= XINPUT_GAMEPAD_LEFT_SHOULDER; break;
                    case 'r': pad.wButtons |= XINPUT_GAMEPAD_RIGHT_SHOULDER; break;
                    case 'L': pad.wButtons |= XINPUT_GAMEPAD_LEFT_THUMB; break;
                    case 'R': pad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB; break;
                    case 't': pad.bLeftTrigger = 255; break;
                    case 'T': pad.bRightTrigger = 255; break;
                    case 'u': pad.sThumbLY = 32767; break;
                    case 'd': pad.sThumbLY = -32767; break;
                    case 'q': pad.sThumbLX = -32767; break;
                    case 'e': pad.sThumbLX = 32767; break;
                    case 's': skip = true; break;
                    case 'f': walk.camera.rig.set_fixed_static(walk.camera.rig.view().eye,walk.hero.body.position); break;
                    case 'k':
                        if (retry_window(check_retry,walk,tick,killed) && !std::exchange(killed,true)) {
                            if (check_retry.target.active()) check_retry.target.monitor(walk,tick,true);
                            else {
                                std::printf("FILM_KILL t=%.2f\n",static_cast<double>(now));
                                walk.hero.health = 0;
                            }
                        }
                        break;
                    default: fail("OPENUSM_FILM_PAD has an unknown order");
                }
            }
            if (mission_movie) finish_mission_movie();
            const auto* state = walk.campaign ? walk.campaign->mission_state.get() : nullptr;
            if (walk.igc && skip && tick%60 == 0) SendMessageW(window,WM_KEYDOWN,VK_RETURN,0);
            if (state && state->dialog && !state->dialog->answer && tick%120 == 119) {
                campaign_key(VK_RETURN);
                ++boxes;
            }
            // The defeat's box stays a second, so that a shot can show it.
            if (!walk.death || walk.death->phase() != openusm::world::vitals::HeroDeath::Phase::Dialog) asked = 0;
            else if (++asked == 120) campaign_key(VK_RETURN);
            if (walk.campaign && walk.campaign->progress.complete) break;
            update_city(&pad);
            if (now < next || now < from) continue;
            next += step;
            const auto& p = walk.hero.body.position;
            std::string who;
            const auto list = [&](const CityFighter& f, const char* slot) {
                char text[160];
                const bool drawn = f.part < scene.parts.size() && scene.parts[f.part].visible;
                std::snprintf(text,sizeof text," %s:%u,hp%d,%s%s@%.1f,%.1f,%.1f",slot,f.script_entity,f.health,drawn ? "drawn" : "HIDDEN",
                              f.in_limbo ? ",limbo" : "",static_cast<double>(f.body.position[0]),static_cast<double>(f.body.position[1]),
                              static_cast<double>(f.body.position[2]));
                who += text;
            };
            if (rival_slot_filled()) list(walk.rival,"rival");
            for (const auto& f : walk.extra_fighters) list(f,"extra");
            const auto& chase = walk.camera.rig;
            std::printf("FILM t=%.2f shot=%zu igc=%s black=%d fixed=%d hp=%d death=%d hero=%.1f,%.1f,%.1f eye=%.1f,%.1f,%.1f checkpoint=%.0f%s\n",
                        static_cast<double>(now),shots,walk.igc ? walk.igc->name.c_str() : "-",city_fade(),chase.fixed_static(),walk.hero.health,
                        walk.death.has_value(),static_cast<double>(p[0]),static_cast<double>(p[1]),static_cast<double>(p[2]),
                        static_cast<double>(chase.view().eye[0]),static_cast<double>(chase.view().eye[1]),static_cast<double>(chase.view().eye[2]),
                        static_cast<double>(story_checkpoint().value_or(-1)),who.c_str());
            if (capture_file.empty()) continue;
            wchar_t name[32];
            std::swprintf(name,32,L"-%03zu.bmp",shots++);
            if (!render(capture_file.substr(0,capture_file.rfind(L'.'))+name)) fail("The chapter film could not render");
        }
        std::printf("CHAPTER_FILM shots=%zu boxes=%zu complete=%d\n",shots,boxes,walk.campaign && walk.campaign->progress.complete);
    }
    // --jump-probe N: N standing starts over the resident streets. Runs, jumps,
    // jumps again in the air and reports every flight that turned round.
    void probe_double_jump(unsigned count) {
        auto& walk = *city;
        auto& hero = walk.hero;
        std::mt19937 dice(20260);
        const auto roll = [&](float low, float high) { return std::uniform_real_distribution<float>(low,high)(dice); };
        const Vec home = hero.body.position;
        std::size_t flights = 0, turned = 0, walls = 0, tried = 0;
        std::map<int,std::size_t> kinds;
        double reach_total = 0;
        while (flights < count && tried < count*20u) {
            ++tried;
            const float angle = roll(-3.14159f,3.14159f), away = roll(0,90), heading = roll(-3.14159f,3.14159f);
            Vec at{home[0]+std::sin(angle)*away,home[1]+40,home[2]+std::cos(angle)*away};
            const auto floor = openusm::world::ground_height(walk.collision(),at,at[1]-60);
            if (!floor) continue;
            at[1] = *floor;
            const Vec ahead{std::sin(heading),0,std::cos(heading)};
            // Room to run and land: nothing solid 26 m ahead at three heights.
            bool open = true;
            for (const float tall : {0.6f,1.4f,3.0f,5.0f})
                open = open && openusm::world::line_clear(walk.collision(),{at[0],at[1]+tall,at[2]},
                                                          {at[0]+ahead[0]*26,at[1]+tall,at[2]+ahead[2]*26});
            if (!open) continue;
            hero.body = {};
            hero.body.position = at;
            hero.body.grounded = true;
            hero.facing = heading;
            hero.health = hero.max_health;
            yaw = heading+3.14159265f;
            pitch = 0.27f;
            XINPUT_GAMEPAD pad{};
            const auto run = [&](int ticks, WORD buttons) {
                for (int i = 0; i < ticks; ++i) {
                    // The stick that points where he goes, whatever the camera does.
                    const auto& f = walk.camera.rig.view().forward;
                    const float flat = std::max(1e-4f,std::hypot(f[0],f[2])), fx = f[0]/flat, fz = f[2]/flat;
                    const float forward = ahead[0]*fx+ahead[2]*fz, side = -ahead[0]*fz+ahead[2]*fx;
                    pad.sThumbLY = static_cast<SHORT>(std::clamp(forward,-1.0f,1.0f)*32767);
                    pad.sThumbLX = static_cast<SHORT>(std::clamp(-side,-1.0f,1.0f)*32767);
                    pad.wButtons = buttons;
                    update_city(&pad);
                }
            };
            run(90,0);
            const Vec start = hero.body.position;
            const auto along = [&](const Vec& v) { return v[0]*ahead[0]+v[2]*ahead[2]; };
            run(24,XINPUT_GAMEPAD_A);
            run(static_cast<int>(roll(6,40)),0);
            const Vec before = hero.body.momentum;
            const Vec second = hero.body.position;
            const bool air = !hero.body.grounded;
            float worst = 1e9f;
            bool wall = false;
            Vec where{};
            for (int i = 0; i < 90; ++i) {
                run(1,i < 24 ? XINPUT_GAMEPAD_A : WORD{0});
                if (hero.body.grounded) break;
                wall = wall || hero.body.wall_normal.has_value();
                const float speed = along(hero.body.momentum);
                if (speed < worst) { worst = speed; where = hero.body.position; }
            }
            ++flights;
            ++kinds[static_cast<int>(hero.body.jump_type)];
            walls += wall;
            const Vec moved{hero.body.position[0]-second[0],0,hero.body.position[2]-second[2]};
            reach_total += static_cast<double>(along(moved));
            if (!air || (worst > 0.5f && !wall)) continue;
            ++turned;
            // The thinnest faces around, and any that stands within 2 m.
            const Vec eye{second[0],second[1]+0.5f,second[2]};
            walk.collision().visit(eye[0]-2,eye[0]+2,eye[2]-2,eye[2]+2,[&](const auto& t) {
                if (turned > 6) return;
                const Vec ab{t[1][0]-t[0][0],t[1][1]-t[0][1],t[1][2]-t[0][2]}, ac{t[2][0]-t[0][0],t[2][1]-t[0][1],t[2][2]-t[0][2]};
                const auto n = cross(ab,ac);
                const float area = std::sqrt(dot(n,n));
                bool near_box = true;
                for (std::size_t axis = 0; axis < 3; ++axis)
                    near_box = near_box && std::min({t[0][axis],t[1][axis],t[2][axis]}) < eye[axis]+2 &&
                               std::max({t[0][axis],t[1][axis],t[2][axis]}) > eye[axis]-2;
                if (area > 0.01f && !near_box) return;
                std::printf("JUMP_FACE area=%.7f",static_cast<double>(area));
                for (const auto& v : t) std::printf(" %.3f,%.3f,%.3f",static_cast<double>(v[0]),static_cast<double>(v[1]),static_cast<double>(v[2]));
                std::puts("");
            });
            std::printf("JUMP_TURNED n=%zu type=%d wall=%d from=%.2f,%.2f,%.2f heading=%.2f second=%.2f,%.2f,%.2f speed=%.2f worst=%.2f at=%.2f,%.2f,%.2f\n",
                        flights,static_cast<int>(hero.body.jump_type),wall,static_cast<double>(start[0]),static_cast<double>(start[1]),
                        static_cast<double>(start[2]),static_cast<double>(heading),static_cast<double>(second[0]),static_cast<double>(second[1]),
                        static_cast<double>(second[2]),static_cast<double>(along(before)),static_cast<double>(worst),
                        static_cast<double>(where[0]),static_cast<double>(where[1]),static_cast<double>(where[2]));
        }
        std::printf("JUMP_ARC %.1f\n",static_cast<double>(walk.jump_profile.off_wall_facing_arc));
        std::printf("JUMP_PROBE flights=%zu tried=%zu turned=%zu walls=%zu mean_reach=%.2f",flights,tried,turned,walls,
                    flights ? reach_total/static_cast<double>(flights) : 0.0);
        for (const auto& [kind,times] : kinds) std::printf(" type%d=%zu",kind,times);
        std::puts("");
    }
