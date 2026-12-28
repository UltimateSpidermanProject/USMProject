// NATIVE: inside Enhanced. Capture only the far paint drawn this frame.
// This is a colour crossfade, never a visibility test or a scene edit.
    Target far_color_target;
    bool far_color_ready=false;
    void store_far_color(const View& view) {
        if (!render_stages::on(render_stages::Distance) || view.region) return;
        if (!far_color_target.image.handle || far_color_target.size.width!=size.width || far_color_target.size.height!=size.height) {
            s.destroy(far_color_target.image);
            far_color_target.size=size;
            far_color_target.use=Use::None;
            far_color_target.format=kLight;
            image(far_color_target.image,size,kLight,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT);
        }
        vkCmdEndRenderingKHR(s.command);
        turn(paint,Use::CopyFrom);
        turn(far_color_target,Use::CopyTo);
        VkImageCopy region{};
        region.srcSubresource=region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.extent={size.width,size.height,1};
        vkCmdCopyImage(s.command,paint.image.handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       far_color_target.image.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        turn(far_color_target,Use::Sample);
        turn(paint,Use::Color);
        turn(normal,Use::Color);
        turn(motion,Use::Color);
        turn(depth,Use::Depth);
        begin({{paint.image.view,false,{}},{normal.image.view,false,{}},{motion.image.view,false,{}}},
              depth.image.view,false,true,view.area);
        far_color_ready=true;
        if (std::getenv("OPENUSM_GPU_TIMES")) {
            static bool printed=false;
            if (!printed) std::printf("TEST_FAR width=%u height=%u\n",size.width,size.height);
            printed=true;
        }
    }
