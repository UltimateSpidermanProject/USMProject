#include "render/model_view.h"
#include "core/parallel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openusm::render {

namespace {

struct Projected {
    float x, y;        // Pixels.
    float inv_depth;   // 1 / view depth.
    float u, v;        // Divided by depth.
    float su, sv;      // Sphere-map coordinates, divided by depth.
    float r, g, b, a;  // Divided by depth, 0..1.
};

std::array<float,4> sample(const format::DdsImage& image, float u, float v, bool clamp_edges = false) {
    const auto w = static_cast<int>(image.width), h = static_cast<int>(image.height);
    if (w <= 0 || h <= 0 || image.rgba.size() < static_cast<std::size_t>(w)*static_cast<std::size_t>(h)*4)
        return {1, 1, 1, 1};
    if (clamp_edges) {
        u = std::clamp(u, 0.5f/static_cast<float>(w), 1.0f-0.5f/static_cast<float>(w));
        v = std::clamp(v, 0.5f/static_cast<float>(h), 1.0f-0.5f/static_cast<float>(h));
    } else {
        u -= std::floor(u);
        v -= std::floor(v);
    }
    const float fx = u*static_cast<float>(w)-0.5f, fy = v*static_cast<float>(h)-0.5f;
    const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    const float tx = fx-static_cast<float>(x0), ty = fy-static_cast<float>(y0);
    const auto texel = [&](int x, int y) {
        if (clamp_edges) {
            x = std::clamp(x, 0, w-1);
            y = std::clamp(y, 0, h-1);
        } else {
            x = ((x%w)+w)%w;
            y = ((y%h)+h)%h;
        }
        return &image.rgba[(static_cast<std::size_t>(y)*static_cast<std::size_t>(w)+static_cast<std::size_t>(x))*4];
    };
    const auto* a = texel(x0, y0);
    const auto* b = texel(x0+1, y0);
    const auto* c = texel(x0, y0+1);
    const auto* d = texel(x0+1, y0+1);
    std::array<float,4> out{};
    for (std::size_t k = 0; k < 4; ++k) {
        const float top = static_cast<float>(a[k])+(static_cast<float>(b[k])-static_cast<float>(a[k]))*tx;
        const float bottom = static_cast<float>(c[k])+(static_cast<float>(d[k])-static_cast<float>(c[k]))*tx;
        out[k] = (top+(bottom-top)*ty)/255.0f;
    }
    return out;
}

std::array<float,3> unit(std::array<float,3> n) {
    const float length = std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    if (!(length > 1e-12f)) return {0, 0, 0};
    return {n[0]/length, n[1]/length, n[2]/length};
}

}  // namespace

ModelViewCamera frame_model(const std::array<float,3>& minimum, const std::array<float,3>& maximum, float aspect,
                            float fill) {
    ModelViewCamera camera;
    for (std::size_t j = 0; j < 3; ++j) camera.target[j] = (minimum[j]+maximum[j])*0.5f;
    const float half_height = std::max(1e-4f, (maximum[1]-minimum[1])*0.5f);
    const float radius = std::hypot((maximum[0]-minimum[0])*0.5f, (maximum[2]-minimum[2])*0.5f);
    const float t = std::tan(camera.fov_y*0.5f);
    if (!(aspect > 0)) aspect = 1;
    if (!(fill > 0)) fill = 1;
    camera.distance = std::max(half_height/(fill*t), radius/(fill*t*aspect))+radius;
    return camera;
}

format::DdsImage rasterize_model(const std::vector<Vertex>& vertices,
                                 const std::vector<std::array<float,3>>& positions,
                                 const std::vector<std::uint32_t>& indices,
                                 const std::vector<ModelViewBatch>& batches,
                                 const ModelViewCamera& camera, unsigned width, unsigned height,
                                 const std::vector<std::array<float,3>>& normals) {
    format::DdsImage image;
    image.width = width;
    image.height = height;
    image.row_stride = std::size_t{width}*4;
    image.rgba.assign(std::size_t{width}*height*4, 0);
    if (width == 0 || height == 0 || vertices.empty()) return image;
    const bool posed = positions.size() == vertices.size();
    const bool posed_normals = normals.size() == vertices.size();
    std::vector<float> depth(std::size_t{width}*height, 0.0f);  // 1/depth, 0 = empty.
    const float cs = std::cos(camera.yaw), sn = std::sin(camera.yaw);
    const float f = 1.0f/std::tan(camera.fov_y*0.5f);
    const float aspect = static_cast<float>(width)/static_cast<float>(height);
    constexpr float near_depth = 1e-3f;
    const auto position_of = [&](std::uint32_t index) {
        const auto& source = vertices[index];
        return posed ? positions[index] : std::array<float,3>{source.x, source.y, source.z};
    };
    const auto normal_of = [&](std::uint32_t index) {
        return unit(posed_normals ? normals[index] : vertices[index].normal);
    };
    // View space: the model turned by yaw about the vertical axis.
    const auto view_normal = [&](const std::array<float,3>& n) {
        return std::array<float,3>{cs*n[0]+sn*n[2], n[1], -sn*n[0]+cs*n[2]};
    };
    const auto project = [&](std::uint32_t index, float extrusion, Projected& out) {
        const auto& source = vertices[index];
        auto p = position_of(index);
        const auto n = normal_of(index);
        for (std::size_t j = 0; j < 3; ++j) p[j] += extrusion*n[j];
        const float x = p[0]-camera.target[0], y = p[1]-camera.target[1], z = p[2]-camera.target[2];
        const float rx = cs*x+sn*z, rz = -sn*x+cs*z;
        const float view_depth = camera.distance-rz;
        if (!(view_depth > near_depth) || !std::isfinite(view_depth)) return false;
        const float inv = 1.0f/view_depth;
        out.x = (f*rx*inv/aspect*0.5f+0.5f)*static_cast<float>(width);
        out.y = (0.5f-f*y*inv*0.5f)*static_cast<float>(height);
        out.inv_depth = inv;
        out.u = source.u*inv;
        out.v = source.v*inv;
        // viewport.vert: 0.5 + (0.5, -0.5) * (n . view_right, n . view_up).
        const auto vn = view_normal(n);
        out.su = (0.5f+0.5f*vn[0])*inv;
        out.sv = (0.5f-0.5f*vn[1])*inv;
        out.a = static_cast<float>((source.color>>24)&0xffu)/255.0f*inv;
        out.r = static_cast<float>((source.color>>16)&0xffu)/255.0f*inv;
        out.g = static_cast<float>((source.color>>8)&0xffu)/255.0f*inv;
        out.b = static_cast<float>(source.color&0xffu)/255.0f*inv;
        return std::isfinite(out.x) && std::isfinite(out.y);
    };
    // Rasterizes one triangle; shade returns false to drop a pixel.
    const auto raster = [&](const std::array<Projected,3>& p, int y0, int y1, const auto& shade) {
        const float area = (p[1].x-p[0].x)*(p[2].y-p[0].y)-(p[2].x-p[0].x)*(p[1].y-p[0].y);
        if (std::fabs(area) < 1e-8f) return;
        const int left = std::max(0, static_cast<int>(std::floor(std::min({p[0].x, p[1].x, p[2].x}))));
        const int right = std::min(static_cast<int>(width)-1,
                                   static_cast<int>(std::ceil(std::max({p[0].x, p[1].x, p[2].x}))));
        const int top = std::max(y0, static_cast<int>(std::floor(std::min({p[0].y, p[1].y, p[2].y}))));
        const int bottom = std::min(y1-1,
                                    static_cast<int>(std::ceil(std::max({p[0].y, p[1].y, p[2].y}))));
        const float inverse_area = 1.0f/area;
        for (int py = top; py <= bottom; ++py) {
            const float cy = static_cast<float>(py)+0.5f;
            for (int px = left; px <= right; ++px) {
                const float cx = static_cast<float>(px)+0.5f;
                const float w0 = ((p[1].x-cx)*(p[2].y-cy)-(p[2].x-cx)*(p[1].y-cy))*inverse_area;
                const float w1 = ((p[2].x-cx)*(p[0].y-cy)-(p[0].x-cx)*(p[2].y-cy))*inverse_area;
                const float w2 = 1.0f-w0-w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const float inv = w0*p[0].inv_depth+w1*p[1].inv_depth+w2*p[2].inv_depth;
                const auto at = static_cast<std::size_t>(py)*width+static_cast<std::size_t>(px);
                if (!(inv > depth[at])) continue;
                const float z = 1.0f/inv;
                const auto lerp = [&](float Projected::*field) {
                    return (w0*(p[0].*field)+w1*(p[1].*field)+w2*(p[2].*field))*z;
                };
                std::array<float,3> rgb{};
                if (!shade(lerp, rgb)) continue;
                depth[at] = inv;
                auto* out = &image.rgba[at*4];
                for (std::size_t k = 0; k < 3; ++k)
                    out[k] = static_cast<std::uint8_t>(std::lround(std::clamp(rgb[k], 0.0f, 1.0f)*255.0f));
                out[3] = 255;
            }
        }
    };
    const auto triangles = [&](const ModelViewBatch& batch, const auto& each) {
        if (batch.first > indices.size() || batch.count > indices.size()-batch.first) return;
        for (std::size_t t = batch.first; t+3 <= batch.first+batch.count; t += 3) {
            const std::array<std::uint32_t,3> tri{indices[t], indices[t+1], indices[t+2]};
            if (tri[0] >= vertices.size() || tri[1] >= vertices.size() || tri[2] >= vertices.size()) continue;
            each(tri);
        }
    };
    // Each strip owns disjoint colour and depth rows. Replay the same
    // triangle order within it, including the outline and alpha tests.
    // Avoid scheduling overhead for thumbnails and small previews.
    const auto strips = image.rgba.size() >= 640u*480u*4u ? std::min(4u,parallel::worker_count()) : 1u;
    const auto draw_strip = [&](std::size_t strip) {
        const int y0 = static_cast<int>(strip*height/strips);
        const int y1 = static_cast<int>((strip+1)*height/strips);
        // Outline pass first: the extruded hull, only its faces turned away from
        // the camera, in black; the model then wins wherever it covers the hull.
        for (const auto& batch : batches) {
            if (!(batch.outline > 0)) continue;
            triangles(batch, [&](const std::array<std::uint32_t,3>& tri) {
                std::array<float,3> n{};
                for (const auto i : tri) {
                    const auto vn = view_normal(normal_of(i));
                    for (std::size_t j = 0; j < 3; ++j) n[j] += vn[j];
                }
                if (n[2] >= 0) return;  // faces the camera (it sits on +Z)
                std::array<Projected,3> p{};
                for (std::size_t k = 0; k < 3; ++k)
                    if (!project(tri[k], batch.outline, p[k])) return;
                raster(p, y0, y1, [](const auto&, std::array<float,3>& rgb) {
                    rgb = {0, 0, 0};
                    return true;
                });
            });
        }
        for (const auto& batch : batches) {
            triangles(batch, [&](const std::array<std::uint32_t,3>& tri) {
                std::array<Projected,3> p{};
                for (std::size_t k = 0; k < 3; ++k)
                    if (!project(tri[k], 0, p[k])) return;
                raster(p, y0, y1, [&](const auto& lerp, std::array<float,3>& rgb) {
                    std::array<float,4> colour{lerp(&Projected::r), lerp(&Projected::g), lerp(&Projected::b),
                                               lerp(&Projected::a)};
                    if (batch.person) {
                        // viewport.frag flag 8: base = diffuse (or the vertex colour).
                        const auto base = batch.texture ? sample(*batch.texture, lerp(&Projected::u), lerp(&Projected::v))
                                                        : colour;
                        if (batch.cutout && base[3] <= 0) return false;
                        std::array<float,4> sphere{1, 1, 1, 1};
                        if (batch.sphere) sphere = sample(*batch.sphere, lerp(&Projected::su), lerp(&Projected::sv), true);
                        const float ink = batch.ink ? sphere[3] : 1.0f;
                        for (std::size_t k = 0; k < 3; ++k)
                            rgb[k] = base[k]*std::clamp(batch.tint[k], 0.0f, 1.0f)*ink+(batch.highlight ? sphere[k] : 0.0f);
                        return true;
                    }
                    if (batch.texture) {
                        const auto texel = sample(*batch.texture, lerp(&Projected::u), lerp(&Projected::v));
                        for (std::size_t k = 0; k < 4; ++k) colour[k] *= texel[k];
                    }
                    if (colour[3] < 0.5f) return false;
                    rgb = {colour[0], colour[1], colour[2]};
                    return true;
                });
            });
        }
    };
    if (strips == 1) draw_strip(0);
    else parallel::run_jobs(strips,draw_strip);
    return image;
}

ModelViewCoverage model_view_coverage(const format::DdsImage& image) {
    ModelViewCoverage coverage;
    coverage.pixels = std::size_t{image.width}*image.height;
    if (image.rgba.size() < coverage.pixels*4) return coverage;
    for (std::size_t i = 0; i < coverage.pixels; ++i) {
        const auto* p = &image.rgba[i*4];
        if (p[3] < 128) continue;
        ++coverage.covered;
        if (std::max({p[0], p[1], p[2]}) > 24) ++coverage.lit;
    }
    return coverage;
}

}  // namespace openusm::render
