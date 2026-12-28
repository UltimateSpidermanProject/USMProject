// Read-only playback coverage of exact and shared PC animation rigs.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/byte_reader.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"

namespace {
using namespace openusm;
using namespace openusm::format;

struct Resource {
    std::string pack;
    std::size_t row = 0;
    std::vector<std::uint8_t> bytes;

    PcmeshBytes view() const { return {bytes.data(), bytes.size()}; }
};

struct Rig {
    std::vector<Resource> meshes;
    std::vector<Resource> skeletons;
    std::size_t clip_count = 0;
    std::string name;
};

struct Bank {
    Resource resource;
    PcanimBank metadata;
};

struct Corpus {
    std::vector<Bank> banks;
    std::map<std::uint32_t, Rig> rigs;
    std::size_t packs = 0, errors = 0, clips = 0, mesh_rows = 0, skeleton_rows = 0;

    void load(const std::vector<std::string>& paths) {
        for (const auto& path : paths) {
            if (fs::extension_of(path) != ".PCPACK") continue;
            ++packs;
            const auto pack = std::filesystem::path(path).filename().string();
            const auto bytes = fs::read_file(path);
            if (!bytes) {
                ++errors;
                std::fprintf(stderr, "%s: %s\n", path.c_str(), to_string(bytes.error()));
                continue;
            }
            const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
            if (!directory) {
                ++errors;
                std::fprintf(stderr, "%s: %s\n", path.c_str(), to_string(directory.error()));
                continue;
            }
            for (const auto& row : directory->tl_entries) {
                if (row.tl_type != 8) continue;
                const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
                if (!view) {
                    ++errors;
                    continue;
                }
                auto bank = parse_pcanim(view->data, view->size);
                if (!bank) {
                    ++errors;
                    std::fprintf(stderr, "%s TL8 %zu: %s\n", pack.c_str(), row.vector_index, to_string(bank.error()));
                    continue;
                }
                for (const auto& clip : bank->clips) {
                    const auto& source = bank->skeletons[clip.skeleton_index];
                    auto& rig = rigs[source.hash];
                    ++rig.clip_count;
                    rig.name = source.text();
                    ++clips;
                }
                banks.push_back({{pack, row.vector_index, {view->data, view->data+view->size}}, std::move(*bank)});
            }
        }
        for (const auto& path : paths) {
            if (fs::extension_of(path) != ".PCPACK") continue;
            const auto bytes = fs::read_file(path);
            if (!bytes) continue;
            const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
            if (!directory) continue;
            const auto pack = std::filesystem::path(path).filename().string();
            for (const auto& row : directory->tl_entries) {
                if (!row.payload_size || (row.tl_type != 2 && row.tl_type != 11)) continue;
                if (pcanim_shared_npc_rig(row.name_hash)) rigs.try_emplace(row.name_hash);
                const auto found = rigs.find(row.name_hash);
                if (found == rigs.end()) continue;
                const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
                if (!view || view->empty()) {
                    ++errors;
                    continue;
                }
                auto& list = row.tl_type == 2 ? found->second.meshes : found->second.skeletons;
                if (row.tl_type == 2) ++mesh_rows;
                else ++skeleton_rows;
                const auto duplicate = std::any_of(list.begin(), list.end(), [&](const auto& prior) {
                    return prior.bytes.size() == view->size &&
                           std::equal(prior.bytes.begin(), prior.bytes.end(), view->data);
                });
                if (!duplicate) list.push_back({pack, row.vector_index, {view->data, view->data+view->size}});
            }
        }
    }
};

float max_stretch(const PcanimPreview& preview, const DecodedPcMesh& mesh) {
    const auto length = [](const auto& a, const auto& b) {
        return std::hypot(a[0]-b[0], a[1]-b[1], a[2]-b[2]);
    };
    if (!mesh.bounds) return 0;
    const auto span = length(mesh.bounds->max, mesh.bounds->min);
    const auto vertices = mesh.vertices.size();
    float ratio = 0;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        for (std::size_t j = 0; j < 3; ++j) {
            const auto a = mesh.indices[i+j], b = mesh.indices[i+(j+1)%3];
            const auto rest = length(mesh.vertices[a].position, mesh.vertices[b].position);
            if (rest <= span*0.005f) continue;
            for (const auto frame : {std::size_t{0}, preview.frames/2, preview.frames-1}) {
                ratio = std::max(ratio, length(preview.positions[frame*vertices+a],
                                               preview.positions[frame*vertices+b])/rest);
            }
        }
    }
    return ratio;
}

struct Counts {
    std::size_t models = 0, decoded_models = 0, attempted = 0, played = 0, suspected = 0, partial = 0;
    std::size_t pedestrian = 0, pedestrian_played = 0, no_skeleton = 0;
    std::size_t clips_with_preview = 0, clips_without_mesh = 0;
    std::map<Error, std::size_t> failures;
};

void inspect_rig(const Corpus& corpus, std::uint32_t identity, const Rig& rig, Counts& counts, bool details) {
    std::size_t played = 0, attempted = 0, meshes = 0;
    std::vector<bool> available(rig.clip_count, false);
    for (const auto& mesh : rig.meshes) {
        const auto parsed = parse_pcmesh(mesh.bytes.data(), mesh.bytes.size());
        if (!parsed) {
            std::printf("MESH\t%s\t%zu\t%s\n", mesh.pack.c_str(), mesh.row, to_string(parsed.error()));
            continue;
        }
        for (std::size_t index = 0; index < parsed->meshes.size(); ++index) {
            const auto& part = parsed->meshes[index];
            if (!part.bone_count()) continue;
            ++counts.models;
            ++meshes;
            const auto geometry = decode_pcmesh_mesh(mesh.bytes.data(), mesh.bytes.size(), *parsed, index);
            if (!geometry || geometry->vertices.empty() || geometry->indices.empty()) {
                std::printf("MESH\t%s\t%zu\t%zu\t%s\n", mesh.pack.c_str(), mesh.row, index,
                            geometry ? "no geometry" : to_string(geometry.error()));
                continue;
            }
            ++counts.decoded_models;
            std::size_t match_index = 0;
            for (const auto& bank : corpus.banks) {
                for (std::size_t i = 0; i < bank.metadata.clips.size(); ++i) {
                    const auto& clip = bank.metadata.clips[i];
                    if (bank.metadata.skeletons[clip.skeleton_index].hash != identity) continue;
                    const auto slot = match_index++;
                    Result<PcanimPreview> preview(Error::BadVersion);
                    const Resource* selected = nullptr;
                    bool matching_version = false;
                    for (const auto& skeleton : rig.skeletons) {
                        const ByteReader reader(skeleton.bytes.data(), skeleton.bytes.size());
                        const auto version = reader.u32_at(4), hash = reader.u32_at(8);
                        if (!version || !hash || *version != clip.version || *hash != identity) continue;
                        matching_version = true;
                        preview = build_pcanim_preview(bank.resource.view(), i, skeleton.view(), mesh.view(), part, *geometry);
                        if (preview) {
                            selected = &skeleton;
                            break;
                        }
                    }
                    if (!matching_version) {
                        ++counts.no_skeleton;
                        continue;
                    }
                    ++attempted;
                    ++counts.attempted;
                    if (clip.form == PcanimClipForm::kPedestrian) {
                        ++counts.pedestrian;
                        if (preview) ++counts.pedestrian_played;
                    }
                    float stretch = 0;
                    if (preview) {
                        available[slot] = true;
                        ++played;
                        ++counts.played;
                        if (preview->partial_pose) ++counts.partial;
                        stretch = max_stretch(*preview, *geometry);
                        if (stretch > 4) ++counts.suspected;
                    } else {
                        ++counts.failures[preview.error()];
                    }
                    if (details) {
                        std::printf("CLIP\t%08x\t%s\t%zu\t%zu\t%s\t%zu\t%zu\t%.*s\t%s\t%.5f\t%s\t%zu\n",
                            identity, mesh.pack.c_str(), mesh.row, index, bank.resource.pack.c_str(),
                            bank.resource.row, i, static_cast<int>(clip.name.text().size()), clip.name.text().data(),
                            preview ? "OK" : to_string(preview.error()), static_cast<double>(stretch),
                            selected ? selected->pack.c_str() : "-", selected ? selected->row : 0);
                    }
                }
            }
        }
    }
    const auto playable = std::count(available.begin(), available.end(), true);
    counts.clips_with_preview += static_cast<std::size_t>(playable);
    if (!meshes) counts.clips_without_mesh += rig.clip_count;
    std::printf("RIG\t%08x\t%s\tclips=%zu\tmeshes=%zu\tskeletons=%zu\tattempted=%zu\tplayed=%zu\tplayable_clips=%td\n",
                identity, rig.name.c_str(), rig.clip_count, meshes, rig.skeletons.size(), attempted, played, playable);
}

bool inspect_shared(const Corpus& corpus, bool all_clips) {
    std::size_t target_rigs = 0, mesh_count = 0, previews = 0;
    std::size_t pedestrian_pairs = 0, pedestrian_played = 0;
    std::size_t character_pairs = 0, character_played = 0, empty_pairs = 0;
    for (const auto& [identity, rig] : corpus.rigs) {
        const auto* name = pcanim_shared_npc_rig(identity);
        if (!name || rig.meshes.empty()) continue;
        const bool pedestrian = std::string_view(name) == "ped_shared";
        if (!pedestrian) ++target_rigs;
        const auto hash = retail_hash(name);
        const auto source = corpus.rigs.find(hash);
        if (source == corpus.rigs.end()) continue;
        std::vector<std::pair<const Resource*, const Resource*>> skeletons;
        for (const auto& target : rig.skeletons)
            for (const auto& donor : source->second.skeletons)
                if (pedestrian || pcanim_character_layout_matches(donor.view(), target.view()))
                    skeletons.emplace_back(&target, &donor);
        std::vector<std::pair<const Bank*, std::size_t>> sample;
        std::size_t empty_clips = 0;
        for (const auto& bank : corpus.banks) {
            for (std::size_t i = 0; i < bank.metadata.clips.size(); ++i) {
                const auto& clip = bank.metadata.clips[i];
                const auto form = pedestrian ? PcanimClipForm::kPedestrian : PcanimClipForm::kCharacter;
                if (clip.form == form && bank.metadata.skeletons[clip.skeleton_index].hash == hash) {
                    if (clip.has_no_pose_samples()) {
                        ++empty_clips;
                        continue;
                    }
                    sample.emplace_back(&bank, i);
                    if (!pedestrian && !all_clips) break;
                }
            }
        }
        std::vector<bool> available(sample.size());
        std::size_t rig_pairs = 0, rig_played = 0;
        for (const auto& mesh : rig.meshes) {
            const auto parsed = parse_pcmesh(mesh.bytes.data(), mesh.bytes.size());
            if (!parsed) continue;
            for (std::size_t i = 0; i < parsed->meshes.size(); ++i) {
                const auto& part = parsed->meshes[i];
                if (!part.bone_count()) continue;
                const auto geometry = decode_pcmesh_mesh(mesh.bytes.data(), mesh.bytes.size(), *parsed, i);
                if (!pedestrian) ++mesh_count;
                if (!geometry || geometry->vertices.empty() || geometry->indices.empty()) continue;
                empty_pairs += empty_clips;
                bool mesh_played = false;
                for (std::size_t j = 0; j < sample.size(); ++j) {
                    const auto& [bank, clip] = sample[j];
                    ++rig_pairs;
                    bool played = false;
                    auto error = Error::BadVersion;
                    for (const auto& [target, donor] : skeletons) {
                        const auto preview = build_pcanim_preview(bank->resource.view(), clip, target->view(),
                            mesh.view(), part, *geometry, donor->view());
                        if (!preview) {
                            error = preview.error();
                            continue;
                        }
                        if (!all_clips && !pedestrian) {
                            std::printf("SHARED\t%08x\t%s\t%zu\t%zu\t%s\t%s\t%zu\t%zu\t%s\n",
                                identity, mesh.pack.c_str(), mesh.row, i, name, bank->resource.pack.c_str(),
                                bank->resource.row, clip, preview->clip_name.c_str());
                        }
                        played = true;
                        break;
                    }
                    if (played) {
                        available[j] = true;
                        mesh_played = true;
                        ++rig_played;
                        if (!all_clips && !pedestrian) break;
                    } else if (all_clips || pedestrian) {
                        std::printf("%s\t%08x\t%s\t%zu\t%zu\t%s\t%zu\t%zu\t%s\n",
                            pedestrian ? "PED_SHARED_FAIL" : "SHARED_CLIP_FAIL",
                            identity, mesh.pack.c_str(), mesh.row, i, bank->resource.pack.c_str(),
                            bank->resource.row, clip, to_string(error));
                    }
                }
                if (!pedestrian && mesh_played) ++previews;
                if (!pedestrian && !mesh_played)
                    std::printf("SHARED_FAIL\t%08x\t%s\t%zu\t%zu\t%s\n",
                                identity, mesh.pack.c_str(), mesh.row, i, name);
            }
        }
        if (all_clips || pedestrian) {
            const auto clips = static_cast<std::size_t>(std::count(available.begin(), available.end(), true));
            std::printf("%s\t%08x\t%s\tclips=%zu\tplayable_clips=%zu\tpairs=%zu\tplayed=%zu\n",
                        pedestrian ? "PED_SHARED_RIG" : "SHARED_RIG", identity, name,
                        sample.size(), clips, rig_pairs, rig_played);
            std::fflush(stdout);
        }
        if (pedestrian) {
            pedestrian_pairs += rig_pairs;
            pedestrian_played += rig_played;
        } else {
            character_pairs += rig_pairs;
            character_played += rig_played;
        }
    }
    std::printf("SHARED_PREVIEW target_rigs=%zu meshes=%zu meshes_with_sample=%zu\n", target_rigs, mesh_count, previews);
    std::printf("PED_SHARED pairs=%zu played=%zu\n", pedestrian_pairs, pedestrian_played);
    if (all_clips) std::printf("CHARACTER_SHARED pairs=%zu played=%zu empty_pairs=%zu\n",
                                character_pairs, character_played, empty_pairs);
    return previews > 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string option = argc == 3 ? argv[2] : "";
    if (argc < 2 || argc > 3 ||
        (argc == 3 && option != "--details" && option != "--shared" && option != "--shared-all")) {
        std::fprintf(stderr, "usage: pcanim_preview_verify PC_PACK_ROOT [--details | --shared | --shared-all]\n");
        return 2;
    }
    auto paths = openusm::fs::list_files_recursive(argv[1]);
    if (!paths) {
        std::fprintf(stderr, "Cannot enumerate packs: %s\n", openusm::to_string(paths.error()));
        return 1;
    }
    std::sort(paths->begin(), paths->end());
    Corpus corpus;
    corpus.load(*paths);
    const auto rig_ids = std::count_if(corpus.rigs.begin(), corpus.rigs.end(), [](const auto& entry) {
        return entry.second.clip_count != 0;
    });
    std::printf("CORPUS packs=%zu banks=%zu clips=%zu rig_ids=%td tl2_rows=%zu tl11_rows=%zu errors=%zu\n",
                corpus.packs, corpus.banks.size(), corpus.clips, rig_ids, corpus.mesh_rows,
                corpus.skeleton_rows, corpus.errors);
    std::fflush(stdout);
    if (corpus.banks.empty() || !corpus.mesh_rows || !corpus.skeleton_rows) return 3;
    if (option == "--shared" || option == "--shared-all") {
        if (!inspect_shared(corpus, option == "--shared-all")) return 3;
        return corpus.errors == 0 ? 0 : 1;
    }
    Counts counts;
    for (const auto& [identity, rig] : corpus.rigs) {
        if (!rig.clip_count) continue;
        inspect_rig(corpus, identity, rig, counts, option == "--details");
        std::fflush(stdout);
    }
    std::printf("PREVIEW skinned_meshes=%zu decoded_meshes=%zu attempted=%zu played=%zu partial=%zu "
                "missing_skeleton_pairs=%zu pedestrian_pairs=%zu pedestrian_played=%zu stretch_over_4=%zu "
                "clips_with_preview=%zu clips_without_mesh=%zu\n",
                counts.models, counts.decoded_models, counts.attempted, counts.played, counts.partial, counts.no_skeleton,
                counts.pedestrian, counts.pedestrian_played, counts.suspected,
                counts.clips_with_preview, counts.clips_without_mesh);
    for (const auto& [error, count] : counts.failures) std::printf("FAILURES %s %zu\n", to_string(error), count);
    if (!counts.attempted || !counts.played) return 3;
    return corpus.errors == 0 ? 0 : 1;
}
