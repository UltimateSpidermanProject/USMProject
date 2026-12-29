// Members of Enhanced: the rain of the remastered picture (shaders/enhanced/rain.frag).
// NATIVE: retail follows the camera with one emitter; this one rains on the city.

    Target rain, rain_cover;  // the drops, over the window; the city from straight above
    std::array<Target,kOverlappingViews> own_rain;
    VkPipeline rain_pipe{};
    bool rain_shown = false;
    std::array<float,2> rain_center{};
    std::uint64_t rain_revision = ~std::uint64_t{0};
    static constexpr std::uint32_t kRainCover = 1024;
    static constexpr float kRainReach = 100, kRainHeight = 1.0f/1200, kRainLow = 0.25f;
    static constexpr std::array<float,2> kRainLean{0.13f,0.06f};  // wind over speed of fall

    void rain_pipelines() {
        Recipe r{enh_full_vert,sizeof(enh_full_vert),enh_rain_frag,sizeof(enh_rain_frag),{kLight}};
        rain_pipe = build(r);
        target(rain_cover,{kRainCover,kRainCover},VK_FORMAT_D32_SFLOAT,true);
    }
    void rain_resize() {  // soft thin lines: 1.45 million pixels carry them on any screen
        const float pixels = static_cast<float>(size.width)*static_cast<float>(size.height);
        const float part = std::min(1.0f,std::sqrt(1.45e6f/std::max(pixels,1.0f)));
        const auto side = [part](std::uint32_t n) { return std::max(1u,static_cast<std::uint32_t>(static_cast<float>(n)*part)); };
        target(rain,{side(size.width),side(size.height)},kLight);
    }
    void rain_release() {
        vkDestroyPipeline(s.device,rain_pipe,nullptr);
        for (auto& layer : own_rain) s.destroy(layer.image);
        s.destroy(rain.image);
        s.destroy(rain_cover.image);
    }
    // What has a roof over it: straight up, or a tower would keep the street on
    // its lee side dry. The city stands still: only drawn again when it changed
    // or the camera is somewhere else.
    void draw_rain_cover(const Frame& f) {
        rain_shown = f.enhanced.rain > 0;
        if (!rain_shown) return;
        const auto& eye = f.enhanced.eye;
        const std::array<float,2> here{eye[0],eye[2]};
        const bool near_center = std::max(std::abs(here[0]-rain_center[0]),std::abs(here[1]-rain_center[1])) < 20;
        if (rain_revision == f.enhanced.revision && near_center) return;
        rain_revision = f.enhanced.revision;
        rain_center = {std::round(here[0]/10)*10,std::round(here[1]/10)*10};
        Matrix m{};
        m[0] = m[9] = 1/kRainReach;
        m[6] = kRainHeight;
        m[12] = -rain_center[0]/kRainReach;
        m[13] = -rain_center[1]/kRainReach;
        m[14] = kRainLow;
        m[15] = 1;
        turn(rain_cover,Use::Depth);
        begin({},rain_cover.image.view,true,true,whole(rain_cover));
        window(rain_cover.size);
        bind_mesh();
        use_world(0);
        vkCmdBindPipeline(s.command,VK_PIPELINE_BIND_POINT_GRAPHICS,sun_pipe);
        vkCmdSetDepthBias(s.command,0,0,0);
        push(m,false);
        std::uint32_t number = 0;
        if (f.enhanced.solid) for (const auto& d : *f.enhanced.solid) draw_item(d,number++);
        vkCmdEndRenderingKHR(s.command);
    }
    bool rain_in_view(const View& view) const {
        return rain_shown && (view.shows & 0xa0u) == 0x20u;
    }
    Target& rain_target(const View& view) {
        return view.slot >= 0 ? own_rain[static_cast<std::size_t>(view.slot)] : rain;
    }
    void draw_rain(const Frame& f, const View& view, std::size_t index) {
        if (!rain_in_view(view)) return;
        auto& drops = rain_target(view);
        if (!drops.image.handle || drops.size.width != rain.size.width || drops.size.height != rain.size.height)
            target(drops,rain.size,kLight);
        for (auto* input : {&depth,&normal,&rain_cover}) turn(*input,Use::Sample);
        turn(drops,Use::Color);
        begin({{drops.image.view,false}},VK_NULL_HANDLE,false,false,shrink(view.area,size,drops.size));
        window(drops.size);
        vkCmdBindPipeline(s.command,VK_PIPELINE_BIND_POINT_GRAPHICS,rain_pipe);
        use_world(index);
        pictures({{depth.image.view,true},{normal.image.view,false},{rain_cover.image.view,true}});
        // One pixel at one metre: from the height of the view the camera shows.
        const auto& c = view.camera;
        const float up = std::sqrt(c[1]*c[1]+c[5]*c[5]+c[9]*c[9]), ahead = std::sqrt(c[3]*c[3]+c[7]*c[7]+c[11]*c[11]);
        const float pixel = 2*ahead/std::max(up*static_cast<float>(rain.size.height),1e-3f);
        Screen data{};
        data.a = {f.enhanced.rain_seconds,f.enhanced.rain,f.enhanced.rain_detail ? 1.0f : 0.0f,pixel};
        data.b = {rain_center[0],rain_center[1],kRainReach,1};
        data.c = {kRainLean[0],kRainLean[1],kRainHeight,kRainLow};
        vkCmdPushConstants(s.command,layout,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(data),&data);
        vkCmdDraw(s.command,3,1,0,0);
        vkCmdEndRenderingKHR(s.command);
        if (view.slot >= 0) turn(drops,Use::Sample);
    }
