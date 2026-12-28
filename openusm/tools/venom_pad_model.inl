// PC VENOM_TRICK_RACE_RES. Visible geometry only. Do not
// infer a hull from these sections: the ENTITY has its own COLL resource.
std::vector<openusm::format::DecodedPcMesh> decode_venom_pad_parts(
        RoamView& roam, const PackImage& pack, const openusm::format::Pcmesh& meshes,
        openusm::format::PcPackPayloadView bytes) {
    using namespace openusm::format;
    const auto ent = city_resource(pack,openusm::retail_hash("fx_tmvenompad"),4,false);
    if (ent.empty() || ent.size < 0x380) return {};
    const auto nodes = conglomerate_mesh_nodes(parse_conglomerate_nodes(ent.data,ent.size));
    if (!nodes || nodes->size() != 4 || nodes->front().offset != 0x390) return {};
    const auto parts = bind_conglomerate_meshes(*nodes,meshes);
    if (!parts || parts->size() != nodes->size()) return {};
    // VERIFIED: four named C330 children. Bone order is 001,000,002,003.
    // As in TRAFFICLIGHTA the final matrix is 0x50 before child #1.
    // INFERENCE: these identity bases with individual translations are the
    // rest poses. Reject any variant that does not have the measured layout.
    constexpr std::array<float,12> rigid{1,0,0,0, 0,1,0,0, 0,0,1,0};
    std::vector<DecodedPcMesh> out;
    for (std::size_t i = 0; i < nodes->size(); ++i) {
        const auto& node = (*nodes)[i];
        const auto index = (*parts)[i];
        if (node.bone != i+1 || !node.mesh_hash || node.mesh_hash != meshes.meshes.at(index).name.hash) return {};
        std::array<float,16> pose{};
        std::memcpy(pose.data(),ent.data+0x280+i*0x40,sizeof(pose));
        if (!std::equal(rigid.begin(),rigid.end(),pose.begin()) || pose[15] != 1) return {};
        auto mesh = decode_pcmesh_mesh(bytes.data,bytes.size,meshes,index);
        if (!mesh || mesh->vertices.empty()) return {};
        for (std::size_t j = 0; j < 3; ++j) {
            const float offset = pose[12+j];
            if (!std::isfinite(offset)) return {};
            for (auto& vertex : mesh->vertices) vertex.position[j] += offset;
            if (mesh->bounds) {
                mesh->bounds->min[j] += offset;
                mesh->bounds->max[j] += offset;
            }
        }
        out.push_back(std::move(*mesh));
    }
    // VERIFIED: both materials reference the same IFL at PCMESH +0x181C.
    // TL1 fx_venompads is a list, not DDS data. Keep each real texture's
    // own TL row for the normal renderer and its optional replacements.
    const auto* list = unique_tl1(pack,openusm::retail_hash("fx_venompads"));
    if (!list) return {};
    const auto raw = pcpack_payload_view(pack.bytes.data(),pack.bytes.size(),*list);
    if (!raw) return {};
    const auto frames = read_ifl_frames(*raw);
    if (!frames || frames->size() != 2 || (*frames)[0] != openusm::retail_hash("fx_venompad_off") ||
        (*frames)[1] != openusm::retail_hash("fx_venompad")) return {};
    std::array<SceneTexture,2> images;
    for (std::size_t i = 0; i < images.size(); ++i) {
        const auto* row = unique_tl1(pack,(*frames)[i]);
        auto image = hud_texture(pack,(*frames)[i]);
        if (!row || !image) return {};
        images[i] = SceneTexture{std::move(*image),{pack.path,row->vector_index}};
    }
    for (std::size_t i = 0; i < images.size(); ++i) {
        roam.race_pad_textures[i] = roam.textures.size();
        roam.textures.push_back(std::move(images[i]));
    }
    std::printf("ROAM_PAD_MODEL pieces=%zu off=%08X on=%08X\n",out.size(),(*frames)[0],(*frames)[1]);
    return out;
}

std::optional<std::size_t> venom_pad_picture(const RoamView& roam,
        const openusm::world::WorldEntity& actor,openusm::world::EntityHandle handle) {
    if (actor.ifl_frame == 0 || actor.ifl_frame == 1)
        return roam.race_pad_textures[static_cast<std::size_t>(actor.ifl_frame)];
    // VERIFIED: fx_tmvenompad type 15 locks frame 1 on ENABLE, 0 on DISABLE.
    // If the local controller was not instantiated, use the actual signal
    // of this handle. The race sends ENABLE at @275B and DISABLE at @21EA.
    static const auto on = openusm::world::retail_signal_hash("entity::ENABLE_TRICK_WAYPOINT");
    static const auto off = openusm::world::retail_signal_hash("entity::DISABLE_TRICK_WAYPOINT");
    const auto& raised = roam.world->raised();
    for (auto it = raised.rbegin(); it != raised.rend(); ++it) {
        if (it->second != handle) continue;
        if (it->first == on || it->first == off) return roam.race_pad_textures[it->first == on ? 1 : 0];
    }
    return roam.race_pad_textures[0];
}
