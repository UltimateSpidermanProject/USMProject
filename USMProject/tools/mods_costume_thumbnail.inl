// Inside App. The caller supplies an isolated, fully textured gallery model.
// The same idle pose and ink/sphere materials appear in the rotating viewer.
    static std::shared_ptr<const HudImage> mods_costume_thumbnail(const UnlockModel& model) {
        const auto& body = model.pose();
        if (body.vertices.empty() || body.indices.empty()) return {};
        // The costume grid is 164 x 116. Render at twice the tile resolution
        // so the mask, webbing and outline survive the UI's downsampling.
        constexpr unsigned tile_w = 328, tile_h = 232;
        const auto* idle = body.animation && body.animation->frames && body.animation->duration > 0
            ? &*body.animation : nullptr;
        const auto count = body.parts.empty() ? body.vertices.size() : body.parts.front().vertex_count;
        const auto& points = idle && idle->positions.size() >= count ? idle->positions : body.bind_positions;
        const auto n = std::min(count,points.size());
        if (!n) return std::make_shared<HudImage>(render_unlock_model(model,0,tile_w,tile_h));

        // Frame the mask and chest in the first pose, rather than the entire
        // animation or the bind pose. Custom meshes may lack a head joint.
        float feet = points.front()[1], crown = feet;
        for (std::size_t i = 0; i < n; ++i) {
            feet = std::min(feet,points[i][1]);
            crown = std::max(crown,points[i][1]);
        }
        const float span = crown-feet;
        if (!(span > 1e-5f) || !std::isfinite(span)) return {};
        std::array<float,3> centre{};
        if (idle && !idle->head.empty() && idle->head.front()[1] > crown-span*0.30f &&
            idle->head.front()[1] <= crown) {
            centre = idle->head.front();
        } else {
            std::size_t samples = 0;
            for (std::size_t i = 0; i < n; ++i) if (points[i][1] >= crown-span*0.12f) {
                centre[0] += points[i][0];
                centre[2] += points[i][2];
                ++samples;
            }
            if (!samples) return {};
            centre[0] /= static_cast<float>(samples);
            centre[2] /= static_cast<float>(samples);
        }
        openusm::render::ModelViewCamera shot;
        const float half = span*0.18f;
        shot.fov_y = 0.36f;
        shot.yaw = -0.18f;
        shot.target = {centre[0],crown-half*0.84f,centre[2]};
        shot.distance = half/std::tan(shot.fov_y*0.5f);
        auto portrait = render_unlock_model(model,0,tile_w,tile_h,&shot);
        // A non-humanoid replacement may put a prop above the skeleton.
        // Show its entire silhouette instead of a nearly empty crop.
        const auto coverage = openusm::render::model_view_coverage(portrait);
        if (coverage.covered < coverage.pixels/12)
            portrait = render_unlock_model(model,0,tile_w,tile_h);
        return std::make_shared<HudImage>(std::move(portrait));
    }
