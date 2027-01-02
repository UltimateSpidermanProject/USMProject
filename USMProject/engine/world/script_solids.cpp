#include "world/script_solids.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world {
namespace {
using V = std::array<float, 3>;
V cross(const V& a, const V& b) { return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]}; }
V unit(const V& v, const V& otherwise) {
    const float length = std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
    return length > 1e-4f ? V{v[0]/length, v[1]/length, v[2]/length} : otherwise;
}
}  // namespace

std::string script_prop_name(const std::string& type_name) {
    std::string path = type_name;
    for (auto& c : path) c = c == '/' ? '\\' : static_cast<char>(retail_ascii_lower(c));
    const auto folder = path.find_last_of('\\');
    if (folder == std::string::npos) return {};
    for (const char* other : {"characters\\", "vehicles\\", "polytube\\"})
        if (path.rfind(other, 0) == 0) return {};
    if (path.find("\\aeps\\") != std::string::npos) return {};
    return resource_name(path);
}

bool ScriptSolids::stands(const WorldEntity& entity, const format::Colmesh& mesh) {
    if (entity.kind != WorldEntity::Kind::Created || !entity.solid || entity.position.x == -999.0f) return false;
    const auto body = [&](const char* name) {
        const auto found = entity.ifc.find(script_string_hash(std::string(name)));
        return found == entity.ifc.end() ? 0.0f : found->second;
    };
    if (body("ENABLED") == 1 && body("SUSPENDED") == 0) return false;
    // The TV holding the rescue victim has its own collision mesh, with a 0.4 m radius.
    return !mesh.nodes.empty() && (mesh.nodes.front().radius > 0.5f || script_prop_name(entity.type_name) == "tvbox");
}

std::array<float, 16> ScriptSolids::pose_of(const WorldEntity& entity) {
    const V z = unit({entity.facing.x, entity.facing.y, entity.facing.z}, {0, 0, 1});
    const auto& up = entity.map_up ? entity.map_up : entity.up;
    const V over = up ? V{up->x, up->y, up->z} : V{0, 1, 0};
    const V x = unit(cross(over, z), {1, 0, 0}), y = cross(z, x);
    return {x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0,
            entity.position.x, entity.position.y, entity.position.z, 1};
}

void ScriptSolids::add_child(format::Colmesh& whole, const format::Colmesh& child, const std::array<float, 16>& pose) {
    for (auto leaf : child.leaves) {
        for (auto& p : leaf.vertices) {
            const auto from = p;
            for (std::size_t a = 0; a < 3; ++a) p[a] = from[0]*pose[a] + from[1]*pose[4+a] + from[2]*pose[8+a] + pose[12+a];
        }
        whole.leaves.push_back(std::move(leaf));
    }
}

bool ScriptSolids::update(std::vector<Placed> now) {
    if (now == placed_) return false;
    placed_ = std::move(now);
    set_ = {};
    for (const auto& one : placed_) {
        const auto faces = format::colmesh_world_triangles(*one.mesh, one.pose);
        set_.add(faces);
        if (!one.crawlable)
            for (const auto& face : faces) set_.no_crawl.insert(face_key(face));
    }
    return true;
}

}  // namespace openusm::world
