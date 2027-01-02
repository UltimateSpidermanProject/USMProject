    // Use GPU timestamps: CPU streaming, the FPS cap and VSync must not
    // push the render resolution down. A fixed scale bypasses the controller.
    struct DynamicFrameBudget {
        float ceiling = 1.0f, current = 1.0f;
        unsigned level = 0, slow = 0, fast = 0, cooldown = 0;
        double average_ms = 0;
        bool held = false;
        float scale(const openusm::render::Enhanced& scene,double gpu_ms) {
            const auto requested = std::clamp(scene.scale,0.5f,1.0f);
            if (scene.hold_scale) {
                held = true;
                return scene.automatic_scale && level == scene.level && ceiling == requested ? current : requested;
            }
            if (!scene.automatic_scale) {
                level = 0;
                return requested;
            }
            if (level != scene.level || ceiling != requested) {
                level = scene.level;
                ceiling = current = requested;
                slow = fast = cooldown = 0;
                average_ms = 0;
                return current;
            }
            if (std::exchange(held,false)) {
                slow = fast = 0;
                average_ms = 0;
                return current;
            }
            if (gpu_ms <= 0) return current;
            if (cooldown) {
                --cooldown;
                return current;
            }
            average_ms += (gpu_ms-average_ms)*(average_ms > 0 ? 0.125 : 1.0);
            slow = average_ms > 14.5 ? slow+1 : 0;
            fast = average_ms < 10.0 ? fast+1 : 0;
            if (slow >= 20 || fast >= 180) {
                // Pixel costs scale with the square of the resolution. Skip
                // intermediate allocations when a heavy scene is far over budget.
                auto next = current + 0.0625f;
                if (slow >= 20) {
                    const auto target = current*static_cast<float>(std::sqrt(13.5/average_ms));
                    const auto aligned = std::floor(target*16.0f)/16.0f;
                    next = std::clamp(aligned,current-0.1875f,current-0.0625f);
                }
                next = std::clamp(next,0.5f,ceiling);
                if (current != next && std::getenv("OPENUSM_GPU_TIMES"))
                    std::printf("ADAPTIVE_SCALE gpu_ms=%.3f scale=%.3f\n",gpu_ms,static_cast<double>(next));
                if (current != next) {
                    current = next;
                    cooldown = 90;
                    average_ms = 0;
                }
                slow = fast = 0;
            }
            return current;
        }
    } frame_budget;
