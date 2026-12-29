    // Use GPU timestamps: CPU streaming, the FPS cap and VSync must not
    // push the render resolution down. A fixed scale bypasses the controller.
    struct DynamicFrameBudget {
        float ceiling = 1.0f, current = 1.0f;
        unsigned level = 0, slow = 0, fast = 0;
        float scale(const openusm::render::Enhanced& scene,double gpu_ms) {
            const auto requested = std::clamp(scene.scale,0.5f,1.0f);
            if (!scene.automatic_scale) {
                level = 0;
                return requested;
            }
            if (level != scene.level || ceiling != requested) {
                level = scene.level;
                ceiling = current = requested;
                slow = fast = 0;
                return current;
            }
            if (gpu_ms <= 0) return current;
            slow = gpu_ms > 14.5 ? slow+1 : 0;
            fast = gpu_ms < 10.0 ? fast+1 : 0;
            if (slow >= 20 || fast >= 180) {
                const auto next = std::clamp(current + (slow >= 20 ? -0.0625f : 0.0625f),0.5f,ceiling);
                if (current != next && std::getenv("OPENUSM_GPU_TIMES"))
                    std::printf("ADAPTIVE_SCALE gpu_ms=%.3f scale=%.3f\n",gpu_ms,static_cast<double>(next));
                current = next;
                slow = fast = 0;
            }
            return current;
        }
    } frame_budget;
