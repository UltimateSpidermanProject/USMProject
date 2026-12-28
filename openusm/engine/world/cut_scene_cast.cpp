#include "world/cut_scene_cast.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "format/scene_stream.h"

namespace openusm::world::cut_cast {

SegmentEffects segment_effects(const format::CutSegment& segment) noexcept {
    SegmentEffects e;
    // 0x74142F: cmp [seg+8],0 / jl; 0x408790: cmp arg,0 jl / cmp arg,4 jge.
    if (segment.lighting_preset >= 0 && segment.lighting_preset < 4)
        e.time_of_day = static_cast<std::size_t>(segment.lighting_preset);
    e.flag_5104e0_off = segment.flag_0 || segment.hero_suspended;
    e.clear_player_list = !segment.keep_list_8;
    e.civilians_off = !segment.keep_pedestrians;
    e.traffic_off = !segment.keep_traffic;
    e.hero_suspended = segment.hero_suspended;
    e.sound_hash = segment.sound_hash;
    return e;
}

WorldToggles apply_segment(WorldToggles current, const SegmentEffects& effects) noexcept {
    // Each call only writes false; a segment that keeps civilians or traffic
    // leaves the current value (0x74187A / 0x741892 skip the call).
    if (effects.civilians_off) current.civilians = false;
    if (effects.traffic_off) current.traffic = false;
    return current;
}

ClipRole classify_clip(std::uint32_t kind, std::uint32_t rig_hash, std::uint32_t spawn_class) noexcept {
    using namespace format;
    if (kind == kSceneClipCamera) return ClipRole::Camera;
    if (kind == kSceneClipPanel) return ClipRole::Panel;
    if (kind == kSceneClipCharacter) return ClipRole::Character;
    if (kind != kSceneClipRigid) return ClipRole::Other;
    if (rig_hash == retail_hash("page_camera")) return ClipRole::PageCamera;
    if (rig_hash == retail_hash("morph")) return ClipRole::MorphSlider;
    const auto marker = retail_hash("entity_event");
    if (rig_hash == marker || spawn_class == marker) return ClipRole::EventMarker;
    return ClipRole::Object;
}

std::vector<ModelCandidate> model_candidates(const format::CutActorBinding& binding, std::uint32_t instance_hash,
                                             std::uint32_t rig_hash) {
    std::vector<ModelCandidate> out;
    const auto add = [&](ModelCandidate::Source source, std::uint32_t hash) {
        if (!hash) return;
        for (const auto& c : out)
            if (c.hash == hash) return;
        out.push_back({source, hash});
    };
    if (binding.entry != nullptr) add(ModelCandidate::Source::SpawnClass, binding.entry->class_hash);
    if (binding.entry != nullptr && !binding.entry->model_path.empty()) {
        const auto& path = binding.entry->model_path;
        const auto slash = path.find_last_of("\\/");
        add(ModelCandidate::Source::EntryModelPath,
            retail_hash(slash == std::string::npos ? std::string_view(path) : std::string_view(path).substr(slash + 1)));
    }
    if (!binding.list_index)
        add(ModelCandidate::Source::InstanceName,
            binding.entry != nullptr ? retail_hash(binding.resolved_name) : instance_hash);
    add(ModelCandidate::Source::Rig, rig_hash);
    return out;
}

const char* model_source_name(ModelCandidate::Source source) noexcept {
    switch (source) {
    case ModelCandidate::Source::SpawnClass: return "class";
    case ModelCandidate::Source::EntryModelPath: return "model_path";
    case ModelCandidate::Source::InstanceName: return "instance";
    case ModelCandidate::Source::Rig: return "rig";
    }
    return "?";
}

std::optional<std::size_t> child_track_matrix(std::uint16_t child_bone, std::size_t track_matrices) noexcept {
    if (child_bone == 0 || static_cast<std::size_t>(child_bone) > track_matrices) return std::nullopt;
    return static_cast<std::size_t>(child_bone) - 1;
}

SpawnSetup spawn_setup(std::uint32_t spawn_flags) noexcept {
    if (!(spawn_flags & 1u)) return SpawnSetup::None;                   // 0x73E535
    return (spawn_flags & 2u) ? SpawnSetup::PoliceVehicle : SpawnSetup::RandomVehicle;  // 0x73E53D
}

std::vector<ChildVisibility> police_vehicle_children() {
    // 0x73E57F..0x73E6A0, string table at 0x8A5DD4..0x8A5FB0 (VERIFIED).
    return {
        {"POLICE_GEAR", true},                                      // 0x73E587 (0x8A5ABC)
        {"N1", true}, {"N1_D", true}, {"N1_P", true},               // 0x732940 show
        {"N1_D_WINDOW_NOTINT", true}, {"N1_P_WINDOW_NOTINT", true},
        {"N1_XTRAS_NOTINT", true},
        {"N2", false}, {"N2_D", false}, {"N2_P", false},            // 0x7328C0 hide
        {"N2_D_WINDOW_NOTINT", false}, {"N2_P_WINDOW_NOTINT", false},
        {"N2_XTRAS_NOTINT", false},
        {"N5", false}, {"N5_D", false}, {"N5_P", false},
        {"N5_D_WINDOW_NOTINT", false}, {"N5_P_WINDOW_NOTINT", false},
        {"N5_XTRAS_NOTINT", false},
        {"T1", false}, {"T1_XTRAS_NOTINT", false},
        {"T2", true}, {"T2_XTRAS_NOTINT", true},                    // 0x732940 show
        {"T3", false}, {"T3_XTRAS_NOTINT", false},
    };
}

VehicleAppearance cut_random_vehicle_appearance(const format::RandDraw& rand) {
    // ftol(rand * n/32768): 0x39D00000 and 0x38C00000 are exact, so it is
    // (rand * n) >> 15 for rand in 0..0x7FFF.
    const auto scaled = [&](std::uint32_t n) { return static_cast<int>(((rand() & 0x7FFFu) * n) >> 15); };
    VehicleAppearance out;
    out.body_type = kBodyModcar;
    out.color_index = static_cast<std::size_t>(scaled(13));  // 0x6C25F0..0x6C2605
    out.front = scaled(3);                                   // 0x6C260C..0x6C2621
    out.rear = scaled(3);                                    // 0x6C2623..0x6C2638
    const auto color = kCarColors[out.color_index], white = kCarColors[0];
    const auto set = [&](std::string name, bool visible, std::uint32_t c) {
        VehiclePartCall call;
        call.kind = VehiclePartCall::Kind::kSetPart;
        call.name = std::move(name);
        call.visible = visible;
        call.color = c;
        out.calls.push_back(std::move(call));
    };
    // 0x6BB260: rows of 0x96CAB8 in its call order N_D, N_D_WINDOW, N_P,
    // N_P_WINDOW, N_XTRAS, N.
    const auto front_row = [&](int row, bool visible) {
        const auto n = "N" + std::to_string(row + 1);
        set(n + "_D", visible, color);
        set(n + "_D_WINDOW_NOTINT", visible, white);
        set(n + "_P", visible, color);
        set(n + "_P_WINDOW_NOTINT", visible, white);
        set(n + "_XTRAS_NOTINT", visible, white);
        set(n, visible, color);
    };
    const auto rear_row = [&](int row, bool visible) {  // 0x6BB350, rows of 0x96D208
        const auto t = "T" + std::to_string(row + 1);
        set(t + "_XTRAS_NOTINT", visible, white);
        set(t, visible, color);
    };
    // The switches 0x6C263E (front: rows 0, 1, 4) and 0x6C26AE (rear: 0, 1, 2),
    // shown row first. A draw outside 0..2 calls nothing (cannot happen).
    constexpr int kFront[3][3] = {{0, 1, 4}, {1, 0, 4}, {4, 0, 1}};
    constexpr int kRear[3][3] = {{0, 1, 2}, {1, 0, 2}, {2, 0, 1}};
    for (int i = 0; i < 3; ++i) front_row(kFront[out.front][i], i == 0);
    for (int i = 0; i < 3; ++i) rear_row(kRear[out.rear][i], i == 0);
    set("BODY", true, color);          // 0x6C27B0 (show, colour)
    set("POLICE_GEAR", false, white);  // 0x6C27D5 (hide, car_colors[0])
    return out;
}

Result<std::vector<ObjectPart>> object_parts(const std::vector<format::ConglomerateNode>& nodes,
                                             const format::Pcmesh& mesh, SpawnSetup setup,
                                             const VehicleAppearance* look, std::size_t matrices) {
    std::vector<ObjectPart> parts;
    const auto drawn = format::conglomerate_mesh_nodes(nodes);
    if (drawn && !drawn->empty()) {
        const auto meshes = format::bind_conglomerate_meshes(*drawn, mesh);
        if (!meshes) return meshes.error();
        std::vector<ChildVisibility> visibility;
        if (setup == SpawnSetup::PoliceVehicle) visibility = police_vehicle_children();
        for (std::size_t i = 0; i < drawn->size(); ++i) {
            const auto& node = (*drawn)[i];
            if (!node.bone) return Error::ValidationFailed;
            bool shown = true;
            std::uint32_t color = kCarColors[0];
            for (const auto& child : visibility)
                if (retail_hash(child.name) == node.name_hash) shown = child.visible;
            if (look != nullptr)
                for (const auto& call : look->calls)
                    if (retail_hash(call.name) == node.name_hash) {
                        const auto state = vehicle_node_state(*look, call.name);
                        shown = state.visible;
                        color = state.color;
                        break;
                    }
            if (shown) parts.push_back({(*meshes)[i], static_cast<std::size_t>(node.bone) - 1, node.name_hash, color});
        }
        return parts;
    }
    for (std::size_t i = 0; i < mesh.meshes.size(); ++i)
        if (!format::pcmesh_is_lod(mesh, i)) parts.push_back({i, 0, 0});
    if (parts.size() > 1 && matrices == parts.size() + 1)
        for (std::size_t i = 0; i < parts.size(); ++i) parts[i].matrix = i + 1;
    return parts;
}

std::uint16_t police_ifl_frame(std::uint32_t child_name) noexcept {
    return child_name == retail_hash("N1_XTRAS_NOTINT") || child_name == retail_hash("T2_XTRAS_NOTINT") ? 0 : 1;
}

float panel_horizontal_fov(float camera_fov, float height_over_width) noexcept {
    if (height_over_width <= 0.0f || 1.0f / height_over_width >= 1.333f) return camera_fov;
    return 2.0f * std::atan(std::tan(camera_fov * 0.5f) * 0.75f / height_over_width);
}

float lens_vertical_fov(float horizontal_fov, float height_over_width) noexcept {
    return 2.0f * std::atan(std::tan(horizontal_fov * 0.5f) * height_over_width);
}

std::array<float, 3> anchor_vector(const AnchorFrame& frame, const std::array<float, 3>& v) noexcept {
    const float s = std::sin(frame.yaw), c = std::cos(frame.yaw);
    return {v[0] * c + v[2] * s, v[1], v[2] * c - v[0] * s};
}

std::array<float, 3> anchor_point(const AnchorFrame& frame, const std::array<float, 3>& p) noexcept {
    const auto r = anchor_vector(frame, p);
    return {r[0] + frame.origin[0], r[1] + frame.origin[1], r[2] + frame.origin[2]};
}

std::array<float, 4> anchor_camera_rotation(const AnchorFrame& frame, const std::array<float, 4>& q) noexcept {
    // b = conj of the yaw quaternion (0, sin(yaw/2), 0, cos(yaw/2)).
    const float bx = 0, by = -std::sin(frame.yaw * 0.5f), bz = 0, bw = std::cos(frame.yaw * 0.5f);
    const auto [ax, ay, az, aw] = q;
    return {aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz};
}

std::array<float, 3> unanchor_point(const AnchorFrame& frame, const std::array<float, 3>& p) noexcept {
    const std::array<float, 3> d{p[0] - frame.origin[0], p[1] - frame.origin[1], p[2] - frame.origin[2]};
    return anchor_vector({{}, -frame.yaw}, d);
}

std::array<float, 4> unanchor_camera_rotation(const AnchorFrame& frame, const std::array<float, 4>& q) noexcept {
    return anchor_camera_rotation({{}, -frame.yaw}, q);
}

std::array<float, 4> camera_rotation_from_axes(const std::array<float, 3>& forward,
                                               const std::array<float, 3>& up) noexcept {
    const auto unit = [](std::array<float, 3> v) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 0) for (auto& c : v) c /= l;
        return v;
    };
    const auto cross = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        return std::array<float, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const auto z = unit(forward);
    const auto x = unit(cross(up, z));
    const auto y = cross(z, x);
    // Rows of the rotation matrix: x, y, z.
    const float m00 = x[0], m01 = x[1], m02 = x[2], m10 = y[0], m11 = y[1], m12 = y[2], m20 = z[0], m21 = z[1],
                m22 = z[2];
    const float trace = m00 + m11 + m22;
    float qx, qy, qz, qw;
    if (trace > 0) {
        const float s = std::sqrt(trace + 1.0f) * 2;
        qw = 0.25f * s, qx = (m21 - m12) / s, qy = (m02 - m20) / s, qz = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2;
        qw = (m21 - m12) / s, qx = 0.25f * s, qy = (m01 + m10) / s, qz = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2;
        qw = (m02 - m20) / s, qx = (m01 + m10) / s, qy = 0.25f * s, qz = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2;
        qw = (m10 - m01) / s, qx = (m02 + m20) / s, qy = (m12 + m21) / s, qz = 0.25f * s;
    }
    return {qx, qy, qz, qw};
}

std::vector<std::size_t> segment_region_indices(const format::CutSegment& segment,
                                                const std::vector<std::string>& district_names) {
    const auto lower = [](std::string text) {
        for (auto& c : text) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return text;
    };
    std::vector<std::size_t> out;
    for (const auto& region : segment.regions)
        for (std::size_t i = 0; i < district_names.size(); ++i)
            if (lower(district_names[i]) == lower(region) &&
                std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
    return out;
}

ActorRelease actor_release(const format::CutEntityEntry* entry, bool spawned_by_cut) noexcept {
    ActorRelease r;
    if (spawned_by_cut && (entry == nullptr || !entry->keep_after_cut)) {
        r.destroy = true;  // 0x7401EE -> 0x5D6F70
        return r;
    }
    r.detach = true;  // 0x740126 / 0x7402A7: 0x4E0E50(0) then 0x4E1100(world po)
    if (entry != nullptr) {
        r.end_anim = entry->end_anim_hash;  // 0x74013E / 0x7402CF: [entry+0x1C], [entry+0x18]
        r.end_anim_set = entry->end_anim_set_hash;
        r.end_placement = entry->has_end_placement;  // 0x740162 / 0x7402EC
    }
    return r;
}

bool parked_in_rest_pose(const std::vector<std::array<float, 3>>& left_hand,
                         const std::vector<std::array<float, 3>>& right_hand,
                         const std::vector<std::array<float, 3>>& chest) noexcept {
    if (left_hand.size() < 2 || right_hand.size() != left_hand.size() || chest.size() != left_hand.size()) return false;
    const auto still = [](const std::vector<std::array<float, 3>>& track) {
        return std::all_of(track.begin(), track.end(), [&](const auto& p) {
            return std::abs(p[0] - track[0][0]) < 0.005f && std::abs(p[1] - track[0][1]) < 0.005f &&
                   std::abs(p[2] - track[0][2]) < 0.005f;
        });
    };
    if (!still(left_hand) || !still(right_hand) || !still(chest)) return false;
    std::array<float, 3> l{}, r{};
    for (std::size_t i = 0; i < 3; ++i) {
        l[i] = left_hand[0][i] - chest[0][i];
        r[i] = right_hand[0][i] - chest[0][i];
    }
    const float reach_l = std::hypot(l[0], l[1], l[2]), reach_r = std::hypot(r[0], r[1], r[2]);
    if (reach_l < 0.4f || std::abs(reach_l - reach_r) > 0.05f * reach_l || std::abs(l[1] - r[1]) > 0.05f * reach_l)
        return false;
    return (l[0] * r[0] + l[2] * r[2]) < -0.93f * reach_l * reach_r;
}

}  // namespace openusm::world::cut_cast
