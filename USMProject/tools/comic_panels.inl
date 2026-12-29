// NATIVE: inside the page compositor. The enhanced framebuffer is shared.
// An opaque panel uses its scissored view. A transparent panel overpaints
// only the fully covered pixels of the authored layer.
    const auto draw_comic_panel=[&](std::size_t i, bool covered_only=false) {
        if (!remastered || !frame.paged() || !render_stages::on(render_stages::Panels)) return false;
        const auto& r=frame.camera_regions[i];
        if (covered_only ? !panel_needs_coverage(r.shows) : (r.shows & 0x60u) != 0x60u) return false;

        for (std::size_t k=0; k<r.looks.size(); ++k) {
            // Unlisted characters use the first look if the world is visible.
            const auto layer = (1u << k) | (k == 0 ? 0x20u : 0u);
            const auto flags = r.looks[k].flags;
            if ((r.shows & layer) && flags && flags != (CastLook::On | CastLook::Ink)) return false;
        }
        // Keep the authored blend when a character is fading over another layer.
        if (covered_only)
            for (const auto& item : frame.draws) {
                if (item.camera_region && item.camera_region != i+1) continue;
                const auto layer = item.cast_list && item.cast_list <= r.looks.size() ? 1u << (item.cast_list-1u) : 0x20u;
                if ((r.shows & layer) && (item.flags & Character) && (item.flags >> 24)) return false;
            }
        const auto& cameras=enhanced->views;
        const auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& v){return v.region==i+1;});
        if (it==cameras.end()) return false;
        if (it->spoiled) return false;  // no picture of its own (Enhanced::own)
        enhanced->present(i+1,covered_only);
        if (covered_only && !(r.shows & 0x20u) && std::getenv("OPENUSM_GPU_TIMES")) {
            static unsigned cut_reports=0;
            // a requested capture must report its actual frame even after the 12 previews.
            if (const auto* fixed = render_stages::FixedIgcFrame::current; capture && fixed)
                std::printf("TEST_CAST_MASK camera=%zu shows=%02X hold=0 coverage=depth3x3 frame=%zu seconds=%.5f same_view=%u\n",
                            i+1,r.shows,fixed->index,static_cast<double>(frame.enhanced.seconds),
                            static_cast<unsigned>(it->camera==r.camera && it->shows==r.shows));
            else if (cut_reports++<12) std::printf("TEST_CAST_MASK camera=%zu shows=%02X hold=0 coverage=depth3x3\n",i+1,r.shows);
        }
        vkCmdSetViewport(command,0,1,&viewport);
        vkCmdSetScissor(command,0,1,&scissor);
        vkCmdBindVertexBuffers(command,0,1,&vertices.handle,&offset);
        vkCmdBindIndexBuffer(command,indices.handle,0,VK_INDEX_TYPE_UINT32);
        bound_pipeline={};
        bound_scenery=0;
        if (std::getenv("OPENUSM_GPU_TIMES")) {
            static unsigned reports=0;
            if (reports++<12) std::printf("TEST_PANEL camera=%zu views=%zu extent=%ux%u lights=%zu coverage=%s\n",
                                         i+1,cameras.size(),r.width,r.height,frame.enhanced.lights.size(),
                                         covered_only ? "depth3x3" : "opaque");
        }
        return true;
    };
