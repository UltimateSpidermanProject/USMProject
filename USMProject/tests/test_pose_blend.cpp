// Tests for the joint blend (format/pose_blend). The synthetic cases check the
// rule read at 0x5FD0C0 / 0x5F63C0; the corpus case checks that the hero's
// clips survive the trip through the joints.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/pose_blend.h"
#include "test_harness.h"
#include "world/ragdoll.h"

namespace {

using namespace openusm::format;

bool near(float a, float b, float tolerance = 1e-4f) { return std::abs(a-b) <= tolerance; }
std::array<float,16> at(float x, float y, float z) { return {1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1}; }

// A shoulder at the origin, an elbow 1 along x and a vertex 1 further.
std::vector<PcrigJoint> arm() {
    std::vector<PcrigJoint> joints(2);
    joints[0].bind = joints[0].inverse_bind = at(0,0,0);
    joints[1].parent = 0;
    joints[1].bind = at(1,0,0);
    joints[1].inverse_bind = at(-1,0,0);
    return joints;
}

PcanimPreview posed(float degrees) {
    const float a = degrees*3.14159265f/180, c = std::cos(a), s = std::sin(a);
    PcanimPreview clip;
    clip.frames = 1;
    clip.skin_slots = 2;
    clip.skin_base = {{2,0,0}};
    clip.skin_normal = {{0,1,0}};
    clip.skin_bones = {{1,0,0,0}};
    clip.skin_weights = {{1,0,0,0}};
    // The whole arm turns about z at the shoulder.
    clip.skin_deformation = {{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1},{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1}};
    return clip;
}

}  // namespace

OPENUSM_TEST(PoseBlend, a_turning_limb_keeps_its_length) {
    const auto rig = make_pose_rig(arm());
    CHECK_TRUE(rig.valid());
    const auto from = posed(0), to = posed(120);
    auto pose = sample_pose(rig,from,0);
    CHECK_EQ(pose.size(),std::size_t{2});
    blend_pose(pose,sample_pose(rig,to,0),0.5f);
    const auto out = skin_vertex(from,pose_deformation(rig,pose),0);
    // 60 degrees and still 2 long; mixing the vertices would leave 1.
    CHECK_TRUE(near(out.position[0],1) && near(out.position[1],std::sqrt(3.0f)) && near(out.position[2],0));
    CHECK_TRUE(near(out.normal[0],-std::sqrt(3.0f)/2) && near(out.normal[1],0.5f));
}

OPENUSM_TEST(PoseBlend, mirror_moves_the_other_arm_without_reflecting_the_mesh) {
    auto joints = arm();
    joints[1].name = "BIP01 R HAND";
    joints.push_back(PcrigJoint{"L_HAND",0,at(-1,0,0),{},at(1,0,0)});
    const auto rig = make_pose_rig(joints);
    std::vector<JointPose> pose{{},{ {0,0,0,1}, {2,1,0} },{ {0,0,0,1}, {-1,0,0} }};
    const auto original = pose;
    mirror_pose(rig,pose);
    CHECK_TRUE(near(pose[1].position[0],1) && near(pose[1].position[1],0));
    CHECK_TRUE(near(pose[2].position[0],-2) && near(pose[2].position[1],1));
    mirror_pose(rig,pose);
    for (std::size_t i = 0; i < pose.size(); ++i)
        for (std::size_t k = 0; k < 3; ++k) CHECK_TRUE(near(pose[i].position[k],original[i].position[k]));
}

OPENUSM_TEST(PoseBlend, rotations_take_the_short_way) {
    // 0x5FD10E negates the second weight when the quaternions oppose.
    const std::array<float,4> a{0,0,0,1}, b{0,0,-std::sin(0.5f),-std::cos(0.5f)};
    const auto half = blend_rotation(a,b,0.5f);
    CHECK_TRUE(near(half[2],std::sin(0.25f)) && near(half[3],std::cos(0.25f)));
    const auto same = blend_rotation(a,a,0.3f);  // over 0.999999 it is a lerp
    CHECK_TRUE(near(same[3],1));
}

OPENUSM_TEST(PoseBlend, refuses_what_it_cannot_pose) {
    auto loop = arm();
    loop[0].parent = 1;
    CHECK_FALSE(make_pose_rig(loop).valid());
    const auto rig = make_pose_rig(arm());
    CHECK_TRUE(sample_pose(rig,PcanimPreview{},0).empty());
    CHECK_TRUE(pose_deformation(rig,{}).empty());
}

OPENUSM_TEST(PoseBlendCorpus, hero_clips_survive_the_joints) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero rig");
    struct Hero {
        std::array<std::string,3> packs;  // mesh, clips, skeleton: the viewer's own pairing
        std::optional<std::uint32_t> skeleton;
    };
    for (const auto& hero : {Hero{{"ULTIMATE_SPIDERMAN.PCPACK","CH_VWR_ULTIMATE_SPIDERMAN_VWR.PCPACK","GAME.PCPACK"},
                                  openusm::retail_hash("ultimate_spiderman")},
                             Hero{{"VENOM.PCPACK","VENOM.PCPACK","VENOM.PCPACK"},std::nullopt}}) {
        struct Pack {
            std::vector<std::uint8_t> bytes;
            PcPackDirectory directory;
        };
        std::array<Pack,3> packs;
        for (std::size_t i = 0; i < packs.size(); ++i) {
            auto bytes = openusm::fs::read_file(std::string(root)+"/"+hero.packs[i]);
            CHECK_OK(bytes,hero.packs[i]);
            packs[i].bytes = std::move(*bytes);
            auto directory = parse_pcpack_directory(packs[i].bytes.data(),packs[i].bytes.size());
            CHECK_OK(directory,hero.packs[i]);
            packs[i].directory = std::move(*directory);
        }
        const auto row = [&](const Pack& pack, std::uint8_t type, std::optional<std::uint32_t> hash) {
            const auto& rows = pack.directory.tl_entries;
            const auto found = std::find_if(rows.begin(),rows.end(),[&](const auto& e) {
                return e.tl_type == type && e.payload_size && (hash ? e.name_hash == *hash : e.vector_index == 0); });
            CHECK_TRUE(found != rows.end());
            const auto payload = pcpack_payload_view(pack.bytes.data(),pack.bytes.size(),*found);
            CHECK_OK(payload,"hero payload");
            return PcmeshBytes{payload->data,payload->size};
        };
        const auto mesh = row(packs[0],2,std::nullopt), bank = row(packs[1],8,std::nullopt),
                   skeleton = row(packs[2],11,hero.skeleton);
        const auto parsed = parse_pcmesh(mesh.data,mesh.size);
        CHECK_OK(parsed,"hero mesh");
        const auto geometry = decode_pcmesh_mesh(mesh.data,mesh.size,*parsed,0);
        CHECK_OK(geometry,"hero geometry");
        const auto joints = export_classic_pc_rig(skeleton,mesh,parsed->meshes[0]);
        CHECK_OK(joints,"hero rig");
        const auto rig = make_pose_rig(*joints);
        CHECK_TRUE(rig.valid());
        const auto parsed_bank = parse_pcanim(bank.data,bank.size);
        CHECK_OK(parsed_bank,"hero clips");
        std::size_t clips = 0;
        float worst = 0;
        for (std::size_t c = 0; c < parsed_bank->clips.size(); c += 10) {
            const auto clip = build_pcanim_preview(bank,c,skeleton,mesh,parsed->meshes[0],*geometry,{},true,true);
            if (!clip) continue;
            const auto frame = clip->frames/2;
            const auto pose = sample_pose(rig,*clip,static_cast<float>(frame));
            CHECK_EQ(pose.size(),rig.order.size());
            const auto deformation = pose_deformation(rig,pose);
            const auto count = clip->skin_base.size();
            for (std::size_t v = 0; v < count; ++v) {
                const auto out = skin_vertex(*clip,deformation,v);
                for (std::size_t k = 0; k < 3; ++k)
                    worst = std::max(worst,std::abs(out.position[k]-clip->positions[frame*count+v][k]));
            }
            ++clips;
        }
        // The ten bodies of his ragdoll on the same clips (world/ragdoll).
        {
            namespace rd = openusm::world::ragdoll;
            const auto bones = rd::map_bones(*joints);
            CHECK_TRUE(bones[7] >= 0 && bones[14] >= 0);
            CHECK_EQ(rig.mirrored_joints[static_cast<std::size_t>(bones[14])],static_cast<std::size_t>(bones[7]));
            CHECK_EQ(rig.mirrored_joints[static_cast<std::size_t>(bones[7])],static_cast<std::size_t>(bones[14]));
            std::array<std::array<int,3>,10> within{};
            int poses = 0;
            float worst_gap = 0, worst_far = 0;
            for (std::size_t c = 0; c < parsed_bank->clips.size(); c += 10) {
                const auto clip = build_pcanim_preview(bank,c,skeleton,mesh,parsed->meshes[0],*geometry,{},true,true);
                if (!clip) continue;
                rd::Ragdoll doll;
                auto pose = sample_pose(rig,*clip,static_cast<float>(clip->frames/2));
                CHECK_TRUE(doll.start(rig,bones,pose,{0,2,-8},{}));
                ++poses;
                for (std::size_t b = 1; b < 10; ++b) {
                    const auto& body = rd::body_rows()[b];
                    const auto at = doll.angles(b);
                    within[b][0] += at.turn >= body.low-0.05f && at.turn <= body.high+0.05f;
                    within[b][1] += body.cones < 1 || at.lean[0] <= body.cone[0].angle+0.05f;
                    within[b][2] += body.cones < 2 || at.lean[1] <= body.cone[1].angle+0.05f;
                }
                const auto same = pose_deformation(rig,doll.pose(rig)), was = pose_deformation(rig,pose);
                for (std::size_t m = 0; m < same.size(); ++m)
                    for (std::size_t k = 0; k < 16; ++k) CHECK_TRUE(near(same[m][k],was[m][k],2e-3f));
                float gap = 0, far_off = 0, began = 0;
                for (const auto& m : was) for (const float v : m) began = std::max(began,std::abs(v));
                for (int i = 0; i < 60; ++i) {
                    doll.step(1.0f/60,-10);
                    gap = std::max(gap,doll.slack());
                }
                for (const auto& m : pose_deformation(rig,doll.pose(rig)))
                    for (std::size_t k = 0; k < 16; ++k) far_off = std::max(far_off,std::abs(m[k]));
                worst_gap = std::max(worst_gap,gap);
                CHECK_TRUE(far_off < began+2.0f);
                worst_far = std::max(worst_far,far_off);
            }
            std::printf("RAGDOLL poses=%d gap=%.3f reach=%.2f\n",poses,static_cast<double>(worst_gap),static_cast<double>(worst_far));
            CHECK_TRUE(worst_gap < 0.05f);
            for (std::size_t b = 1; b < 10; ++b)
                std::printf("RAGDOLL_LIMITS body=%zu turn=%d lean=%d,%d of=%d\n",b,within[b][0],within[b][1],within[b][2],poses);
            for (const std::size_t hinge : {3u,5u,7u,9u}) CHECK_TRUE(within[hinge][0]*2 >= poses);
        }
        std::printf("POSE_BLEND joints=%zu clips=%zu worst=%.6f\n",rig.order.size(),clips,static_cast<double>(worst));
        CHECK_TRUE(clips > 5);
        CHECK_TRUE(worst < 1e-3f);
    }
}

// Shocker aims with one clip turned to each side: between them the arm points
// ahead at its full length, where a mix of vertices folds it onto the shoulder.
OPENUSM_TEST(PoseBlend, an_aimed_pose_is_not_flattened) {
    const auto rig = make_pose_rig(arm());
    auto left = posed(80), right = posed(-80);
    for (auto* clip : {&left,&right}) {
        const auto& m = clip->skin_deformation[0];
        const float reach = clip == &left ? 1.0f : -1.0f;
        clip->positions = {{2*m[0],2*m[1],0}};
        clip->left_hand = {{2*m[0],2*m[1],0}};
        clip->left_prop = {{m[0],m[1],0,0, m[4],m[5],0,0, 0,0,1,0, 2*m[0],2*m[1],0,1}};
        CHECK_TRUE(clip->left_hand[0][1]*reach > 0);
    }
    const auto level = blend_aim_clips(rig,{&left,&right,&left,&right},0.5f);
    CHECK_EQ(level.frames,std::size_t{1});
    CHECK_TRUE(near(level.positions[0][0],2,1e-3f) && near(level.positions[0][1],0,1e-3f));
    CHECK_TRUE(near(level.left_hand[0][0],2,1e-3f) && near(level.left_hand[0][1],0,1e-3f));
    CHECK_TRUE(near(level.left_prop[0][0],1,1e-3f) && near(level.left_prop[0][12],2,1e-3f));
    // Raised and lowered pairs: all the way up is the upper pair alone.
    const auto high = blend_aim_clips(rig,{&left,&left,&right,&right},1);
    CHECK_TRUE(near(high.positions[0][1],left.positions[0][1],1e-3f));
    // A clip without its skin gives nothing.
    auto bare = left;
    bare.skin_deformation.clear();
    CHECK_EQ(blend_aim_clips(rig,{&left,&bare,&left,&right},0.5f).frames,std::size_t{0});
}
