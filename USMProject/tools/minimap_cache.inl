// Remaster minimap, owned by one CityWalk. The two dedicated
// canvases are read only inside remaster_crop. The union includes the
// compass padding and the partially covered pixels at the right and bottom.
struct MinimapBaseCache {
    static bool enabled() {
        static const bool on = [] {
            const auto* mode = std::getenv("OPENUSM_TEST_MINI");
            return !mode || std::string_view(mode) != "0";
        }();
        return on;
    }

    static bool clear(HudImage& pixels, const HudClip& crop, float scale) {
        const auto bound = [&](float value, std::uint32_t limit, bool upper) {
            const float p = value*scale;
            return static_cast<std::size_t>(std::clamp(upper ? std::ceil(p) : p,0.0f,static_cast<float>(limit)));
        };
        const auto x0 = bound(crop.left,pixels.width,false), x1 = bound(crop.right,pixels.width,true);
        const auto y0 = bound(crop.top,pixels.height,false), y1 = bound(crop.bottom,pixels.height,true);
        if (x0>=x1 || y0>=y1) return false;
        for (auto y=y0; y<y1; ++y)
            std::memset(pixels.rgba.data()+y*pixels.row_stride+4*x0,0,(x1-x0)*4);
        return true;
    }

    // Only the frame's fixed 0.5 s stub and the black backing are retained.
    // All district samples, transparent borders, compass and pins are live.
    bool ready(const HudClip& clip, float scale, std::uint64_t generation) {
        const auto current = openusm::mods::snapshot();
        const std::array<float,4> area{clip.left,clip.top,clip.right,clip.bottom};
        if (!rgba.empty() && current && bundle.lock()==current && revision==generation &&
            density==scale && aperture==area) return true;
        rgba.clear();
        bundle = current;
        revision = generation;
        density = scale;
        aperture = area;
        return false;
    }
    void transfer(HudImage& pixels, unsigned left, unsigned top, unsigned right, unsigned bottom, bool hit) {
        const auto stride = static_cast<std::size_t>(right-left)*4;
        if (!hit) {
            columns.resize(right-left);
            for (auto x=left; x<right; ++x)
                columns[x-left] = (static_cast<float>(x)+0.5f)/density; // no side margin
            rgba.resize(stride*(bottom-top));
        }
        for (auto y=top; y<bottom; ++y) {
            auto* canvas = pixels.rgba.data()+pixels.row_stride*y+4*left;
            auto* saved = rgba.data()+stride*(y-top);
            if (hit) std::memcpy(canvas,saved,stride);
            else std::memcpy(saved,canvas,stride);
        }
    }
    std::vector<float> columns;
private:
    std::weak_ptr<const openusm::mods::Bundle> bundle;
    std::array<float,4> aperture{};
    float density = 0;
    std::uint64_t revision = 0;
    std::vector<std::uint8_t> rgba;
};
