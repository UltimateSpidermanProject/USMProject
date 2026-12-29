// NATIVE: automatic resolution only. Keep a stable size over a run of
// frames. A hysteresis band avoids resizing the targets on every spike.
    struct DynamicFrameBudget {
        float ceiling=1.0f, multiplier=1.0f;
        unsigned level=0, frames=0, slow=0;
        double sum=0;
        std::chrono::steady_clock::time_point previous{};
        float scale(const openusm::render::Enhanced& scene,VkExtent2D extent) {
            const float pixels=std::max(1.0f,static_cast<float>(extent.width)*static_cast<float>(extent.height));
            const float automatic=std::clamp(std::sqrt((scene.level>1?1.55e6f:1.8e6f)/pixels),0.5f,1.0f);
            if (!render_stages::on(render_stages::Budget) || std::abs(scene.scale-automatic)>0.0001f || automatic==1.0f) {
                level=0;
                return scene.scale;
            }
            const auto now=std::chrono::steady_clock::now();
            const double ms=std::chrono::duration<double,std::milli>(now-previous).count();
            previous=now;
            if (level!=scene.level || ceiling!=automatic || ms>250.0) {
                level=scene.level;
                ceiling=automatic;
                multiplier=0.875f;
                frames=slow=0;
                sum=0;
            } else {
                sum+=std::min(ms,48.0);
                if (ms>19.0) ++slow;
                if (++frames>=90) {
                    if (sum>90*16.55 || slow>22) multiplier=std::max(0.69f,multiplier-0.0625f);
                    else if (sum<90*13.0 && slow<4) multiplier=std::min(1.0f,multiplier+0.0625f);
                    if (std::getenv("OPENUSM_GPU_TIMES"))
                        std::printf("TEST_SCALE level=%u mean_ms=%.3f late=%u next=%.3f\n",
                                    level,sum/90,slow,static_cast<double>(multiplier*ceiling));
                    sum=0;
                    frames=slow=0;
                }
            }
            return std::max(0.5f,ceiling*multiplier);
        }
    } frame_budget;
