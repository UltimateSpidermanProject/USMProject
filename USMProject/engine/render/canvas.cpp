#include "render/canvas.h"

#include <algorithm>
#include <cmath>

#include "core/parallel.h"

namespace openusm::render {

namespace {

unsigned pixels_for(unsigned layout, float scale) {
    return std::max(1u, static_cast<unsigned>(std::lround(static_cast<float>(layout) * scale)));
}

}  // namespace

Canvas::Canvas(unsigned canvas_width, float scale)
    : side_margin(static_cast<int>((std::max(canvas_width, kLayoutWidth) - kLayoutWidth) / 2)),
      layout_width_(std::max(canvas_width, kLayoutWidth)),
      scale_(std::isfinite(scale) ? std::clamp(scale, 1.0f, 4.0f) : 1.0f),
      image_{pixels_for(layout_width_, scale_), pixels_for(kLayoutHeight, scale_), pixels_for(layout_width_, scale_) * 4,
             std::vector<std::uint8_t>(std::size_t{pixels_for(layout_width_, scale_)} *
                                       pixels_for(kLayoutHeight, scale_) * 4)} {}

CanvasClip Canvas::full_bounds() const noexcept {
    return {-static_cast<float>(side_margin), 0,
            static_cast<float>(layout_width_) - static_cast<float>(side_margin), kLayoutHeight};
}

const Canvas::Image& Canvas::finish() {
    flush();
    return image_;
}

Canvas::Image& Canvas::pixels() {
    flush();
    return image_;
}

void Canvas::quad(const std::array<Vertex, 4>& v, const Image* texture, CanvasClip clip, bool sharpen) {
    triangle(v[0], v[1], v[2], texture, clip, sharpen);
    triangle(v[2], v[1], v[3], texture, clip, sharpen);
}

void Canvas::triangle(Vertex a, Vertex b, Vertex c, const Image* texture, CanvasClip clip, bool sharpen) {
    // Layout units to pixels. Stretched: layout 0..640 spans the whole width.
    const float margin = layout_stretch_ ? 0.0f : static_cast<float>(side_margin);
    const float stretch = layout_stretch_ ? static_cast<float>(layout_width_) / kLayoutWidth : 1.0f;
    const auto to_pixels = [&](Vertex& v) {
        v.x = (v.x * stretch + margin) * scale_;
        v.y *= scale_;
    };
    to_pixels(a);
    to_pixels(b);
    to_pixels(c);
    clip = {(clip.left * stretch + margin) * scale_, clip.top * scale_, (clip.right * stretch + margin) * scale_,
            clip.bottom * scale_};

    const auto edge = [](const Vertex& p, const Vertex& q, float x, float y) {
        return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
    };
    float area = edge(a, b, c.x, c.y);
    if (area == 0 || !std::isfinite(area)) return;
    if (area < 0) {
        std::swap(b, c);
        area = -area;
    }
    const auto low = [](float a0, float a1, float a2, float minimum, float maximum) {
        return static_cast<int>(std::floor(std::clamp(std::min({a0, a1, a2}), minimum, maximum)));
    };
    const auto high = [](float a0, float a1, float a2, float minimum, float maximum) {
        return static_cast<int>(std::ceil(std::clamp(std::max({a0, a1, a2}), minimum, maximum)));
    };
    Prepared t{};
    t.left = std::max(0, low(a.x, b.x, c.x, clip.left, clip.right));
    t.top = std::max(0, low(a.y, b.y, c.y, clip.top, clip.bottom));
    t.right = std::min(static_cast<int>(image_.width), high(a.x, b.x, c.x, clip.left, clip.right));
    t.bottom = std::min(static_cast<int>(image_.height), high(a.y, b.y, c.y, clip.top, clip.bottom));
    if (t.left >= t.right || t.top >= t.bottom) return;
    if (texture && (texture->width == 0 || texture->height == 0)) return;
    t.a = a;
    t.b = b;
    t.c = c;
    t.texture = texture;
    t.clip = clip;
    t.inverse_area = 1.0f / area;
    t.sharpen = 1;
    t.sample_width_x = t.sample_width_y = 1.0f;
    t.filtered = texture && (scale_ > 1.0f || (detailed_art_sampling_ && !sharpen));
    if (texture) {
        // The texel rectangle this triangle maps; filtering never reads
        // outside it, so atlas neighbours cannot bleed into an edge.
        const float w = static_cast<float>(texture->width), h = static_cast<float>(texture->height);
        const float u0 = std::clamp(std::min({a.u, b.u, c.u}), 0.0f, 1.0f) * w;
        const float u1 = std::clamp(std::max({a.u, b.u, c.u}), 0.0f, 1.0f) * w;
        const float v0 = std::clamp(std::min({a.v, b.v, c.v}), 0.0f, 1.0f) * h;
        const float v1 = std::clamp(std::max({a.v, b.v, c.v}), 0.0f, 1.0f) * h;
        t.texel_left = std::min(static_cast<int>(texture->width) - 1, static_cast<int>(std::floor(u0)));
        t.texel_top = std::min(static_cast<int>(texture->height) - 1, static_cast<int>(std::floor(v0)));
        t.texel_right = std::clamp(static_cast<int>(std::ceil(u1)) - 1, t.texel_left, static_cast<int>(texture->width) - 1);
        t.texel_bottom = std::clamp(static_cast<int>(std::ceil(v1)) - 1, t.texel_top, static_cast<int>(texture->height) - 1);
        if (detailed_art_sampling_ && !sharpen) {
            // Estimate the footprint of a screen pixel in texture space.
            // The half-texel minimum keeps coarse source artwork from
            // snapping abruptly between colours at large display scales.
            const auto sample_width = [&](float tb, float tc, float extent) {
                const float dx = (tb * (c.y - a.y) - tc * (b.y - a.y)) * t.inverse_area;
                const float dy = (tc * (b.x - a.x) - tb * (c.x - a.x)) * t.inverse_area;
                return std::clamp((std::abs(dx) + std::abs(dy)) * extent, 0.5f, 1.0f);
            };
            t.sample_width_x = sample_width(b.u - a.u, c.u - a.u, w);
            t.sample_width_y = sample_width(b.v - a.v, c.v - a.v, h);
        }
        if (sharpen) {
            // Pixels per texel along the larger axis of the triangle.
            const float px = std::max({a.x, b.x, c.x}) - std::min({a.x, b.x, c.x});
            const float py = std::max({a.y, b.y, c.y}) - std::min({a.y, b.y, c.y});
            const float tx = std::max(1e-3f, u1 - u0), ty = std::max(1e-3f, v1 - v0);
            t.sharpen = std::clamp(std::max(px / tx, py / ty), 1.0f, 4.0f);
        }
    }
    constexpr std::array<unsigned, 4> shifts{16u, 8u, 0u, 24u};
    for (unsigned k = 0; k < 4; ++k) {
        t.color[0][k] = static_cast<float>((a.color >> shifts[k]) & 255u);
        t.color[1][k] = static_cast<float>((b.color >> shifts[k]) & 255u);
        t.color[2][k] = static_cast<float>((c.color >> shifts[k]) & 255u);
    }
    // A triangle whose tint is fully transparent cannot change a pixel.
    if (t.color[0][3] < 0.5f && t.color[1][3] < 0.5f && t.color[2][3] < 0.5f) return;
    pending_.push_back(t);
}

void Canvas::rasterize(const Prepared& t, int band_top, int band_bottom) {
    const int top = std::max(t.top, band_top), bottom = std::min(t.bottom, band_bottom);
    if (top >= bottom) return;
    const auto& a = t.a;
    const auto& b = t.b;
    const auto& c = t.c;
    // Top-left fill rule: a pixel on a shared edge belongs to one triangle.
    const auto inside = [](float e, const Vertex& p, const Vertex& q) {
        return e > 0 || (e == 0 && (p.y < q.y || (p.y == q.y && p.x > q.x)));
    };
    const auto& clip = t.clip;
    const auto* texture = t.texture;
    const bool sharper_samples = t.sample_width_x < 1.0f || t.sample_width_y < 1.0f;
    const float inv_sample_width_x = 1.0f / t.sample_width_x;
    const float inv_sample_width_y = 1.0f / t.sample_width_y;
    const float cbx = c.x - b.x, cby = c.y - b.y;
    const float acx = a.x - c.x, acy = a.y - c.y;
    const float bax = b.x - a.x, bay = b.y - a.y;
    const auto& ca = t.color[0];
    const auto& cb = t.color[1];
    const auto& cc = t.color[2];
    const float texture_width = texture ? static_cast<float>(texture->width) : 0;
    const float texture_height = texture ? static_cast<float>(texture->height) : 0;
    // A constant tint (the usual panel quad) needs no per-pixel interpolation.
    const bool uniform_tint = ca == cb && cb == cc;
    // Columns whose centres lie inside the clip.
    const int clip_first = std::max(t.left, static_cast<int>(std::ceil(clip.left - 0.5f)));
    const int clip_end = std::min(t.right, static_cast<int>(std::ceil(clip.right - 0.5f)));
    for (int y = top; y < bottom; ++y) {
        const float py = static_cast<float>(y) + 0.5f;
        if (py < clip.top || py >= clip.bottom) continue;
        const float row_a = cbx * (py - b.y), row_b = acx * (py - c.y), row_c = bax * (py - a.y);
        // Each edge is linear in x along the row; intersecting the three
        // half-planes gives the covered span. It is widened by a pixel each
        // side and every pixel is still tested, so the fill rule is unchanged.
        float span_low = -1e30f, span_high = 1e30f;
        bool empty = false;
        const auto limit = [&](float r, float d, float origin) {
            if (d > 0) span_high = std::min(span_high, origin + r / d);
            else if (d < 0) span_low = std::max(span_low, origin + r / d);
            else if (r < 0) empty = true;
        };
        limit(row_a, cby, b.x);
        limit(row_b, acy, c.x);
        limit(row_c, bay, a.x);
        if (empty || span_low > span_high + 2) continue;
        const int first = std::max(clip_first, static_cast<int>(std::floor(std::max(span_low, -1e9f) - 0.5f)) - 1);
        const int end = std::min(clip_end, static_cast<int>(std::ceil(std::min(span_high, 1e9f) - 0.5f)) + 2);
        auto* row = image_.rgba.data() + image_.row_stride * static_cast<unsigned>(y);
        for (int x = first; x < end; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float ea = row_a - cby * (px - b.x), eb = row_b - acy * (px - c.x), ec = row_c - bay * (px - a.x);
            if (!inside(ea, b, c) || !inside(eb, c, a) || !inside(ec, a, b)) continue;
            const float wa = ea * t.inverse_area, wb = eb * t.inverse_area, wc = ec * t.inverse_area;
            // Texel color and alpha, 0-255.
            float texel[4] = {255, 255, 255, 255};
            if (texture) {
                const float u = a.u * wa + b.u * wb + c.u * wc, v = a.v * wa + b.v * wb + c.v * wc;
                if (t.filtered) {
                    const float fx = std::clamp(u * texture_width - 0.5f, static_cast<float>(t.texel_left),
                                                static_cast<float>(t.texel_right));
                    const float fy = std::clamp(v * texture_height - 0.5f, static_cast<float>(t.texel_top),
                                                static_cast<float>(t.texel_bottom));
                    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
                    const int x1 = std::min(x0 + 1, t.texel_right), y1 = std::min(y0 + 1, t.texel_bottom);
                    float wx = fx - static_cast<float>(x0), wy = fy - static_cast<float>(y0);
                    if (sharper_samples) {
                        wx = std::clamp((wx - 0.5f) * inv_sample_width_x + 0.5f, 0.0f, 1.0f);
                        wy = std::clamp((wy - 0.5f) * inv_sample_width_y + 0.5f, 0.0f, 1.0f);
                    }
                    const auto* r0 = texture->rgba.data() + texture->row_stride * static_cast<unsigned>(y0);
                    const auto* r1 = texture->rgba.data() + texture->row_stride * static_cast<unsigned>(y1);
                    const std::uint8_t* s[4] = {r0 + 4 * x0, r0 + 4 * x1, r1 + 4 * x0, r1 + 4 * x1};
                    const float w[4] = {(1 - wx) * (1 - wy), wx * (1 - wy), (1 - wx) * wy, wx * wy};
                    if (s[0][3] == 255 && s[1][3] == 255 && s[2][3] == 255 && s[3][3] == 255) {
                        // Opaque neighbours all have the same alpha, which
                        // cancels out of the colour interpolation.
                        for (int ch = 0; ch < 3; ++ch)
                            texel[ch] = w[0]*s[0][ch] + w[1]*s[1][ch] + w[2]*s[2][ch] + w[3]*s[3][ch];
                    } else {
                        // Alpha-weighted colour keeps transparent edges from darkening.
                        float alpha = 0, rgb[3] = {0, 0, 0};
                        for (int k = 0; k < 4; ++k) {
                            const float weight = w[k] * s[k][3];
                            alpha += weight;
                            for (int ch = 0; ch < 3; ++ch) rgb[ch] += weight * s[k][ch];
                        }
                        if (alpha <= 0) continue;
                        const float inverse_alpha = 1.0f / alpha;
                        for (int ch = 0; ch < 3; ++ch) texel[ch] = rgb[ch] * inverse_alpha;
                        texel[3] = t.sharpen > 1 ? std::clamp((alpha - 127.5f) * t.sharpen + 127.5f, 0.0f, 255.0f) : alpha;
                    }
                } else {
                    const auto sample = [](float uv, float extent, std::uint32_t last) {
                        return std::min(last, static_cast<std::uint32_t>(std::clamp(uv, 0.0f, 1.0f) * extent));
                    };
                    const auto tx = sample(u, texture_width, texture->width - 1);
                    const auto ty = sample(v, texture_height, texture->height - 1);
                    const auto* pixel = texture->rgba.data() + texture->row_stride * ty + 4 * tx;
                    for (int ch = 0; ch < 4; ++ch) texel[ch] = pixel[ch];
                }
            }
            const float tint_alpha = uniform_tint ? ca[3] : ca[3] * wa + cb[3] * wb + cc[3] * wc;
            const float source_alpha = texture ? tint_alpha * texel[3] / 255 : tint_alpha;
            if (source_alpha < 0.5f) continue;
            auto* target = row + 4 * static_cast<unsigned>(x);
            if (source_alpha >= 255.0f) {
                // Opaque: the blend below reduces to the source colour.
                for (unsigned k = 0; k < 3; ++k) {
                    const float tint = uniform_tint ? ca[k] : ca[k] * wa + cb[k] * wb + cc[k] * wc;
                    const float source = texture ? tint * texel[k] / 255 : tint;
                    target[k] = static_cast<std::uint8_t>(std::clamp(source + 0.5f, 0.0f, 255.0f));
                }
                target[3] = 255;
                continue;
            }
            const float behind = target[3] * (1 - source_alpha / 255);
            const float alpha = source_alpha + behind;
            const float inverse_alpha = 1.0f / alpha;
            for (unsigned k = 0; k < 3; ++k) {
                const float tint = uniform_tint ? ca[k] : ca[k] * wa + cb[k] * wb + cc[k] * wc;
                const float source = texture ? tint * texel[k] / 255 : tint;
                target[k] = static_cast<std::uint8_t>(
                    std::clamp((source * source_alpha + target[k] * behind) * inverse_alpha + 0.5f, 0.0f, 255.0f));
            }
            target[3] = static_cast<std::uint8_t>(std::clamp(alpha + 0.5f, 0.0f, 255.0f));
        }
    }
}

void Canvas::flush() {
    if (pending_.empty()) return;
    std::size_t work = 0;
    for (const auto& t : pending_)
        work += static_cast<std::size_t>(t.right - t.left) * static_cast<std::size_t>(t.bottom - t.top);
    const unsigned workers = workers_ ? workers_ : parallel::worker_count();
    const int height = static_cast<int>(image_.height);
    if (workers <= 1 || work < 40000) {
        for (const auto& t : pending_) rasterize(t, 0, height);
        pending_.clear();
        return;
    }
    // Rows are dealt out in small interleaved chunks so uneven layers
    // (a header band, a full-screen backdrop) balance across workers.
    constexpr int chunk_rows = 8;
    const int chunks = (height + chunk_rows - 1) / chunk_rows;
    const auto stride = static_cast<int>(workers);
    parallel::run_jobs(workers, [&](std::size_t job) {
        for (int chunk = static_cast<int>(job); chunk < chunks; chunk += stride) {
            const int y0 = chunk * chunk_rows;
            const int y1 = std::min(height, y0 + chunk_rows);
            for (const auto& t : pending_) rasterize(t, y0, y1);
        }
    });
    pending_.clear();
}

format::DdsImage upscale_glyph_atlas(const format::DdsImage& atlas, unsigned factor, float edge_contrast) {
    if (factor <= 1 || atlas.width == 0 || atlas.height == 0) return atlas;
    const unsigned sw = atlas.width, sh = atlas.height;
    // Premultiplied float copy.
    std::vector<float> source(std::size_t{sw} * sh * 4);
    for (unsigned y = 0; y < sh; ++y)
        for (unsigned x = 0; x < sw; ++x) {
            const auto* p = atlas.rgba.data() + atlas.row_stride * y + 4 * x;
            auto* q = source.data() + (std::size_t{y} * sw + x) * 4;
            const float a = p[3] / 255.0f;
            q[0] = p[0] / 255.0f * a;
            q[1] = p[1] / 255.0f * a;
            q[2] = p[2] / 255.0f * a;
            q[3] = a;
        }
    const auto weights = [](float t, float w[4]) {
        // Catmull-Rom for offsets -1, 0, 1, 2 around the integer below.
        const float t2 = t * t, t3 = t2 * t;
        w[0] = 0.5f * (-t3 + 2 * t2 - t);
        w[1] = 0.5f * (3 * t3 - 5 * t2 + 2);
        w[2] = 0.5f * (-3 * t3 + 4 * t2 + t);
        w[3] = 0.5f * (t3 - t2);
    };
    const unsigned dw = sw * factor, dh = sh * factor;
    format::DdsImage out{dw, dh, dw * 4, std::vector<std::uint8_t>(std::size_t{dw} * dh * 4)};
    const float inverse = 1.0f / static_cast<float>(factor);
    parallel::for_each_index(dh, [&](std::size_t row) {
        const auto oy = static_cast<unsigned>(row);
        const float fy = (static_cast<float>(oy) + 0.5f) * inverse - 0.5f;
        const int iy = static_cast<int>(std::floor(fy));
        float wy[4];
        weights(fy - static_cast<float>(iy), wy);
        for (unsigned ox = 0; ox < dw; ++ox) {
            const float fx = (static_cast<float>(ox) + 0.5f) * inverse - 0.5f;
            const int ix = static_cast<int>(std::floor(fx));
            float wx[4];
            weights(fx - static_cast<float>(ix), wx);
            float sum[4] = {0, 0, 0, 0};
            for (int j = 0; j < 4; ++j) {
                const auto yy = static_cast<unsigned>(std::clamp(iy - 1 + j, 0, static_cast<int>(sh) - 1));
                for (int i = 0; i < 4; ++i) {
                    const auto xx = static_cast<unsigned>(std::clamp(ix - 1 + i, 0, static_cast<int>(sw) - 1));
                    const float w = wx[i] * wy[j];
                    const auto* q = source.data() + (std::size_t{yy} * sw + xx) * 4;
                    for (int k = 0; k < 4; ++k) sum[k] += w * q[k];
                }
            }
            const float a = std::clamp(sum[3], 0.0f, 1.0f);
            const float steep = std::clamp((a - 0.5f) * edge_contrast + 0.5f, 0.0f, 1.0f);
            auto* p = out.rgba.data() + out.row_stride * oy + 4 * ox;
            for (int k = 0; k < 3; ++k) {
                const float colour = a > 1e-4f ? std::clamp(sum[k], 0.0f, a) / a : 0.0f;
                p[k] = static_cast<std::uint8_t>(colour * 255.0f + 0.5f);
            }
            p[3] = static_cast<std::uint8_t>(steep * 255.0f + 0.5f);
        }
    });
    return out;
}

}  // namespace openusm::render
