#pragma once

// U23 / N19: the unlockables character and costume viewers draw a live 3D
// model inside the 2D menu (character_viewer per-frame 0x642C90 spins the
// CH_VWR_<name> entity at 0.4712389 rad/s, const 0x8955FC, wrapping at 2*pi,
// 0x87EE00; VERIFIED). The menu overlay is a CPU canvas composited after the
// 3D frame, so the viewer renders the model here, with its own depth buffer,
// into an RGBA image that the canvas then draws as one textured quad.
//
// NATIVE: a z-buffered software rasterizer. Plain batches draw texture times
// vertex colour, alpha tested at 0.5 like Canvas. Character (us_person)
// batches follow the viewport shader's person path (tools/shaders/
// viewport.frag, flag 8): diffuse * tint * sphere-map ink + sphere-map
// highlight, the sphere map sampled at the view-space normal, and the
// black outline hull extruded along the normal and drawn only where it lies
// behind the model (the retail outline pass). INFERENCE: the retail viewer's
// light rig is not recovered, so no level light is added. Pixels no triangle
// covers keep alpha 0.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "format/dds_image.h"
#include "render/frame.h"

namespace openusm::render {

struct ModelViewBatch {
    std::size_t first = 0, count = 0;            // Index range (multiple of 3).
    const format::DdsImage* texture = nullptr;   // nullptr: vertex colour only.
    // Character material (us_person): see the header comment.
    bool person = false;
    bool cutout = false;                         // person: drop texels whose alpha is 0
    std::array<float,3> tint{1, 1, 1};
    const format::DdsImage* sphere = nullptr;
    bool ink = false, highlight = false;
    float outline = 0;                           // hull extrusion in model units, 0 = none
};

// Right-handed, Y up. The model turns by `yaw` about the vertical axis
// through `target`; the camera sits `distance` in front of it (+Z), looking
// at `target`.
struct ModelViewCamera {
    std::array<float,3> target{};
    float yaw = 0;
    float distance = 3;
    float fov_y = 0.8f;   // Radians.
};

// Frames an axis-aligned box so its full height fits `fill` of the image
// height whatever the yaw (the box's horizontal radius is used for depth).
// INFERENCE: the retail viewer camera (vt+0x2E8 with 2.0 / 3.0 for Carnage
// and Venom, 0x642C90) is not recovered; this frames the whole model.
[[nodiscard]] ModelViewCamera frame_model(const std::array<float,3>& minimum, const std::array<float,3>& maximum,
                                          float aspect, float fill = 0.92f);

// `positions` / `normals` override the vertices' xyz / normal when they hold
// one entry per vertex (a posed frame). Returns a width x height RGBA image.
[[nodiscard]] format::DdsImage rasterize_model(const std::vector<Vertex>& vertices,
                                               const std::vector<std::array<float,3>>& positions,
                                               const std::vector<std::uint32_t>& indices,
                                               const std::vector<ModelViewBatch>& batches,
                                               const ModelViewCamera& camera, unsigned width, unsigned height,
                                               const std::vector<std::array<float,3>>& normals = {});

struct ModelViewCoverage {
    std::size_t pixels = 0;     // width * height
    std::size_t covered = 0;    // alpha >= 128
    std::size_t lit = 0;        // covered and not near black (max RGB > 24)
};
[[nodiscard]] ModelViewCoverage model_view_coverage(const format::DdsImage& image);

}  // namespace openusm::render
