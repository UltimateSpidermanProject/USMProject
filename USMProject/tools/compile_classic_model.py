"""Compile a bind-aligned, textured GLB for the classic PC hero slot."""

import argparse
import io
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np
from PIL import Image


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(exe, *args):
    return subprocess.run([str(exe), *map(str, args)], check=True, capture_output=True).stdout


def extent(data, offset, size):
    require(0 <= offset <= len(data) and 0 <= size <= len(data) - offset, "invalid byte extent")
    return memoryview(data)[offset:offset + size]


def words(data, offset, count):
    return struct.unpack("<" + "I" * count, extent(data, offset, count * 4))


class Glb:
    def __init__(self, path):
        data = path.read_bytes()
        magic, version, length, json_length, chunk = struct.unpack("<4sIII4s", extent(data, 0, 20))
        require((magic, version, length, chunk) == (b"glTF", 2, len(data), b"JSON"), "invalid GLB header")
        self.doc = json.loads(bytes(extent(data, 20, json_length)))
        offset = 20 + json_length
        length, chunk = struct.unpack("<I4s", extent(data, offset, 8))
        require(chunk == b"BIN\0" and offset + 8 + length == len(data), "GLB needs one embedded buffer")
        self.data = extent(data, offset + 8, length)
        require(not self.doc.get("extensionsRequired") and len(self.doc["buffers"]) == 1
                and "uri" not in self.doc["buffers"][0], "unsupported GLB extensions or buffers")
        self.data = extent(self.data, 0, self.doc["buffers"][0]["byteLength"])

    def view(self, index):
        view = self.doc["bufferViews"][index]
        require(view["buffer"] == 0 and not view.get("extensions"), "unsupported buffer view")
        return extent(self.data, view.get("byteOffset", 0), view["byteLength"])

    def accessor(self, index, shape, components):
        a = self.doc["accessors"][index]
        component = a["componentType"]
        require(a["type"] == shape and component in components and not a.get("sparse")
                and not a.get("normalized") and not a.get("extensions"), "unsupported GLB accessor")
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[shape]
        dtype = np.dtype({5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[component])
        size = width * dtype.itemsize
        v = self.doc["bufferViews"][a["bufferView"]]
        stride = v.get("byteStride", size)
        count = a["count"]
        require(count > 0 and stride >= size, "invalid accessor stride or count")
        view = extent(self.view(a["bufferView"]), a.get("byteOffset", 0), (count - 1) * stride + size)
        result = np.ndarray((count, width), dtype, buffer=view, strides=(stride, dtype.itemsize)).copy()
        require(np.isfinite(result).all(), "nonfinite GLB accessor")
        return result


def read_pieces(asset, reference):
    doc = asset.doc
    require(len(doc["skins"]) == 1, "expected one classic Spider-Man skin")
    skin, = doc["skins"]
    donor_skin, = reference.doc["skins"]
    joint_nodes = [doc["nodes"][i] for i in skin["joints"]]
    names = [node["name"] for node in joint_nodes]
    donor_names = [reference.doc["nodes"][i]["name"] for i in donor_skin["joints"]]
    require(len(names) == len(set(names)) == 66 and set(names) == set(donor_names), "joint names differ from donor")
    permutation = [donor_names.index(name) for name in names]
    inverse_bind = asset.accessor(skin["inverseBindMatrices"], "MAT4", (5126,))
    donor_bind = reference.accessor(donor_skin["inverseBindMatrices"], "MAT4", (5126,))
    require(inverse_bind.shape == (66, 16) and np.allclose(inverse_bind, donor_bind[permutation], rtol=0, atol=1e-5),
            "GLB inverse bind differs from the classic donor")
    roots = set(doc["scenes"][doc.get("scene", 0)]["nodes"])
    pieces = []
    for index, node in enumerate(doc["nodes"]):
        if "mesh" not in node:
            continue
        require(index in roots and node.get("skin") == 0 and not any(k in node for k in
                ("matrix", "translation", "rotation", "scale", "weights")), "mesh nodes must share the donor bind space")
        for primitive in doc["meshes"][node["mesh"]]["primitives"]:
            require(primitive.get("mode", 4) == 4 and not primitive.get("targets") and
                    not primitive.get("extensions"), "expected indexed triangle geometry")
            attrs = primitive["attributes"]
            require("JOINTS_1" not in attrs and "WEIGHTS_1" not in attrs, "at most four influences are supported")
            pos = asset.accessor(attrs["POSITION"], "VEC3", (5126,))
            normal = asset.accessor(attrs["NORMAL"], "VEC3", (5126,))
            uv = asset.accessor(attrs["TEXCOORD_0"], "VEC2", (5126,))
            joints = asset.accessor(attrs["JOINTS_0"], "VEC4", (5121, 5123))
            weight = asset.accessor(attrs["WEIGHTS_0"], "VEC4", (5126,))
            indices = asset.accessor(primitive["indices"], "SCALAR", (5121, 5123, 5125)).ravel()
            require(len(pos) == len(normal) == len(uv) == len(joints) == len(weight) <= 65535
                    and joints.max() < 66 and (weight >= 0).all()
                    and np.allclose(weight.sum(axis=1), 1, rtol=0, atol=1e-5)
                    and np.allclose(np.linalg.norm(normal, axis=1), 1, rtol=0, atol=1e-3)
                    and (uv >= 0).all() and (uv <= 1).all()
                    and indices.max() < len(pos) and len(indices) % 3 == 0, "invalid classic-model geometry or skin")
            triangles = indices.reshape(-1, 3)
            require(all((triangles[:, a] != triangles[:, b]).all() for a, b in ((0, 1), (1, 2), (2, 0))),
                    "repeated-index triangle")
            material = doc["materials"][primitive["material"]]
            base = material["pbrMetallicRoughness"]["baseColorTexture"]
            require(base.get("texCoord", 0) == 0 and not base.get("extensions"), "expected an untransformed UV0 texture")
            texture = doc["textures"][base["index"]]["source"]
            pieces.append((pos, normal, uv, np.array(permutation)[joints], weight, triangles, texture))
    require(pieces, "GLB has no skinned pieces")
    return pieces


def make_atlas(asset, pieces, path):
    # 4-pixel duplicate borders keep the lowest mip from immediately sampling
    # an adjacent island. These four slots are sized for CJ's source art.
    placements = [(392, 132, 64, 64), (260, 4, 124, 248),
                  (392, 4, 116, 120), (4, 4, 248, 248)]
    atlas_width, atlas_height = 512, 256
    image = Image.new("RGB", (atlas_width, atlas_height))
    mappings = {}
    for i in sorted({piece[-1] for piece in pieces}):
        require(0 <= i < len(placements), "expected up to four atlas images")
        x, y, width, height = placements[i]
        source = asset.doc["images"][i]
        with Image.open(io.BytesIO(asset.view(source["bufferView"]))) as raster:
            pixels = np.asarray(raster.convert("RGB").resize((width, height), Image.Resampling.LANCZOS))
        border = 4
        padded = np.pad(pixels, ((border, border), (border, border), (0, 0)), mode="edge")
        image.paste(Image.fromarray(padded), (x - border, y - border))
        mappings[i] = (np.array([(x + .5) / atlas_width, (y + .5) / atlas_height]),
                       np.array([(width - 1) / atlas_width, (height - 1) / atlas_height]))
    image.save(path)
    return mappings


def model_layout(data, meshes):
    require(words(data, 0, 2) == (0x204D4350, 0x601), "unsupported PCMESH header")
    count, table = words(data, 8, 2)
    entries = [words(data, table + 12 * i, 3) for i in range(count)]
    require(all(entry[0] >> 24 in (1, 2) for entry in entries), "additional PCMESH entry kinds")
    records = [offset for size_kind, offset, _ in entries if size_kind >> 24 == 2]
    require(len(records) == len(meshes) == 3, "expected one classic mesh and its two LODs")
    spans = []
    layout = []
    for index, (record, meta) in enumerate(zip(records, meshes)):
        require(meta["name"] == f"ultimate_spiderman{index:03}" and meta["bones"] == 66, "unexpected donor mesh")
        mesh = words(data, record, 16)
        sections = [words(data, mesh[3] + 8 * i, 2)[1] for i in range(mesh[2])]
        layout.append((record, mesh, sections))
        for section in sections:
            s = words(data, section, 24)
            require(s[18] == 64 and s[16] == s[14] * 64, "unexpected donor vertex buffer layout")
            extent(data, s[15], s[16])
            spans.append((s[15], s[15] + s[16]))
    spans.sort()
    start, end = spans[0]
    require(max(offset + (size_kind & 0xFFFFFF) for size_kind, offset, _ in entries) <= start,
            "geometry overlaps declared PCMESH objects")
    for a, b in spans[1:]:
        require(a == end, "donor vertex buffers must form one contiguous arena")
        end = b
    require(all(words(data, s, 24)[12] + 2 * words(data, s, 24)[11] <= start
                for _, _, sections in layout for s in sections), "donor indices overlap the vertex arena")
    return layout, start, end


def compile_mesh(data, meshes, pieces, mappings):
    layout, arena_start, limit = model_layout(data, meshes)
    cursor = arena_start
    output = bytearray(data)

    def place(payload, alignment):
        nonlocal cursor
        cursor = (cursor + alignment - 1) // alignment * alignment
        offset = cursor
        cursor += len(payload)
        require(cursor <= limit, "compiled model exceeds donor vertex arena")
        output[offset:cursor] = payload
        return offset

    donor = words(data, layout[0][2][0], 24)
    definition, definition_state, definition_tail = words(data, donor[21], 3)
    require(bytes(extent(data, definition + 4, 9)) == b"usperson\0" and
            definition_state == definition_tail == 0, "expected classic usperson declaration")
    material = donor[0]
    count, table = words(data, 8, 2)
    material_entries = (words(data, table + 12 * i, 3) for i in range(count))
    matches = [at for packed, at, _ in material_entries
               if packed >> 24 == 1 and (packed & 0xFFFFFF) >= 0x50 and words(data, at, 1)[0] == material]
    require(len(matches) == 1, "expected one donor material")
    diffuse = words(data, matches[0] + 0x18, 1)[0]
    require(words(data, diffuse, 1) == (0x02EB5FD4,), "donor material does not reference US_BODY_HIGH")
    for record, _, sections in layout:
        require(len(pieces) <= len(sections), "not enough donor section slots for this GLB")
        center = np.array(struct.unpack_from("<3f", data, record + 0x20))
        radius = struct.unpack_from("<f", data, record + 0x30)[0]
        require(math.isfinite(radius) and radius > 0, "invalid donor culling sphere")
        struct.pack_into("<I", output, record + 8, len(pieces))
        for section, (pos, normal, uv, joints, weight, indices, image) in zip(sections, pieces):
            require(np.linalg.norm(pos - center, axis=1).max() <= radius, "new geometry leaves donor culling sphere")
            palette = sorted(set(joints[weight > 0]))
            require(len(palette) <= 20, "a primitive exceeds the classic donor palette limit of 20")
            local = np.zeros(joints.shape, dtype="<f4")
            local[weight > 0] = np.searchsorted(palette, joints[weight > 0])
            offset, scale = mappings[image]
            vertex = np.column_stack((pos, normal, offset + scale * uv, local, weight)).astype("<f4")
            p = place(np.asarray(palette, dtype="<u2").tobytes(), 2)
            # Native classic PCMESH front faces have reversed winding from GLB.
            i = place(indices[:, (0, 2, 1)].astype("<u2").tobytes(), 2)
            v = place(vertex.tobytes(), 64)
            # Native rebase mutates each section's vertex definition so each
            # draw keeps its own declaration record, including across LODs.
            s = list(words(data, section, 24))
            require(0 < s[21] and s[21] + 12 <= arena_start, "section declaration overlaps geometry")
            require(words(data, s[21], 3)[1:] == (0, 0), "unsupported section declaration")
            struct.pack_into("<I", output, s[21], definition)
            s[0], s[2], s[3] = material, len(palette), p
            s[10:17] = [4, indices.size, i, 0, len(pos), v, vertex.nbytes]
            struct.pack_into("<24I", output, section, *s)
            section_center = (pos.min(axis=0) + pos.max(axis=0)) * .5
            section_radius = np.linalg.norm(pos - section_center, axis=1).max() + 1e-5
            struct.pack_into("<5f", output, section + 0x10, *section_center, 1, section_radius)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("pack", "glb", "rig", "model-tool", "texture-tool", "texconv"):
        parser.add_argument("--" + arg, required=True, type=Path)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="usmproject-classic-compile-") as scratch:
        work = Path(scratch)
        asset = Glb(args.glb)
        reference = Glb(args.rig)
        pieces = read_pieces(asset, reference)
        atlas = work / "atlas.png"
        mappings = make_atlas(asset, pieces, atlas)
        run(args.texconv, "-f", "BC1_UNORM", "-dx9", "-m", "5", "-o", work, atlas)
        inventory = json.loads(run(args.model_tool, "list", args.pack, "--row", 0))
        mesh_row, = inventory["mesh_rows"]
        source = args.pack.read_bytes()
        donor_bytes = extent(source, mesh_row["payload_offset"], mesh_row["payload_bytes"])
        # The reference rig is checked against the actual donor, not only the
        # supplied GLB. Serialized PCMESH matrices use row-vector storage.
        layout, _, _ = model_layout(donor_bytes, mesh_row["meshes"])
        inverse = reference.accessor(reference.doc["skins"][0]["inverseBindMatrices"], "MAT4", (5126,))
        for _, mesh, _ in layout:
            donor_matrices = np.frombuffer(extent(donor_bytes, mesh[5], 66 * 64), "<f4").reshape(66, 4, 4)
            require(np.allclose(inverse.reshape(66, 4, 4) @ donor_matrices, np.eye(4), rtol=0, atol=1e-5),
                    "reference GLB does not match the pack's original bind matrices")
        compiled = compile_mesh(donor_bytes, mesh_row["meshes"], pieces, mappings)
        pcm = work / "model.PCMESH"
        pcm.write_bytes(compiled)
        geometry_pack = work / "geometry.PCPACK"
        run(args.model_tool, "replace-pcmesh", args.pack, "--row", 0, "--pcmesh", pcm, "--out", geometry_pack)
        textures = json.loads(run(args.texture_tool, "list", args.pack))["textures"]
        texture, = [row for row in textures if row["name_hash"] == "0x02eb5fd4" and row["replaceable_v1"]]
        output = Path(tempfile.mkdtemp(prefix="usmproject-classic-model-"))
        packed = output / args.pack.name
        run(args.texture_tool, "replace", geometry_pack, "--row", texture["vector_index"],
            "--dds", atlas.with_suffix(".DDS"), "--out", packed)
        (output / "model.PCMESH").write_bytes(compiled)
        (output / "atlas.png").write_bytes(atlas.read_bytes())
        report = {"pack": str(packed), "pcmesh": str(output / "model.PCMESH"),
                  "vertices_per_lod": sum(len(piece[0]) for piece in pieces),
                  "triangles_per_lod": sum(len(piece[5]) for piece in pieces), "lods": 3}
        print(json.dumps(report))


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.stderr.decode(errors="replace") or str(error)) from error
