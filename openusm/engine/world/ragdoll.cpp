#include "world/ragdoll.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace openusm::world::ragdoll {
namespace {

Vec3 add(const Vec3& a, const Vec3& b) noexcept { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
Vec3 sub(const Vec3& a, const Vec3& b) noexcept { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Vec3 scale(const Vec3& a, float s) noexcept { return {a[0]*s,a[1]*s,a[2]*s}; }
float dot(const Vec3& a, const Vec3& b) noexcept { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float length(const Vec3& a) noexcept { return std::sqrt(dot(a,a)); }

Quat times(const Quat& a, const Quat& b) noexcept {
    return {a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],a[3]*b[1]+a[1]*b[3]+a[2]*b[0]-a[0]*b[2],
            a[3]*b[2]+a[2]*b[3]+a[0]*b[1]-a[1]*b[0],a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};
}
Quat conjugate(const Quat& q) noexcept { return {-q[0],-q[1],-q[2],q[3]}; }
Quat unit(Quat q) noexcept {
    const float n = std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (n > 0) for (auto& v : q) v /= n;
    return q;
}
Vec3 rotate(const Quat& q, const Vec3& v) noexcept {
    const Vec3 u{q[0],q[1],q[2]};
    const auto t = scale(cross(u,v),2);
    return add(add(v,scale(t,q[3])),cross(u,t));
}
Quat turned(const Quat& q, const Vec3& by) noexcept {
    const float angle = length(by);
    if (angle < 1e-9f) return q;
    const float s = std::sin(angle*0.5f)/angle;
    return unit(times({by[0]*s,by[1]*s,by[2]*s,std::cos(angle*0.5f)},q));
}

struct Placed { Quat turn; Vec3 at; };
std::vector<Placed> in_model(const format::PoseRig& rig, const std::vector<format::JointPose>& pose) {
    std::vector<Placed> out(pose.size());
    for (const auto i : rig.order) {
        const auto local = unit(pose[i].rotation);
        if (rig.parents[i] < 0) out[i] = {local,pose[i].position};
        else {
            const auto& up = out[static_cast<std::size_t>(rig.parents[i])];
            out[i] = {unit(times(up.turn,local)),add(up.at,rotate(up.turn,pose[i].position))};
        }
    }
    return out;
}

// The turn from `from` to `to` about `axis`, all in one frame.
float turn_about(const Vec3& from, const Vec3& to, const Vec3& axis) noexcept {
    return std::atan2(dot(cross(from,to),axis),dot(from,to));
}
Vec3 lean_onto(const Vec3& from, const Vec3& to, const Vec3& v) noexcept {  // the swing that takes `from` to `to`
    const auto axis = cross(from,to);
    const float c = dot(from,to);
    if (c < -0.9999f) return v;
    return add(add(scale(v,c),cross(axis,v)),scale(axis,dot(axis,v)/(1+c)));
}

}  // namespace

const std::array<BodyRow, 10>& body_rows() noexcept {
    constexpr Vec3 back{-1,0,0}, ahead{1,0,0}, y{0,1,0}, under{0,-1,0}, z{0,0,1}, none{};
    static const std::array<BodyRow, 10> rows{{
        {2, 0, 0, 0.2f, 300, -1, false, 0, 0, none, none, none, none, 0, {}},
        {0, 0, 0.35f, 0.15f, 50, 0, false, -0.75f, 0.75f, back, back, y, y, 1, {{{back, 0.873f}}}},
        {12, 13, 0, 0.1f, 50, 0, false, -1.6f, -0.2f, back, back, y, y, 2, {{{back, 1.571f}, {z, 2.164f}}}},
        {13, 14, 0.15f, 0.1f, 50, 2, true, -2.09f, -0.09f, y, y, ahead, ahead, 0, {}},
        {5, 6, 0, 0.1f, 50, 0, false, 0.2f, 1.6f, back, back, y, y, 2, {{{back, 1.571f}, {z, 2.164f}}}},
        {6, 7, 0.15f, 0.1f, 50, 4, true, -2.09f, -0.09f, y, y, ahead, ahead, 0, {}},
        {15, 16, 0, 0.15f, 50, 0, false, -0.6f, 0.6f, ahead, back, under, y, 2, {{{ahead, 0.873f}, {y, 1.676f}}}},
        {16, 17, 0.15f, 0.15f, 50, 6, true, -2.09f, -0.09f, y, y, ahead, ahead, 0, {}},
        {8, 9, 0, 0.15f, 50, 0, false, -0.6f, 0.6f, ahead, back, under, y, 2, {{{ahead, 0.873f}, {under, 1.676f}}}},
        {9, 10, 0.15f, 0.15f, 50, 8, true, -2.09f, -0.09f, y, y, ahead, ahead, 0, {}},
    }};
    return rows;
}

BoneMap map_bones(const std::vector<format::PcrigJoint>& joints) {
    const auto plain = [](std::string name) {
        for (auto& c : name) c = c == '_' ? ' ' : c >= 'a' && c <= 'z' ? static_cast<char>(c-32) : c;
        return name.rfind("BIP01 ",0) == 0 ? name.substr(6) : name;
    };
    BoneMap out;
    out.fill(-1);
    for (std::size_t b = 0; b < out.size(); ++b)
        for (std::size_t j = 0; j < joints.size() && out[b] < 0; ++j)
            if (plain(joints[j].name) == plain(kBones[b])) out[b] = static_cast<int>(j);
    return out;
}

bool Ragdoll::start(const format::PoseRig& rig, const BoneMap& bones, std::vector<format::JointPose> pose,
                    const Vec3& push, const Vec3& before) {
    bodies_.clear();
    const auto& rows = body_rows();
    if (!rig.valid() || pose.size() != rig.order.size()) return false;
    for (const auto& row : rows)
        for (const int bone : {row.bone,row.end}) {
            const int joint = bones[static_cast<std::size_t>(bone)];
            if (joint < 0 || static_cast<std::size_t>(joint) >= pose.size()) return false;
        }
    bones_ = bones;
    held_ = std::move(pose);
    const auto placed = in_model(rig,held_);
    const auto bone_of = [&](int bone) -> const Placed& {
        return placed[static_cast<std::size_t>(bones[static_cast<std::size_t>(bone)])];
    };
    float mass = 0;
    std::vector<Vec3> origins;
    for (const auto& row : rows) {
        const auto& from = bone_of(row.bone);
        const auto back = conjugate(from.turn);
        const auto tip = add(rotate(back,sub(bone_of(row.end).at,from.at)),Vec3{-row.beyond,0,0});
        Body body;
        body.turn = from.turn;
        body.centre = scale(tip,0.5f);  // +0x08
        body.at = add(from.at,rotate(from.turn,body.centre));
        body.tips = {scale(tip,-0.5f),scale(tip,0.5f)};
        body.inverse_mass = 1.0f/row.mass;
        // INFERENCE: a solid cylinder of the table's radius.
        const float r2 = row.radius*row.radius, l2 = dot(tip,tip);
        const float along = 2.0f/(row.mass*r2), across = 12.0f/(row.mass*(3*r2+l2));
        const float n = std::sqrt(l2);
        for (std::size_t k = 0; k < 3; ++k) {
            const float share = n > 1e-5f ? tip[k]*tip[k]/l2 : 0.0f;
            body.inverse_inertia[k] = along*share+across*(1-share);
        }
        body.speed = before;
        origins.push_back(from.at);
        mass += row.mass;
        bodies_.push_back(body);
    }
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const auto& up = bodies_[static_cast<std::size_t>(rows[i].parent)];
        bodies_[i].joint = rotate(conjugate(up.turn),sub(origins[i],up.at));
    }
    // The impulse is the pelvis's alone; the actor has its share of the whole.
    bodies_[0].speed = add(before,scale(sub(push,before),mass/rows[0].mass));
    centre_ = {};
    for (std::size_t i = 0; i < rows.size(); ++i) centre_ = add(centre_,scale(bodies_[i].at,rows[i].mass/mass));
    return true;
}

JointAngles Ragdoll::angles(std::size_t i) const {
    JointAngles out;
    const auto& row = body_rows()[i];
    if (row.parent < 0 || i >= bodies_.size()) return out;
    const auto& up = bodies_[static_cast<std::size_t>(row.parent)];
    const auto& own = bodies_[i];
    const auto axis = rotate(up.turn,row.axis), own_axis = rotate(own.turn,row.own_axis);
    // The parent's side seen from the body's own. The sign is measured: elbows
    // and knees of the hero's clips bend by 0.05..2.5 this way, the hinges' own
    // range, and his arms turn to the side of theirs (PCANIM_REAL_CORPUS).
    out.turn = turn_about(rotate(own.turn,row.own_side),lean_onto(axis,own_axis,rotate(up.turn,row.side)),own_axis);
    for (int c = 0; c < row.cones; ++c) {
        const auto k = static_cast<std::size_t>(c);
        out.lean[k] = std::acos(std::clamp(dot(rotate(up.turn,row.cone[k].axis),own_axis),-1.0f,1.0f));
    }
    return out;
}

float Ragdoll::slack() const {
    float worst = 0;
    const auto& rows = body_rows();
    for (std::size_t i = 1; i < bodies_.size(); ++i) {
        const auto& up = bodies_[static_cast<std::size_t>(rows[i].parent)];
        const auto& own = bodies_[i];
        worst = std::max(worst,length(sub(sub(own.at,rotate(own.turn,own.centre)),add(up.at,rotate(up.turn,own.joint)))));
    }
    return worst;
}

void Ragdoll::solve(float floor) {
    const auto& rows = body_rows();
    const auto inertia = [](const Body& body, const Vec3& v) {
        auto own = rotate(conjugate(body.turn),v);
        for (std::size_t k = 0; k < 3; ++k) own[k] *= body.inverse_inertia[k];
        return rotate(body.turn,own);
    };
    const auto push_apart = [&](Body& a, Body* b, const Vec3& arm_a, const Vec3& arm_b, const Vec3& gap) {
        const float far_off = length(gap);
        if (far_off < 1e-7f) return;
        const auto n = scale(gap,1/far_off);
        const auto weight = [&](const Body& body, const Vec3& arm) {
            const auto c = cross(arm,n);
            return body.inverse_mass+dot(c,inertia(body,c));
        };
        const float total = weight(a,arm_a)+(b ? weight(*b,arm_b) : 0.0f);
        const auto impulse = scale(n,far_off/total);
        a.at = add(a.at,scale(impulse,a.inverse_mass));
        a.turn = turned(a.turn,inertia(a,cross(arm_a,impulse)));
        if (!b) return;
        b->at = sub(b->at,scale(impulse,b->inverse_mass));
        b->turn = turned(b->turn,scale(inertia(*b,cross(arm_b,impulse)),-1));
    };
    // `by` turns the child against its parent.
    const auto twist = [&](Body& own, Body& up, const Vec3& by) {
        const float angle = length(by);
        if (angle < 1e-6f) return;
        const auto n = scale(by,1/angle);
        const float a = dot(n,inertia(own,n)), b = dot(n,inertia(up,n));
        own.turn = turned(own.turn,scale(n,angle*a/(a+b)));
        up.turn = turned(up.turn,scale(n,-angle*b/(a+b)));
    };
    for (std::size_t i = 1; i < bodies_.size(); ++i) {
        const auto& row = rows[i];
        auto& own = bodies_[i];
        auto& up = bodies_[static_cast<std::size_t>(row.parent)];
        if (row.hinge) {
            const auto a = rotate(own.turn,row.own_axis), b = rotate(up.turn,row.axis);
            twist(own,up,cross(a,b));
        }
        const auto now = angles(i);
        const auto axis = rotate(own.turn,row.own_axis);
        const float past = now.turn < row.low ? row.low-now.turn : now.turn > row.high ? row.high-now.turn : 0.0f;
        if (past != 0) twist(own,up,scale(axis,-past*0.5f));  // eased: the pose it begins in may be past it
        for (int c = 0; c < row.cones; ++c) {
            const auto k = static_cast<std::size_t>(c);
            const float over = now.lean[k]-row.cone[k].angle;
            const auto n = cross(rotate(own.turn,row.own_axis),rotate(up.turn,row.cone[k].axis));
            const float s = length(n);
            if (over > 0 && s > 1e-4f) twist(own,up,scale(n,over*0.5f/s));
        }
        const auto arm = scale(rotate(own.turn,own.centre),-1), at = rotate(up.turn,own.joint);
        push_apart(own,&up,arm,at,sub(add(up.at,at),add(own.at,arm)));
    }
    for (std::size_t i = 0; i < bodies_.size(); ++i)
        for (const auto& tip : bodies_[i].tips) {
            const auto arm = rotate(bodies_[i].turn,tip);
            const float under = floor+rows[i].radius*0.5f-(bodies_[i].at[1]+arm[1]);
            if (under > 0) push_apart(bodies_[i],nullptr,arm,{},{0,under,0});
        }
}

void Ragdoll::step(float seconds, float floor) {
    if (!active() || !(seconds > 0)) return;
    constexpr int kParts = 4, kRounds = 4;
    const float dt = seconds/kParts;
    const auto& rows = body_rows();
    for (int part = 0; part < kParts; ++part) {
        std::vector<Body> was = bodies_;
        for (auto& body : bodies_) {
            body.at = add(body.at,scale(body.speed,dt));
            body.turn = turned(body.turn,scale(body.spin,dt));
        }
        for (int round = 0; round < kRounds; ++round) solve(floor);
        Vec3 centre{}, drift{};
        float mass = 0;
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            auto& body = bodies_[i];
            body.speed = scale(sub(body.at,was[i].at),1/dt);
            auto turn = times(body.turn,conjugate(was[i].turn));
            if (turn[3] < 0) for (auto& v : turn) v = -v;
            body.spin = scale({turn[0],turn[1],turn[2]},2/dt);
            const float fast = length(body.spin);
            if (fast > 25.0f) body.spin = scale(body.spin,25.0f/fast);  // NATIVE bound, retail's is +0x138
            centre = add(centre,scale(body.at,rows[i].mass));
            drift = add(drift,scale(body.speed,rows[i].mass));
            mass += rows[i].mass;
        }
        // What the ten share is the actor's own movement.
        const auto back = sub(centre_,scale(centre,1/mass));
        for (auto& body : bodies_) {
            body.at = add(body.at,back);
            body.speed = sub(body.speed,scale(drift,1/mass));
        }
    }
}

std::vector<format::JointPose> Ragdoll::pose(const format::PoseRig& rig) const {
    if (!active() || held_.size() != rig.order.size()) return {};
    std::vector<int> driver(held_.size(),-1);
    const auto& rows = body_rows();
    for (std::size_t i = 0; i < rows.size(); ++i)
        driver[static_cast<std::size_t>(bones_[static_cast<std::size_t>(rows[i].bone)])] = static_cast<int>(i);
    auto out = held_;
    std::vector<Placed> placed(held_.size());
    for (const auto i : rig.order) {
        const Placed* up = rig.parents[i] < 0 ? nullptr : &placed[static_cast<std::size_t>(rig.parents[i])];
        if (driver[i] >= 0) {
            const auto& body = bodies_[static_cast<std::size_t>(driver[i])];
            placed[i] = {body.turn,sub(body.at,rotate(body.turn,body.centre))};
            out[i].rotation = up ? unit(times(conjugate(up->turn),placed[i].turn)) : placed[i].turn;
            out[i].position = up ? rotate(conjugate(up->turn),sub(placed[i].at,up->at)) : placed[i].at;
        } else {
            const auto local = unit(held_[i].rotation);
            placed[i] = up ? Placed{unit(times(up->turn,local)),add(up->at,rotate(up->turn,held_[i].position))}
                           : Placed{local,held_[i].position};
        }
    }
    return out;
}

}  // namespace openusm::world::ragdoll
