// The remastered picture. Included by vulkan_viewport.cpp, after State.
//
// NATIVE: none of this is retail. A frame with Frame::enhanced.level > 0 has its
// world drawn here: materials to a G-buffer, sun and sky light by ray queries (or
// shadow maps), reflections, fog shafts, a temporal upscaler, bloom and a tone
// curve. The result is laid into the swapchain pass where the retail world would
// have been drawn, so the pause backdrop, the HUD and captures work unchanged.

#include "enhanced_shaders.h"

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsubobject-linkage"  // only vulkan_viewport.cpp includes this
#endif

struct VulkanViewport::State::Enhanced {
    enum class Use { None, Color, Depth, Sample, Storage, CopyFrom, CopyTo };
    struct Target {
        Image image;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkExtent2D size{};
        Use use = Use::None;
        bool is_depth = false;
    };
    struct Accel {
        VkAccelerationStructureKHR handle{};
        Buffer storage;
        VkDeviceAddress address{};
    };
    struct DrawInfo {
        std::array<float,4> tint, light_direction, light_color, texgen;
        std::uint32_t diffuse, secondary, tertiary, flags, first, surface, additive, spare;
        float extrusion, spares[3];
    };
    static_assert(sizeof(DrawInfo) == 112);
    static constexpr std::size_t kLights = 128, kViews = 8, kBloom = 6, kOverlappingViews = 3;
    static constexpr std::uint32_t kSceneTextures = 4096, kTextures = kSceneTextures+kSceneryTextures, kCube = 256, kSunMap = 2048;
    struct SceneData {
        Matrix camera, inverse_camera, previous;
        std::array<float,4> eye, sun, sun_color, sky_color, ground_color, haze, size, full, jitter, view_right, view_up,
                            rim, fog_color, fog_range, mode, more;
        std::array<std::array<float,16>,kLights> lights;
        std::array<std::array<std::uint32_t,4>,144> light_tiles;
        std::array<float,4> lamp_far;  // zw: Frame::pen
        std::array<std::array<float,4>,4> lod_steps;
        std::array<std::array<float,4>,512> building_light;
        std::array<Matrix,2> cascades;
    };
    static_assert(sizeof(SceneData)%16 == 0);
    struct PassData { Matrix camera; std::array<float,4> extra; };
    struct Screen { std::array<float,4> a, b, c, d; };
    static constexpr std::uint32_t kPush = 80;

    State& s;
    bool rays = false;  // the device can trace
    bool broken = false;
    std::uint32_t texture_limit = kTextures;        // of the scene; the distant districts' come after
    std::uint32_t scenery_limit = kSceneryTextures;
    VkDeviceSize uniform_step = 0;
    VkDescriptorSetLayout world_layout{}, screen_layout{}, detail_layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet world_set{};
    VkPipelineLayout layout{}, detail_pipes{};
    VkSampler smooth{}, exact{}, detail{};
    // World pipelines: cull none / back / front.
    std::array<VkPipeline,3> solid{};
    std::array<VkPipeline,4> film{};       // blended, additive, character blend, subtractive
    std::array<VkPipeline,2> flat{}, sky{}, cube_sky{};  // decals: opaque both-sided, front; sky: solid, blended
    VkPipeline stain{}, far_blend{};       // translucent geometry over the paint
    VkPipeline sun_pipe{}, detail_pipe{};
    std::array<VkPipeline,2> ray_pipe{}, light_pipe{}, fog_pipe{};  // plain, traced
    VkPipeline blur_pipe{}, add_pipe{}, temporal_pipe{}, bloom_pipe{}, bloom_add_pipe{}, final_pipe{}, hdr_pipe{};

    Target paint, normal, motion, depth, seen, seen_blur, lit, fog, sun_maps;
    std::array<Target,2> history;
    std::array<Target,kBloom> bloom;
    std::size_t bloom_levels = 0;
    unsigned newest = 0;
    bool history_valid = false;
    Image cube;
    std::array<VkImageView,6> cube_faces{};
    // One recording per face plus the all-faces initialization/invalidation.
    std::array<VkCommandBuffer,7> cube_copies{};
    std::uint32_t cube_mips = 0;
    unsigned cube_next = 0;
    bool cube_ready = false;
    VkExtent2D full{}, size{};

    Buffer gpu_vertices, gpu_indices, before, draw_data, scene_data, instances, scratch;
    std::vector<std::array<float,3>> last;        // positions of the frame before
    std::vector<VertexRange> last_moving;
    std::map<VkImage,Image> sharp;                 // the texture an image was enlarged to
    std::set<VkImage> enlarged;                    // already filled
    bool textures_changed = true, scene_changed = true, sets_changed = true;
    Accel solid_accel, moving_accel, top_accel;
    std::uint64_t accel_revision = ~std::uint64_t{0};
    std::uint32_t solid_count = 0, scratch_align = 256;
    static constexpr std::uint32_t kGpuStampCount = 8*kViews+8;
    VkQueryPool stamps{};
    double tick_ms = 0;
    std::vector<const char*> stamp_names;
    std::map<std::string,double> stamp_sum;
    unsigned stamp_frames = 0;
    struct Past { std::size_t region; Matrix camera; int slot; };
    std::vector<Past> old_cameras;
    // A camera that a later one is laid over (a body leaving its panel) keeps
    // its finished picture apart: the shared one ends up with the later camera's.
    std::array<std::array<Target,2>,kOverlappingViews> own;
    std::vector<char> hold_state;  // per region: 0 live, 1 kept from this frame on, 2 already kept
    std::vector<CameraRegion> old_regions;
    unsigned frame_number = 0;
    unsigned old_level = 0;

    explicit Enhanced(State& state) : s(state) {}
    ~Enhanced() { release(); }

    // ---- memory -------------------------------------------------------------
    void gpu_buffer(Buffer& buffer, VkDeviceSize bytes, VkBufferUsageFlags usage, bool host = false) {
        if (buffer.handle && buffer.size >= bytes) return;
        s.destroy(buffer);
        auto create = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        create.size = std::max<VkDeviceSize>(bytes+bytes/4,256);
        create.usage = usage|(rays ? static_cast<VkBufferUsageFlags>(VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) : 0u);
        check(vkCreateBuffer(s.device,&create,nullptr,&buffer.handle),"Create enhanced buffer");
        VkMemoryRequirements needs{};
        vkGetBufferMemoryRequirements(s.device,buffer.handle,&needs);
        auto address = info<VkMemoryAllocateFlagsInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO);
        address.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocation.pNext = rays ? &address : nullptr;
        allocation.allocationSize = needs.size;
        allocation.memoryTypeIndex = s.memory_type(needs.memoryTypeBits,host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(s.device,&allocation,nullptr,&buffer.memory),"Allocate enhanced buffer");
        check(vkBindBufferMemory(s.device,buffer.handle,buffer.memory,0),"Bind enhanced buffer");
        if (host) check(vkMapMemory(s.device,buffer.memory,0,VK_WHOLE_SIZE,0,&buffer.mapped),"Map enhanced buffer");
        buffer.size = create.size;
        sets_changed = true;
    }
    VkDeviceAddress address(const Buffer& buffer) const {
        auto query = info<VkBufferDeviceAddressInfo>(VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO);
        query.buffer = buffer.handle;
        return vkGetBufferDeviceAddress(s.device,&query);
    }
    void image(Image& out, VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
               std::uint32_t mips = 1, std::uint32_t layers = 1, bool shared = false) {
        auto create = info<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        if (layers == 6) create.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        create.imageType = VK_IMAGE_TYPE_2D;
        create.format = format;
        create.extent = {extent.width,extent.height,1};
        create.mipLevels = mips;
        create.arrayLayers = layers;
        create.samples = VK_SAMPLE_COUNT_1_BIT;
        create.usage = usage;
        check(vkCreateImage(s.device,&create,nullptr,&out.handle),"Create enhanced image");
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(s.device,out.handle,&needs);
        const auto type = s.memory_type(needs.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (!shared || !s.bind_scene_image(out,needs,type)) {
            auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
            allocation.allocationSize = needs.size;
            allocation.memoryTypeIndex = type;
            check(vkAllocateMemory(s.device,&allocation,nullptr,&out.memory),"Allocate enhanced image");
            check(vkBindImageMemory(s.device,out.handle,out.memory,0),"Bind enhanced image");
        }
        out.view = view(out.handle,format,aspect,0,mips,0,layers);
    }
    VkImageView view(VkImage handle, VkFormat format, VkImageAspectFlags aspect, std::uint32_t mip, std::uint32_t mips,
                     std::uint32_t layer, std::uint32_t layers) {
        auto create = info<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        create.image = handle;
        create.viewType = layers == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
        create.format = format;
        create.subresourceRange = {aspect,mip,mips,layer,layers};
        VkImageView result{};
        check(vkCreateImageView(s.device,&create,nullptr,&result),"Create enhanced view");
        return result;
    }
    void target(Target& out, VkExtent2D extent, VkFormat format, bool is_depth = false) {
        s.destroy(out.image);
        out.format = format;
        out.size = extent;
        out.use = Use::None;
        out.is_depth = is_depth;
        const VkImageUsageFlags extra=(&out==&paint)?static_cast<VkImageUsageFlags>(VK_IMAGE_USAGE_TRANSFER_SRC_BIT):0u; // far paint
        image(out.image,extent,format,VK_IMAGE_USAGE_SAMPLED_BIT|extra|(is_depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
              : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT),is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
    }
    struct Access { VkPipelineStageFlags stage; VkAccessFlags read, write; VkImageLayout layout; };
    static Access access(Use use, bool is_depth) {
        switch (use) {
        case Use::Color: return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT,
                                 VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        case Use::Depth: return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        case Use::Sample: return {VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|(is_depth ? static_cast<VkFlags>(VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT) : 0u),
                                  VK_ACCESS_SHADER_READ_BIT|(is_depth ? static_cast<VkFlags>(VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT) : 0u),0,
                                  is_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        case Use::Storage: return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,VK_ACCESS_SHADER_WRITE_BIT,VK_IMAGE_LAYOUT_GENERAL};
        case Use::CopyFrom: return {VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT,0,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
        case Use::CopyTo: return {VK_PIPELINE_STAGE_TRANSFER_BIT,0,VK_ACCESS_TRANSFER_WRITE_BIT,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL};
        case Use::None: break;
        }
        return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,0,0,VK_IMAGE_LAYOUT_UNDEFINED};
    }
    void turn(VkImage handle, Use from, Use to, bool is_depth, std::uint32_t mip = 0, std::uint32_t mips = 1,
              std::uint32_t layer = 0, std::uint32_t layers = 1, VkCommandBuffer into = VK_NULL_HANDLE) {
        const auto a = access(from,is_depth), b = access(to,is_depth);
        auto barrier = info<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
        barrier.oldLayout = a.layout;
        barrier.newLayout = b.layout;
        barrier.srcAccessMask = a.write;
        barrier.dstAccessMask = b.read|b.write;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = handle;
        barrier.subresourceRange = {static_cast<VkImageAspectFlags>(is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT),
                                    mip,mips,layer,layers};
        vkCmdPipelineBarrier(into ? into : s.command,a.stage,b.stage,0,0,nullptr,0,nullptr,1,&barrier);
    }
    void turn(Target& t, Use to) {
        if (t.use == to && to == Use::Sample) return;
        turn(t.image.handle,t.use,to,t.is_depth);
        t.use = to;
    }
    void memory_barrier(VkPipelineStageFlags from, VkAccessFlags wrote, VkPipelineStageFlags to, VkAccessFlags reads) {
        auto barrier = info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        barrier.srcAccessMask = wrote;
        barrier.dstAccessMask = reads;
        vkCmdPipelineBarrier(s.command,from,to,0,1,&barrier,0,nullptr,0,nullptr);
    }

    // ---- set up -------------------------------------------------------------
    void init(const VkPhysicalDeviceProperties& device_info) {
        uniform_step = (sizeof(SceneData)+device_info.limits.minUniformBufferOffsetAlignment-1)/
            device_info.limits.minUniformBufferOffsetAlignment*device_info.limits.minUniformBufferOffsetAlignment;
        tick_ms = static_cast<double>(device_info.limits.timestampPeriod)*1e-6;
        const auto pictures_limit = std::min({kTextures,device_info.limits.maxPerStageDescriptorSamplers-16,
                                              device_info.limits.maxPerStageDescriptorSampledImages-16});
        texture_limit = std::min(kSceneTextures,pictures_limit);
        scenery_limit = pictures_limit-texture_limit;
        if (rays) {
            auto limits = info<VkPhysicalDeviceAccelerationStructurePropertiesKHR>(
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR);
            auto all = info<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
            all.pNext = &limits;
            vkGetPhysicalDeviceProperties2(s.physical,&all);
            scratch_align = std::max(scratch_align,limits.minAccelerationStructureScratchOffsetAlignment);
        }
        constexpr VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT;
        std::vector<VkDescriptorSetLayoutBinding> bindings{
            {0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stages,nullptr},{1,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,1,stages,nullptr},
            {2,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stages,nullptr},{3,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stages,nullptr}};
        if (rays) bindings.push_back({4,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr});
        bindings.push_back({5,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr});
        bindings.push_back({6,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,texture_limit+scenery_limit,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr});
        std::vector<VkDescriptorBindingFlags> flags(bindings.size(),0);
        flags.back() = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        auto extra = info<VkDescriptorSetLayoutBindingFlagsCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO);
        extra.bindingCount = static_cast<std::uint32_t>(flags.size());
        extra.pBindingFlags = flags.data();
        auto create = info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        create.pNext = &extra;
        create.bindingCount = static_cast<std::uint32_t>(bindings.size());
        create.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(s.device,&create,nullptr,&world_layout),"Create enhanced world layout");
        std::vector<VkDescriptorSetLayoutBinding> pictures;
        for (std::uint32_t i = 0; i < 5; ++i)
            pictures.push_back({i,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr});
        create.pNext = nullptr;
        create.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        create.bindingCount = 5;
        create.pBindings = pictures.data();
        check(vkCreateDescriptorSetLayout(s.device,&create,nullptr,&screen_layout),"Create enhanced picture layout");
        const VkDescriptorSetLayoutBinding pair[]{{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
                                                  {1,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr}};
        create.bindingCount = 2;
        create.pBindings = pair;
        check(vkCreateDescriptorSetLayout(s.device,&create,nullptr,&detail_layout),"Create enhanced detail layout");
        const VkDescriptorSetLayout sets[]{world_layout,screen_layout};
        const VkPushConstantRange push{stages,0,kPush};
        auto pipes = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        pipes.setLayoutCount = 2;
        pipes.pSetLayouts = sets;
        pipes.pushConstantRangeCount = 1;
        pipes.pPushConstantRanges = &push;
        check(vkCreatePipelineLayout(s.device,&pipes,nullptr,&layout),"Create enhanced pipeline layout");
        pipes.setLayoutCount = 1;
        pipes.pSetLayouts = &detail_layout;
        pipes.pushConstantRangeCount = 0;
        check(vkCreatePipelineLayout(s.device,&pipes,nullptr,&detail_pipes),"Create enhanced detail pipeline layout");
        std::vector<VkDescriptorPoolSize> sizes{{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,1},
                                                {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,texture_limit+scenery_limit+1}};
        if (rays) sizes.push_back({VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1});
        auto pool_info = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        pool_info.maxSets = 1;
        pool_info.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
        pool_info.pPoolSizes = sizes.data();
        check(vkCreateDescriptorPool(s.device,&pool_info,nullptr,&pool),"Create enhanced descriptor pool");
        auto allocation = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        allocation.descriptorPool = pool;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &world_layout;
        check(vkAllocateDescriptorSets(s.device,&allocation,&world_set),"Allocate enhanced world set");
        auto sampler = info<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.maxLod = VK_LOD_CLAMP_NONE;
        check(vkCreateSampler(s.device,&sampler,nullptr,&smooth),"Create enhanced sampler");
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.anisotropyEnable = VK_TRUE;
        sampler.maxAnisotropy = std::min(8.0f,device_info.limits.maxSamplerAnisotropy);
        sampler.mipLodBias = -0.6f;
        check(vkCreateSampler(s.device,&sampler,nullptr,&detail),"Create enhanced material sampler");
        sampler.anisotropyEnable = VK_FALSE;
        sampler.mipLodBias = 0;
        sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(s.device,&sampler,nullptr,&exact),"Create enhanced point sampler");
        auto query = info<VkQueryPoolCreateInfo>(VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO);
        query.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query.queryCount = kGpuStampCount;
        check(vkCreateQueryPool(s.device,&query,nullptr,&stamps),"Create enhanced timers");
        cube_mips = 1;
        for (auto side = kCube; side > 4; side /= 2) ++cube_mips;
        image(cube,{kCube,kCube},kLight,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
              VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,cube_mips,6);
        for (std::uint32_t i = 0; i < 6; ++i)
            cube_faces[i] = view(cube.handle,kLight,VK_IMAGE_ASPECT_COLOR_BIT,0,1,i,1);
        prepare_cube_copies();
        target(sun_maps,{kSunMap*2,kSunMap},VK_FORMAT_D32_SFLOAT,true);
        pipelines();
    }
    static constexpr VkFormat kLight = VK_FORMAT_R16G16B16A16_SFLOAT, kMotion = VK_FORMAT_R16G16_SFLOAT;

    struct Recipe {
        const std::uint32_t* vertex; std::size_t vertex_size;
        const std::uint32_t* fragment = nullptr; std::size_t fragment_size = 0;
        std::vector<VkFormat> colors{};
        bool mesh = false, depth_test = false, depth_write = false, depth_target = false, bias = false;
        VkCullModeFlags cull = VK_CULL_MODE_NONE;
        int blend = 0;              // 0 none, 1 alpha, 2 additive by alpha, 3 one plus one; first target only
        bool first_only = false;    // leave the other targets alone
        VkRenderPass pass{};
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        VkBlendOp color_blend_op = VK_BLEND_OP_ADD;
    };
    VkPipeline build(const Recipe& r) {
        VkPipelineShaderStageCreateInfo stages[]{info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
                                                 info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = s.make_shader(r.vertex,r.vertex_size);
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        if (r.fragment) stages[1].module = s.make_shader(r.fragment,r.fragment_size);
        stages[0].pName = stages[1].pName = "main";
        const VkVertexInputBindingDescription bindings[]{{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
                                                         {1,sizeof(std::array<float,3>),VK_VERTEX_INPUT_RATE_VERTEX}};
        const VkVertexInputAttributeDescription attributes[]{
            {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,x)},{1,0,VK_FORMAT_R8G8B8A8_UNORM,offsetof(Vertex,color)},
            {2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,u)},{3,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,normal)},
            {4,1,VK_FORMAT_R32G32B32_SFLOAT,0}};
        auto input = info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        if (r.mesh) {
            input.vertexBindingDescriptionCount = 2;
            input.pVertexBindingDescriptions = bindings;
            input.vertexAttributeDescriptionCount = 5;
            input.pVertexAttributeDescriptions = attributes;
        }
        auto assembly = info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        auto viewport = info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
        viewport.viewportCount = viewport.scissorCount = 1;
        auto raster = info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
        raster.cullMode = r.cull;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1;
        raster.depthBiasEnable = r.bias;
        auto multisample = info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
        multisample.rasterizationSamples = r.samples;
        auto depth_state = info<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
        depth_state.depthTestEnable = r.depth_test;
        depth_state.depthWriteEnable = r.depth_write;
        depth_state.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        std::vector<VkPipelineColorBlendAttachmentState> blends(std::max<std::size_t>(r.colors.size(),r.pass ? 1 : 0));
        for (std::size_t i = 0; i < blends.size(); ++i) {
            blends[i].colorWriteMask = i && r.first_only ? 0u : r.first_only ? 0x7u : 0xfu;
            if (i || !r.blend) continue;
            blends[i].blendEnable = VK_TRUE;
            blends[i].srcColorBlendFactor = r.blend == 3 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA;
            blends[i].dstColorBlendFactor = r.blend == 1 ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
            blends[i].colorBlendOp = r.color_blend_op;
            blends[i].srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            blends[i].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        }
        auto blend = info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
        blend.attachmentCount = static_cast<std::uint32_t>(blends.size());
        blend.pAttachments = blends.data();
        const VkDynamicState states[]{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR,VK_DYNAMIC_STATE_DEPTH_BIAS};
        auto dynamic = info<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
        dynamic.dynamicStateCount = r.bias ? 3 : 2;
        dynamic.pDynamicStates = states;
        auto rendering = info<VkPipelineRenderingCreateInfoKHR>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR);
        rendering.colorAttachmentCount = static_cast<std::uint32_t>(r.colors.size());
        rendering.pColorAttachmentFormats = r.colors.data();
        rendering.depthAttachmentFormat = r.depth_target ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_UNDEFINED;
        auto create = info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
        create.pNext = r.pass ? nullptr : &rendering;
        create.stageCount = r.fragment ? 2 : 1;
        create.pStages = stages;
        create.pVertexInputState = &input;
        create.pInputAssemblyState = &assembly;
        create.pViewportState = &viewport;
        create.pRasterizationState = &raster;
        create.pMultisampleState = &multisample;
        create.pDepthStencilState = &depth_state;
        create.pColorBlendState = &blend;
        create.pDynamicState = &dynamic;
        create.layout = layout;
        create.renderPass = r.pass;
        VkPipeline result{};
        const auto status = vkCreateGraphicsPipelines(s.device,VK_NULL_HANDLE,1,&create,nullptr,&result);
        for (const auto& stage : stages) vkDestroyShaderModule(s.device,stage.module,nullptr);
        check(status,"Create enhanced pipeline");
        return result;
    }
#define ENH(name) enh_##name, sizeof(enh_##name)
    void pipelines() {
        const std::vector<VkFormat> gbuffer{kLight,kLight,kMotion};
        for (std::size_t i = 0; i < 3; ++i) {
            Recipe r{ENH(world_vert),ENH(world_frag),gbuffer};
            r.mesh = r.depth_test = r.depth_write = r.depth_target = true;
            r.cull = i == 0 ? VK_CULL_MODE_NONE : i == 1 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT;
            solid[i] = build(r);
            if (i == 2) break;
            r.bias = true;
            flat[i] = build(r);
        }
        for (int i = 0; i < 2; ++i) {
            Recipe r{ENH(world_vert),ENH(world_frag),gbuffer};
            r.mesh = r.depth_target = true;
            r.blend = i;
            sky[static_cast<std::size_t>(i)] = build(r);
            Recipe face{ENH(world_vert),ENH(cube_frag),{kLight}};
            face.mesh = true;
            face.blend = i;
            cube_sky[static_cast<std::size_t>(i)] = build(face);
        }
        Recipe distant{ENH(world_vert),ENH(world_frag),gbuffer};
        distant.mesh=distant.depth_target=distant.depth_test=distant.first_only=true;
        distant.blend=1;
        far_blend=build(distant);
        Recipe mark{ENH(world_vert),ENH(stain_frag),gbuffer};
        mark.mesh = mark.depth_test = mark.depth_target = mark.bias = mark.first_only = true;
        mark.blend = 1;
        stain = build(mark);
        for (std::size_t i = 0; i < film.size(); ++i) {
            Recipe r{ENH(world_vert),ENH(effect_frag),{kLight}};
            r.mesh = r.depth_test = r.depth_target = r.bias = true;
            r.blend = i == 1 || i == 3 ? 2 : 1;
            if (i == 2) r.cull = VK_CULL_MODE_BACK_BIT;
            if (i == 3) r.color_blend_op = VK_BLEND_OP_REVERSE_SUBTRACT;
            film[i] = build(r);
        }
        Recipe sun{ENH(world_vert)};
        sun.mesh = sun.depth_test = sun.depth_write = sun.depth_target = sun.bias = true;
        sun_pipe = build(sun);
        const auto screen = [&](const std::uint32_t* code, std::size_t bytes, VkFormat format, int blend = 0) {
            Recipe r{ENH(full_vert),code,bytes,{format}};
            r.blend = blend;
            return build(r);
        };
        ray_pipe[0] = screen(ENH(rays_frag),kSeen);
        light_pipe[0] = screen(ENH(light_frag),kLight);
        fog_pipe[0] = screen(ENH(fog_frag),kLight);
        if (rays) {
            ray_pipe[1] = screen(ENH(rays_frag_rays),kSeen);
            light_pipe[1] = screen(ENH(light_frag_rays),kLight);
            fog_pipe[1] = screen(ENH(fog_frag_rays),kLight);
        }
        blur_pipe = screen(ENH(blur_frag),kSeen);
        add_pipe = screen(ENH(copy_frag),kLight,3);
        temporal_pipe = screen(ENH(temporal_frag),kLight);
        bloom_pipe = screen(ENH(bloom_frag),kLight);
        bloom_add_pipe = screen(ENH(bloom_frag),kLight,3);
        rain_pipelines();
        auto stage = info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        stage.module = s.make_shader(ENH(detail_comp));
        stage.pName = "main";
        auto create = info<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
        create.stage = stage;
        create.layout = detail_pipes;
        const auto status = vkCreateComputePipelines(s.device,VK_NULL_HANDLE,1,&create,nullptr,&detail_pipe);
        vkDestroyShaderModule(s.device,stage.module,nullptr);
        check(status,"Create enhanced detail pipeline");
    }
    static constexpr VkFormat kSeen = VK_FORMAT_R8G8B8A8_UNORM;
    // The last step is drawn inside the swapchain's own pass.
    void swapchain_created() {
        Recipe r{ENH(full_vert),ENH(final_frag)};
        r.pass = s.render_pass;
        r.samples = s.samples;
        final_pipe = build(r);
        if (s.hdr) hdr_pipe = build(Recipe{ENH(full_vert),ENH(hdr_frag),{s.swap_format}});
    }
#undef ENH
    void swapchain_lost() {
        vkDestroyPipeline(s.device,final_pipe,nullptr);
        vkDestroyPipeline(s.device,hdr_pipe,nullptr);
        final_pipe = hdr_pipe = {};
    }
    bool full_bloom = true;
    void resize(float scale, const openusm::render::Enhanced& e) {
        const VkExtent2D wanted{std::max(1u,static_cast<std::uint32_t>(static_cast<float>(s.extent.width)*scale+0.5f)),
                                std::max(1u,static_cast<std::uint32_t>(static_cast<float>(s.extent.height)*scale+0.5f))};
        const bool display_changed = full.width != s.extent.width || full.height != s.extent.height;
        const bool resolution_changed = !full.width || size.width != wanted.width || size.height != wanted.height;
        const bool bloom_changed = e.full_bloom != full_bloom;
        if (!display_changed && !resolution_changed && !bloom_changed &&
            e.shadow_blur == bool(seen_blur.image.handle) && e.volumetric_fog == bool(fog.image.handle)) return;
        full = s.extent;
        size = wanted;
        full_bloom = e.full_bloom;
        if (resolution_changed) {
            target(paint,size,kLight);
            target(normal,size,kLight);
            target(motion,size,kMotion);
            target(depth,size,VK_FORMAT_D32_SFLOAT,true);
            target(seen,size,kSeen);
            target(lit,size,kLight);
            rain_resize();
        }
        if (!e.shadow_blur) s.destroy(seen_blur.image);
        else if (resolution_changed || !seen_blur.image.handle) target(seen_blur,size,kSeen);
        if (!e.volumetric_fog) s.destroy(fog.image);
        else if (resolution_changed || !fog.image.handle)
            target(fog,{std::max(1u,size.width/2),std::max(1u,size.height/2)},kLight);
        if (display_changed) {
            for (auto& picture : history) target(picture,full,kLight);
        }
        if (display_changed || bloom_changed) {
            VkExtent2D step = full;
            const std::size_t levels = e.full_bloom ? kBloom : 1;
            for (bloom_levels = 0; bloom_levels < levels && (!bloom_levels || std::min(step.width,step.height) > 16); ++bloom_levels) {
                step = {std::max(1u,step.width/2),std::max(1u,step.height/2)};
                target(bloom[bloom_levels],step,kLight);
            }
            for (std::size_t i = bloom_levels; i < kBloom; ++i) s.destroy(bloom[i].image);
        }
        history_valid = false;
        usm_report::line("Remaster: internal=%ux%u output=%ux%u",size.width,size.height,full.width,full.height);
        std::printf("VULKAN_ENHANCED size=%ux%u full=%ux%u rays=%d\n",size.width,size.height,full.width,full.height,rays);
    }
    void release_frame_targets() {
        for (auto* t : {&far_color_target,&paint,&normal,&motion,&depth,&seen,&seen_blur,&lit,&fog,&history[0],&history[1],&rain})
            s.destroy(t->image);
        for (auto& t : bloom) s.destroy(t.image);
        for (auto& pair : own) for (auto& t : pair) s.destroy(t.image);
        for (auto& t : own_rain) s.destroy(t.image);
        full = {};
        history_valid = false;
    }
    void drop(Accel& accel) {
        if (accel.handle) vkDestroyAccelerationStructureKHR(s.device,accel.handle,nullptr);
        s.destroy(accel.storage);
        accel = {};
    }
    void release() {
        swapchain_lost();
        for (auto pipe : solid) vkDestroyPipeline(s.device,pipe,nullptr);
        for (auto pipe : film) vkDestroyPipeline(s.device,pipe,nullptr);
        for (auto* pipes : {&flat,&sky,&cube_sky,&ray_pipe,&light_pipe,&fog_pipe})
            for (auto pipe : *pipes) vkDestroyPipeline(s.device,pipe,nullptr);
        for (auto pipe : {stain,far_blend,sun_pipe,detail_pipe,blur_pipe,add_pipe,temporal_pipe,bloom_pipe,bloom_add_pipe})
            vkDestroyPipeline(s.device,pipe,nullptr);
        release_frame_targets();
        s.destroy(sun_maps.image);
        rain_release();
        release_cube_copies();
        for (auto face : cube_faces) vkDestroyImageView(s.device,face,nullptr);
        s.destroy(cube);
        for (auto& [handle, big] : sharp) s.destroy(big);
        sharp.clear();
        for (auto* accel : {&solid_accel,&moving_accel,&top_accel}) drop(*accel);
        for (auto* buffer : {&gpu_vertices,&gpu_indices,&before,&draw_data,&scene_data,&instances,&scratch,&scratch_moving,&scratch_top,&scratch_scenery}) s.destroy(*buffer);
        for (auto old : old_views) vkDestroyImageView(s.device,old,nullptr);
        for (auto sampler : {smooth,exact,detail}) vkDestroySampler(s.device,sampler,nullptr);
        vkDestroyQueryPool(s.device,stamps,nullptr);
        vkDestroyDescriptorPool(s.device,pool,nullptr);
        vkDestroyPipelineLayout(s.device,layout,nullptr);
        vkDestroyPipelineLayout(s.device,detail_pipes,nullptr);
        for (auto set : {world_layout,screen_layout,detail_layout}) vkDestroyDescriptorSetLayout(s.device,set,nullptr);
    }
    // A retail texture is going away.
    void forget(VkImage handle) {
        const auto found = sharp.find(handle);
        if (found == sharp.end()) return;
        auto big = found->second;
        sharp.erase(found);
        enlarged.erase(handle);
        s.destroy(big);
        textures_changed = true;
    }

#include "vulkan_enhanced_frame.inl"
#include "vulkan_rain.inl"
};
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
