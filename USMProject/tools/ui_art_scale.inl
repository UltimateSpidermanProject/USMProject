// Reconstruct interface art at draw time from the local texture. Interpolate
// coverage and premultiplied color so an invisible texel cannot tint an edge.
namespace ui_art_scale {
struct Tap {
    std::array<unsigned,4> index{};
    std::array<float,4> weight{};
};

std::vector<Tap> taps(unsigned size, unsigned factor) {
    std::vector<Tap> result(size*factor);
    for (unsigned i = 0; i < result.size(); ++i) {
        const float at = (static_cast<float>(i)+0.5f)/factor-0.5f;
        const int base = static_cast<int>(std::floor(at));
        const float t = at-base, t2 = t*t, t3 = t2*t;
        auto& tap = result[i];
        tap.weight = {-0.5f*t+t2-0.5f*t3,1-2.5f*t2+1.5f*t3,
                      0.5f*t+2*t2-1.5f*t3,-0.5f*t2+0.5f*t3};
        for (int j = 0; j < 4; ++j)
            tap.index[j] = static_cast<unsigned>(std::clamp(base+j-1,0,static_cast<int>(size)-1));
    }
    return result;
}

std::optional<HudImage> enlarge(const HudImage& source, std::size_t budget, unsigned requested_factor = 0) {
    const auto edge = std::max(source.width,source.height);
    if (std::min(source.width,source.height) < 16 || edge > 1024 ||
        source.row_stride != 4u*source.width || source.rgba.size() != source.row_stride*source.height)
        return std::nullopt;
    const std::size_t per_image = (requested_factor ? 32u : 16u)*1024u*1024u;
    const auto fits = [&](unsigned factor) {
        return 4ull*source.width*source.height*factor*factor <= std::min(budget,per_image);
    };
    unsigned factor = requested_factor ? requested_factor : edge <= 128 ? 6u : edge <= 512 ? 4u : 2u;
    while (factor > 1 && !fits(factor)) factor = requested_factor ? factor-1 : factor/2;
    if (factor <= 1) return std::nullopt;
    const unsigned width = source.width*factor, height = source.height*factor;
    const std::size_t stride = 4ull*width, bytes = stride*height;
    const auto horizontal = taps(source.width,factor), vertical = taps(source.height,factor);
    using Color = std::array<float,4>;
    std::vector<Color> rows(std::size_t{source.height}*width);
    for (unsigned y = 0; y < source.height; ++y) {
        const auto* row = source.rgba.data()+y*source.row_stride;
        for (unsigned x = 0; x < width; ++x) {
            auto& pixel = rows[std::size_t{y}*width+x];
            const auto& tap = horizontal[x];
            for (std::size_t j = 0; j < tap.index.size(); ++j) {
                const auto* src = row+4u*tap.index[j];
                const float weighted_alpha = tap.weight[j]*src[3];
                for (unsigned c = 0; c < 3; ++c) pixel[c] += weighted_alpha*src[c];
                pixel[3] += weighted_alpha;
            }
        }
    }

    HudImage out{width,height,stride,std::vector<std::uint8_t>(bytes)};
    const auto channel = [](float value) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(value,0.0f,255.0f)));
    };
    for (unsigned y = 0; y < height; ++y) {
        const auto& tap = vertical[y];
        for (unsigned x = 0; x < width; ++x) {
            Color pixel{};
            for (std::size_t j = 0; j < tap.index.size(); ++j) {
                const auto& src = rows[std::size_t{tap.index[j]}*width+x];
                for (unsigned c = 0; c < 4; ++c) pixel[c] += tap.weight[j]*src[c];
            }
            auto* dest = out.rgba.data()+y*stride+4u*x;
            // Keep subpixel coverage, with a slightly tighter alpha edge.
            const float alpha = pixel[3];
            dest[3] = channel(127.5f + (alpha-127.5f)*1.08f);
            if (!dest[3]) continue;
            const auto* center = source.rgba.data()+(y/factor)*source.row_stride+4u*(x/factor);
            for (unsigned c = 0; c < 3; ++c) {
                const float filtered = pixel[c]/alpha;
                // Add back a little local contrast on opaque art only.
                const float detail = alpha >= 254 && center[3] == 255 ?
                    0.14f*(center[c]-filtered) : 0.0f;
                dest[c] = channel(filtered+detail);
            }
        }
    }
    return out;
}
}  // namespace ui_art_scale
