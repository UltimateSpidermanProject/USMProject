// Members of App: the rain of the remastered picture. NATIVE: it rains when the
// game rains (missions) or when the picture's hour is the rainy one; the retail
// emitter (city_rain_geometry) keeps running but is not drawn then.

    std::chrono::steady_clock::time_point rain_clock_at{};
    double rain_clock = 0;
    bool remaster_rains() const {
        return drawn_level() && options.shaders && city && city->raining && !city->interior_return && textured && !wire &&
               !opening_active() && !rain_hidden_by_cutscene();
    }
    void rain_frame(openusm::render::Enhanced& out) {
        const auto now = std::chrono::steady_clock::now();
        const double passed = std::clamp(std::chrono::duration<double>(now-rain_clock_at).count(),0.0,0.1);
        rain_clock_at = now;
        if (!remaster_rains()) return;
        rain_clock = std::fmod(rain_clock+passed,1024.0);
        static const char* const held = std::getenv("OPENUSM_RAIN_TIME");  // captures: seconds, the rain stands still
        out.rain = 1;
        out.rain_seconds = held ? static_cast<float>(std::atof(held)) : static_cast<float>(rain_clock);
        out.rain_detail = options.effects_detail != 0;
        out.wetness = std::max(out.wetness,0.85f);  // a mission may rain at any hour
    }
