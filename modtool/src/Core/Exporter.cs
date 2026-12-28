// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace UsmModTool.Core
{
    using Obj = Dictionary<string, object>;

    public static class Exporter
    {
        public static byte[] Glb(Game game, Pack pack, Entry file, MeshFile mf, Mesh mesh, bool withTextures = true)
        {
            var w = new GlbWriter();
            var rig = Rig.Build(mesh, game?.Skeleton(pack, file.Hash));
            var parts = mesh.Sections.Select(mf.Decode).ToList();
            w.Extras["usm_pack"] = pack.Name; w.Extras["usm_mesh"] = mesh.Name; w.Extras["usm_file"] = "0x" + file.Hash.ToString("X8");
            var materials = new Dictionary<string, int>();
            var pictures = new Dictionary<uint, int>();
            var prims = new List<object>();
            for (int i = 0; i < parts.Count; i++)
            {
                var p = parts[i];
                if (p.Triangles.Length == 0) continue;
                if (!materials.TryGetValue(p.Material, out int mat))
                {
                    var src = mf.MaterialOf(mesh.Sections[i]);
                    var pbr = new Obj { { "metallicFactor", 0 }, { "roughnessFactor", 1 } };
                    if (withTextures && src != null && src.TextureHash != 0)
                    {
                        if (!pictures.TryGetValue(src.TextureHash, out int t))
                        {
                            var dds = game != null ? game.Texture(pack, src.TextureHash) : pack.Find(Tl.Texture, src.TextureHash) is Entry te ? pack.Data(te) : null;
                            t = -1;
                            if (dds != null && Dds.Is(dds)) try { t = w.Texture(src.Texture, Dds.Decode(dds).ToPng(p.Skinned)); } catch (ToolException) { }
                            pictures[src.TextureHash] = t;
                        }
                        if (t >= 0) pbr["baseColorTexture"] = new Obj { { "index", t } };
                    }
                    materials[p.Material] = mat = w.Materials.Count;
                    w.Materials.Add(new Obj { { "name", p.Material }, { "pbrMetallicRoughness", pbr }, { "doubleSided", !p.Skinned }, { "extras", new Obj { { "usm_shader", src?.Shader ?? "" } } } });
                }
                prims.Add(Primitive(w, p, mat, rig != null));
            }
            if (prims.Count == 0) throw new ToolException(L.F("The mesh {0} has no triangles.", mesh.Name));
            w.Meshes.Add(new Obj { { "name", mesh.Name }, { "primitives", prims } });
            int skin = rig == null ? -1 : AddSkeleton(w, rig);
            var node = new Obj { { "name", mesh.Name }, { "mesh", 0 }, { "extras", new Obj { { "usm_pack", pack.Name }, { "usm_mesh", mesh.Name } } } };
            if (skin >= 0) node["skin"] = skin;
            w.Roots.Add(w.Nodes.Count);
            w.Nodes.Add(node);
            return w.Finish();
        }

        static Obj Primitive(GlbWriter w, Part p, int material, bool skinned)
        {
            int n = p.Vertices.Length;
            var pos = new float[n * 3]; var nrm = new float[n * 3]; var uv = new float[n * 2]; var col = new byte[n * 4];
            var jt = new ushort[n * 4]; var wt = new float[n * 4];
            bool good = p.HasNormals;
            for (int i = 0; i < n; i++)
            {
                var v = p.Vertices[i];
                pos[i * 3] = -v.Pos.X; pos[i * 3 + 1] = v.Pos.Y; pos[i * 3 + 2] = v.Pos.Z;
                var m = v.Normal.Len;
                if (m < 1e-6f) good = false;
                else { var u = v.Normal.Unit; nrm[i * 3] = -u.X; nrm[i * 3 + 1] = u.Y; nrm[i * 3 + 2] = u.Z; }
                uv[i * 2] = v.U; uv[i * 2 + 1] = v.V;
                col[i * 4] = (byte)(v.Color >> 16); col[i * 4 + 1] = (byte)(v.Color >> 8); col[i * 4 + 2] = (byte)v.Color; col[i * 4 + 3] = (byte)(v.Color >> 24);
                float sum = v.W0 + v.W1 + v.W2 + v.W3;
                for (int k = 0; k < 4; k++) if (v.Weight(k) > 0) { jt[i * 4 + k] = (ushort)v.Bone(k); wt[i * 4 + k] = v.Weight(k) / sum; }
            }
            var a = new Obj { { "POSITION", w.Floats(pos, "VEC3", 3, true) } };
            if (good) a["NORMAL"] = w.Floats(nrm, "VEC3", 3);
            a["TEXCOORD_0"] = w.Floats(uv, "VEC2", 2);
            if (!p.Skinned) a["COLOR_0"] = w.Bytes(col, "VEC4", 4, true);
            if (skinned) { a["JOINTS_0"] = w.Shorts(jt, "VEC4", 4); a["WEIGHTS_0"] = w.Floats(wt, "VEC4", 4); }
            return new Obj { { "attributes", a }, { "indices", w.Indices(p.Triangles) }, { "material", material } };
        }

        static int AddSkeleton(GlbWriter w, Rig rig)
        {
            int first = w.Nodes.Count, n = rig.Joints.Length;
            var world = rig.Joints.Select(j => j.Bind.Mirror()).ToArray();
            var ibm = new float[n * 16];
            for (int i = 0; i < n; i++)
            {
                var j = rig.Joints[i];
                var local = j.Parent < 0 ? world[i] : world[i] * world[j.Parent].Inverse();
                Clean(local);
                var inv = world[i].Inverse();
                Clean(inv);
                Buffer.BlockCopy(inv.M, 0, ibm, i * 64, 64);
                var node = new Obj { { "name", j.Name }, { "matrix", local.M } };
                var kids = Enumerable.Range(0, n).Where(k => rig.Joints[k].Parent == i).Select(k => first + k).ToArray();
                if (kids.Length > 0) node["children"] = kids;
                w.Nodes.Add(node);
            }
            var roots = Enumerable.Range(0, n).Where(i => rig.Joints[i].Parent < 0).Select(i => first + i).ToArray();
            w.Roots.Add(w.Nodes.Count);
            w.Nodes.Add(new Obj { { "name", "Armature" }, { "children", roots } });
            w.Skins.Add(new Obj { { "joints", Enumerable.Range(first, n).ToArray() }, { "skeleton", w.Nodes.Count - 1 }, { "inverseBindMatrices", w.Floats(ibm, "MAT4", 16, false, 0) } });
            return w.Skins.Count - 1;
        }
        static void Clean(Mat m) { m.M[3] = m.M[7] = m.M[11] = 0; m.M[15] = 1; }

        /// <summary>
        /// The skeleton of a model with a dummy made of blocks, one per bone, already weighted. It is a drawing of the bones made by
        /// this tool: it contains no geometry or textures of the game, so it can be shared.
        /// </summary>
        public static byte[] Template(Rig rig, string name)
        {
            if (rig == null) throw new ToolException(L.T("That model has no bones."));
            var w = new GlbWriter();
            w.Extras["usm_mesh"] = name;
            int n = rig.Joints.Length;
            var pos = rig.Joints.Select(j => j.Bind.Pos).ToArray();
            float height = pos.Max(p => p.Y) - pos.Min(p => p.Y);
            float[][] colors = { new[] { .85f, .25f, .2f, 1 }, new[] { .2f, .4f, .85f, 1 }, new[] { .95f, .75f, .2f, 1 }, new[] { .3f, .7f, .4f, 1 } };
            string[] names = { "body", "left", "right", "other" };
            if (!rig.Joints.Any(j => Body(j.Name))) throw new ToolException(L.T("The bones of this model have no known names. Export the whole model."));
            var made = new Dictionary<int, List<int>>();
            for (int i = 0; i < n; i++)
            {
                string b = rig.Joints[i].Name.ToUpperInvariant();
                int g = b.StartsWith("L_") ? 1 : b.StartsWith("R_") ? 2 : b.StartsWith("PELVIS") || b.StartsWith("SPINE") || b.StartsWith("NECK") || b.StartsWith("HEAD") ? 0 : 3;
                if (!made.ContainsKey(g)) made[g] = new List<int>();
                made[g].Add(i);
            }
            var prims = new List<object>();
            foreach (var g in made.OrderBy(x => x.Key))
            {
                var p = new Part { Skinned = true, HasNormals = true, Material = names[g.Key] };
                var vs = new List<Vertex>(); var ts = new List<int>();
                bool trunk = g.Key == 0 && Torso(rig, pos, height, vs, ts);
                foreach (int i in g.Value) if (!trunk || !Trunk.Contains(rig.Joints[i].Name.ToUpperInvariant())) Bone(rig, pos, i, height, vs, ts);
                if (ts.Count == 0) continue;
                p.Vertices = vs.ToArray(); p.Triangles = ts.ToArray();
                w.Materials.Add(new Obj { { "name", names[g.Key] }, { "pbrMetallicRoughness", new Obj { { "metallicFactor", 0 }, { "roughnessFactor", 1 }, { "baseColorFactor", colors[g.Key] } } } });
                prims.Add(Primitive(w, p, w.Materials.Count - 1, true));
            }
            w.Meshes.Add(new Obj { { "name", "maniqui_" + name }, { "primitives", prims } });
            int skin = AddSkeleton(w, rig);
            w.Roots.Add(w.Nodes.Count);
            w.Nodes.Add(new Obj { { "name", "maniqui_" + name }, { "mesh", 0 }, { "skin", skin } });
            return w.Finish();
        }

        static readonly Dictionary<string, float> Thick = new Dictionary<string, float>
        {
            { "PELVIS", .085f }, { "SPINE", .075f }, { "SPINE1", .085f }, { "SPINE2", .095f }, { "NECK", .032f }, { "NECK_AUX", .032f }, { "HEAD", .055f }, { "CLAVICLE", .035f }, { "UPPERARM", .032f },
            { "FOREARM", .027f }, { "HAND", .022f }, { "THIGH", .048f }, { "CALF", .036f }, { "FOOT", .028f }, { "TOE", .024f }
        };

        static string Bare(string name) { var n = name.ToUpperInvariant(); return n.StartsWith("L_") || n.StartsWith("R_") ? n.Substring(2) : n; }
        /// <summary>Helper bones (pivots, cameras, props) keep their place in the skeleton but have no piece of the dummy.</summary>
        static bool Body(string name) => Thick.ContainsKey(Bare(name)) && Bare(name) != "NECK_AUX" || Bare(name).StartsWith("FINGER");

        static readonly string[] Trunk = { "PELVIS", "SPINE", "SPINE1", "SPINE2" };

        /// <summary>
        /// The torso in one piece that bends with the four bones of the back, so no seam shows between them.
        /// </summary>
        static bool Torso(Rig rig, V3[] pos, float height, List<Vertex> vs, List<int> ts)
        {
            int At(string n) => Array.FindIndex(rig.Joints, j => string.Equals(j.Name, n, StringComparison.OrdinalIgnoreCase));
            var b = Trunk.Select(At).ToArray(); int neck = At("NECK");
            if (neck < 0 || b.Any(i => i < 0)) return false;
            V3 Between(V3 p, V3 q, float t) => p + (q - p) * t;
            V3 hip = pos[b[0]], top = pos[neck], chest = pos[b[3]];
            // Centre, half width, half depth, bone, other bone, how much of the other.
            var rings = new List<(V3 C, float W, float D, int A, int B, float T)>
            {
                (hip - new V3(0, .052f * height, 0), .002f, .002f, b[0], b[0], 0), (hip - new V3(0, .045f * height, 0), .04f, .035f, b[0], b[0], 0), (hip - new V3(0, .02f * height, 0), .072f, .054f, b[0], b[0], 0),
                (hip, .079f, .058f, b[0], b[0], 0), (Between(hip, pos[b[1]], .6f), .073f, .054f, b[0], b[1], .5f), (Between(pos[b[1]], pos[b[2]], .35f), .069f, .052f, b[1], b[2], .2f),
                (pos[b[2]], .076f, .056f, b[1], b[2], .6f), (Between(pos[b[2]], chest, .6f), .083f, .059f, b[2], b[3], .4f), (Between(chest, top, .25f), .092f, .062f, b[3], b[3], 0),
                (Between(chest, top, .6f), .09f, .06f, b[3], b[3], 0), (Between(chest, top, .85f), .07f, .048f, b[3], b[3], 0), (Between(chest, top, .97f), .036f, .032f, b[3], b[3], 0), (top, .002f, .002f, b[3], b[3], 0)
            };
            const int around = 20;
            int first = vs.Count;
            foreach (var q in rings)
                for (int k = 0; k <= around; k++)
                {
                    float w = k * 2 * (float)Math.PI / around;
                    var v = new Vertex { Pos = q.C + new V3((float)Math.Cos(w) * q.W * height, 0, (float)Math.Sin(w) * q.D * height), U = k / (float)around, V = vs.Count, Color = 0xFFFFFFFF, B0 = q.A, W0 = 1 - q.T };
                    if (q.T > 0) v.SetSkin(1, q.B, q.T);
                    vs.Add(v);
                }
            for (int r = 0; r < rings.Count; r++)
                for (int k = 0; k <= around; k++)
                {
                    int i = first + r * (around + 1) + k, up = Math.Min(r + 1, rings.Count - 1), down = Math.Max(r - 1, 0);
                    float w = k * 2 * (float)Math.PI / around;
                    var tangent = new V3(-(float)Math.Sin(w) * rings[r].W, 0, (float)Math.Cos(w) * rings[r].D);
                    var rise = vs[first + up * (around + 1) + k].Pos - vs[first + down * (around + 1) + k].Pos;
                    var n = r == 0 ? new V3(0, -1, 0) : r == rings.Count - 1 ? new V3(0, 1, 0) : V3.Cross(rise, tangent).Unit;
                    var v = vs[i]; v.Normal = n; v.V = 1 - r / (float)(rings.Count - 1); vs[i] = v;
                }
            for (int r = 0; r + 1 < rings.Count; r++)
                for (int k = 0; k < around; k++)
                {
                    int q = first + r * (around + 1) + k, u = q + around + 1;
                    foreach (var f in new[] { new[] { q, q + 1, u }, new[] { q + 1, u + 1, u } })
                    {
                        // Clockwise seen from outside, like the game.
                        var n = V3.Cross(vs[f[1]].Pos - vs[f[0]].Pos, vs[f[2]].Pos - vs[f[0]].Pos);
                        bool turned = V3.Dot(n, vs[f[0]].Normal + vs[f[1]].Normal + vs[f[2]].Normal) > 0;
                        ts.AddRange(turned ? new[] { f[0], f[2], f[1] } : f);
                    }
                }
            return true;
        }

        /// <summary>One piece of the dummy: a rounded, narrowing bar from this joint to the next.</summary>
        static void Bone(Rig rig, V3[] pos, int i, float height, List<Vertex> vs, List<int> ts)
        {
            string bare = Bare(rig.Joints[i].Name);
            if (!Body(rig.Joints[i].Name)) return;
            var kids = Enumerable.Range(0, pos.Length).Where(k => rig.Joints[k].Parent == i && Body(rig.Joints[k].Name) && (pos[k] - pos[i]).Len > height * .004f).ToList();
            string[] spine = { "SPINE", "SPINE1", "SPINE2", "NECK", "HEAD" };
            var main = kids.Where(k => spine.Contains(rig.Joints[k].Name.ToUpperInvariant())).ToList();
            if (main.Count > 0) kids = main;
            else if (kids.Count > 1) { var mid = kids.Where(k => rig.Joints[k].Name.EndsWith("_2") || Bare(rig.Joints[k].Name) == "HAND").ToList(); if (mid.Count > 0) kids = mid; }
            V3 a = pos[i], b;
            float t = Thick.TryGetValue(bare, out float x) ? x * height : .008f * height;
            if (bare == "HEAD") b = a + new V3(0, .085f * height, .015f * height);
            else if (kids.Count > 0) { b = new V3(); foreach (int k in kids) b += pos[k]; b *= 1f / kids.Count; }
            else
            {
                int up = rig.Joints[i].Parent;
                var dir = up >= 0 && (a - pos[up]).Len > 1e-5f ? (a - pos[up]).Unit : new V3(0, 1, 0);
                b = a + dir * (bare == "TOE" ? .035f * height : bare.StartsWith("FINGER") ? .016f * height : .02f * height);
            }
            V3 d = (b - a).Unit, side = V3.Cross(d, Math.Abs(d.Y) > .8f ? new V3(0, 0, 1) : new V3(0, 1, 0)).Unit, face = V3.Cross(side, d).Unit;
            float length = (b - a).Len, flat = bare == "HAND" ? .5f : bare.StartsWith("SPINE") || bare == "PELVIS" ? .68f : 1, end = t * (Thick.ContainsKey(bare) && !bare.StartsWith("SPINE") && bare != "HEAD" ? .78f : 1);
            const int around = 14, cap = 4;
            int first = vs.Count, rings = cap * 2 + 2;
            for (int r = 0; r < rings; r++)
            {
                // Half a sphere, the bar, the other half.
                bool late = r > cap;
                float angle = (late ? r - cap - 1 : r - cap) / (float)cap * (float)Math.PI / 2, radius = late ? end : t, round = Math.Min(radius, length * .5f + radius * .5f);
                float along = (late ? length : 0) + (float)Math.Sin(angle) * round, wide = radius * Math.Max(.02f, (float)Math.Cos(angle));
                for (int k = 0; k <= around; k++)
                {
                    float w = k * 2 * (float)Math.PI / around, c = (float)Math.Cos(w), s = (float)Math.Sin(w);
                    V3 n = (side * (c * (float)Math.Cos(angle)) + face * (s * (float)Math.Cos(angle) / flat) + d * (float)Math.Sin(angle)).Unit;
                    vs.Add(new Vertex { Pos = a + d * along + side * (wide * c) + face * (wide * flat * s), Normal = n, U = k / (float)around, V = r / (float)(rings - 1), Color = 0xFFFFFFFF, B0 = i, W0 = 1 });
                }
            }
            for (int r = 0; r + 1 < rings; r++)
                for (int k = 0; k < around; k++)
                {
                    int q = first + r * (around + 1) + k, u = q + around + 1;
                    ts.AddRange(new[] { q, q + 1, u, q + 1, u + 1, u });
                }
            // Clockwise seen from outside, like the game.
            int t0 = ts.Count - around * (rings - 1) * 6, probe = t0 + (cap * around + 0) * 6;
            V3 p0 = vs[ts[probe]].Pos, p1 = vs[ts[probe + 1]].Pos, p2 = vs[ts[probe + 2]].Pos;
            if (V3.Dot(V3.Cross(p1 - p0, p2 - p0), vs[ts[probe]].Normal) > 0) for (int k = t0; k < ts.Count; k += 3) { int h = ts[k + 1]; ts[k + 1] = ts[k + 2]; ts[k + 2] = h; }
        }

        public static int Textures(Pack p, string folder, bool png)
        {
            Directory.CreateDirectory(folder);
            int n = 0;
            foreach (var e in p.Table(Tl.Texture))
            {
                if (e.Size == 0) continue;
                var d = p.Data(e);
                if (!Dds.Is(d)) continue;
                var name = Safe.Below(folder,"0x"+e.Hash.ToString("X8")+"_"+Names.Safe(Names.Of(e.Hash)));
                if (png) try { Safe.New(name + ".png", Dds.Decode(d).ToPng()); n++; continue; } catch (ToolException) { }
                Safe.New(name + ".dds", d);
                n++;
            }
            return n;
        }
    }
}
