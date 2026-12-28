// NATIVE: hold a single immutable bundle while binding a whole scene. The
// texture travels with the scene even when the next F6 replaces the bundle.
class GlbBinder {
    const std::shared_ptr<const openusm::mods::Bundle> bundle=openusm::mods::snapshot();
    const openusm::mods::GlbMeshes* materials=nullptr;
    std::map<const openusm::format::DdsImage*,std::size_t> slots;
public:
    explicit GlbBinder(const std::wstring& path) {
        if (bundle->glb.empty()) return;
        const auto key=openusm::mods::pack_key(std::filesystem::path(path).filename().u8string());
        const auto it=bundle->glb.find(key);
        if (it!=bundle->glb.end()) materials=&it->second;
    }
    bool bind(Scene& to,Batch& item) {
        if (!materials) return false;
        const auto mesh=materials->find(item.glb_mesh);
        if (mesh==materials->end() || item.section>=mesh->second->parts.size()) return false;
        const auto& surface=mesh->second->parts[item.section];
        if (!surface.pixels) return false;
        const auto id=slots.emplace(surface.pixels.get(),to.textures.size());
        if (id.second) {
            SceneTexture texture;
            texture.image=surface.pixels;
            // Empty pack excludes this image from retail TL1 and GPU caches.
            // Shared ownership keeps this identity stable for scene merging.
            texture.source.row=reinterpret_cast<std::uintptr_t>(texture.image.get());
            texture.glb=true;
            to.textures.push_back(std::move(texture));
        }
        item.texture_index=id.first->second;
        item.glb_bound=true;
        item.additive=false;
        item.depth_layer=0;
        item.depth_bias=0;
        if (!item.person) item.shader_name.clear();
        item.cutout=surface.style.alpha==openusm::mods::GlbAlpha::mask;
        item.translucent=surface.style.alpha==openusm::mods::GlbAlpha::blend;
        item.surface={};
        item.surface.blend=item.cutout?1u:item.translucent?2u:0u;
        item.surface.two_sided=surface.style.double_sided;
        item.surface.clamp_u=surface.style.clamp_u;
        item.surface.clamp_v=surface.style.clamp_v;
        item.time_colors.reset();
        if (item.person) {
            item.person->tint={1,1,1,1};
            item.person->blend=item.surface.blend;
            item.person->glb=true;
        }
        return true;
    }
};
