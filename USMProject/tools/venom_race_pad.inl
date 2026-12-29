// Included after read_pack_resource. Collision is independent
// of texture mode. The fixed offset belongs only to this PC entity image.
void load_venom_race_pad(RoamView& roam, const std::filesystem::path& root) {
    const auto file = root/"VENOM_TRICK_RACE_RES.PCPACK";
    const auto ent = read_pack_resource(file,openusm::retail_hash("fx_tmvenompad"),4);
    if (!ent) return;
    // VERIFIED: fx_tmvenompad ENT +0x970, cg_mesh::_un_mash PC 0x53B15E.
    const auto key = read_u32(ent->data(),ent->size(),0x970);
    if (!key || *key != openusm::retail_hash("fx_tmvenompad000") ||
        read_u32(ent->data(),ent->size(),0x974) != openusm::format::kColmeshKeyType) return;
    const auto payload = read_pack_resource(file,*key,openusm::format::kColmeshKeyType);
    if (!payload) return;
    if (const auto mesh = openusm::format::parse_colmesh(payload->data(),payload->size()))
        roam.race_pad.load(*mesh);
}

// The same for the platform of Spider-Man's races, which the script waits for
// him to stand on: TRICK_RACE_RES, a disc of 5 m whose entity names its COLL
// (0x4FBEEF).
void load_race_platform(RoamView& roam, const std::filesystem::path& root) {
    const auto file = root/"TRICK_RACE_RES.PCPACK";
    const auto ent = read_pack_resource(file,openusm::retail_hash("itm_marktrick_plata"),openusm::format::kEntityKeyType);
    if (!ent) return;
    const auto geometry = openusm::format::parse_entity_geometry(ent->data(),ent->size());
    if (!geometry || geometry->kind != openusm::format::EntityGeometry::Kind::Mesh) return;
    const auto payload = read_pack_resource(file,geometry->mesh_hash,openusm::format::kColmeshKeyType);
    if (!payload) return;
    if (const auto mesh = openusm::format::parse_colmesh(payload->data(),payload->size())) roam.race_platform.load(*mesh);
    std::printf("ROAM_RACE_PLATFORM faces=%zu\n",roam.race_platform.local_count());
}

// Same orientation for rendering and collision, including the script's spin.
RoamView::Basis roam_object_basis(const RoamView& roam, const openusm::world::WorldEntity& entity,
                                  openusm::world::EntityHandle handle) {
    // look_at: Z along the facing.
    Vec z{entity.facing.x,entity.facing.y,entity.facing.z};
    if (!(dot(z,z) > 1e-6f)) z = {0,0,1};
    z = unit(z);
    auto x = cross(Vec{0,1,0},z);
    x = dot(x,x) > 1e-6f ? unit(x) : Vec{1,0,0};
    RoamView::Basis basis{x,cross(z,x),z};
    if (const auto spin = roam.spins.find(handle); spin != roam.spins.end())
        for (auto& row : basis) {
            const auto& r = spin->second;
            row = {r[0][0]*row[0]+r[1][0]*row[1]+r[2][0]*row[2],r[0][1]*row[0]+r[1][1]*row[1]+r[2][1]*row[2],
                   r[0][2]*row[0]+r[1][2]*row[1]+r[2][2]*row[2]};
        }
    return basis;
}

void refresh_venom_race_pad(RoamView& roam) {
    namespace ow = openusm::world;
    roam.race_pad.clear();
    roam.race_platform.clear();
    if (!roam.city || !roam.world || !roam.city->mission()) return;
    const bool his = roam.city->mission()->script == "trick_race";
    if (!his && roam.city->mission()->script != "venom_trick_race") return;
    // VERIFIED: PK_VENOM_TRICK_RACE, set_objects @2728 creates this pad,
    // @2743 the trigger on it. run_marker @21D9 checks for ground, @2290
    // destroys the trigger. Keep no reference into the script's entity map.
    for (const auto& pair : roam.world->entities()) {
        const auto& trigger = pair.second;
        if (trigger.kind != ow::WorldEntity::Kind::Trigger || !trigger.active || !trigger.trigger_follows) continue;
        const auto* actor = roam.world->entity(trigger.trigger_follows);
        if (!actor || actor->kind != ow::WorldEntity::Kind::Created || !actor->solid || !actor->visible ||
            actor->position.x == -999.0f || actor->type_name.substr(actor->type_name.find_last_of("\\/")+1) !=
                (his ? "itm_marktrick_plata" : "fx_tmvenompad"))
            continue;
        const auto& pos = actor->position;
        const auto& scale = actor->render_scale;
        (his ? roam.race_platform : roam.race_pad).place(trigger.trigger_follows,{pos.x,pos.y,pos.z},roam_object_basis(roam,*actor,trigger.trigger_follows),
                            {scale.x,scale.y,scale.z});
        return;
    }
}

// NATIVE: start the existing test's downward cast above the moving COLL,
// without supplying a floor, attaching the hero or writing the script.
std::optional<float> probe_ride_floor(const CityWalk& walk, const openusm::world::WorldEntity& trigger,
                                     const Vec& at, int number, int frames) {
    namespace ow = openusm::world;
    const auto& pad = walk.roam->race_pad;
    const bool linked = trigger.trigger_follows && trigger.trigger_follows == pad.owner();
    if (!linked && trigger.trigger_follows) {
        const auto& roam = *walk.roam;
        const auto* led = roam.world->entity(trigger.trigger_follows);
        if (led && led->type_name.find("fx_tmvenompad") != std::string::npos) {
            std::printf("ROAM_RIDE_PAD_MISS %d frame=%d trigger=%u active=%d follows=%u current=%u local=%zu world=%zu "
                        "created=%d solid=%d visible=%d interior=%d script=%s\n",number,frames,trigger.handle,
                        trigger.active,trigger.trigger_follows,pad.owner(),pad.local_count(),pad.faces().size(),
                        led->kind == ow::WorldEntity::Kind::Created,led->solid,led->visible,walk.interior_return.has_value(),
                        roam.city->mission() ? roam.city->mission()->script.c_str() : "-");
        }
    }
    const Vec above{at[0],(linked ? pad.top() : at[1])+1,at[2]};
    const float lower = at[1]-trigger.trigger_radius-1;
    const auto floor = ow::ground_height(walk.collision(),above,lower);
    if (linked) {
        const auto surface = ow::ground_height(pad.faces(),above,lower);
        const auto underside = ow::ground_height(pad.faces(),at,lower);
        const auto terrain = ow::ground_height({walk.surface,&walk.collision_grid},above,lower);
        std::printf("ROAM_RIDE_PAD %d frame=%d owner=%u faces=%zu pos=%.3f,%.3f,%.3f top=%.3f support=%d underside=%d terrain=%d\n",
                    number,frames,pad.owner(),pad.faces().size(),static_cast<double>(at[0]),static_cast<double>(at[1]),
                    static_cast<double>(at[2]),static_cast<double>(pad.top()),surface && floor == surface,
                    underside.has_value(),terrain.has_value());
    }
    return floor;
}
