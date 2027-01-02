// Members of App for the Original edition alone: what remaster_*.inl defines
// and the viewer mentions (edition_original.h). Nothing here draws anything.

    using Part = openusm::remaster::Part;
    static constexpr bool ui_new(Part) { return false; }
    static constexpr bool ui_hud() { return false; }
    static constexpr bool ui_any() { return false; }
    static std::vector<FrontRow> interface_rows() { return {}; }
    static void interfaces_change(const FrontRow&, int) {}
    static void verify_interfaces(const std::wstring&) { fail("The interfaces test requires the Remaster edition"); }
    static constexpr bool remaster() { return false; }
    static constexpr std::size_t kRemasterRows = 9;
    static constexpr bool remaster_world = false;  // the city behind the menus
    bool page_shown = false;  // a comic page is on the screen
    bool tips_test = false;
    static constexpr bool gallery_ready() { return false; }
    static constexpr unsigned picture_level() { return 0; }
    static constexpr unsigned drawn_level() { return 0; }
    std::vector<FrontRow> front_rows() const { return retail_front_rows(); }

    // Kept drawings.
    std::wstring remaster_hud_key, remaster_front_key;
    std::map<std::string,openusm::format::DdsImage> remaster_pictures;
    std::size_t remaster_group = 0;
    bool remaster_canvas_used = false, remaster_hud_up = false;
    struct RemasterCard { std::wstring key; };
    std::array<RemasterCard,1> cards;
    std::uint64_t light_scene = 0;

    // Interface.
    // The overlay's share of the window for the menus.
    std::array<float,2> front_display_size() const { return fit_display(static_cast<float>(front_canvas_width())/HudCanvas::height); }
    openusm::remaster::Painter remaster_painter;
    openusm::remaster::Painter& remaster_paint() { return remaster_painter; }
    void remaster_backdrop(openusm::remaster::Painter&) {}
    struct RemasterKey {};
    void remaster_gallery(RemasterKey, ULONGLONG) {}
    void remaster_loading(RemasterKey, ULONGLONG) {}
    std::optional<HudCanvas> remaster_hud_canvas;
    HudCanvas& remaster_canvas(bool = false) { return remaster_hud_canvas.emplace(HudCanvas::width,hud_scale()); }
    RemasterSink* remaster_begin_hud(std::uint64_t) { return nullptr; }
    std::size_t remaster_minimap(std::optional<float>) { return 0; }
    void remaster_present_hud(HudCanvas&, int) {}
    void refresh_remaster_front(ULONGLONG) {}
    std::optional<bool> remaster_front_input(WPARAM) { return std::nullopt; }
    bool remaster_mouse(int, int, bool) { return false; }
    bool remaster_close_tip() { return false; }
    void remaster_let_go() {}
    static constexpr const HudPanel* probe_boss = nullptr;
    void remaster_ask(std::nullopt_t) {}
    void remaster_beside_map() {}
    void remaster_forget_tips() {}
    void remaster_pass_boxes() {}
    void cards_update() {}
    void remaster_toggle() {}
    void verify_remaster(const std::wstring&) {}

    // The city behind the menus.
    static constexpr bool remaster_world_page() { return false; }
    void remaster_poll_world() {}
    bool remaster_release_world() { return true; }
    void remaster_step_world() {}
    void remaster_camera(Vec&, Vec&, Vec&, float&) const {}

    // The map.
    struct RemasterMap {
        struct Panel { std::vector<openusm::remaster::Zone> zones; };
        std::array<Panel,1> panels;
        std::array<bool,openusm::world::zoom_map::kFilterCount> on{};
        bool focus = false;
    } rmap;
    void remaster_map_open() {}
    void remaster_map_page() {}
    void remaster_map_probe() {}
    void remaster_map_frame() {}
    float remaster_map_hour() const { return 0; }
    void remaster_map_input(openusm::world::zoom_map::Input&, const CityPadInput&, float) {}
    bool remaster_map_key(WPARAM, bool) { return false; }
    bool remaster_map_click(int, int) { return false; }
    static const openusm::world::zoom_map::Pose& remaster_map_pose(const openusm::world::zoom_map::Pose& pose) { return pose; }

    // The black sweep between screens.
    enum class WipeStep { None, Cover, Hold, Reveal };
    struct Wipe { WipeStep step = WipeStep::None; bool loaded = false; int frames = 0; std::function<void()> then; } wipe;
    static constexpr bool wipe_keeps_overlay() { return false; }
    bool wipe_test = false;
    static constexpr bool wipes_on() { return false; }
    static constexpr bool wipe_covering() { return false; }
    void wipe_start(bool) {}
    void wipe_update() {}
    static bool wipe_defer(const std::function<void()>&) { return false; }

#ifdef OPENUSM_HAS_VULKAN
    // The picture: the game's own hour, light and rain.
    struct LightClock { std::size_t from = 0, to = 0; float blend = 0; bool own = false; };
    LightClock light_clock;
    LightClock light_hour() const { return {options.city_time,options.city_time,0,false}; }
    struct LightHourGuard {  // the frame may change the hour while it is drawn
        std::size_t& hour;
        std::size_t kept;
        bool* rain;
        bool rained;
        ~LightHourGuard() {
            hour = kept;
            if (rain) *rain = rained;
        }
    };
    static std::size_t light_phase(const Batch&, std::size_t phase) { return phase; }
    static std::array<float,4> light_tint(std::uint32_t) { return {1,1,1,1}; }
    template<class Regions>
    void light_frame(openusm::render::Frame&, std::size_t, std::size_t, const Regions&) {}
    static constexpr openusm::render::Surface light_surface(const Batch&) { return openusm::render::Surface::Plain; }
    void picture_place() {}
    static constexpr bool remaster_rains() { return false; }
    static bool beam_siren(const std::string&) { return false; }
    static bool symbiote_geometry(openusm::render::Frame&, const std::vector<std::uint8_t>&) { return false; }
#endif
