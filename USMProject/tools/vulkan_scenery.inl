// Distant districts for the option "DISTANCIA DE DIBUJADO". Included by
// vulkan_viewport.cpp, after State. NATIVE: retail draws nothing past 167 m but
// the boxes of the far city.
//
// Each district is one Scenery: its vertices, their bare positions (the second
// stream of the remastered picture) and its indices in one buffer of the card,
// never rewritten. A worker fills it in system memory; frames copy it in chunks.
// Distant pictures share a reduced base level. Only buildings get a mip chain.
// Identical pictures can be shared across districts with the same mip policy.

struct SceneryStaging {
    explicit SceneryStaging(VulkanViewport::State& state) : owner(state) {}
    ~SceneryStaging() { owner.retire({buffer,{},{},{}}); }
    SceneryStaging(const SceneryStaging&) = delete;
    SceneryStaging& operator=(const SceneryStaging&) = delete;
    VulkanViewport::State& owner;
    Buffer buffer;
};

struct SceneryTexture {
    explicit SceneryTexture(VulkanViewport::State& state) : owner(state) {}
    ~SceneryTexture() {
        if (image.handle) owner.retire({{},{},image,slot});
    }
    SceneryTexture(const SceneryTexture&) = delete;
    SceneryTexture& operator=(const SceneryTexture&) = delete;
    VulkanViewport::State& owner;
    Image image;
    std::uint32_t slot = kSceneryTextures; // no descriptor slot until image creation succeeds
    VkExtent2D size{};
    std::vector<VkDeviceSize> levels;  // offsets in `from`, until it is on the card
    std::shared_ptr<SceneryStaging> from;
    std::uint64_t key = 0;
};

struct Scenery {
    explicit Scenery(VulkanViewport::State& state) : owner(state) {}
    ~Scenery() { owner.retire({buffer,accel_storage,{},0,accel,mesh_page,mesh_offset}); }
    Scenery(const Scenery&) = delete;
    Scenery& operator=(const Scenery&) = delete;
    VulkanViewport::State& owner;
    Buffer buffer;
    std::size_t mesh_page = kNoTexturePage;
    VkDeviceSize mesh_offset = 0;
    VkDeviceSize positions = 0, indices = 0, bytes = 0;
    std::uint32_t vertex_count = 0, solid = 0;  // the first `solid` indices throw shadows
    std::vector<std::shared_ptr<SceneryTexture>> textures;
    std::shared_ptr<SceneryStaging> from;
    VkDeviceSize copied = 0;
    bool queued = false, resident = false, paced = false;
    // Sun shadows of the remastered picture.
    VkAccelerationStructureKHR accel{};
    Buffer accel_storage;
    VkDeviceAddress accel_address{};
};

void VulkanViewport::State::retire(RetiredScenery item) {
    const SceneryGuard lock(scenery_mutex);
    scenery_retired.push_back(item);
}

// After the fence of the last frame: nothing on the card uses them any more.
void VulkanViewport::State::free_retired_scenery(bool flush) {
    // A teleport or a distance change can retire hundreds of images at once.
    // Keep the slots reserved until each descriptor has actually been released.
    constexpr std::size_t per_frame = 48;
    std::vector<RetiredScenery> gone;
    const SceneryGuard lock(scenery_mutex);
    if (scenery_spare.handle && (flush || ++scenery_spare_frames >= 120))
        destroy(scenery_spare);
    if (flush || scenery_retired.size() <= per_frame) gone.swap(scenery_retired);
    else {
        const auto first = scenery_retired.end()-per_frame;
        gone.assign(first,scenery_retired.end());
        scenery_retired.erase(first,scenery_retired.end());
    }
    for (auto& item : gone) {
        if (item.accel) vkDestroyAccelerationStructureKHR(device,item.accel,nullptr);
        // The only mapped retiree is SceneryStaging. Never cache device-local
        // geometry, a partial allocation, or a large one-off transfer.
        if (!flush && item.first.mapped && item.first.size && item.first.size <= (16u<<20) &&
            item.first.size > scenery_spare.size) {
            std::swap(scenery_spare,item.first);
            scenery_spare_frames = 0;
        }
        if (item.mesh_page != kNoTexturePage) item.first.memory = {};
        destroy(item.first);
        destroy(item.second);
        if (item.mesh_page != kNoTexturePage) {
            auto& page = scenery_mesh_pages[item.mesh_page];
            const auto range = page.occupied.find(item.mesh_offset);
            scenery_mesh_slack += range->second;
            page.occupied.erase(range);
            if (page.occupied.empty()) {
                scenery_mesh_slack -= kTexturePageBytes;
                vkFreeMemory(device,page.memory,nullptr);
                page = {};
            }
        }
        if (!item.image.handle) continue;
        if (item.image.descriptor) vkFreeDescriptorSets(device,scenery_pool,1,&item.image.descriptor);
        vkDestroyImageView(device,item.image.view,nullptr);
        vkDestroyImage(device,item.image.handle,nullptr);
        if (item.image.page == kNoTexturePage) vkFreeMemory(device,item.image.memory,nullptr);
        else {
            auto& page = scenery_pages[item.image.page];
            page.occupied.erase(item.image.page_offset);
            if (page.occupied.empty()) {
                vkFreeMemory(device,page.memory,nullptr);
                page = {};
            }
        }
        if (item.slot == kSceneryTextures) continue;
        scenery_texture_bytes -= item.image.bytes;
        scenery_descriptors[item.slot] = {};
        scenery_free.push_back(item.slot);
    }
}

void VulkanViewport::State::release_scenery() {
    scenery_queue.clear();
    free_retired_scenery(true);
    for (const auto& page : scenery_pages) vkFreeMemory(device,page.memory,nullptr);
    for (const auto& page : scenery_mesh_pages) vkFreeMemory(device,page.memory,nullptr);
    vkDestroyDescriptorPool(device,scenery_pool,nullptr);
}

// Lock only the page metadata. A driver allocation can block long enough to
// stall retirement on the render thread. Recheck after allocating, as a fence
// or another worker may have made a range available in the meantime.
// Return the handle by value: the vector may grow as soon as the lock drops.
static VkDeviceMemory reserve_scenery_memory(VkDevice device, SceneryLock& mutex,
        std::vector<TexturePage>& pages, VkMemoryRequirements needs, VkMemoryAllocateInfo allocation,
        std::size_t& index, VkDeviceSize& start, VkDeviceSize* slack = nullptr) {
    const auto claim = [&]() -> VkDeviceMemory { // caller holds mutex
        for (std::size_t i = 0; i < pages.size(); ++i) {
            auto& page = pages[i];
            if (!page.memory || page.type != allocation.memoryTypeIndex) continue;
            const auto room = page.first_fit(needs.size,needs.alignment);
            if (!room) continue;
            page.occupied.emplace(*room,needs.size);
            if (slack) *slack -= needs.size;
            index = i;
            start = *room;
            return page.memory;
        }
        return {};
    };
    if (needs.size <= kTexturePageBytes/2) {
        {
            const SceneryGuard lock(mutex);
            if (const auto memory = claim()) return memory;
        }
        allocation.allocationSize = kTexturePageBytes;
        VkDeviceMemory fresh{};
        const auto result = vkAllocateMemory(device,&allocation,nullptr,&fresh);
        if (result == VK_SUCCESS) {
            VkDeviceMemory existing{};
            try {
                const SceneryGuard lock(mutex);
                existing = claim();
                if (!existing) {
                    std::size_t i = 0;
                    while (i < pages.size() && pages[i].memory) ++i;
                    if (i == pages.size()) pages.emplace_back();
                    auto& page = pages[i];
                    // Finish all potentially throwing operations before publishing.
                    page.occupied.emplace(0,needs.size);
                    page.type = allocation.memoryTypeIndex;
                    page.memory = fresh;
                    if (slack) *slack += kTexturePageBytes-needs.size;
                    index = i;
                    start = 0;
                    return fresh;
                }
            } catch (...) {
                vkFreeMemory(device,fresh,nullptr);
                throw;
            }
            vkFreeMemory(device,fresh,nullptr);
            return existing;
        }
        // A full page may not fit on a small device. No slot was published.
        if (result != VK_ERROR_OUT_OF_DEVICE_MEMORY && result != VK_ERROR_OUT_OF_HOST_MEMORY)
            check(result,"Allocate distant scenery page");
    }
    allocation.allocationSize = needs.size;
    VkDeviceMemory dedicated{};
    check(vkAllocateMemory(device,&allocation,nullptr,&dedicated),"Allocate distant scenery memory");
    return dedicated;
}

void VulkanViewport::State::make_scenery_image(Image& image, VkExtent2D size, std::uint32_t levels) {
    auto create = info<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    create.imageType = VK_IMAGE_TYPE_2D;
    create.format = VK_FORMAT_R8G8B8A8_UNORM;
    create.extent = {size.width,size.height,1};
    create.mipLevels = levels;
    create.arrayLayers = 1;
    create.samples = VK_SAMPLE_COUNT_1_BIT;
    create.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    VkImage handle{};
    check(vkCreateImage(device,&create,nullptr,&handle),"Create distant texture");
    image.handle = handle;
    VkMemoryRequirements needs{};
    vkGetImageMemoryRequirements(device,image.handle,&needs);
    const auto type = memory_type(needs.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocation.memoryTypeIndex = type;
    image.memory = reserve_scenery_memory(device,scenery_mutex,scenery_pages,needs,allocation,
                                          image.page,image.page_offset);
    check(vkBindImageMemory(device,image.handle,image.memory,image.page_offset),"Bind distant texture");
    image.bytes = needs.size;
    image.mods_levels = levels;
    image.view = make_view(image.handle,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_ASPECT_COLOR_BIT);
}

namespace {
// Half the size on each side that still can be halved; the average of four texels.
format::DdsImage halved(const format::DdsImage& from) {
    format::DdsImage out;
    out.width = std::max(1u,from.width/2);
    out.height = std::max(1u,from.height/2);
    out.row_stride = std::size_t{out.width}*4;
    out.rgba.resize(out.row_stride*out.height);
    for (std::uint32_t y = 0; y < out.height; ++y)
        for (std::uint32_t x = 0; x < out.width; ++x) {
            const std::uint32_t x0 = std::min(x*2,from.width-1), x1 = std::min(x*2+1,from.width-1);
            const std::uint32_t y0 = std::min(y*2,from.height-1), y1 = std::min(y*2+1,from.height-1);
            for (std::size_t c = 0; c < 4; ++c) {
                const auto at = [&](std::uint32_t px, std::uint32_t py) {
                    return static_cast<unsigned>(from.rgba[(std::size_t{py}*from.width+px)*4+c]); };
                out.rgba[(std::size_t{y}*out.width+x)*4+c] =
                    static_cast<std::uint8_t>((at(x0,y0)+at(x1,y0)+at(x0,y1)+at(x1,y1)+2)/4);
            }
        }
    return out;
}
std::uint64_t picture_key(const format::DdsImage& image) {
    std::uint64_t key = 1469598103934665603ull^(std::uint64_t{image.width}<<32|image.height);
    std::size_t i = 0;
    for (; i+8 <= image.rgba.size(); i += 8) {
        std::uint64_t word;
        std::memcpy(&word,image.rgba.data()+i,8);
        key = (key^word)*1099511628211ull;
        key ^= key>>29;
    }
    for (; i < image.rgba.size(); ++i) key = (key^image.rgba[i])*1099511628211ull;
    return key;
}
}  // namespace

std::shared_ptr<Scenery> VulkanViewport::State::prepare_scenery(const SceneryModel& model) {
    if (model.vertices.empty() || model.indices.empty()) return nullptr;
    auto out = std::make_shared<Scenery>(*this);
    std::vector<std::vector<format::DdsImage>> fresh;  // levels of the pictures nobody had
    std::vector<std::shared_ptr<SceneryTexture>> owners;
    std::vector<std::uint64_t> keys;
    for (std::size_t i = 0; i < model.pictures.size(); ++i)
        keys.push_back(picture_key(*model.pictures[i]) ^ (model.mipmapped[i] ? (std::uint64_t{1} << 63) : 0));
    std::vector<bool> known(keys.size());
    {
        const SceneryGuard lock(scenery_mutex);
        out->textures.resize(keys.size());
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const auto found = scenery_textures.find(keys[i]);
            if (found != scenery_textures.end()) out->textures[i] = found->second.lock();
            known[i] = out->textures[i] != nullptr;
        }
    }
    std::map<std::uint64_t,std::size_t> mine;  // equal pictures of this same district
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (known[i] || !mine.emplace(keys[i],i).second) continue;
        std::vector<format::DdsImage> levels;
        const auto& full = *model.pictures[i];
        if (std::max(full.width,full.height) > 32) levels.push_back(halved(full));
        else levels.push_back(full);
        while (model.mipmapped[i] && std::max(levels.back().width,levels.back().height) > 1)
            levels.push_back(halved(levels.back()));
        auto texture = std::make_shared<SceneryTexture>(*this);
        texture->key = keys[i];
        texture->size = {levels.front().width,levels.front().height};
        fresh.push_back(std::move(levels));
        owners.push_back(texture);
        out->textures[i] = std::move(texture);
    }
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (!out->textures[i]) out->textures[i] = out->textures[mine.at(keys[i])];

    const auto vertex_bytes = model.vertices.size()*sizeof(Vertex), position_bytes = model.vertices.size()*sizeof(std::array<float,3>);
    out->positions = vertex_bytes;
    out->indices = vertex_bytes+position_bytes;
    out->bytes = out->indices+model.indices.size()*sizeof(std::uint32_t);
    out->vertex_count = static_cast<std::uint32_t>(model.vertices.size());
    out->solid = static_cast<std::uint32_t>(model.solid);
    VkDeviceSize staged = out->bytes;
    for (std::size_t i = 0; i < fresh.size(); ++i)
        for (const auto& level : fresh[i]) {
            owners[i]->levels.push_back(staged);
            staged += level.rgba.size();
        }
    auto staging = std::make_shared<SceneryStaging>(*this);
    {
        const SceneryGuard lock(scenery_mutex);
        if (scenery_spare.size >= staged) std::swap(staging->buffer,scenery_spare);
    }
    make_buffer(staging->buffer,staged,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    auto* to = static_cast<std::uint8_t*>(staging->buffer.mapped);
    std::memcpy(to,model.vertices.data(),vertex_bytes);
    auto* bare = to+out->positions;
    for (std::size_t i = 0; i < model.vertices.size(); ++i)
        std::memcpy(bare+i*sizeof(std::array<float,3>),&model.vertices[i],sizeof(std::array<float,3>));
    std::memcpy(to+out->indices,model.indices.data(),model.indices.size()*sizeof(std::uint32_t));
    for (std::size_t i = 0; i < fresh.size(); ++i)
        for (std::size_t k = 0; k < fresh[i].size(); ++k)
            std::memcpy(to+owners[i]->levels[k],fresh[i][k].rgba.data(),fresh[i][k].rgba.size());
    out->from = staging;

    auto create = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    create.size = out->bytes;
    create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    const bool traced = scenery_rays;
    if (traced) create.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|
                                VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    VkBuffer handle{};
    check(vkCreateBuffer(device,&create,nullptr,&handle),"Create distant district buffer");
    out->buffer.handle = handle;
    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(device,out->buffer.handle,&needs);
    auto address = info<VkMemoryAllocateFlagsInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO);
    address.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocation.pNext = traced ? &address : nullptr;
    allocation.memoryTypeIndex = memory_type(needs.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    out->buffer.memory = reserve_scenery_memory(device,scenery_mutex,scenery_mesh_pages,needs,allocation,
        out->mesh_page,out->mesh_offset,&scenery_mesh_slack);
    check(vkBindBufferMemory(device,out->buffer.handle,out->buffer.memory,out->mesh_offset),"Bind distant district buffer");
    out->buffer.size = needs.size;

    // Do not hold the frame's retirement lock throughout a whole district's
    // image allocations. Only one picture needs to be published at a time.
    {
        const SceneryGuard lock(scenery_mutex);
        if (!scenery_pool) {
            const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,kSceneryTextures};
            auto pool = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
            pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
            pool.maxSets = kSceneryTextures;
            pool.poolSizeCount = 1;
            pool.pPoolSizes = &size;
            check(vkCreateDescriptorPool(device,&pool,nullptr,&scenery_pool),"Create distant texture pool");
            scenery_descriptors.resize(kSceneryTextures);
            for (std::uint32_t i = kSceneryTextures; i-- > 0;) scenery_free.push_back(i);
        }
    }
    for (std::size_t i = 0; i < owners.size(); ++i) {
        auto& texture = *owners[i];
        make_scenery_image(texture.image,texture.size,static_cast<std::uint32_t>(fresh[i].size()));
        const SceneryGuard lock(scenery_mutex);
        if (scenery_free.empty()) throw std::runtime_error("Too many distant textures");
        texture.slot = scenery_free.back();
        scenery_free.pop_back();
        scenery_texture_bytes += texture.image.bytes;
        texture.from = staging;
        auto sets = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        sets.descriptorPool = scenery_pool;
        sets.descriptorSetCount = 1;
        sets.pSetLayouts = &texture_layout;
        VkDescriptorSet descriptor{};
        check(vkAllocateDescriptorSets(device,&sets,&descriptor),"Allocate distant texture descriptor");
        texture.image.descriptor = descriptor;
        const VkDescriptorImageInfo sampled{mods_sampler,texture.image.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        auto write = info<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        write.dstSet = texture.image.descriptor;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &sampled;
        vkUpdateDescriptorSets(device,1,&write,0,nullptr);
        scenery_descriptors[texture.slot] = {texture.image.descriptor,texture.image.view};
        scenery_textures[texture.key] = owners[i];
    }
    return out;
}

// At the start of a frame's commands.
void VulkanViewport::State::record_scenery_uploads() {
    // Blocks invalidated before their first draw no longer need a transfer.
    // A shared texture retains its own staging reference until its last user.
    while (!scenery_queue.empty() && scenery_queue.front().use_count() == 1)
        scenery_queue.erase(scenery_queue.begin());
    if (scenery_queue.empty()) return;
    auto& item = *scenery_queue.front();
    // Near geometry and HUD uploads already ran. In interactive mode bound
    // the remaining work by bytes and image count. A single large image can
    // exceed the budget, but we always finish its mip chain in one transition.
    constexpr VkDeviceSize budget = 2u << 20;
    const auto remaining = item.bytes - item.copied;
    const auto chunk = item.paced ? std::min(remaining,budget) : remaining;
    if (chunk) {
        const VkBufferCopy part{item.copied,item.copied,chunk};
        vkCmdCopyBuffer(command,item.from->buffer.handle,item.buffer.handle,1,&part);
        item.copied += chunk;
    }
    VkDeviceSize used = chunk;
    bool complete = item.copied == item.bytes;
    std::vector<SceneryTexture*> pictures;
    if (complete) {
        for (const auto& texture : item.textures) {
            if (!texture->from || std::find(pictures.begin(),pictures.end(),texture.get()) != pictures.end()) continue;
            if (item.paced && used && (pictures.size() >= 32 || used + texture->image.bytes > budget)) {
                complete = false;
                break;
            }
            used += texture->image.bytes;
            pictures.push_back(texture.get());
        }
    }
    std::vector<VkImageMemoryBarrier> turns;
    for (const auto* picture : pictures) {
        turns.push_back(texture_transition(picture->image.handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                           0,VK_ACCESS_TRANSFER_WRITE_BIT));
        turns.back().subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
    }
    if (!turns.empty())
        vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,
                             static_cast<std::uint32_t>(turns.size()),turns.data());
    for (auto* picture : pictures) {
        std::vector<VkBufferImageCopy> levels;
        for (std::uint32_t k = 0; k < picture->levels.size(); ++k) {
            VkBufferImageCopy one{};
            one.bufferOffset = picture->levels[k];
            one.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,k,0,1};
            one.imageExtent = {std::max(1u,picture->size.width>>k),std::max(1u,picture->size.height>>k),1};
            levels.push_back(one);
        }
        vkCmdCopyBufferToImage(command,picture->from->buffer.handle,picture->image.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<std::uint32_t>(levels.size()),levels.data());
    }
    for (auto& turn : turns) {
        turn = texture_transition(turn.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                  VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
        turn.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
    }
    auto written = info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
    written.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    written.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
    vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&written,0,nullptr,
                         static_cast<std::uint32_t>(turns.size()),turns.data());
    // The last reference to the staging memory retires it: freed after this frame.
    for (auto* picture : pictures) {
        scenery_fresh.push_back(picture->slot);
        picture->from.reset();
        picture->levels.clear();
    }
    if (complete) {
        item.from.reset();
        item.resident = true;
        scenery_queue.erase(scenery_queue.begin());
    }
}

std::shared_ptr<Scenery> VulkanViewport::prepare_scenery(const SceneryModel& model) { return state_->prepare_scenery(model); }
void VulkanViewport::upload_scenery(const std::shared_ptr<Scenery>& item, bool paced) {
    if (!item || item->queued) return;
    item->paced = paced;
    item->queued = true;
    state_->scenery_queue.push_back(item);
}
std::uint32_t VulkanViewport::scenery_texture(const Scenery& item, std::size_t picture) {
    return kSceneryPicture|item.textures.at(picture)->slot;
}
std::size_t VulkanViewport::scenery_bytes(const Scenery& item) { return static_cast<std::size_t>(item.buffer.size+item.accel_storage.size); }
std::size_t VulkanViewport::scenery_budget_overhead() const {
    const SceneryGuard lock(state_->scenery_mutex);
    // Charge page capacity once, with at most one reusable page of slack.
    // Rounding holes alone to page multiples could raise usage on eviction.
    const auto slack = state_->scenery_mesh_slack;
    const auto unused = slack > kTexturePageBytes ? slack-kTexturePageBytes : 0;
    return static_cast<std::size_t>(state_->scenery_texture_bytes+unused);
}
std::size_t VulkanViewport::scenery_picture_bytes() const {
    const SceneryGuard lock(state_->scenery_mutex);
    return static_cast<std::size_t>(state_->scenery_texture_bytes);
}
bool VulkanViewport::scenery_resident(const Scenery& item) { return item.resident; }
