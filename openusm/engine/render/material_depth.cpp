#include "render/material_depth.h"

#include <cstring>

namespace openusm::render {

DepthBiasRule depth_bias_rule(std::string_view shader) noexcept {
    using K = DepthBiasRule;
    if (shader == "usbuildingsimple") return {0x74, K::kFieldPlusOne, 0};          // 0x407BF6
    if (shader == "smsimple" || shader == "ussimpletrilinear" ||                    // 0x416A4E 0x416EDE
        shader == "ussimpleprop" || shader == "usmsimplemorphable")                 // 0x41788E 0x417D6E
        return {0x80, K::kFieldPlusOne, 0};
    if (shader == "ussimpleinterior" || shader == "usmsimplemorphableinterior")     // 0x41736E 0x4181CE
        return {0x3c, K::kFieldPlusOne, 0};
    if (shader == "smtranslucent" || shader == "ustranslucenttrilinear")            // 0x4188E8 0x418F48
        return {0x80, K::kConstant, 4.0f};
    if (shader == "ustranslucentinterior") return {0x3c, K::kConstant, 4.0f};       // 0x419405
    if (shader == "usstreet") return {0x7c, K::kConstant, 1.0f};                    // 0x41A93F
    if (shader == "usfloor") return {0x38, K::kConstant, 1.0f};                     // 0x41AFEF
    return {};
}

float material_depth_bias(std::string_view shader, const std::uint8_t* object,
                          std::size_t object_size) noexcept {
    const auto rule = depth_bias_rule(shader);
    if (rule.kind == DepthBiasRule::kNone || !object || object_size < rule.field + 4) return 0;
    std::uint32_t field = 0;
    std::memcpy(&field, object + rule.field, 4);
    if (!field) return 0;
    if (rule.kind == DepthBiasRule::kConstant) return rule.constant;
    // fild of the u32 + 1 (as a signed int, +2^32 when negative), _ftol2, fild.
    const auto plus_one = static_cast<std::uint32_t>(field + 1u);
    return static_cast<float>(plus_one);
}

}  // namespace openusm::render
