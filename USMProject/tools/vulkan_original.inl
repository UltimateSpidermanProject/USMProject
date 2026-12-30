// The Original edition alone (OPENUSM_REMASTER=0). Included by
// vulkan_viewport.cpp in the place of vulkan_enhanced.inl: State::enhanced is
// never made, so none of this runs.
struct VulkanViewport::State::Enhanced {
    explicit Enhanced(State&) {}
    struct View {
        Matrix camera;
        std::size_t region = 0;
        unsigned shows = 0x7f;
        bool spoiled = false;
    };
    std::vector<View> views;
    std::vector<char> hold_state;
    bool rays = false, scene_changed = false, textures_changed = false;
    void init(const VkPhysicalDeviceProperties&) {}
    void forget(VkImage) {}
    void release_frame_targets() {}
    void swapchain_lost() {}
    void swapchain_created() {}
    bool draw(const Frame&, bool) { return false; }
    void to_hdr_screen(VkImageView, VkImageView) {}
    void present(std::size_t = 0, bool = false) {}
};
