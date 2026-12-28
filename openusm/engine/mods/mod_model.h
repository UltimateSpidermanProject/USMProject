// NATIVE: bounded GLB 2.0 triangle meshes in the donor's bind space.
#pragma once
#include "mod_material.h"
#include <array>
#include <string>
#include <vector>
#include <cstdint>
#include <string_view>

namespace openusm::mods {
struct Piece {
    struct Point {
        std::array<float,3> position{}, normal{};
        std::array<float,2> uv{};
        std::array<unsigned,4> joints{};
        std::array<float,4> weights{};
    };
    std::vector<Point> vertices;
    std::vector<std::uint16_t> indices;
    std::vector<unsigned> palette;
    std::string material;
    int image=-1;
    GlbStyle style; // NATIVE: copied on each palette split
};
struct Model {
    std::vector<Piece> pieces;
    std::vector<std::string> joint_names, png;
};
Model parse_glb(std::string_view bytes);
using Blob=std::vector<std::uint8_t>;
void patch_mesh(Blob& donor,std::uint32_t target,const Model& model,const Blob& skeletons);
}
