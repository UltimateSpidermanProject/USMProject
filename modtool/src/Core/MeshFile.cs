// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

namespace UsmModTool.Core
{
    public sealed class Material
    {
        public int At, Size, Entry;
        public string Name, Shader, Texture;
        public uint NameHash, TextureHash;
        /// <summary>Characters only: the sphere map (dark edge in its alpha, shine in its color) and what the shader does with it.</summary>
        public string Sphere;
        public uint SphereHash;
        public float[] Tint = { 1, 1, 1 };
        public bool Highlight, Ink, Outline;
        public int Blend;
        /// <summary>Where this shader keeps the name of its color texture, or -1. Measured over the 618 packs of the game.</summary>
        public static int TextureField(string shader)
        {
            shader = shader.ToLowerInvariant();
            if (shader.StartsWith("usperson") || shader == "us_frontend" || shader.StartsWith("usocean")) return 0x18;
            if (shader == "uslod" || shader == "uscolorvol") return -1;
            if (shader.EndsWith("interior") || shader == "usfloor") return 0x1C;
            return 0x60;
        }
    }

    public sealed class Section
    {
        public int At, Primitive, IndexCount, IndexAt, VertexCount, VertexAt, VertexBytes, Stride, DefinitionAt;
        public string MaterialName, Definition;
        public uint MaterialHash;
        public ushort[] Palette;
        public int PaletteAt;
        public bool Skinned => Stride == 64;
    }

    public sealed class Mesh
    {
        public int At, Index, SectionTable, BoneCount, BonesAt, LodCount;
        public string Name;
        public uint NameHash;
        public V3 Center;
        public float Radius;
        public List<Section> Sections = new List<Section>();
        /// <summary>Bind matrices (bone to model), in the game's space.</summary>
        public Mat[] Bind;
        public List<string> Lods = new List<string>();
    }

    /// <summary>One vertex in the game's space.</summary>
    public struct Vertex
    {
        public V3 Pos, Normal;
        public float U, V;
        public uint Color;
        /// <summary>Bones of the model (not palette slots) and weights.</summary>
        public int B0, B1, B2, B3;
        public float W0, W1, W2, W3;
        public int Bone(int i) => i == 0 ? B0 : i == 1 ? B1 : i == 2 ? B2 : B3;
        public float Weight(int i) => i == 0 ? W0 : i == 1 ? W1 : i == 2 ? W2 : W3;
        public void SetSkin(int i, int b, float w)
        {
            if (i == 0) { B0 = b; W0 = w; } else if (i == 1) { B1 = b; W1 = w; } else if (i == 2) { B2 = b; W2 = w; } else { B3 = b; W3 = w; }
        }
    }

    public sealed class Part
    {
        public string Material;
        public Vertex[] Vertices;
        public int[] Triangles;     // three per face, the game's order (clockwise)
        public bool Skinned, HasNormals;
    }

    /// <summary>What to write for one material of an imported model.</summary>
    public sealed class NewMaterial
    {
        /// <summary>Material of the original file whose settings (shader, tint, outline) are copied.</summary>
        public Material Template;
        public string Name, Texture;
    }

    public sealed class NewPart
    {
        public string Material;
        public Vertex[] Vertices;
        public int[] Triangles;
    }

    /// <summary>
    /// A .PCMESH (version 0x601): materials, meshes with their sections, bones and levels of detail.
    /// Every reference is an offset from the start of the file.
    /// </summary>
    public sealed class MeshFile
    {
        /// <summary>Bones one draw can use: the most any mesh of the game has.</summary>
        public const int MaxPalette = 20;

        public byte[] Data;
        public readonly List<Material> Materials = new List<Material>();
        public readonly List<Mesh> Meshes = new List<Mesh>();

        string Str(uint at) { return at == 0 ? "" : Text(Data, (int)at + 4, 28); }
        static string Text(byte[] d, int at, int max)
        {
            if (at < 0 || at > d.Length - max) throw new ToolException(L.F("Damaged mesh ({0}).", "text"));
            int n = 0;
            while (n < max && d[at + n] != 0) n++;
            return Encoding.GetEncoding(1252).GetString(d, at, n);
        }
        uint U(int at) => Bin.U32(Data, at);

        public static MeshFile Parse(byte[] d)
        {
            var f = new MeshFile { Data = d };
            if (d.Length < 20 || Bin.U32(d, 0) != 0x204D4350) throw new ToolException(L.T("This is not a PCMESH mesh."));
            if (Bin.U32(d, 4) != 0x601 || Bin.U32(d, 16) != 0) throw new ToolException(L.T("Unknown mesh version."));
            int count = Bin.I32(d, 8), dir = Bin.I32(d, 12);
            for (int i = 0; i < count; i++)
            {
                uint k = f.U(dir + i * 12);
                int at = (int)f.U(dir + i * 12 + 4);
                if (k >> 24 == 1) f.Materials.Add(f.ReadMaterial(at, (int)(k & 0xFFFFFF), i));
                else if (k >> 24 == 2) f.Meshes.Add(f.ReadMesh(at, f.Meshes.Count));
            }
            return f;
        }

        Material ReadMaterial(int at, int size, int entry)
        {
            var m = new Material { At = at, Size = size, Entry = entry, Name = Str(U(at)), NameHash = U((int)U(at)), Shader = Str(U(at + 4)) };
            int field = Material.TextureField(m.Shader);
            if (field >= 0 && size >= field + 4)
            {
                uint t = U(at + field);
                if (t != 0) { m.Texture = Str(t); m.TextureHash = U((int)t); Names.Learn(m.TextureHash, m.Texture); }
            }
            if (size >= 0x50 && m.Shader.StartsWith("usperson", StringComparison.OrdinalIgnoreCase))
            {
                uint t = U(at + 0x20);
                if (t != 0 && t + 32 <= Data.Length) { m.Sphere = Str(t); m.SphereHash = U((int)t); Names.Learn(m.SphereHash, m.Sphere); }
                for (int i = 0; i < 3; i++) m.Tint[i] = Bin.F32(Data, at + 0x28 + i * 4);
                m.Highlight = U(at + 0x3C) == 1; m.Ink = U(at + 0x40) == 1; m.Outline = U(at + 0x48) == 1; m.Blend = (int)U(at + 0x4C);
            }
            return m;
        }

        Mesh ReadMesh(int at, int index)
        {
            var m = new Mesh
            {
                At = at, Index = index, Name = Str(U(at)), NameHash = U((int)U(at)), SectionTable = (int)U(at + 12),
                BoneCount = (int)U(at + 16), BonesAt = (int)U(at + 20), LodCount = (int)U(at + 24),
                Center = new V3(Bin.F32(Data, at + 0x20), Bin.F32(Data, at + 0x24), Bin.F32(Data, at + 0x28)), Radius = Bin.F32(Data, at + 0x30)
            };
            if (m.BoneCount > 4096 || m.LodCount > 64) throw new ToolException(L.F("Damaged mesh ({0}).", "bones/LOD"));
            Names.Learn(m.NameHash, m.Name);
            m.Bind = new Mat[m.BoneCount];
            for (int b = 0; b < m.BoneCount; b++)
            {
                var v = new float[16];
                for (int i = 0; i < 16; i++) v[i] = Bin.F32(Data, m.BonesAt + b * 64 + i * 4);
                v[3] = v[7] = v[11] = 0; v[15] = 1;
                m.Bind[b] = new Mat(v);
            }
            int lods = (int)U(at + 28), n = (int)U(at + 8);
            for (int i = 0; i < m.LodCount; i++) m.Lods.Add(Str(U(lods + i * 8)));
            for (int i = 0; i < n; i++)
            {
                int s = (int)U(m.SectionTable + i * 8 + 4);
                var q = new Section
                {
                    At = s, MaterialName = Str(U(s)), MaterialHash = U((int)U(s)), PaletteAt = (int)U(s + 12), Primitive = (int)U(s + 0x28),
                    IndexCount = (int)U(s + 0x2C), IndexAt = (int)U(s + 0x30), VertexCount = (int)U(s + 0x38), VertexAt = (int)U(s + 0x3C),
                    VertexBytes = (int)U(s + 0x40), Stride = (int)U(s + 0x48), DefinitionAt = (int)U(s + 0x54)
                };
                if (q.DefinitionAt != 0) q.Definition = Str(U(q.DefinitionAt));
                int np = (int)U(s + 8);
                if (np < 0 || np > 4096) throw new ToolException(L.F("Damaged mesh ({0}).", "bone palette"));
                q.Palette = new ushort[np];
                for (int k = 0; k < np; k++) q.Palette[k] = Bin.U16(Data, q.PaletteAt + k * 2);
                m.Sections.Add(q);
            }
            return m;
        }

        public Material MaterialOf(Section s) => Materials.FirstOrDefault(m => m.NameHash == s.MaterialHash);

        static readonly Dictionary<string, int[]> Layouts = new Dictionary<string, int[]>
        {
            // definition: normal, uv, color (-1 = it has none)
            { "us_grunge", new[] { -1, 12, 28 } }, { "us_grunge_morphable", new[] { -1, 12, 28 } }, { "us_outline", new[] { 20, 12, -1 } },
            { "usoutlineinterior", new[] { 20, 12, -1 } }, { "usocean", new[] { 12, -1, -1 } }, { "usbuildingglass", new[] { -1, 12, 20 } },
            { "usocean2", new[] { -1, 12, -1 } }, { "smshiny", new[] { 12, -1, -1 } }, { "usshinyinterior", new[] { 12, -1, -1 } }
        };

        public static bool CanImport(Section s) => s.Definition != null && (s.Stride == 64 || s.Stride == 24);

        /// <summary>Reads one section as a triangle list.</summary>
        public Part Decode(Section s)
        {
            int[] lay = s.Stride == 64 ? new[] { 12, 24, -1 } : s.Stride == 24 ? new[] { -1, 12, 20 } : s.Stride == 12 ? new[] { -1, -1, -1 } : null;
            if (s.Definition != null && Layouts.TryGetValue(s.Definition.ToLowerInvariant(), out var special)) lay = special;
            if (lay == null) throw new ToolException(L.F("Unknown vertex format: {0}", s.Definition));
            var p = new Part { Material = s.MaterialName, Skinned = s.Skinned, HasNormals = lay[0] >= 0, Vertices = new Vertex[s.VertexCount] };
            for (int i = 0; i < s.VertexCount; i++)
            {
                int a = s.VertexAt + i * s.Stride;
                var v = new Vertex { Pos = new V3(Bin.F32(Data, a), Bin.F32(Data, a + 4), Bin.F32(Data, a + 8)), Color = 0xFFFFFFFF };
                if (lay[0] >= 0) v.Normal = new V3(Bin.F32(Data, a + lay[0]), Bin.F32(Data, a + lay[0] + 4), Bin.F32(Data, a + lay[0] + 8));
                if (lay[1] >= 0) { v.U = Bin.F32(Data, a + lay[1]); v.V = Bin.F32(Data, a + lay[1] + 4); }
                if (lay[2] >= 0) v.Color = U(a + lay[2]);
                if (s.Skinned)
                    for (int k = 0; k < 4; k++)
                    {
                        float w = Bin.F32(Data, a + 48 + k * 4);
                        int slot = (int)Bin.F32(Data, a + 32 + k * 4);
                        if (w > 0 && (slot < 0 || slot >= s.Palette.Length)) throw new ToolException(L.F("Damaged mesh ({0}).", "bone index"));
                        v.SetSkin(k, w > 0 ? s.Palette[slot] : 0, w > 0 ? w : 0);
                    }
                p.Vertices[i] = v;
            }
            var idx = new int[s.IndexCount != 0 ? s.IndexCount : s.VertexCount];
            for (int i = 0; i < idx.Length; i++)
            {
                idx[i] = s.IndexCount != 0 ? Bin.U16(Data, s.IndexAt + i * 2) : i;
                if (idx[i] >= s.VertexCount) throw new ToolException(L.F("Damaged mesh ({0}).", "vertex index"));
            }
            var t = new List<int>();
            void Face(int a, int b, int c) { if (a != b && b != c && a != c) { t.Add(a); t.Add(b); t.Add(c); } }
            if (s.Primitive == 4) for (int i = 0; i + 2 < idx.Length; i += 3) Face(idx[i], idx[i + 1], idx[i + 2]);
            else if (s.Primitive == 5) for (int i = 0; i + 2 < idx.Length; i++) { if ((i & 1) == 0) Face(idx[i], idx[i + 1], idx[i + 2]); else Face(idx[i + 1], idx[i], idx[i + 2]); }
            else throw new ToolException(L.T("Unknown primitive type."));
            p.Triangles = t.ToArray();
            return p;
        }

        // ---- writing -----------------------------------------------------------------------------------------

        sealed class Space
        {
            // Free holes left by the geometry that is going away, then the end of the file.
            public byte[] Data;
            public int End;
            public readonly List<int[]> Holes = new List<int[]>();
            /// <summary>Only buffers go to the holes; records and texts go together at the end, where the next import can find them.</summary>
            public int Put(byte[] b, int align, bool buffer = false)
            {
                // The tightest hole.
                int[] best = null;
                if (buffer) foreach (var h in Holes) if (Bin.Align(h[0], align) + b.Length <= h[1] && (best == null || h[1] - h[0] < best[1] - best[0])) best = h;
                if (best != null)
                {
                    int a = Bin.Align(best[0], align);
                    Buffer.BlockCopy(b, 0, Data, a, b.Length);
                    // What the alignment skipped is still free.
                    if (a - best[0] >= 16) Holes.Add(new[] { best[0], a });
                    best[0] = a + b.Length;
                    return a;
                }
                int at = Bin.Align(End, align);
                if (at + b.Length > Data.Length) Array.Resize(ref Data, Math.Max(Data.Length * 2, at + b.Length));
                Buffer.BlockCopy(b, 0, Data, at, b.Length);
                End = at + b.Length;
                return at;
            }
        }

        const uint Note = 0x31544D55; // "UMT1"

        /// <summary>Sorted ranges, with the ones that touch joined; a few bytes of alignment padding between two buffers are free too.</summary>
        List<int[]> Join(List<int[]> ranges)
        {
            var r = new List<int[]>();
            foreach (var x in ranges.OrderBy(x => x[0]))
            {
                var last = r.LastOrDefault();
                if (last != null && x[0] - last[1] < 64 && Enumerable.Range(last[1], Math.Max(0, x[0] - last[1])).All(i => Data[i] == 0 || Data[i] == 0xE3 || Data[i] == 0xCD)) last[1] = Math.Max(last[1], x[1]);
                else r.Add(new[] { x[0], x[1] });
            }
            return r;
        }

        static byte[] FixedString(string s)
        {
            var b = new byte[32];
            if (s.Length > 27) s = s.Substring(0, 27);
            Bin.Put(b, 0, Names.Hash(s));
            Encoding.GetEncoding(1252).GetBytes(s, 0, s.Length, b, 4);
            return b;
        }

        /// <summary>
        /// Writes new geometry into some meshes of the file. The skeleton, the name and every other mesh stay as they were.
        /// </summary>
        /// <param name="dropLods">Detach the levels of detail, so the new model is drawn at any distance.</param>
        public MeshFile Replace(Dictionary<int, List<NewPart>> parts, List<NewMaterial> materials, bool dropLods, ICollection<string> retired = null)
        {
            var sp = new Space { Data = (byte[])Data.Clone(), End = Data.Length };
            var going = parts.Keys.Select(i => Meshes[i]).ToList();
            // An earlier import left a note at the end of the file: where the original ended and which parts of it were already free.
            int original = Data.Length; bool again = false;
            var free = new List<int[]>();
            if (Data.Length > 32 && U(Data.Length - 4) == Note)
            {
                original = Bin.I32(Data, Data.Length - 8); again = true;
                for (int i = 0, n = Bin.I32(Data, Data.Length - 12); i < n; i++) free.Add(new[] { Bin.I32(Data, Data.Length - 12 - (n - i) * 8), Bin.I32(Data, Data.Length - 8 - (n - i) * 8) });
            }
            var used = new List<int[]>();
            foreach (var m in Meshes)
            {
                bool leaves = going.Contains(m);
                foreach (var s in m.Sections)
                {
                    var into = leaves ? free : used;
                    if (s.VertexBytes > 0) into.Add(new[] { s.VertexAt, s.VertexAt + s.VertexBytes });
                    if (s.IndexCount > 0) into.Add(new[] { s.IndexAt, s.IndexAt + s.IndexCount * 2 });
                    if (s.Palette.Length > 0) into.Add(new[] { s.PaletteAt, s.PaletteAt + s.Palette.Length * 2 });
                    if (leaves) continue;
                    used.Add(new[] { s.At, s.At + 0x60 }); used.Add(new[] { (int)U(s.At), (int)U(s.At) + 32 });
                    if (s.DefinitionAt > 0) { used.Add(new[] { s.DefinitionAt, s.DefinitionAt + 12 }); used.Add(new[] { (int)U(s.DefinitionAt), (int)U(s.DefinitionAt) + 32 }); }
                }
                if (!leaves && m.Sections.Count > 0) used.Add(new[] { m.SectionTable, m.SectionTable + m.Sections.Count * 8 });
            }
            foreach (var m in Materials.Where(m => retired == null || !retired.Contains(m.Name)))
            {
                used.Add(new[] { m.At, m.At + m.Size });
                for (int k = 0; k + 4 <= m.Size; k += 4) { long t = U(m.At + k); if (t >= original && t + 32 <= Data.Length) used.Add(new[] { (int)t, (int)t + 32 }); }
            }
            // Everything past the original end was written by this tool, so what nobody uses there is free.
            if (again) free.Add(new[] { original, Data.Length });
            used = used.Where(x => x[1] > x[0]).OrderBy(x => x[0]).ToList();
            foreach (var f in Join(free))
            {
                int from = f[0];
                foreach (var x in used)
                {
                    if (x[1] <= from || x[0] >= f[1]) continue;
                    if (x[0] > from) sp.Holes.Add(new[] { from, x[0] });
                    from = Math.Max(from, x[1]);
                }
                if (from < f[1]) sp.Holes.Add(new[] { from, f[1] });
            }
            foreach (var h in sp.Holes) Array.Clear(sp.Data, h[0], h[1] - h[0]);
            if (sp.Holes.Count > 0 && Data.Length - sp.Holes.Last()[1] < 64 && sp.Holes.Last()[0] >= original) { sp.End = sp.Holes.Last()[0]; sp.Holes.RemoveAt(sp.Holes.Count - 1); }
            var known = Join(free).Where(f => f[0] < original).Select(f => new[] { f[0], Math.Min(f[1], original) }).ToList();

            var definitions = new Dictionary<string, int>();
            int StringAt(string s) { if (!definitions.TryGetValue(s, out int at)) definitions[s] = at = sp.Put(FixedString(s), 4); return at; }

            // Materials first in the directory: the game resolves them before it reaches the meshes.
            var rows = new List<uint[]>();
            int count = Bin.I32(Data, 8), dir = Bin.I32(Data, 12);
            for (int i = 0; i < count; i++) rows.Add(new[] { U(dir + i * 12), U(dir + i * 12 + 4), U(dir + i * 12 + 8) });
            var third = rows.Select(x => x[2]).ToArray();
            // Before the new ones come: they may take the very place of these.
            if (retired != null && retired.Count > 0)
            {
                var gone = new HashSet<uint>(Materials.Where(m => retired.Contains(m.Name)).Select(m => (uint)m.At));
                rows.RemoveAll(r => r[0] >> 24 == 1 && gone.Contains(r[1]));
            }
            int firstMesh = rows.FindIndex(r => r[0] >> 24 != 1);
            if (firstMesh < 0) firstMesh = rows.Count;
            foreach (var nm in materials)
            {
                var raw = Bin.Slice(Data, nm.Template.At, nm.Template.Size);
                // Texts written by an earlier import are not there any more.
                for (int k = 0; k + 4 <= raw.Length; k += 4) { uint t = Bin.U32(raw, k); if (again && t >= original && t + 32 <= Data.Length - 16) Bin.Put(raw, k, (uint)StringAt(Str(t))); }
                Bin.Put(raw, 0, (uint)StringAt(nm.Name));
                // The face-morphing shader is the same one plus blend targets that a new mesh does not have.
                if (nm.Template.Shader.StartsWith("uspersonmorphable", StringComparison.OrdinalIgnoreCase)) Bin.Put(raw, 4, (uint)StringAt("usperson"));
                if (nm.Texture != null) Bin.Put(raw, Material.TextureField(nm.Template.Shader), (uint)StringAt(nm.Texture));
                int at = sp.Put(raw, 16);
                rows.Insert(firstMesh++, new[] { 1u << 24 | (uint)nm.Template.Size, (uint)at, third[nm.Template.Entry] });
            }
            if (again || materials.Count > 0 || rows.Count != count)
            {
                var table = new byte[rows.Count * 12];
                for (int i = 0; i < rows.Count; i++) for (int k = 0; k < 3; k++) Bin.Put(table, i * 12 + k * 4, rows[i][k]);
                int at = sp.Put(table, 4);
                Bin.Put(sp.Data, 8, (uint)rows.Count);
                Bin.Put(sp.Data, 12, (uint)at);
            }

            foreach (var pair in parts)
            {
                var mesh = Meshes[pair.Key];
                var template = mesh.Sections.Where(CanImport).OrderByDescending(s => s.VertexCount).FirstOrDefault();
                if (template == null) throw new ToolException(L.F("The mesh {0} uses a vertex format that can only be exported.", mesh.Name));
                var made = new List<int>();
                float radius = mesh.Radius;
                foreach (var part in pair.Value)
                    foreach (var piece in Split(part, template.Skinned))
                    {
                        made.Add(WriteSection(sp, template, piece, StringAt(piece.Material), StringAt));
                        foreach (var v in piece.Vertices) radius = Math.Max(radius, (v.Pos - mesh.Center).Len * 1.02f);
                    }
                if (made.Count == 0) throw new ToolException(L.T("The model has no triangles."));
                var refs = new byte[made.Count * 8];
                for (int i = 0; i < made.Count; i++) Bin.Put(refs, i * 8 + 4, (uint)made[i]);
                int tableAt = sp.Put(refs, 8);
                Bin.Put(sp.Data, mesh.At + 8, (uint)made.Count);
                Bin.Put(sp.Data, mesh.At + 12, (uint)tableAt);
                Bin.Put(sp.Data, mesh.At + 0x30, radius);
                Bin.Put(sp.Data, mesh.At + 0x3C, (uint)pair.Value.Sum(p => p.Triangles.Length / 3));
                if (dropLods) Bin.Put(sp.Data, mesh.At + 24, 0u);
            }
            int tail = known.Count * 8 + 12, end = Bin.Align(sp.End + tail, 16);
            Array.Resize(ref sp.Data, end);
            Array.Clear(sp.Data, sp.End, end - sp.End);
            for (int i = 0; i < known.Count; i++) { Bin.Put(sp.Data, end - tail + i * 8, (uint)known[i][0]); Bin.Put(sp.Data, end - tail + i * 8 + 4, (uint)known[i][1]); }
            Bin.Put(sp.Data, end - 12, (uint)known.Count); Bin.Put(sp.Data, end - 8, (uint)original); Bin.Put(sp.Data, end - 4, Note);
            return Parse(sp.Data);
        }

        static int WriteSection(Space sp, Section template, NewPart p, int materialName, Func<string, int> str)
        {
            bool skinned = template.Skinned;
            var palette = new List<int>();
            var body = new byte[p.Vertices.Length * template.Stride];
            V3 lo = new V3(1e9f, 1e9f, 1e9f), hi = new V3(-1e9f, -1e9f, -1e9f);
            for (int i = 0; i < p.Vertices.Length; i++)
            {
                var v = p.Vertices[i];
                int a = i * template.Stride;
                Bin.Put(body, a, v.Pos.X); Bin.Put(body, a + 4, v.Pos.Y); Bin.Put(body, a + 8, v.Pos.Z);
                lo = new V3(Math.Min(lo.X, v.Pos.X), Math.Min(lo.Y, v.Pos.Y), Math.Min(lo.Z, v.Pos.Z));
                hi = new V3(Math.Max(hi.X, v.Pos.X), Math.Max(hi.Y, v.Pos.Y), Math.Max(hi.Z, v.Pos.Z));
                if (skinned)
                {
                    Bin.Put(body, a + 12, v.Normal.X); Bin.Put(body, a + 16, v.Normal.Y); Bin.Put(body, a + 20, v.Normal.Z);
                    Bin.Put(body, a + 24, v.U); Bin.Put(body, a + 28, v.V);
                    for (int k = 0; k < 4; k++)
                    {
                        float w = v.Weight(k);
                        int slot = 0;
                        if (w > 0) { slot = palette.IndexOf(v.Bone(k)); if (slot < 0) { slot = palette.Count; palette.Add(v.Bone(k)); } }
                        Bin.Put(body, a + 32 + k * 4, (float)slot);
                        Bin.Put(body, a + 48 + k * 4, w);
                    }
                }
                else { Bin.Put(body, a + 12, v.U); Bin.Put(body, a + 16, v.V); Bin.Put(body, a + 20, v.Color); }
            }
            if (palette.Count > MaxPalette || p.Vertices.Length > 65535) throw new ToolException(L.T("Internal error: a section is too big."));
            var index = new byte[p.Triangles.Length * 2];
            for (int i = 0; i < p.Triangles.Length; i++) Bin.Put16(index, i * 2, (ushort)p.Triangles[i]);
            var pal = new byte[Math.Max(1, palette.Count) * 2];
            for (int i = 0; i < palette.Count; i++) Bin.Put16(pal, i * 2, (ushort)palette[i]);

            int vertexAt = sp.Put(body, 64, true), indexAt = sp.Put(index, 4, true), paletteAt = skinned ? sp.Put(pal, 4) : 0;
            // Each section owns its declaration record: the game patches it in place when it loads.
            var def = new byte[12];
            Bin.Put(def, 0, (uint)str(template.Definition.StartsWith("uspersonmorphable", StringComparison.OrdinalIgnoreCase) ? "usperson" : template.Definition));
            int defAt = sp.Put(def, 4);
            V3 c = (lo + hi) * 0.5f;
            float r = p.Vertices.Max(v => (v.Pos - c).Len) + 1e-4f;
            var s = new byte[0x60];
            Bin.Put(s, 0, (uint)materialName);
            Bin.Put(s, 8, (uint)(skinned ? palette.Count : 0));
            Bin.Put(s, 12, (uint)paletteAt);
            Bin.Put(s, 0x10, c.X); Bin.Put(s, 0x14, c.Y); Bin.Put(s, 0x18, c.Z); Bin.Put(s, 0x1C, 1f); Bin.Put(s, 0x20, r);
            Bin.Put(s, 0x28, 4u);
            Bin.Put(s, 0x2C, (uint)p.Triangles.Length);
            Bin.Put(s, 0x30, (uint)indexAt);
            Bin.Put(s, 0x38, (uint)p.Vertices.Length);
            Bin.Put(s, 0x3C, (uint)vertexAt);
            Bin.Put(s, 0x40, (uint)body.Length);
            Bin.Put(s, 0x48, (uint)template.Stride);
            Bin.Put(s, 0x54, (uint)defAt);
            return sp.Put(s, 16);
        }

        /// <summary>Cuts a part into pieces of up to 65535 vertices and 20 bones, the limits of one draw.</summary>
        static IEnumerable<NewPart> Split(NewPart p, bool skinned)
        {
            var left = new List<int>(Enumerable.Range(0, p.Triangles.Length / 3));
            while (left.Count > 0)
            {
                var bones = new HashSet<int>();
                var map = new Dictionary<int, int>();
                var verts = new List<Vertex>();
                var tris = new List<int>();
                var rest = new List<int>();
                foreach (int t in left)
                {
                    var need = new HashSet<int>();
                    int fresh = 0;
                    for (int c = 0; c < 3; c++)
                    {
                        int i = p.Triangles[t * 3 + c];
                        if (!map.ContainsKey(i)) fresh++;
                        if (skinned) for (int k = 0; k < 4; k++) if (p.Vertices[i].Weight(k) > 0 && !bones.Contains(p.Vertices[i].Bone(k))) need.Add(p.Vertices[i].Bone(k));
                    }
                    if (bones.Count + need.Count > MaxPalette || verts.Count + fresh > 65000) { rest.Add(t); continue; }
                    bones.UnionWith(need);
                    for (int c = 0; c < 3; c++)
                    {
                        int i = p.Triangles[t * 3 + c];
                        if (!map.TryGetValue(i, out int at)) { map[i] = at = verts.Count; verts.Add(p.Vertices[i]); }
                        tris.Add(at);
                    }
                }
                yield return new NewPart { Material = p.Material, Vertices = verts.ToArray(), Triangles = tris.ToArray() };
                left = rest;
            }
        }
    }
}
