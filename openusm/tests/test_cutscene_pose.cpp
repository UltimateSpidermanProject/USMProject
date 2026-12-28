#include "test_harness.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim_preview.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/scene_stream.h"
#include "world/cutscene_pose.h"
#include "world/script_actors.h"
#include <cstring>

namespace {

namespace cc=openusm::world::cut_cast;
namespace ia=openusm::world::interaction;
namespace fmt=openusm::format;

fmt::PcmeshBytes payload(const std::vector<std::uint8_t>& bytes,std::uint32_t key,std::uint32_t kind) {
    const auto dir=fmt::parse_pcpack_directory(bytes.data(),bytes.size());
    if (dir) for (const auto& row:dir->generic_entries) {
        if (row.name_hash!=key || row.key_type!=kind || !row.payload_size) continue;
        const auto view=fmt::pcpack_payload_view(bytes.data(),bytes.size(),row);
        if (view) return {view->data,view->size};
    }
    return {};
}

// Reproduce the pre-existing upright fallback used for an ordinary owner.
ia::Pose upright(const openusm::world::WorldEntity& entity) {
    ia::Pose pose;
    pose.position={entity.position.x,entity.position.y,entity.position.z};
    pose.forward={entity.facing.x,entity.facing.y,entity.facing.z};
    pose.right={pose.forward[2],0,-pose.forward[0]};
    return pose;
}

}  // namespace

OPENUSM_TEST(CutsceneState, retained_object_relative_trigger_uses_anchor_and_axes) {
    // Synthetic: local up lies along Z. The yaw anchor puts it along X.
    const std::array<float,16> root{1,0,0,0, 0,0,1,0, 0,-1,0,0, 31,1,-25,1};
    const cc::AnchorFrame anchor{{10,2,-2},1.570796327f};
    const auto posed=cc::retained_pose(root,anchor);
    openusm::world::MissionWorld world;
    cc::RetainedObjectPoses kept;
    const auto id=kept.place(world,openusm::retail_hash("test_sign"),posed);
    const auto* entity=world.entity(id);
    CHECK_TRUE(entity!=nullptr);
    auto owner=upright(*entity);
    ia::Interface actions;
    auto& lift=actions.create(openusm::retail_hash("test_lift"),0,{});
    lift.nondirectional=true;
    lift.triggers.push_back({0.01f,{5,9,0},true});
    ia::ActivationInput press;
    press.slot1_pressed=true;
    ia::Pose hero;
    hero.position={-6,3,-38}; // (36,1,-16) rotated and translated
    CHECK_FALSE(ia::find_activation({{id,owner,&actions}},press,hero));
    kept.orient(openusm::world::MissionWorld::kHero,owner);
    CHECK_FALSE(lift.holds(owner,hero.position));
    kept.orient(id,owner);
    const auto activation=ia::find_activation({{id,owner,&actions}},press,hero);
    CHECK_TRUE(activation.has_value());
    CHECK_EQ(activation->found.entity,id);
    CHECK_EQ(activation->button,0u);
    const ia::PointTrigger absolute{0.01f,{2,3,4},false};
    CHECK_TRUE(absolute.contains(owner,{2,3,4}));
    CHECK_FALSE(absolute.contains(owner,hero.position));
    owner.position[0]+=5.0f;
    kept.orient(id,owner);
    CHECK_FALSE(lift.holds(owner,hero.position));
    hero.position[0]+=5.0f;
    CHECK_TRUE(lift.holds(owner,hero.position));
    ia::Pose turned;
    kept.orient(id,turned);
    CHECK_EQ(turned.up[1],1.0f);
}

OPENUSM_TEST(CutsceneState, s07_kept_boards_offer_three_pavement_rescues) {
    // Real last packet, not the first pose of the billboard above the shop.
    const auto* corpus=std::getenv("OPENUSM_CORPUS");
    if (!corpus || !*corpus) SKIP_AT("set OPENUSM_CORPUS for S07 board tracks");
    const std::filesystem::path packs=corpus;
    const auto pack=openusm::fs::read_file((packs/"S07_TAM3_PACK.PCPACK").string());
    const auto game=openusm::fs::read_file((packs/"GAME.PCPACK").string());
    CHECK_TRUE(pack && game);
    const auto stream=payload(*pack,openusm::retail_hash("s07_tam_sign"),26);
    const auto scene=fmt::parse_scene_stream(stream.data,stream.size);
    CHECK_TRUE(scene && scene->packets.size()==5);
    // VERIFIED PCPACK: start_tam3 @3B71..3B77, @3C31..3C37,
    // @3D00..3D06. Expected centres computed from the packet's constant
    // quaternion channels independently of the viewer.
    struct Board { const char* name; ia::PointTrigger zone; ia::Vec3 centre; };
    const Board boards[]{
        {"jg_des_boarda",{16,{5,9,0},true},{34.950f,3.058f,-16.250f}},
        {"jg_des_boardb",{36,{0,9,0},true},{18.457f,0.681f,-21.357f}},
        {"jg_des_boardc",{36,{0,8,0},true},{15.466f,1.541f,-40.930f}}
    };
    openusm::world::MissionWorld world;
    cc::RetainedObjectPoses kept;
    for (const auto& board:boards) {
        const auto key=openusm::retail_hash(board.name);
        unsigned matches=0;
        for (const auto& clip:scene->packets.back().clips) {
            if (clip.kind!=fmt::kSceneClipRigid || clip.instance!=key) continue;
            ++matches;
            auto rig=payload(*pack,clip.rig,2);
            if (!rig.data) rig=payload(*game,clip.rig,2);
            CHECK_TRUE(rig.data!=nullptr);
            const auto track=fmt::decode_pcanim_rigid_track({stream.data+clip.offset,clip.size},rig);
            CHECK_TRUE(track && track->bones && track->poses.size()==50*track->bones);
            const auto& root=track->poses[track->poses.size()-track->bones];
            const auto id=kept.place(world,key,cc::retained_pose(root,std::nullopt));
            const auto* e=world.entity(id);
            CHECK_TRUE(e!=nullptr);
            auto owner=upright(*e);
            const ia::Vec3 street{board.centre[0],0.2f,board.centre[2]};
            CHECK_FALSE(board.zone.contains(owner,street));
            kept.orient(id,owner);
            CHECK_TRUE(board.zone.contains(owner,street));
            auto precise=board.zone;
            precise.radius_sq=0.01f;
            CHECK_TRUE(precise.contains(owner,board.centre));
        }
        CHECK_EQ(matches,1u);
    }
}

OPENUSM_TEST(CutsceneState, s07_script_placement_is_not_a_chase_node) {
    namespace ow=openusm::world;
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for S07 transition");
    const auto pack=openusm::fs::read_file((std::filesystem::path(root)/"PK_S07_GG_VS_SPIDEY.PCPACK").string());
    CHECK_TRUE(pack);
    if (!pack) return;
    const auto bytes=payload(*pack,openusm::retail_hash("s07_gg_path"),46);
    CHECK_TRUE(bytes.data);
    if (!bytes.data) return;
    const auto resolve=[&](const std::string&) {
        return std::optional<std::vector<std::uint8_t>>(
            std::in_place,bytes.data,bytes.data+bytes.size);
    };
    ow::MissionWorld world;
    const auto id=world.create_entity({},"characters\\green_goblin\\green_goblin",std::string("GG"));
    auto* foe=world.entity(id);
    CHECK_TRUE(foe);
    if (!foe) return;
    foe->base_machines={"gg_phase_1"};
    foe->path_graph="s07_gg_path";
    foe->path_start=37;
    foe->position={-85.3892f,11.1609f,66.1049f};
    ow::ScriptActors actors;
    actors.step(world,1.0f/120,resolve);
    CHECK_TRUE(actors.path_of(id) && !actors.path_of(id)->done());
    const auto word=[](float value) {
        std::uint32_t bits=0;
        std::memcpy(&bits,&value,sizeof bits);
        return bits;
    };
    // PK_S07_GG_VS_SPIDEY @416D, c7:250, followed by one wait.
    ow::LibraryCall change;
    change.library_class=7;
    change.signature="teleport_to_point(vector3d)";
    change.args={id,word(-169.727f),word(0.984f),word(-26.986f)};
    change.strings.resize(4);
    std::vector<std::uint32_t> ret;
    CHECK_TRUE(world.library_call({},change,ret));
    CHECK_TRUE(foe->path_placement);
    actors.step(world,1.0f/120,resolve);
    CHECK_FALSE(foe->path_placement);
    CHECK_FALSE(actors.path_of(id));
    CHECK_EQ(foe->position.x,-169.727f);
    CHECK_EQ(foe->position.y,0.984f);
    CHECK_EQ(foe->position.z,-26.986f);
    foe->base_machines={"gg_phase_2"};
    actors.step(world,1.0f/120,resolve);
    CHECK_FALSE(actors.path_of(id));
    CHECK_TRUE(world.library_call({},change,ret));
    CHECK_FALSE(foe->path_placement);
}
