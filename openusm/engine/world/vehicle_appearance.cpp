#include "world/vehicle_appearance.h"

#include <map>

#include "core/retail_string_hash.h"

namespace openusm::world {
namespace {

// string_hash globals built by the static ctor (pe_tool hashglobals).
// 0x96CAB8: five 24-byte rows {N, N_D, N_D_WINDOW_NOTINT, N_P,
// N_P_WINDOW_NOTINT, N_XTRAS_NOTINT} for N1..N5 (VERIFIED).
constexpr const char* kFrontRows[5][6] = {
    {"N1", "N1_D", "N1_D_WINDOW_NOTINT", "N1_P", "N1_P_WINDOW_NOTINT", "N1_XTRAS_NOTINT"},
    {"N2", "N2_D", "N2_D_WINDOW_NOTINT", "N2_P", "N2_P_WINDOW_NOTINT", "N2_XTRAS_NOTINT"},
    {"N3", "N3_D", "N3_D_WINDOW_NOTINT", "N3_P", "N3_P_WINDOW_NOTINT", "N3_XTRAS_NOTINT"},
    {"N4", "N4_D", "N4_D_WINDOW_NOTINT", "N4_P", "N4_P_WINDOW_NOTINT", "N4_XTRAS_NOTINT"},
    {"N5", "N5_D", "N5_D_WINDOW_NOTINT", "N5_P", "N5_P_WINDOW_NOTINT", "N5_XTRAS_NOTINT"}};
// 0x96CB30: 8-byte rows {N, N_XTRAS_NOTINT} used by body type 3. The ctor
// stores N3_XTRAS_NOTINT in the N5 row (0x96CB54); kept as found (VERIFIED).
constexpr const char* kFrontPairs[5][2] = {
    {"N1", "N1_XTRAS_NOTINT"}, {"N2", "N2_XTRAS_NOTINT"}, {"N3", "N3_XTRAS_NOTINT"},
    {"N4", "N4_XTRAS_NOTINT"}, {"N5", "N3_XTRAS_NOTINT"}};
// 0x96D208: 8-byte rows {T, T_XTRAS_NOTINT} for T1..T5 (VERIFIED).
constexpr const char* kRearPairs[5][2] = {
    {"T1", "T1_XTRAS_NOTINT"}, {"T2", "T2_XTRAS_NOTINT"}, {"T3", "T3_XTRAS_NOTINT"},
    {"T4", "T4_XTRAS_NOTINT"}, {"T5", "T5_XTRAS_NOTINT"}};

// Which table rows a draw shows first, then hides, in call order.
// Body type 1: PC 0x6D8AD1 (front) and 0x6D8B84 (rear).
// Body type 3: PC 0x6D8CC5 (front) and 0x6D8D65 (rear). VERIFIED.
constexpr int kFrontOrder1[3][3] = {{0, 1, 4}, {1, 4, 0}, {4, 0, 1}};
constexpr int kRearOrder1[3][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}};
constexpr int kFrontOrder3[3][3] = {{1, 2, 4}, {2, 1, 4}, {4, 1, 2}};
constexpr int kRearOrder3[3][3] = {{1, 3, 4}, {3, 1, 4}, {4, 1, 3}};

// 0x39D00000 = 13/32768 and 0x38C00000 = 3/32768 are exact; ftol of
// rand * n/32768 is (rand * n) >> 15 for rand in 0..0x7FFF.
std::size_t scaled(const format::RandDraw& rand, std::uint32_t n) {
    return static_cast<std::size_t>(((rand() & 0x7FFFu) * n) >> 15);
}

VehiclePartCall part(std::string name, bool visible, std::uint32_t color) {
    VehiclePartCall call;
    call.kind = VehiclePartCall::Kind::kSetPart;
    call.name = std::move(name);
    call.visible = visible;
    call.color = color;
    return call;
}

VehiclePartCall simple(VehiclePartCall::Kind kind, std::string name, std::uint32_t color = kCarColors[0]) {
    VehiclePartCall call;
    call.kind = kind;
    call.name = std::move(name);
    call.color = color;
    return call;
}

// PC 0x6BA500: the six nodes of a front row, colour on N_D, N_P and N,
// white on the windows and extras (VERIFIED push order).
void front_row(std::vector<VehiclePartCall>& out, int body, int row, bool visible, std::uint32_t color) {
    const auto white = kCarColors[0];
    if (body == kBodyModcar) {
        const auto& r = kFrontRows[row];
        out.push_back(part(r[1], visible, color));
        out.push_back(part(r[2], visible, white));
        out.push_back(part(r[3], visible, color));
        out.push_back(part(r[4], visible, white));
        out.push_back(part(r[5], visible, white));
        out.push_back(part(r[0], visible, color));
    } else if (body == kBodyType3) {
        out.push_back(part(kFrontPairs[row][1], visible, white));
        out.push_back(part(kFrontPairs[row][0], visible, color));
    }
}

// PC 0x6BA670: extras white, then T with the colour (VERIFIED).
void rear_row(std::vector<VehiclePartCall>& out, int row, bool visible, std::uint32_t color) {
    out.push_back(part(kRearPairs[row][1], visible, kCarColors[0]));
    out.push_back(part(kRearPairs[row][0], visible, color));
}

}  // namespace

std::size_t pick_traffic_vehicle_type(const std::vector<float>& weights, const format::RandDraw& rand) {
    // The total is summed into a float local (fstp after each fadd).
    float total = 0;
    for (const auto w : weights) total += w;
    if (!(total > 9.999999747378752e-05f)) return 0;  // [0x8711FC]
    // fild rand * [0x87E690] (1/32767 as float) * total, x87 precision;
    // the product of a 15-bit integer and two floats is exact in double.
    double r = static_cast<double>(rand() & 0x7FFFu) * static_cast<double>(3.0518509447574615e-05f) *
               static_cast<double>(total);
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (r < static_cast<double>(weights[i])) return i;
        r -= static_cast<double>(weights[i]);
    }
    return 0;
}

int vehicle_front_group(int body_type, int draw) {
    if (draw < 0 || draw > 2) return -1;
    if (body_type == kBodyModcar) return kFrontOrder1[draw][0];
    if (body_type == kBodyType3) return kFrontOrder3[draw][0];
    return -1;
}

int vehicle_rear_group(int body_type, int draw) {
    if (draw < 0 || draw > 2) return -1;
    if (body_type == kBodyModcar) return kRearOrder1[draw][0];
    if (body_type == kBodyType3) return kRearOrder3[draw][0];
    return -1;
}

VehicleAppearance traffic_vehicle_appearance(int body_type, const format::RandDraw& rand) {
    VehicleAppearance out;
    out.body_type = body_type;
    auto& calls = out.calls;
    using Kind = VehiclePartCall::Kind;
    if (body_type == kBodyModcar || body_type == kBodyType3) {
        // PC 0x6D8A58: body type 1 hides the POLICE_GEAR child first.
        if (body_type == kBodyModcar) calls.push_back(simple(Kind::kHide, "POLICE_GEAR"));
        // PC 0x6D8A7C / 0x6D8C70: colour, front, rear.
        out.color_index = scaled(rand, 13);
        out.front = static_cast<int>(scaled(rand, 3));
        out.rear = static_cast<int>(scaled(rand, 3));
        const auto color = kCarColors[out.color_index];
        const auto& front = body_type == kBodyModcar ? kFrontOrder1[out.front] : kFrontOrder3[out.front];
        const auto& rear = body_type == kBodyModcar ? kRearOrder1[out.rear] : kRearOrder3[out.rear];
        for (int i = 0; i < 3; ++i) front_row(calls, body_type, front[i], i == 0, color);
        for (int i = 0; i < 3; ++i) rear_row(calls, rear[i], i == 0, color);
        // PC 0x6D8C37 / 0x6D8E05: BODY stays white; type 1 also unlocks its IFL.
        calls.push_back(simple(Kind::kTint, "BODY"));
        if (body_type == kBodyModcar) calls.push_back(simple(Kind::kIflUnlock, "BODY"));
    } else if (body_type == kBodyTaxi) {
        // PC 0x6D8E31: white BODY, then unlock BODY and TAXI_LIGHTCONES.
        calls.push_back(simple(Kind::kTint, "BODY"));
        calls.push_back(simple(Kind::kIflUnlock, "BODY"));
        calls.push_back(simple(Kind::kIflUnlock, "TAXI_LIGHTCONES"));
    } else {
        // PC 0x6D8EBE: BODY takes [+0x64], reset to car_colors[0] at 0x6D8A29.
        calls.push_back(simple(Kind::kTint, "BODY"));
    }
    // PC 0x6D8ECA: BODY damage bits from [+0x6C] = 0.
    calls.push_back(simple(Kind::kDamage, "BODY"));
    return out;
}

VehicleNodeState vehicle_node_state(const VehicleAppearance& appearance, const std::string& name) {
    VehicleNodeState state;
    for (const auto& call : appearance.calls) {
        if (call.name != name) continue;
        switch (call.kind) {
        case VehiclePartCall::Kind::kSetPart:
            state.visible = call.visible;
            if (call.visible) state.color = call.color;
            state.damage_level = call.damage_level;
            state.ifl_frame = std::uint16_t{0};
            break;
        case VehiclePartCall::Kind::kHide:
            state.visible = false;
            break;
        case VehiclePartCall::Kind::kTint:
            state.color = call.color;
            break;
        case VehiclePartCall::Kind::kIflUnlock:
            state.ifl_frame.reset();
            break;
        case VehiclePartCall::Kind::kDamage:
            state.damage_level = call.damage_level;
            break;
        }
    }
    return state;
}

std::uint16_t vehicle_damage_word(std::uint16_t word, unsigned level) {
    // or edx,-1; sub edx,(level & 3); shl edx,14; or low 14 bits.
    const auto high = static_cast<std::uint32_t>(~(level & 3u)) << 14;
    return static_cast<std::uint16_t>((high | (word & 0x3FFFu)) & 0xFFFFu);
}

std::uint16_t ifl_lock_word(std::uint16_t word, std::uint16_t frame) {
    return static_cast<std::uint16_t>(word ^ ((word ^ frame) & 0x3FFFu));
}

std::uint16_t ifl_unlock_word(std::uint16_t word) {
    return static_cast<std::uint16_t>(word | 0x3FFFu);
}

unsigned damage_render_param(std::uint16_t word) {
    return 3u - (static_cast<unsigned>(word) >> 14);
}

std::size_t grunge_damage_frame(std::uint16_t word, std::size_t frames) {
    // The parameter is written only when nonzero (PC 0x4E34B2); a missing
    // parameter reads as 0 (PC 0x4146DE). frame = param % count (0x4146E6).
    if (frames == 0) return 0;
    return damage_render_param(word) % frames;
}

void VehicleDents::take(unsigned level, std::optional<int> node_side) noexcept {
    if (node_side != 1) front = level;
    if (node_side != 0) rear = level;
}

namespace {
// 0 of a front row, 1 of a rear one, -1 of neither.
int part_side(std::uint32_t child) noexcept {
    static const auto sides = [] {
        std::map<std::uint32_t, int> out;
        for (const auto& row : kFrontRows)
            for (const auto* name : row) out[retail_hash(name)] = 0;
        for (const auto& row : kRearPairs)
            for (const auto* name : row) out[retail_hash(name)] = 1;
        return out;
    }();
    const auto found = sides.find(child);
    return found == sides.end() ? -1 : found->second;
}
}  // namespace

bool vehicle_part_is_split(std::uint32_t child_hash) noexcept { return part_side(child_hash) >= 0; }

unsigned vehicle_part_dent(const VehicleDents& dents, bool split, std::uint32_t child_hash) noexcept {
    if (!split) return dents.rear;
    const int side = part_side(child_hash);
    return side == 0 ? dents.front : side == 1 ? dents.rear : 0;
}

unsigned vehicle_damage_level(float taken, float whole) {
    const auto left = static_cast<int>(taken) * 4.0f / (static_cast<float>(static_cast<int>(whole)) + 1.0f);
    return left <= 0.0f ? 0u : left >= 3.0f ? 3u : static_cast<unsigned>(left);
}

}  // namespace openusm::world
