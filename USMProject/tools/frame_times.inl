// NATIVE: opt-in time recording in VulkanViewport::State.
    // Optional F4 probe. Keep output outside the measured loop. A frame here
    // runs from one completed present to the next, covering the viewer gap
    // (simulation and assembly) as well as Vulkan. Windows charges CPU time
    // in coarse ticks, useful for groups only, never for an individual frame.
    struct FrameTimingProbe {
        using Clock = std::chrono::steady_clock;
        struct Sample {
            double gap = 0, fence = 0, acquire = 0, upload = 0;
            double other = 0, geometry = 0, draws = 0, world = 0, maps = 0, materials = 0;
            double submit = 0, present = 0, overlay = 0, thread = 0, process = 0;
            std::size_t solid = 0, moving = 0, visible = 0;
        };
        bool enabled = [] {
            const auto* flag = std::getenv("OPENUSM_TEST_CPU_TRACE");
            return flag && flag[0]=='1' && !flag[1];
        }();
        static constexpr std::size_t sample_limit = 4096;
        std::vector<Sample> saved;
        // Host recording costs, not GPU timestamps. Save the largest individual
        // interval for each slow group; never print from inside a frame.
        struct Part { const char* task = "-"; double duration = 0; };
        struct Spike { std::size_t frame; const char* group; double total; Part peak; };
        Part world_peak, maps_peak, other_peak;
        std::vector<Spike> spikes;
        std::size_t frame_count = 0;
        static constexpr std::size_t spike_limit = 512;
        Sample sample;
        double overlay_wait = 0;
        Clock::time_point cursor{};
        std::uint64_t thread_units = 0, process_units = 0;
        static double ms(Clock::duration elapsed) {
            return std::chrono::duration<double,std::milli>(elapsed).count();
        }
        static std::uint64_t time_units(bool current_thread) {
            FILETIME born{}, exited{}, kernel{}, user{};
            const bool ok = (current_thread ?
                GetThreadTimes(GetCurrentThread(),&born,&exited,&kernel,&user) :
                GetProcessTimes(GetCurrentProcess(),&born,&exited,&kernel,&user)) != FALSE;
            if (!ok) return 0;
            const auto ticks = [](const FILETIME& t) {
                return (static_cast<std::uint64_t>(t.dwHighDateTime)<<32) | t.dwLowDateTime;
            };
            return ticks(kernel)+ticks(user);
        }
        void mark(double& into, Part* peak = nullptr, const char* task = nullptr) {
            if (!enabled) return;
            const auto now = Clock::now();
            const double elapsed = ms(now-cursor);
            cursor = now;
            into += elapsed;
            if (peak && elapsed > peak->duration) *peak = {task,elapsed};
        }
        void world(const char* task) { mark(sample.world,&world_peak,task); }
        void maps(const char* task) { mark(sample.maps,&maps_peak,task); }
        void other(const char* task) { mark(sample.other,&other_peak,task); }
        void begin() {
            if (!enabled) return;
            sample = {};
            world_peak = maps_peak = other_peak = {};
            if (saved.empty()) {
                saved.reserve(sample_limit);
                spikes.reserve(spike_limit);
                thread_units = time_units(true);
                process_units = time_units(false);
                cursor = Clock::now();
            } else mark(sample.gap);
            sample.overlay = std::exchange(overlay_wait,0.0);
        }
        void end(std::size_t visible_draws) {
            if (!enabled) return;
            mark(sample.present);
            sample.visible = visible_draws;
            const auto cpu_thread = time_units(true), cpu_process = time_units(false);
            if (cpu_thread >= thread_units) sample.thread = static_cast<double>(cpu_thread-thread_units)*0.0001;
            if (cpu_process >= process_units) sample.process = static_cast<double>(cpu_process-process_units)*0.0001;
            thread_units = cpu_thread;
            process_units = cpu_process;
            ++frame_count;
            if (saved.size() < sample_limit) saved.push_back(sample);
            const auto remember = [&](const char* group, double total, Part peak) {
                if (total > 12.0 && spikes.size() < spike_limit)
                    spikes.push_back({frame_count,group,total,peak});
            };
            remember("world",sample.world,world_peak);
            remember("maps",sample.maps,maps_peak);
            remember("other",sample.other,other_peak);
            if (saved.size() >= sample_limit && spikes.size() >= spike_limit) enabled = false;
        }
        void report() const {
            std::size_t frame = 0;
            for (const auto& v : saved)
                std::printf("TEST_CPU_FRAME frame=%zu gap=%.4f fence=%.4f acquire=%.4f upload=%.4f other=%.4f "
                            "geometry=%.4f draws=%.4f world=%.4f maps=%.4f materials=%.4f submit=%.4f swap=%.4f "
                            "overlay=%.4f thread=%.4f process=%.4f solid=%zu moving=%zu visible=%zu\n",
                            ++frame,v.gap,v.fence,v.acquire,v.upload,v.other,v.geometry,v.draws,v.world,v.maps,
                            v.materials,v.submit,v.present,v.overlay,v.thread,v.process,v.solid,v.moving,v.visible);
            for (const auto& hit : spikes)
                std::printf("TEST_CPU_SPIKE frame=%zu group=%s total_ms=%.4f task=%s task_ms=%.4f\n",
                            hit.frame,hit.group,hit.total,hit.peak.task,hit.peak.duration);
        }
    } frame_timing_probe;
