// NATIVE: inside the page compositor. The enhanced framebuffer is shared.
// An opaque panel may use its scissored view. Never replace an alpha cutout or
// a panel with custom cast colours by an opaque rectangle.
    const auto draw_comic_panel=[&](std::size_t i, bool actors=false) {
        if (!remastered || !frame.paged() || !render_stages::on(render_stages::Panels)) return false;
        const auto& r=frame.camera_regions[i];
        if (actors) {
            // No sky or district: the drawing underneath must stay visible.
            if ((r.shows&0x60u) || !(r.shows&0x1fu)) return false;
            for (std::size_t k=0; k<r.looks.size(); ++k) {
                if (!(r.shows&(1u<<k))) continue;
                const auto flags=r.looks[k].flags;
                if (flags && flags!=(CastLook::On|CastLook::Ink)) return false;
            }
            // The G-buffer has no coverage for a fading body.
            for (const auto& item : frame.draws)
                if (item.cast_list && item.cast_list<=5u && (r.shows&(1u<<(item.cast_list-1u))) &&
                    (item.flags&Character) && (item.flags>>24)) return false;
        } else {
            if ((r.shows&0x60u)!=0x60u) return false;
            for (const auto& look : r.looks) if (look.flags) return false;
        }
        const auto& cameras=enhanced->views;
        const auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& v){return v.region==i+1;});
        if (it==cameras.end()) return false;
        if (it->spoiled) return false;  // no picture of its own (Enhanced::own)
        enhanced->present(i+1,actors);
        if (actors && std::getenv("OPENUSM_GPU_TIMES")) {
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
            if (reports++<12) std::printf("TEST_PANEL camera=%zu views=%zu extent=%ux%u lights=%zu\n",
                                         i+1,cameras.size(),r.width,r.height,frame.enhanced.lights.size());
        }
        return true;
    };
