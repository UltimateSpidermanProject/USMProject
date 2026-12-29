// NATIVE: only scene textures replaced by the mod resolver have a mip chain.
// The caller already put level zero in TRANSFER_DST and copied its RGBA bytes.
// Leave level zero for the normal batch barrier and finish all smaller levels here.
static unsigned mods_levels(VkPhysicalDevice gpu,VkExtent2D extent) {
    VkFormatProperties caps{};
    vkGetPhysicalDeviceFormatProperties(gpu,VK_FORMAT_R8G8B8A8_UNORM,&caps);
    constexpr VkFormatFeatureFlags need=VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|
                                         VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((caps.optimalTilingFeatures&need)!=need) return 1;
    unsigned count=1;
    for (unsigned d=std::max(extent.width,extent.height); d>1; d/=2) ++count;
    return count;
}
static void mods_downsample(VkCommandBuffer cmd,const Image& image,VkExtent2D extent) {
    const auto transfer=VK_PIPELINE_STAGE_TRANSFER_BIT;
    const auto src=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const auto barrier=[&](unsigned i,VkImageLayout a,VkImageLayout b,VkAccessFlags from,VkAccessFlags to) {
        auto change=texture_transition(image.handle,a,b,from,to);
        change.subresourceRange.baseMipLevel=i;
        vkCmdPipelineBarrier(cmd,transfer,to==VK_ACCESS_SHADER_READ_BIT?VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT:transfer,
                             0,0,nullptr,0,nullptr,1,&change);
    };
    VkOffset3D size{static_cast<int>(extent.width),static_cast<int>(extent.height),1};
    for (unsigned level=1;level<image.mods_levels;++level) {
        barrier(level-1,dst,src,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        barrier(level,VK_IMAGE_LAYOUT_UNDEFINED,dst,0,VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageBlit region{};
        region.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level-1,0,1};
        region.srcOffsets[1]=size;
        size={std::max(size.x/2,1),std::max(size.y/2,1),1};
        region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level,0,1};
        region.dstOffsets[1]=size;
        vkCmdBlitImage(cmd,image.handle,src,image.handle,dst,1,&region,VK_FILTER_LINEAR);
        if (level==1) barrier(0,src,dst,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
        else barrier(level-1,src,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT);
    }
    barrier(image.mods_levels-1,dst,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
}
