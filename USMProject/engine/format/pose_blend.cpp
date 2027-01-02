#include "format/pose_blend.h"

#include <algorithm>
#include <cmath>

namespace openusm::format {
namespace {

using Matrix = std::array<float, 16>;  // row-major, row vectors

Matrix multiply(const Matrix& a, const Matrix& b) noexcept {
    Matrix out{};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 4; ++c)
            out[r*4+c] = a[r*4]*b[c]+a[r*4+1]*b[4+c]+a[r*4+2]*b[8+c]+a[r*4+3]*b[12+c];
    return out;
}

Matrix inverse_rigid(const Matrix& m) noexcept {
    Matrix out{m[0],m[4],m[8],0, m[1],m[5],m[9],0, m[2],m[6],m[10],0, 0,0,0,1};
    for (std::size_t i = 0; i < 3; ++i) out[12+i] = -(m[12]*out[i]+m[13]*out[4+i]+m[14]*out[8+i]);
    return out;
}

JointPose from_matrix(const Matrix& m) noexcept {
    JointPose out;
    out.position = {m[12],m[13],m[14]};
    // The largest of the four squared terms, so the root never vanishes.
    const float t = m[0]+m[5]+m[10];
    auto& q = out.rotation;
    if (t > 0) {
        const float s = std::sqrt(t+1)*2;
        q = {(m[6]-m[9])/s,(m[8]-m[2])/s,(m[1]-m[4])/s,0.25f*s};
    } else if (m[0] > m[5] && m[0] > m[10]) {
        const float s = std::sqrt(1+m[0]-m[5]-m[10])*2;
        q = {0.25f*s,(m[1]+m[4])/s,(m[8]+m[2])/s,(m[6]-m[9])/s};
    } else if (m[5] > m[10]) {
        const float s = std::sqrt(1+m[5]-m[0]-m[10])*2;
        q = {(m[1]+m[4])/s,0.25f*s,(m[6]+m[9])/s,(m[8]-m[2])/s};
    } else {
        const float s = std::sqrt(1+m[10]-m[0]-m[5])*2;
        q = {(m[8]+m[2])/s,(m[6]+m[9])/s,0.25f*s,(m[1]-m[4])/s};
    }
    return out;
}

Matrix to_matrix(const JointPose& pose) noexcept {
    auto q = pose.rotation;
    const float length = std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (length > 0) for (auto& v : q) v /= length;
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w),0,
            2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w),0,
            2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y),0,
            pose.position[0],pose.position[1],pose.position[2],1};
}

using Point = std::array<float, 3>;

Point through(const Point& p, const Matrix& m, float w) noexcept {
    Point out{};
    for (std::size_t k = 0; k < 3; ++k) out[k] = p[0]*m[k]+p[1]*m[4+k]+p[2]*m[8+k]+w*m[12+k];
    return out;
}

// The joints of the four clips and of their blend, in mesh space, per frame.
struct AimFrames {
    std::array<std::vector<std::vector<Matrix>>, 4> clips;
    std::vector<std::vector<Matrix>> blended;
    std::array<float, 4> weights{};

    // The joint the point keeps still against in all four clips.
    [[nodiscard]] std::size_t joint_of(const std::array<std::vector<Point>, 4>& tracks) const {
        std::size_t best = 0;
        float least = 1e30f;
        const auto frames = blended.size();
        for (std::size_t j = 0; j < blended.front().size(); ++j) {
            float apart = 0;
            Point first{};
            for (std::size_t c = 0; c < 4; ++c)
                for (const auto f : {std::size_t{0}, frames / 2, frames - 1}) {
                    const auto p = through(tracks[c][f], inverse_rigid(clips[c][f][j]), 1);
                    if (!c && !f) first = p;
                    for (std::size_t k = 0; k < 3; ++k) apart += (p[k]-first[k])*(p[k]-first[k]);
                }
            if (apart < least) {
                least = apart;
                best = j;
            }
        }
        return best;
    }
    [[nodiscard]] Point carry(const std::array<Point, 4>& from, std::size_t frame, std::size_t joint, float w) const {
        Point own{};
        for (std::size_t c = 0; c < 4; ++c) {
            const auto p = through(from[c], inverse_rigid(clips[c][frame][joint]), w);
            for (std::size_t k = 0; k < 3; ++k) own[k] += p[k]*weights[c];
        }
        return through(own, blended[frame][joint], w);
    }
};

}  // namespace

PoseRig make_pose_rig(const std::vector<PcrigJoint>& joints) {
    PoseRig rig;
    std::vector<bool> placed(joints.size(),false);
    for (bool grew = true; grew && rig.order.size() < joints.size();) {
        grew = false;
        for (std::size_t i = 0; i < joints.size(); ++i) {
            const int parent = joints[i].parent;
            if (placed[i] || parent >= static_cast<int>(joints.size()) ||
                (parent >= 0 && !placed[static_cast<std::size_t>(parent)])) continue;
            placed[i] = grew = true;
            rig.order.push_back(i);
        }
    }
    if (rig.order.size() != joints.size()) return {};
    for (const auto& joint : joints) {
        rig.parents.push_back(joint.parent);
        rig.bind.push_back(joint.bind);
        rig.inverse_bind.push_back(joint.inverse_bind);
    }
    const auto bone_name = [](std::string name) {
        for (auto& c : name) c = c == '_' ? ' ' : c >= 'a' && c <= 'z' ? static_cast<char>(c-'a'+'A') : c;
        return name.rfind("BIP01 ",0) == 0 ? name.substr(6) : name;
    };
    std::vector<std::string> names;
    for (const auto& joint : joints) names.push_back(bone_name(joint.name));
    for (std::size_t i = 0; i < names.size(); ++i) {
        auto other = names[i];
        if (other.rfind("L ",0) == 0 || other.rfind("R ",0) == 0)
            other[0] = other[0] == 'L' ? 'R' : 'L';
        const auto match = other == names[i] ? names.end() : std::find(names.begin(),names.end(),other);
        rig.mirrored_joints.push_back(match == names.end() ? i : static_cast<std::size_t>(match-names.begin()));
    }
    return rig;
}

std::array<float, 4> blend_rotation(const std::array<float, 4>& from, const std::array<float, 4>& to,
                                    float weight) noexcept {
    float cosine = from[0]*to[0]+from[1]*to[1]+from[2]*to[2]+from[3]*to[3];
    float a = 1-weight, b = weight;
    if (cosine < 0) {  // 0x5FD10E: the short way round
        cosine = -cosine;
        b = -b;
    }
    if (cosine < 0.999999f) {  // 0x88E94C
        // Retail approximates acos and sin by polynomials (0x5FD18A..).
        const float angle = std::acos(cosine), sine = std::sin(angle);
        a = std::sin(a*angle)/sine;
        b = std::sin(b*angle)/sine;
    }
    std::array<float, 4> out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = a*from[i]+b*to[i];
    return out;
}

void blend_pose(std::vector<JointPose>& from, const std::vector<JointPose>& to, float weight) noexcept {
    for (std::size_t i = 0; i < std::min(from.size(),to.size()); ++i) {
        from[i].rotation = blend_rotation(from[i].rotation,to[i].rotation,weight);
        for (std::size_t k = 0; k < 3; ++k)
            from[i].position[k] += (to[i].position[k]-from[i].position[k])*weight;
    }
}

std::vector<JointPose> sample_pose(const PoseRig& rig, const PcanimPreview& clip, float cursor) {
    const auto count = rig.order.size();
    // Venom's 91 outputs are his 60 bones and then his tentacle controls.
    const auto slots = clip.skin_slots;
    if (!count || !clip.frames || slots < count || clip.skin_deformation.size() < clip.frames*slots ||
        clip.skin_base.size() != clip.skin_bones.size()) return {};
    const auto frame = [&](std::size_t f) {
        std::vector<Matrix> world(count);
        for (std::size_t i = 0; i < count; ++i) world[i] = multiply(rig.bind[i],clip.skin_deformation[f*slots+i]);
        std::vector<JointPose> pose(count);
        for (std::size_t i = 0; i < count; ++i)
            pose[i] = from_matrix(rig.parents[i] < 0 ? world[i]
                : multiply(world[i],inverse_rigid(world[static_cast<std::size_t>(rig.parents[i])])));
        return pose;
    };
    const auto first = std::min(clip.frames-1,static_cast<std::size_t>(std::max(0.0f,cursor)));
    auto pose = frame(first);
    const float rest = cursor-static_cast<float>(first);
    if (rest > 0) blend_pose(pose,frame(first+1 < clip.frames ? first+1 : 0),rest);
    return pose;
}

std::vector<std::array<float, 16>> pose_deformation(const PoseRig& rig, const std::vector<JointPose>& pose) {
    std::vector<Matrix> world(pose.size()), out(pose.size());
    if (pose.size() != rig.order.size()) return {};
    for (const auto i : rig.order) {
        world[i] = to_matrix(pose[i]);
        if (rig.parents[i] >= 0) world[i] = multiply(world[i],world[static_cast<std::size_t>(rig.parents[i])]);
        out[i] = multiply(rig.inverse_bind[i],world[i]);
    }
    return out;
}

void mirror_pose(const PoseRig& rig, std::vector<JointPose>& pose) {
    if (pose.size() != rig.mirrored_joints.size()) return;
    const auto deformation = pose_deformation(rig,pose);
    std::vector<Matrix> world(pose.size());
    for (const auto i : rig.order) {
        auto reflected = deformation[rig.mirrored_joints[i]];
        // Conjugate the mesh-space deformation by X reflection.
        for (std::size_t k = 1; k < 4; ++k) {
            reflected[k] = -reflected[k];
            reflected[4*k] = -reflected[4*k];
        }
        world[i] = multiply(rig.bind[i],reflected);
        const auto parent = rig.parents[i];
        pose[i] = from_matrix(parent < 0 ? world[i]
            : multiply(world[i],inverse_rigid(world[static_cast<std::size_t>(parent)])));
    }
}

SkinnedVertex skin_vertex(const PcanimPreview& clip, const std::vector<std::array<float, 16>>& deformation,
                          std::size_t vertex) noexcept {
    const auto& base = clip.skin_base[vertex];
    const auto& normal = clip.skin_normal[vertex];
    SkinnedVertex out{base,normal};
    for (std::size_t j = 0; j < 4; ++j) {
        const float weight = clip.skin_weights[vertex][j];
        const std::size_t bone = clip.skin_bones[vertex][j];
        if (weight == 0 || bone >= deformation.size()) continue;
        const auto& m = deformation[bone];
        for (std::size_t k = 0; k < 3; ++k) {
            out.position[k] += weight*(base[0]*m[k]+base[1]*m[4+k]+base[2]*m[8+k]+m[12+k]-base[k]);
            out.normal[k] += weight*(normal[0]*m[k]+normal[1]*m[4+k]+normal[2]*m[8+k]-normal[k]);
        }
    }
    return out;
}

PcanimPreview blend_aim_clips(const PoseRig& rig, const std::array<const PcanimPreview*, 4>& clips, float up) {
    const auto& lead = *clips[0];
    const auto frames = lead.frames;
    for (const auto* clip : clips)
        if (!clip->frames || clip->skin_base.size() != lead.skin_base.size() || sample_pose(rig,*clip,0).empty()) return {};
    const auto cursor = [&](std::size_t c, std::size_t f) {
        return frames < 2 ? 0.0f : static_cast<float>(f)*static_cast<float>(clips[c]->frames-1)/static_cast<float>(frames-1);
    };
    const auto nearest = [&](std::size_t c, std::size_t f) {
        return std::min(clips[c]->frames-1,static_cast<std::size_t>(cursor(c,f)+0.5f));
    };
    PcanimPreview out;
    out.frames = frames;
    out.duration = lead.duration;
    out.looping = lead.looping;
    out.clip_name = lead.clip_name;
    out.events = lead.events;
    out.fakeroot_scalar = lead.fakeroot_scalar;
    AimFrames all;
    all.weights = {0.5f*up,0.5f*up,0.5f*(1-up),0.5f*(1-up)};
    const auto joints_of = [&](const std::vector<JointPose>& pose) {
        auto world = pose_deformation(rig,pose);
        for (std::size_t i = 0; i < world.size(); ++i) world[i] = multiply(rig.bind[i],world[i]);
        return world;
    };
    const auto vertices = lead.skin_base.size();
    const bool normals = lead.normals.size() == lead.positions.size();
    out.positions.reserve(frames*vertices);
    if (normals) out.normals.reserve(frames*vertices);
    for (std::size_t f = 0; f < frames; ++f) {
        std::array<std::vector<JointPose>, 4> poses;
        for (std::size_t c = 0; c < 4; ++c) {
            poses[c] = sample_pose(rig,*clips[c],std::min(cursor(c,f),static_cast<float>(clips[c]->frames-1)));
            all.clips[c].push_back(joints_of(poses[c]));
        }
        blend_pose(poses[0],poses[1],0.5f);
        blend_pose(poses[2],poses[3],0.5f);
        blend_pose(poses[2],poses[0],up);
        const auto deformation = pose_deformation(rig,poses[2]);
        all.blended.push_back(joints_of(poses[2]));
        for (std::size_t v = 0; v < vertices; ++v) {
            const auto made = skin_vertex(lead,deformation,v);
            out.positions.push_back(made.position);
            if (normals) out.normals.push_back(made.normal);
        }
    }
    // One point per frame; `stride` tracks side by side, and `first` of them.
    const auto track = [&](const auto& member, std::size_t stride, std::size_t first) {
        std::array<std::vector<Point>, 4> tracks;
        for (std::size_t c = 0; c < 4; ++c) {
            const auto& points = member(*clips[c]);
            if (points.size() != clips[c]->frames*stride) return std::array<std::vector<Point>, 4>{};
            for (std::size_t f = 0; f < frames; ++f) tracks[c].push_back(points[nearest(c,f)*stride+first]);
        }
        return tracks;
    };
    const auto points = [&](const auto& member) {
        std::vector<Point> made;
        const auto tracks = track(member,1,0);
        if (tracks[0].empty()) return made;
        const auto joint = all.joint_of(tracks);
        for (std::size_t f = 0; f < frames; ++f)
            made.push_back(all.carry({tracks[0][f],tracks[1][f],tracks[2][f],tracks[3][f]},f,joint,1));
        return made;
    };
    out.upper_spine = points([](const PcanimPreview& c) -> const auto& { return c.upper_spine; });
    out.mid_spine = points([](const PcanimPreview& c) -> const auto& { return c.mid_spine; });
    out.head = points([](const PcanimPreview& c) -> const auto& { return c.head; });
    out.left_hand = points([](const PcanimPreview& c) -> const auto& { return c.left_hand; });
    out.right_hand = points([](const PcanimPreview& c) -> const auto& { return c.right_hand; });
    out.left_forearm = points([](const PcanimPreview& c) -> const auto& { return c.left_forearm; });
    out.right_forearm = points([](const PcanimPreview& c) -> const auto& { return c.right_forearm; });
    for (std::size_t j = 0; j < lead.joints.size(); ++j) {
        const bool shared = std::all_of(clips.begin(),clips.end(),[&](const auto* c) {
            return j < c->joints.size() && c->joints[j].name == lead.joints[j].name; });
        if (shared) out.joints.push_back({lead.joints[j].name,
                                          points([j](const PcanimPreview& c) -> const auto& { return c.joints[j].at; })});
    }
    // X, Y, Z and position of the pelvis, the head and the upper spine.
    constexpr auto kRows = PcanimPreview::kBoneRows;
    const auto rows = [](const PcanimPreview& c) -> const auto& { return c.bone_rows; };
    if (!track(rows,kRows,3)[0].empty()) {
        out.bone_rows.resize(frames*kRows);
        for (std::size_t bone = 0; bone < kRows; bone += 4) {
            const auto joint = all.joint_of(track(rows,kRows,bone+3));
            for (std::size_t r = 0; r < 4; ++r) {
                const auto tracks = track(rows,kRows,bone+r);
                for (std::size_t f = 0; f < frames; ++f)
                    out.bone_rows[f*kRows+bone+r] =
                        all.carry({tracks[0][f],tracks[1][f],tracks[2][f],tracks[3][f]},f,joint,r == 3 ? 1.0f : 0.0f);
            }
        }
    }
    const auto props = [&](std::vector<Matrix> PcanimPreview::* member) {
        std::vector<Matrix> made;
        std::array<std::vector<Point>, 4> at;
        for (std::size_t c = 0; c < 4; ++c) {
            const auto& own = clips[c]->*member;
            if (own.size() != clips[c]->frames) return made;
            for (std::size_t f = 0; f < frames; ++f) {
                const auto& m = own[nearest(c,f)];
                at[c].push_back({m[12],m[13],m[14]});
            }
        }
        const auto joint = all.joint_of(at);
        for (std::size_t f = 0; f < frames; ++f) {
            Matrix m{};
            for (std::size_t r = 0; r < 4; ++r) {
                std::array<Point, 4> row{};
                for (std::size_t c = 0; c < 4; ++c) {
                    const auto& own = (clips[c]->*member)[nearest(c,f)];
                    row[c] = {own[r*4],own[r*4+1],own[r*4+2]};
                }
                const auto p = all.carry(row,f,joint,r == 3 ? 1.0f : 0.0f);
                for (std::size_t k = 0; k < 3; ++k) m[r*4+k] = p[k];
            }
            m[15] = 1;
            made.push_back(m);
        }
        return made;
    };
    out.left_prop = props(&PcanimPreview::left_prop);
    out.right_prop = props(&PcanimPreview::right_prop);
    return out;
}

}  // namespace openusm::format
