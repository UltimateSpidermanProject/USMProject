// A small C door to the animation decoder of USMProject, for the viewer of USM Mod Tool.
#include <cstring>
#include <memory>

#include "format/pcanim.h"
#include "format/pcanim_preview.h"

using namespace openusm::format;

#define USMA extern "C" __declspec(dllexport)

struct UsmaClip {
    char name[28];
    std::uint32_t hash, skeleton, version, frames;
    float duration;
    std::uint32_t looping;
};

// Clips of one bank; returns how many there are, or a negative error.
USMA int usma_clips(const std::uint8_t* bank, int size, UsmaClip* out, int room) {
    const auto parsed = parse_pcanim(bank, static_cast<std::size_t>(size));
    if (!parsed) return -static_cast<int>(parsed.error());
    int n = 0;
    for (const auto& clip : parsed->clips) {
        if (n < room) {
            UsmaClip c{};
            const auto text = clip.name.text();
            std::memcpy(c.name, text.data(), text.size() < 27 ? text.size() : 27);
            c.hash = clip.name.hash;
            c.skeleton = parsed->skeletons[clip.skeleton_index].hash;
            c.version = clip.version;
            c.frames = clip.has_no_pose_samples() ? 0 : clip.frame_count;
            c.duration = clip.duration;
            c.looping = clip.header_words[13] & 1u;
            out[n] = c;
        }
        ++n;
    }
    return n;
}

// The skeleton whose animations a gang member or a passer-by borrows ("" when it has its own).
USMA const char* usma_shared(std::uint32_t model) {
    const auto* name = pcanim_shared_npc_rig(model);
    return name ? name : "";
}

struct UsmaPose {
    int frames, bones;
    float duration;
    std::vector<float> matrices, root;
};

USMA UsmaPose* usma_open(const std::uint8_t* bank, int bank_size, int clip, const std::uint8_t* skeleton, int skeleton_size,
                         const std::uint8_t* source, int source_size, const std::uint8_t* mesh, int mesh_size, int mesh_index, int* error) {
    try {
        *error = 0;
        const PcmeshBytes bytes{mesh, static_cast<std::size_t>(mesh_size)};
        const auto file = parse_pcmesh(mesh, static_cast<std::size_t>(mesh_size));
        if (!file) { *error = static_cast<int>(file.error()); return nullptr; }
        if (mesh_index < 0 || static_cast<std::size_t>(mesh_index) >= file->meshes.size()) { *error = -1; return nullptr; }
        const auto& chosen = file->meshes[static_cast<std::size_t>(mesh_index)];
        const auto geometry = decode_pcmesh_mesh(mesh, bytes.size, *file, static_cast<std::size_t>(mesh_index));
        if (!geometry) { *error = static_cast<int>(geometry.error()); return nullptr; }
        const auto made = build_pcanim_preview({bank, static_cast<std::size_t>(bank_size)}, static_cast<std::size_t>(clip),
            {skeleton, static_cast<std::size_t>(skeleton_size)}, bytes, chosen, *geometry,
            source ? PcmeshBytes{source, static_cast<std::size_t>(source_size)} : PcmeshBytes{}, false, true);
        if (!made) { *error = static_cast<int>(made.error()); return nullptr; }
        auto pose = std::make_unique<UsmaPose>();
        const auto bones = chosen.bone_count();
        pose->frames = static_cast<int>(made->frames);
        pose->bones = static_cast<int>(bones);
        pose->duration = made->duration;
        pose->matrices.resize(made->frames*bones*16);
        for (std::size_t f = 0; f < made->frames; ++f)
            for (std::size_t b = 0; b < bones; ++b) {
                const auto slot = b < made->skin_order.size() ? made->skin_order[b] : b;
                std::array<float,16> m{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
                if (slot < made->skin_slots) m = made->skin_deformation[f*made->skin_slots+slot];
                std::memcpy(pose->matrices.data()+(f*bones+b)*16, m.data(), 64);
            }
        for (const auto& m : made->fakeroot) pose->root.insert(pose->root.end(), m.begin(), m.end());
        return pose.release();
    } catch (...) { *error = -2; return nullptr; }
}
USMA void usma_info(const UsmaPose* p, int* frames, int* bones, float* duration, int* roots) {
    *frames = p->frames; *bones = p->bones; *duration = p->duration; *roots = static_cast<int>(p->root.size()/16);
}
USMA void usma_read(const UsmaPose* p, float* matrices, float* root) {
    std::memcpy(matrices, p->matrices.data(), p->matrices.size()*4);
    if (!p->root.empty()) std::memcpy(root, p->root.data(), p->root.size()*4);
}
USMA void usma_close(UsmaPose* p) { delete p; }
