#include "world/polytube.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "world/mission_natives.h"

namespace openusm::world::polytube {
namespace {

Point add(const Point& a, const Point& b, float by = 1.0f) {
    return {a[0] + b[0] * by, a[1] + b[1] * by, a[2] + b[2] * by};
}
Point cross(const Point& a, const Point& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float length(const Point& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
Point unit(const Point& a) {
    const float size = length(a);
    return size > 0.0f ? Point{a[0] / size, a[1] / size, a[2] / size} : a;
}

// 0x593EFD..0x593F64: one component, -1..1 of the reach.
float wander(const std::function<std::int32_t()>& crt_rand) {
    return static_cast<float>(crt_rand()) * 3.0518509e-05f * 2.0f - 1.0f;
}
void head_for(PointAnim& anim, const Point& way) {
    const float size = length(way);
    anim.direction = unit(way);
    anim.left = anim.seconds;
    anim.speed = size / anim.seconds;
}

}  // namespace

bool call(Look& look, std::vector<Point>* control, const LibraryCall& call) {
    const auto is = [&call](const char* signature) { return std::strcmp(call.signature, signature) == 0; };
    const auto num = [&call](std::size_t i) {
        float value = 0;
        if (i < call.args.size()) std::memcpy(&value, &call.args[i], sizeof value);
        return value;
    };
    const auto vec = [&num](std::size_t i) { return Point{num(i), num(i + 1), num(i + 2)}; };
    if (is("set_tube_radius(num)")) look.radius = num(1);                 // 0x674A70
    else if (is("set_num_sides(num)")) look.sides = retail_ftol(num(1));  // 0x674B60
    else if (is("set_tiles_per_meter(num)")) look.tiles_per_meter = num(1);
    else if (is("set_additive(num)")) look.additive = num(1) != 0.0f;     // 0x6743F0
    else if (is("set_force_start(num)")) look.open_ends = num(1) != 0.0f; // 0x674550
    else if (is("set_material(str)")) {  // 0x6745D0: the texture by its file name, blend 2
        const std::string path = call.strings.size() > 1 && call.strings[1] ? *call.strings[1] : std::string();
        look.material = path.substr(path.find_last_of("\\/") + 1);
        look.blend_mode = 2;
    } else if (is("build(num,num)")) {  // 0x682170: types 1..4 only
        const auto spline = retail_ftol(num(2));
        if (spline >= 1 && spline <= 4) {
            look.subdivisions = retail_ftol(num(1));
            look.spline = spline;
        }
    } else if (is("simulate_slack(vector3d,vector3d,num)")) {
        if (control) hang(*control, vec(1), vec(4), num(7));
    } else if (is("simulate_tether(entity,entity,num)")) {
        if (call.args.size() > 2) look.tether = Tether{call.args[1], call.args[2], num(3)};
    } else if (is("clear_simulations()")) {
        look.tether.reset();
    } else {
        return false;
    }
    return true;
}

void hang(std::vector<Point>& control, const Point& from, const Point& to, float rope) {
    if (control.empty()) return;
    const auto line = add(to, from, -1.0f);
    const float distance = length(line), slack = std::max(0.0f, rope - distance);
    // A flat parabola of span d is 8 h^2 / (3 d) longer than its span; a rope
    // much longer than the span hangs half its slack down.
    const float sag = std::min(std::sqrt(0.375f * distance * slack), slack * 0.5f);
    const float last = static_cast<float>(control.size() - 1);
    for (std::size_t i = 0; i < control.size(); ++i) {
        const float s = last > 0 ? static_cast<float>(i) / last : 0.0f;
        control[i] = add(from, line, s);
        control[i][1] -= 4 * sag * s * (1 - s);
    }
}

std::vector<Point> curve(const std::vector<Point>& control, int subdivisions, int spline, bool open_ends) {
    const std::size_t count = control.size();
    if (spline == 1 || count < 2 || count + (open_ends ? 2 : 0) < 4 || subdivisions <= 1) return control;  // 0x5DCDC3
    std::vector<Point> out;
    const float step = 1.0f / static_cast<float>(subdivisions - 1);
    const std::size_t next = spline == 4 ? 3 : 1;  // 0x5DCD41
    // `b` and `c` are the stretch; `a` starts with it when the ends are open.
    for (std::size_t from = 0, i = open_ends ? 0 : 1; open_ends ? i + 2 <= count : i + 2 < count; i += next) {
        const auto &b = control[i], &c = control[i + 1];
        const bool first = out.empty();
        const auto a = first && open_ends ? add(b, add(b, c, -1.0f)) : control[from];
        const auto d = i + 2 < count ? control[i + 2] : add(c, add(c, b, -1.0f));
        if (spline == 4 || !first || !open_ends) from += next;
        for (int j = 0; j < subdivisions; ++j) {
            const float t = static_cast<float>(j) * step, t2 = t * t, t3 = t2 * t;
            std::array<float, 4> w{};
            if (spline == 2)  // 0x5C2C30
                w = {(-t3 + 2.0f * t2 - t) * 0.5f, (3.0f * t3 - 5.0f * t2 + 2.0f) * 0.5f,
                     (-3.0f * t3 + 4.0f * t2 + t) * 0.5f, (t3 - t2) * 0.5f};
            else if (spline == 4)  // 0x5C2890
                w = {1.0f - 3.0f * t + 3.0f * t2 - t3, 3.0f * t - 6.0f * t2 + 3.0f * t3, 3.0f * t2 - 3.0f * t3, t3};
            else  // 0x5C2B20
                w = {(-t3 + 3.0f * t2 - 3.0f * t + 1.0f) / 6.0f, (3.0f * t3 - 6.0f * t2 + 4.0f) / 6.0f,
                     (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) / 6.0f, t3 / 6.0f};
            Point p{};
            for (std::size_t k = 0; k < 3; ++k) p[k] = a[k] * w[0] + b[k] * w[1] + c[k] * w[2] + d[k] * w[3];
            out.push_back(p);
        }
    }
    return out;
}

std::vector<std::vector<Vertex>> skin(const std::vector<Point>& points, const Look& look, const Point& eye) {
    std::vector<std::vector<Vertex>> strips;
    std::vector<std::array<float, 2>> section;
    if (look.sides <= 2) {
        section = {{-0.5f * look.radius, 0.0f}, {0.5f * look.radius, 0.0f}};
    } else {
        for (int k = 0; k <= look.sides; ++k) {
            const float angle = static_cast<float>(k) * 6.2831802f / static_cast<float>(look.sides);  // [0x88F174]
            section.push_back({std::cos(angle) * look.radius, std::sin(angle) * look.radius});
        }
    }
    const float across = 1.0f / static_cast<float>(section.size() - 1);
    Point from{}, side{}, up{};
    float v = 0.0f, travelled = 0.0f;
    bool started = false, faced = false;
    for (const auto& full : points) {
        auto to = full;
        if (!started) {
            from = to;
            started = true;
            continue;
        }
        const auto step = add(to, from, -1.0f);
        float size = length(step);
        // The curve repeats a point where two stretches meet. NATIVE: retail
        // divides by the zero length there; the stretch has no area.
        if (size <= 1.0e-6f) continue;
        bool last = false;
        if (look.max_length >= 0.0f && travelled + size > look.max_length) {  // 0x5A6149
            const float kept = std::max(0.0f, look.max_length - travelled);
            to = add(from, step, kept / size);
            size = kept;
            last = true;
            if (size <= 1.0e-6f) break;
        }
        travelled += size;
        const auto along = unit(step);
        const auto view = add(to, eye, -1.0f);
        const auto next_side = unit(cross(along, view));
        const auto next_up = cross(next_side, along);
        if (!faced) {
            side = next_side;
            up = next_up;
            faced = true;
        }
        const float next_v = v - size * look.tiles_per_meter;
        std::vector<Vertex> strip;
        strip.reserve(section.size() * 2);
        for (std::size_t k = 0; k < section.size(); ++k) {
            const float u = static_cast<float>(k) * across;
            strip.push_back({add(add(from, side, section[k][0]), up, section[k][1]), u, v});
            strip.push_back({add(add(to, next_side, section[k][0]), next_up, section[k][1]), u, next_v});
        }
        strips.push_back(std::move(strip));
        from = to;
        side = next_side;
        up = next_up;
        v = next_v;
        if (last) break;
    }
    return strips;
}

void animate_point(Look& look, std::size_t points, std::size_t index, const Point& centre, const Point& amplitude,
                   float seconds, std::uint32_t flags, const std::function<std::int32_t()>& crt_rand) {
    if (index >= points || !(seconds > 0.0f)) return;
    if (look.anims.size() < points) look.anims.resize(points);
    auto& anim = look.anims[index];
    anim.flags = flags | PointAnim::Active;
    anim.centre = centre;
    anim.seconds = seconds;
    if (flags & PointAnim::Random) {
        anim.reach = amplitude[0];
        Point way{};
        for (auto& axis : way) axis = wander(crt_rand) * anim.reach;
        head_for(anim, way);
    } else {
        anim.reach = length(amplitude);
        head_for(anim, amplitude);
    }
}

void advance(Look& look, std::vector<Point>& control, float seconds, const std::function<std::int32_t()>& crt_rand) {
    for (std::size_t i = 0; i < std::min(look.anims.size(), control.size()); ++i) {
        auto& anim = look.anims[i];
        if (!(anim.flags & PointAnim::Active)) continue;
        const float used = std::min(seconds, anim.left);
        anim.left = seconds > anim.left ? 0.0f : anim.left - seconds;
        control[i] = add(control[i], anim.direction, used * anim.speed);
        if (anim.left > 0.0f) continue;
        if (!(anim.flags & (PointAnim::Repeats | PointAnim::Swings))) {
            anim.flags &= ~static_cast<std::uint32_t>(PointAnim::Active);
        } else if (anim.flags & PointAnim::Random) {
            Point way{};
            for (std::size_t k = 0; k < 3; ++k) way[k] = anim.centre[k] + wander(crt_rand) * anim.reach - control[i][k];
            head_for(anim, way);
        } else {
            for (auto& axis : anim.direction) axis = -axis;
            // 0x59403C: from one end to the other it goes twice the reach.
            anim.left = anim.flags & PointAnim::Swings ? anim.seconds * 2.0f : anim.seconds;
        }
    }
}

}  // namespace openusm::world::polytube
