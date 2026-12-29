// Model inspection and topology-preserving OBJ edits through the native readers.
// OBJ is geometry interchange only: it does not serialize skeletal weights,
// bind matrices, LOD links, morphs or the game's material/shader contracts.
#include <cstdio>
#include <iomanip>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

#include "core/byte_reader.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/amalgapak.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "pack_model_edit.h"
#include "pack_model_glb.h"

namespace {
[[noreturn]] void fail(const std::string& text) { throw std::runtime_error(text); }

std::string quoted(std::string_view text) {
    std::string out = "\"";
    const char* hex = "0123456789abcdef";
    for (const auto c : text) {
        const auto b = static_cast<unsigned char>(c);
        if (c == '\\' || c == '"') { out += '\\'; out += c; }
        else if (b < 32) { out += "\\u00"; out += hex[b >> 4]; out += hex[b & 15]; }
        else out += c;
    }
    return out + '"';
}

std::size_t ordinal(const char* text) {
    const std::string s = text;
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) fail("ordinal must be unsigned decimal");
    const auto n = std::stoull(s);
    if (n > std::numeric_limits<std::size_t>::max()) fail("ordinal exceeds size_t");
    return static_cast<std::size_t>(n);
}

std::string token(std::string_view name) {
    std::string result;
    for (const char c : name) {
        result += (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '_' ? c : '_';
    }
    return result.empty() ? "unnamed" : result;
}

int run(int argc, char** argv) {
    if (argc < 3) fail("usage: pack_model list PACK [--row N] | export-obj PACK --row N --mesh N [--flip-winding] | export-glb PACK --row N --mesh N --skeleton-pack PACK --skeleton-row N --out GLB [--flip-winding] | import-obj PACK --row N --mesh N --obj OBJ --out PACK [--flip-winding] | replace-pcmesh PACK --row N --pcmesh PCMESH --out PACK");
    const std::string command = argv[1];
    if (command == "list-parents") {
        if (argc != 3) fail("usage: pack_model list-parents AMALGA_PC.PAK");
        const auto data = openusm::asset_tool::read(argv[2]);
        const auto index = openusm::format::parse_amalgapak(data.data(), data.size());
        if (!index) fail(openusm::to_string(index.error()));
        std::cout << '{';
        bool first = true;
        for (const auto& location : index->locations) {
            if (!first) std::cout << ',';
            first = false;
            std::cout << quoted(location.name()) << ":[";
            for (std::size_t i = 0; i < location.prerequisite_count(); ++i) {
                if (i) std::cout << ',';
                const auto parent = index->prerequisite_indices[location.prerequisite_offset() + i];
                std::cout << quoted(index->locations[parent].name());
            }
            std::cout << ']';
        }
        std::cout << "}\n";
        return 0;
    }
    if (command == "extract-animation") {
        if (argc != 7 || std::string(argv[3]) != "--row" || std::string(argv[5]) != "--out")
            fail("usage: pack_model extract-animation PACK --row N --out PCANIM");
        namespace io = openusm::asset_tool;
        using namespace openusm::format;
        const auto row_number = ordinal(argv[4]);
        const auto pack = io::read(argv[2]);
        const auto directory = parse_pcpack_directory(pack.data(), pack.size());
        if (!directory) fail(openusm::to_string(directory.error()));
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 8 || row.vector_index != row_number || !row.payload_size) continue;
            const auto payload = pcpack_payload_view(pack.data(), pack.size(), row);
            if (!payload) fail(openusm::to_string(payload.error()));
            const auto bank = parse_pcanim(payload->data, payload->size);
            if (!bank) fail(openusm::to_string(bank.error()));
            io::write_new(io::safe_output(std::filesystem::u8path(argv[6])), payload->data, payload->size);
            std::cout << "{\"clips\":[";
            for (std::size_t i = 0; i < bank->clips.size(); ++i) {
                if (i) std::cout << ',';
                const auto& clip = bank->clips[i];
                std::cout << "{\"index\":" << i << ",\"name\":" << quoted(clip.name.text())
                    << ",\"frames\":" << clip.frame_count << '}';
            }
            std::cout << "]}\n";
            return 0;
        }
        fail("animation bank not found");
    }
    const bool importing = command == "import-obj";
    const bool glb = command == "export-glb";
    const bool geometry_only = command == "export-glb-static";
    const bool bind_only = command == "export-glb-bind";
    const bool replacing = command == "replace-pcmesh";
    if (command != "list" && command != "export-obj" && !importing && !glb && !geometry_only && !bind_only && !replacing) fail("unknown model command");
    std::optional<std::size_t> row_index, mesh_index, skeleton_row;
    std::filesystem::path obj_path, out_path, skeleton_path;
    bool flip = false;
    for (int i = 3; i < argc; ++i) {
        const std::string key = argv[i];
        if (key == "--flip-winding" && !flip) { flip = true; continue; }
        if (i + 1 == argc) fail("missing option value");
        if (key == "--row" && !row_index) row_index = ordinal(argv[++i]);
        else if (key == "--mesh" && !mesh_index) mesh_index = ordinal(argv[++i]);
        else if (importing && key == "--obj" && obj_path.empty()) obj_path = std::filesystem::u8path(argv[++i]);
        else if (replacing && key == "--pcmesh" && obj_path.empty()) obj_path = std::filesystem::u8path(argv[++i]);
        else if ((importing || glb || geometry_only || bind_only || replacing) && key == "--out" && out_path.empty()) out_path = std::filesystem::u8path(argv[++i]);
        else if (glb && key == "--skeleton-pack" && skeleton_path.empty()) skeleton_path = std::filesystem::u8path(argv[++i]);
        else if (glb && key == "--skeleton-row" && !skeleton_row) skeleton_row = ordinal(argv[++i]);
        else fail("unknown or repeated option: " + key);
    }
    if (command != "list" && !row_index) fail("command requires an explicit --row");
    if (command != "list" && !replacing && !mesh_index) fail("command requires an explicit --mesh");
    if (replacing && (mesh_index || flip || obj_path.empty() || out_path.empty())) {
        fail("replace-pcmesh requires --row, --pcmesh and --out");
    }
    if (importing && (obj_path.empty() || out_path.empty())) fail("import requires --obj and --out");
    if (glb && (out_path.empty() || skeleton_path.empty() || !skeleton_row)) fail("GLB export requires --skeleton-pack, --skeleton-row and --out");
    if ((geometry_only || bind_only) && out_path.empty()) fail("GLB export requires --out");
    if (command == "list" && (mesh_index || flip)) fail("list accepts only --row");
    const auto bytes = openusm::fs::read_file(argv[2]);
    if (!bytes) fail(openusm::to_string(bytes.error()));
    const auto directory = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) fail(openusm::to_string(directory.error()));
    std::size_t rows = 0, meshes = 0;
    if (command == "list") {
        std::cout << "{\"schema\":\"openusm.pcpack-models.v1\",\"animation_rows\":[";
        bool first_animation = true;
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 8 || !row.payload_size) continue;
            if (!first_animation) std::cout << ',';
            first_animation = false;
            std::cout << row.vector_index;
        }
        std::cout << "],\"skeletons\":[";
        bool first = true;
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 11 || !row.payload_size) continue;
            if (!first) std::cout << ',';
            first = false;
            std::cout << "{\"row\":" << row.vector_index << ",\"hash\":" << row.name_hash << '}';
        }
        std::cout << "],\"mesh_rows\":[";
    }
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type != 2 || (row_index && row.vector_index != *row_index)) continue;
        const auto payload = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!payload) {
            if (command == "list" && !row_index && row.payload_size == 0) continue;
            fail(openusm::to_string(payload.error()));
        }
        const auto parsed = openusm::format::parse_pcmesh(payload->data, payload->size);
        if (!parsed) {
            const auto message = "PCMESH row " + std::to_string(row.vector_index) + ": " + openusm::to_string(parsed.error());
            if (command != "list" || row_index) fail(message);
            std::fprintf(stderr, "%s\n", message.c_str());
            continue;
        }
        if (replacing) {
            using namespace openusm::format;
            namespace io = openusm::asset_tool;
            openusm::model_edit::check_resource_aliases(*directory, row);
            const auto replacement = io::read(obj_path);
            if (replacement.size() != payload->size) fail("replacement PCMESH must fit the original extent exactly");
            const auto incoming = parse_pcmesh(replacement.data(), replacement.size());
            if (!incoming || incoming->meshes.empty() || incoming->meshes.size() != parsed->meshes.size()) {
                fail("invalid replacement PCMESH or changed mesh roster");
            }
            for (std::size_t i = 0; i < incoming->meshes.size(); ++i) {
                const auto& mesh = incoming->meshes[i];
                const auto& source = parsed->meshes[i];
                if (mesh.name.raw_bytes != source.name.raw_bytes || mesh.name.hash != source.name.hash ||
                    mesh.bone_count() != source.bone_count()) fail("replacement changes mesh or rig identity");
                const auto bind = source.bones.slice(payload->data, payload->size);
                const auto new_bind = mesh.bones.slice(replacement.data(), replacement.size());
                if (!bind || !new_bind || bind->size != new_bind->size ||
                    !std::equal(bind->data, bind->data + bind->size, new_bind->data)) {
                    fail("replacement changes bind matrices");
                }
                const auto geometry = decode_pcmesh_mesh(replacement.data(), replacement.size(), *incoming, i);
                if (!geometry || geometry->indices.empty()) fail("replacement contains invalid or empty geometry");
            }
            auto patched = *bytes;
            std::copy(replacement.begin(), replacement.end(), patched.data() + static_cast<std::size_t>(row.payload_offset));
            io::write_new(io::safe_output(out_path), patched.data(), patched.size());
            std::cout << "{\"meshes\":" << incoming->meshes.size() << ",\"pack_bytes\":" << patched.size() << "}\n";
            return 0;
        }
        if (command == "list") {
            if (rows != 0) std::cout << ',';
            std::cout << "{\"row\":" << row.vector_index << ",\"name_hash\":" << row.name_hash
                << ",\"payload_offset\":" << row.payload_offset << ",\"payload_bytes\":" << row.payload_size
                << ",\"meshes\":[";
        }
        ++rows;
        for (std::size_t i = 0; i < parsed->meshes.size(); ++i) {
            const auto& mesh = parsed->meshes[i];
            if (command == "list") {
                if (i != 0) std::cout << ',';
                std::cout << "{\"mesh\":" << i << ",\"name\":" << quoted(mesh.name.text())
                    << ",\"bones\":" << mesh.bone_count() << ",\"lods\":" << mesh.lod_count()
                    << ",\"sections\":[";
                for (std::size_t s = 0; s < mesh.sections.size(); ++s) {
                    const auto& section = mesh.sections[s];
                    if (s != 0) std::cout << ',';
                    std::cout << "{\"section\":" << s << ",\"material\":" << quoted(section.material_name.text());
                    const auto material = std::find_if(parsed->materials.begin(), parsed->materials.end(),
                        [&](const auto& entry) { return entry.name.hash == section.material_name.hash &&
                            entry.name.text() == section.material_name.text(); });
                    if (material != parsed->materials.end() && material->shader.text().rfind("usperson", 0) == 0) {
                        const auto span = parsed->directory[material->directory_index].object_span();
                        const auto fixed_name = openusm::ByteReader(payload->data, payload->size);
                        const auto offset = fixed_name.u32_at(span.offset + 0x18);
                        if (span.size >= 0x1c && offset && *offset <= payload->size && payload->size - *offset >= 32) {
                            const auto hash = fixed_name.u32_at(*offset);
                            const auto* begin = reinterpret_cast<const char*>(payload->data + *offset + 4);
                            const auto* end = std::find(begin, begin + 28, '\0');
                            if (hash && end != begin + 28 && *hash == openusm::retail_hash(std::string_view(begin,
                                    static_cast<std::size_t>(end - begin)))) std::cout << ",\"diffuse_hash\":" << *hash;
                        }
                    }
                    std::cout
                        << ",\"vertex_definition\":" << quoted(section.vertex_definition_name.text())
                        << ",\"stride\":" << section.stride() << ",\"vertices\":" << section.vertex_count()
                        << ",\"indices\":" << section.index_count() << ",\"primitive\":" << section.primitive()
                        << ",\"palette_entries\":" << section.palette_count()
                        << ",\"known_vertex_layout\":" << (section.known_layout() ? "true" : "false") << '}';
                }
                std::cout << "]}";
                ++meshes;
                continue;
            }
            if (i != *mesh_index) continue;
            const auto decoded = openusm::format::decode_pcmesh_mesh(payload->data, payload->size, *parsed, i);
            if (!decoded) fail(std::string("geometry decode: ") + openusm::to_string(decoded.error()));
            if (geometry_only || bind_only) {
                namespace io = openusm::asset_tool;
                std::vector<openusm::format::PcrigJoint> joints;
                if (bind_only) {
                    auto rig = openusm::format::export_pcmesh_bind_rig({payload->data, payload->size}, mesh);
                    if (!rig) fail(std::string("bind rig export: ") + openusm::to_string(rig.error()));
                    joints = std::move(*rig);
                }
                const auto output = openusm::model_glb::build({payload->data, payload->size}, mesh, *decoded,
                    joints, flip, quoted, bind_only);
                io::write_new(io::safe_output(out_path), output.data(), output.size());
                return 0;
            }
            if (glb) {
                namespace io = openusm::asset_tool;
                const auto rig_pack = io::read(skeleton_path);
                const auto rig_dir = openusm::format::parse_pcpack_directory(rig_pack.data(), rig_pack.size());
                if (!rig_dir) fail("invalid skeleton pack");
                for (const auto& rig : rig_dir->tl_entries) {
                    if (rig.tl_type != 11 || rig.vector_index != *skeleton_row) continue;
                    if (rig.name_hash != row.name_hash) fail("mesh and skeleton identities differ");
                    const auto animation = openusm::format::pcpack_payload_view(rig_pack.data(), rig_pack.size(), rig);
                    if (!animation) fail("invalid skeleton payload");
                    const auto joints = openusm::format::export_classic_pc_rig({animation->data,animation->size},
                        {payload->data,payload->size}, mesh);
                    if (!joints) fail(std::string("rig export: ") + openusm::to_string(joints.error()));
                    const auto bytes_glb = openusm::model_glb::build({payload->data,payload->size}, mesh,
                        *decoded, *joints, flip, quoted);
                    io::write_new(io::safe_output(out_path), bytes_glb.data(), bytes_glb.size());
                    std::cout << "{\"joints\":" << joints->size() << ",\"vertices\":" << decoded->vertices.size() << "}\n";
                    return 0;
                }
                fail("skeleton row not found");
            }
            if (importing) {
                namespace edit = openusm::model_edit;
                namespace io = openusm::asset_tool;
                edit::check_resource_aliases(*directory, row);
                std::ifstream input(obj_path);
                if (!input) fail("cannot open OBJ");
                const auto obj = edit::read_obj(input, *decoded, flip);
                const auto edits = edit::plan_edit(*parsed, *decoded, obj);
                auto output = *bytes;
                const auto base = static_cast<std::size_t>(row.payload_offset);
                edit::apply_edits(output, base, edits);
                const auto saved = openusm::format::parse_pcmesh(output.data() + base, payload->size);
                if (!saved) fail("edited PCMESH failed readback");
                const auto geometry = openusm::format::decode_pcmesh_mesh(output.data() + base, payload->size, *saved, i);
                if (!geometry || geometry->indices != decoded->indices || geometry->vertices.size() != obj.positions.size()) {
                    fail("edited geometry failed readback");
                }
                for (std::size_t v = 0; v < geometry->vertices.size(); ++v) {
                    const auto& vertex = geometry->vertices[v];
                    if (vertex.position != obj.positions[v] || vertex.normal != obj.normals[v] ||
                        vertex.uv0 != decoded->vertices[v].uv0) fail("edited vertex failed readback");
                }
                io::write_new(io::safe_output(out_path), output.data(), output.size());
                std::cout << "{\"mesh\":" << i << ",\"vertices\":" << geometry->vertices.size()
                    << ",\"changed_float_words\":" << edits.size() << ",\"pack_bytes\":" << output.size() << "}\n";
                return 0;
            }
            std::cout << "# USMProject geometry-only OBJ; no rig/skin/LOD/material textures\n"
                "# Source coordinates and UVs preserved; winding " << (flip ? "flipped" : "preserved") << "\n"
                << "o mesh_" << i << '_' << token(mesh.name.text()) << '\n' << std::setprecision(9);
            bool uv = true, normal = true;
            for (const auto& v : decoded->vertices) { uv = uv && v.uv0.has_value(); normal = normal && v.normal.has_value(); }
            for (const auto& v : decoded->vertices) std::cout << "v " << v.position[0] << ' ' << v.position[1] << ' ' << v.position[2] << '\n';
            if (uv) for (const auto& v : decoded->vertices) std::cout << "vt " << (*v.uv0)[0] << ' ' << (*v.uv0)[1] << '\n';
            if (normal) for (const auto& v : decoded->vertices) std::cout << "vn " << (*v.normal)[0] << ' ' << (*v.normal)[1] << ' ' << (*v.normal)[2] << '\n';
            for (const auto& section : decoded->sections) {
                std::cout << "g section_" << section.source_section_index << '_' << token(section.material_name.text()) << '\n';
                for (std::size_t index = section.first_index; index < section.first_index + section.index_count; index += 3) {
                    std::cout << 'f';
                    for (std::size_t corner = 0; corner < 3; ++corner) {
                        const auto selected = flip && corner != 0 ? 3 - corner : corner;
                        const auto v = static_cast<std::uint64_t>(decoded->indices[index + selected]) + 1;
                        std::cout << ' ' << v;
                        if (uv || normal) { std::cout << '/'; if (uv) std::cout << v; }
                        if (normal) std::cout << '/' << v;
                    }
                    std::cout << '\n';
                }
            }
            return std::cout.good() ? 0 : 1;
        }
        if (command == "list") std::cout << "]}";
    }
    if (row_index && rows == 0) fail("mesh row not found");
    if (command != "list") fail("mesh index not found");
    std::cout << "],\"rows_parsed\":" << rows << ",\"meshes_parsed\":" << meshes << "}\n";
    return std::cout.good() ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv) {
    try { return run(argc, argv); }
    catch (const std::exception& e) { std::fprintf(stderr, "pack_model: %s\n", e.what()); return 1; }
}
