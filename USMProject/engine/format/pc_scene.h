#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"
#include "format/breakable.h"
#include "format/map_triggers.h"

namespace openusm::format {

using PcWorldPoint = std::array<float, 3>;

struct PcSceneEntity {
    std::uint32_t name_hash = 0;
    std::uint16_t class_id = 0;
    std::optional<std::array<float, 16>> marker_transform;
    std::optional<std::array<float, 16>> placed_prop_transform;
    std::uint32_t placed_prop_mesh = 0;
    // The other things an artist placed (barriers, barrels, wrecks) and the
    // meshes of the composites (street lamps, fire escapes), in the world.
    struct Part {
        std::uint32_t mesh = 0;
        std::array<float, 16> transform{};
    };
    std::vector<Part> parts;
    // The members of a composite (class 5), with a mesh or not, by name and in
    // the world: the "hang" of a fire escape is where pn01_hanger hangs a man.
    struct Member {
        std::uint32_t name_hash = 0;
        std::array<float, 16> transform{};
    };
    std::vector<Member> members;
    std::optional<std::array<float, 16>> composite_transform;
    // Class 6 (power poles, window washers): the name of the ENTITY (type 4)
    // that makes it, and where it stands.
    std::uint32_t entity_resource = 0;
    std::array<float, 16> entity_transform{};
    bool shown = true;  // +0x04 flag 0x200
    std::optional<std::uint8_t> reach;  // +0x08 & 0xF, kept with +0x04 flag 0x200000 (0x4FC7E5)
    // N28: actor::un_mash reads a "has traffic light" byte, aligns to 4 and,
    // when it is set, a u32 stored in traffic_light_interface +0xC
    // (PC 0x4FC228..0x4FC277); world_dynamics then registers the entity with
    // traffic_signal_mgr::add_traffic_light (PC 0x4FC509 -> 0x54E140). In the
    // SCN image the byte sits between the 0x5BADF00D,0 and 0x6BADF00D mash
    // markers. PCPACK_DIRECTORY: over all 618 packs 1091 class-5 images
    // carry it set, every one named *TRAFFICLIGHT*, value 0 or 1; the 228
    // districts of the city SIN hold 825 of them (test_traffic_signal).
    std::optional<std::uint32_t> traffic_light{};
    // The 4x4 entity pose immediately before that marker (PCPACK_DIRECTORY:
    // rigid in all 1091; its x row lies along world x for value 0 and along
    // z for value 1 in 807 of the 825 city lights).
    std::optional<std::array<float, 16>> traffic_light_transform{};
    std::optional<Breakable> breakable{};  // U20
};
// The class of a WATER_EXIT_MARKER (PCPACK_DIRECTORY: 48 of the 54 district
// exits head their group with it; 0x10 is a plain marker, such as HERO_START).
inline constexpr std::uint16_t kWaterExitMarkerClass = 0x12;
// The original parks its traffic there (entity flavour PARKING_MARKER, world/parked_cars.h).
inline constexpr std::uint16_t kParkingMarkerClass = 0x11;

struct PcTerrainBox {
    PcWorldPoint center{};
    std::array<PcWorldPoint, 3> half_axes{};
    std::uint16_t flags = 0;
    // Terrain type of each face, +x -x +y -y +z -z: a nibble that indexes
    // GAME.PCPACK's TERRAIN_TYPES (PC 0x5134B0; the face order is 0x4BC9E0's).
    std::array<std::uint8_t, 6> terrain{};
};

struct PcSceneProp {
    PcWorldPoint position{};
    std::uint32_t mesh_hash = 0;
    std::uint16_t yaw_degrees = 0;
    std::array<std::uint32_t, 4> material_hashes{};
    std::uint8_t reach = 0;    // +0x10 & 0xF: world/draw_reach.h distance (0x53A2DE)
    std::uint8_t cluster = 0;  // +0x11: shares a distance and a centre (0x53A2A5)
};

struct PcSceneSpecialProp {
    PcWorldPoint position{};
    std::uint16_t yaw_degrees = 0;
    std::uint8_t render_flags = 0;
    std::array<std::uint32_t, 9> material_hashes{};
    std::array<std::uint8_t, 3> packed_dimensions{};
    std::uint8_t reach = 0, cluster = 0;  // as PcSceneProp's
};

enum class PcLightType { Point, Spot, Directional };

struct PcSceneLight {
    std::uint32_t name_hash = 0, category = 0, flags = 0;
    PcLightType type = PcLightType::Point;
    PcWorldPoint position{}, axis{}, color{}, ambient{};
    float near_range = 0, cutoff_range = 0, range_scale = 0;
    float near_hot = 0, cutoff_hot = 0, hot_scale = 0;
    float contrast = 0;

    [[nodiscard]] float influence(const PcWorldPoint& point) const noexcept;
    [[nodiscard]] PcWorldPoint direction_to_light(const PcWorldPoint& point) const noexcept;
};

// Section 15: what the props of one cluster measure instead of their own place.
struct PcSceneCluster {
    float limit_squared = 0;
    PcWorldPoint centre{};
};

struct PcSceneTerrain {
    std::vector<PcTerrainBox> collision;
    std::vector<PcSceneProp> props;
    std::vector<PcSceneSpecialProp> special_props;
    std::vector<PcSceneCluster> clusters;  // PcSceneProp::cluster
    std::vector<PcSceneLight> lights;
    std::vector<MapTrigger> triggers;  // section 6 (0x54A170)
};

struct PcQuadPathCell {
    std::array<PcWorldPoint, 4> corners{};
    std::array<std::vector<std::uint32_t>, 4> neighbors;
    std::uint8_t flags = 0;  // byte +0x4D; bit 0 = a pedestrian corner (0x6CCDFC)
};

struct PcTrafficLane {
    std::vector<PcWorldPoint> nodes;
    std::vector<std::size_t> next;
    std::optional<std::size_t> end_intersection;
    // Road record (0..3) of end_intersection that lists this lane as entering,
    // and the lane's position in that record's entering list (PC 0x5C7B10).
    std::uint8_t end_road = 0;
    std::uint8_t end_slot = 0;
    std::uint16_t flags = 0;
};

// The four road records of one junction, keeping only their vehicle lanes.
struct PcTrafficJunction {
    std::array<std::vector<std::size_t>, 4> entering;
    std::array<std::vector<std::size_t>, 4> leaving;
    // Road flag byte +0x16 of each record: bit 2 = car lanes leave by it,
    // bit 3 = sidewalks leave by it (0x5D62AE picks the bit by lane type).
    std::array<std::uint8_t, 4> road_flags{};
    // First reference of the record's combined lane list (+0x10) is a vehicle
    // lane; PC 0x5D6680 picks the turn case from it.
    std::array<bool, 4> vehicle_first{};
    // The sidewalks of the record in combined-list order: 0x5C16E0 takes the
    // first or the last one, which are the two sides of the road.
    std::array<std::vector<std::size_t>, 4> walkways;
};

struct PcWalkwayEnd {
    std::size_t junction = 0;
    std::uint8_t road = 0;
};

// A sidewalk of the same graph (second lane group, lane type 1 of 0x5C0190).
struct PcTrafficWalkway {
    std::vector<PcWorldPoint> nodes;
    std::uint16_t flags = 0;
    // Junction road record at nodes.front() (leaving list) and nodes.back()
    // (entering list).
    std::array<std::optional<PcWalkwayEnd>, 2> ends{};
};

struct PcTrafficGraph {
    std::vector<PcTrafficLane> lanes;
    std::size_t intersections = 0;
    std::vector<PcTrafficJunction> junctions;
    std::vector<PcTrafficWalkway> walkways;
};

struct PcDistrict {
    std::string name;
    PcWorldPoint center{};
    std::array<PcWorldPoint, 3> half_axes{};
    std::vector<std::uint32_t> neighbors;

    [[nodiscard]] bool contains(const PcWorldPoint& position) const noexcept;
};

struct PcSinDistrict {
    std::string name;
    std::uint32_t district_id = 0;
    std::uint32_t flags = 0;
};

struct PcSinStrip {
    std::string name;
    std::vector<PcSinDistrict> districts;
};

struct PcSin {
    std::string master_script;
    std::string district_graph;
    std::vector<PcSinStrip> strips;
};

// Inputs are exactly bounded PC generic type-10 and type-45 payloads.
// SCN returns the entity prefix, including repeated headers within a group.
// Decodes marker transforms and the class-3 placed-prop image. DSG supports the city shape with
// no box vector. Both use payload-relative serialized alignment.
// U08: a scene entity group whose first image carries a cg_mesh resource key
// {hash, 24} (read by cg_mesh::_un_mash, PC 0x53B15E). Class 3 entities carry
// their world pose at +0xC0 of every image of the group (entity_base); a class
// 5 conglomerate gives one pose per member with a mesh, and the member
// collides with the COLL of its own mesh's name.
struct PcSceneCollisionEntity {
    std::uint32_t name_hash = 0;
    std::uint16_t class_id = 0;
    // One key for class 3; a conglomerate may own several (DG_INT_A, GK_V2).
    std::vector<std::uint32_t> collision_meshes;
    std::vector<std::array<float, 16>> poses;
    std::vector<std::uint32_t> pose_names;   // per pose: the instance's own name
    std::vector<std::uint32_t> pose_meshes;  // per pose: its COLL; 0 = every key
    std::vector<std::uint32_t> pose_flags{}; // per pose: +0x08 of its image
};
[[nodiscard]] Result<std::vector<PcSceneCollisionEntity>> parse_pc_scene_collision_entities(
    const std::uint8_t* data, std::size_t size) noexcept;
[[nodiscard]] Result<std::vector<PcSceneEntity>> parse_pc_scene_entities(
    const std::uint8_t* data, std::size_t size) noexcept;
// The meshes of an ENTITY resource, in its own space.
[[nodiscard]] std::vector<PcSceneEntity::Part> parse_entity_parts(const std::uint8_t* data, std::size_t size) noexcept;
// a * b, rows as the scene keeps them (row 3 is the place).
[[nodiscard]] std::array<float, 16> compose_poses(const std::array<float, 16>& a, const std::array<float, 16>& b) noexcept;
// Static collision leaves and packed scenery from scene tags 3 and 11.
[[nodiscard]] Result<PcSceneTerrain> parse_pc_scene_terrain(
    const std::uint8_t* data, std::size_t size) noexcept;
// City sky ENT. The simple night and rain entities have no directional member.
[[nodiscard]] Result<std::optional<PcSceneLight>> parse_pc_sky_light(
    const std::uint8_t* data, std::size_t size) noexcept;
// The single axis-aligned volume form used by both S01 type-39 resources.
[[nodiscard]] Result<PcTerrainBox> parse_pc_mission_zone(
    const std::uint8_t* data, std::size_t size, std::uint32_t name_hash) noexcept;
// Bounds and links of the authored type-13 region navigation cells.
[[nodiscard]] Result<std::vector<PcQuadPathCell>> parse_pc_quad_paths(
    const std::uint8_t* data, std::size_t size) noexcept;
// Generic type-11 traffic graph, retaining motor-vehicle lanes and junction links.
[[nodiscard]] Result<PcTrafficGraph> parse_pc_traffic_graph(
    const std::uint8_t* data, std::size_t size) noexcept;
[[nodiscard]] Result<std::vector<PcDistrict>> parse_pc_district_graph(
    const std::uint8_t* data, std::size_t size) noexcept;
// Exact generic type-41 payload. Reads the PC SIN's serialized strip and
// district images and their names. No scripts are run or packs activated.
[[nodiscard]] Result<PcSin> parse_pc_sin(const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format
