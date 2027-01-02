// Local cache for unmodified, static wall textures. District loading prepares
// these pixels; the render thread only chooses between immutable images.
namespace facade_cache {
using openusm::format::DdsImage;
namespace fs = std::filesystem;
constexpr std::uint32_t kMaxSourceEdge = 256;
constexpr std::uint64_t kSlots = 256;
constexpr std::uint64_t kVersion = 1;

fs::path folder() {
    std::array<wchar_t,32768> base{};
    const auto count = GetEnvironmentVariableW(L"LOCALAPPDATA",base.data(),static_cast<DWORD>(base.size()));
    if (!count || count >= base.size()) return {};
    const auto path = openusm::mods::profile_directory(base.data())/"cache"/"facades-v1";
    std::error_code error;
    fs::create_directories(path,error);
    return error ? fs::path{} : path;
}

bool eligible(const DdsImage& image) {
    if (std::min(image.width,image.height) < 16 || std::max(image.width,image.height) > kMaxSourceEdge ||
        image.row_stride != 4u*image.width || image.rgba.size() != image.row_stride*image.height) return false;
    for (std::size_t i = 3; i < image.rgba.size(); i += 4)
        if (image.rgba[i] != 255) return false;
    return true;
}

std::uint64_t fingerprint(const DdsImage& image) {
    auto value = 14695981039346656037ull ^ (std::uint64_t{image.width} << 32 | image.height);
    for (const auto byte : image.rgba) value = (value ^ byte)*1099511628211ull;
    return value;
}

DdsImage upscale(const DdsImage& source) {
    DdsImage result{source.width*2,source.height*2,source.row_stride*2,{}};
    result.rgba.resize(result.row_stride*result.height);
    const auto pixel = [&](unsigned x, unsigned y) { return source.rgba.data()+y*source.row_stride+4*x; };
    for (unsigned y = 0; y < result.height; ++y) {
        const auto y0 = y/2;
        const auto y1 = y%2 ? std::min(y0+1,source.height-1) : (y0 ? y0-1 : 0);
        for (unsigned x = 0; x < result.width; ++x) {
            const auto x0 = x/2;
            const auto x1 = x%2 ? std::min(x0+1,source.width-1) : (x0 ? x0-1 : 0);
            const auto* center = pixel(x0,y0);
            const auto* horizontal = pixel(x1,y0);
            const auto* vertical = pixel(x0,y1);
            const auto* diagonal = pixel(x1,y1);
            auto* target = result.rgba.data()+y*result.row_stride+4*x;
            for (std::size_t c = 0; c < 3; ++c) {
                // A narrow reconstruction filter keeps line art and mortar
                // seams sharper while still weighting the adjacent texels.
                target[c] = static_cast<std::uint8_t>((49*center[c]+7*horizontal[c]+7*vertical[c]+diagonal[c]+32)/64);
            }
            target[3] = 255;
        }
    }
    return result;
}

DdsImage load_or_generate(const fs::path& cache, const DdsImage& source, bool& hit) {
    const auto id = fingerprint(source);
    // Files are overwritten by their fixed slot. At most 256 MiB of completed
    // entries fit, including across different installs and texture revisions.
    const auto path = cache/(std::to_string(id%kSlots)+".rgba");
    DdsImage result{source.width*2,source.height*2,source.row_stride*2,{}};
    {
        std::ifstream input(path,std::ios::binary);
        std::array<std::uint64_t,3> header{};
        if (input.read(reinterpret_cast<char*>(header.data()),sizeof(header)) &&
            header[0] == kVersion && header[1] == id) {
            result.rgba.resize(result.row_stride*result.height);
            if (input.read(reinterpret_cast<char*>(result.rgba.data()),result.rgba.size()) &&
                input.peek() == std::char_traits<char>::eof() && fingerprint(result) == header[2]) {
                hit = true;
                return result;
            }
        }
    }
    result = upscale(source);
    auto pending = path;
    pending += L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetCurrentThreadId())+L".tmp";
    const std::array<std::uint64_t,3> header{kVersion,id,fingerprint(result)};
    std::ofstream output(pending,std::ios::binary|std::ios::trunc);
    if (output) {
        output.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
        output.write(reinterpret_cast<const char*>(result.rgba.data()),result.rgba.size());
        output.close();
        if (output && MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) return result;
    }
    std::error_code ignored;
    fs::remove(pending,ignored);
    return result;
}

void prepare(Scene& scene, const fs::path& cache, const std::string& district) {
    const auto policy = scene_texture_policy(scene);
    std::size_t hits = 0, built = 0, bytes = 0;
    for (std::size_t i = 0; i < scene.textures.size(); ++i) {
        auto& texture = scene.textures[i];
        if (!policy.facades[i] || texture.source.pack.empty() || !texture.image || !eligible(*texture.image)) continue;
        bool hit = false;
        auto image = std::make_shared<const DdsImage>(load_or_generate(cache,*texture.image,hit));
        hit ? ++hits : ++built;
        bytes += image->rgba.size();
        texture.facade_image = std::move(image);
    }
    if (hits || built) std::printf("FACADE_HD district=%s cached=%zu generated=%zu bytes=%zu\n",
                                  district.c_str(),hits,built,bytes);
}
}  // namespace facade_cache
