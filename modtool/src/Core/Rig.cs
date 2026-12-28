// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.Linq;

namespace UsmModTool.Core
{
    public sealed class Joint
    {
        public string Name;
        public int Parent = -1;
        public Mat Bind;
    }

    /// <summary>
    /// The skeleton of a model. The mesh file has the bind matrices; the names and the hierarchy come from the .PCSKEL,
    /// which describes the body as components (torso, arms, legs, fingers, loose bones).
    /// </summary>
    public sealed class Rig
    {
        public Joint[] Joints;
        /// <summary>False when no skeleton was understood: numbered bones without a hierarchy.</summary>
        public bool Named;

        const uint ArbitraryPO = 0xC5E45DCF, TorsoOneNeck = 0x70EA5DF2, TorsoTwoNeck = 0x7E916D6A, FkArms = 0xE01F4F4D, ArmsIk = 0xF0AD5C8E, LegsIk = 0xA556994F;
        static readonly uint FingerCurl = Names.Hash("Five Finger Top 2 Knuckle Curl Entropy Compressed");
        const int None = 0xFFFF;

        static readonly ToolException Unknown = new ToolException(L.T("Unknown skeleton."));
        static void Need(bool ok) { if (!ok) throw Unknown; }

        public static Rig Build(Mesh mesh, byte[] skeleton)
        {
            if (mesh.BoneCount == 0) return null;
            if (skeleton != null)
            {
                int n = mesh.BoneCount;
                Joint[] best = null; float bestScore = float.MaxValue;
                void Try(Func<int, int> slot)
                {
                    Joint[] hit;
                    try { hit = Read(skeleton, mesh, slot); } catch (ToolException) { return; }
                    float score = Unevenness(hit);
                    if (best == null || score < bestScore - 1e-5f) { best = hit; bestScore = score; }
                }
                var known = Moved.FirstOrDefault(m => mesh.Name.StartsWith(m.Mesh, StringComparison.OrdinalIgnoreCase));
                if (known != null) Try(known.Slot);
                if (best == null) Try(b => b);
                // Some meshes have a bone more (or less) than their skeleton in one or two places of the list, which moves the numbers after it.
                // Of all the places where the body fits, the good one is where the left side mirrors the right one.
                if (best == null)
                    for (int k = 0; k < n * 2; k++) { int d = k < n ? 1 : -1, f = k % n; Try(b => b >= f && b < None ? b + d : b); }
                if (best == null && Bin.U32(skeleton, 4) == 0x10003)
                    for (int m = 0; m < 4; m++)
                        for (int f = 0; f < n; f++) for (int g = f + 1; g < n; g++)
                        {
                            int d = (m & 1) == 0 ? 1 : -1, e = (m & 2) == 0 ? 1 : -1, ff = f, gg = g;
                            Try(b => b >= None || b < ff ? b : b < gg ? b + d : b + d + e);
                        }
                if (best != null) return new Rig { Named = true, Joints = best };
            }
            return new Rig { Joints = mesh.Bind.Select((b, i) => new Joint { Name = "bone_" + i, Bind = b }).ToArray() };
        }

        /// <summary>Models whose mesh lists the bones in another order than the skeleton (hair, coat, props), measured one by one.</summary>
        sealed class Order
        {
            public string Mesh;
            /// <summary>From this skeleton number on, add this much.</summary>
            public (int From, int Add)[] Shift;
            /// <summary>Exceptions: skeleton number, mesh number (-1: not in the mesh).</summary>
            public (int Id, int To)[] Fixed = new (int, int)[0];
            public int Last = None;

            public int Slot(int b)
            {
                if (b >= None) return b;
                foreach (var f in Fixed) if (f.Id == b) return f.To;
                if (b >= Last) return -1;
                int add = 0;
                foreach (var s in Shift) if (b >= s.From) add = s.Add;
                return b + add;
            }
        }

        static readonly Order[] Moved =
        {
            new Order { Mesh = "sable0", Shift = new[] { (13, 4) }, Last = 68 },
            new Order { Mesh = "sharon_carter0", Shift = new[] { (10, 3), (29, 4), (50, 5), (52, 7) }, Last = 64 },
            new Order { Mesh = "ultimate_spidey_v08", Shift = new[] { (29, -1) }, Fixed = new[] { (28, -1) } },
            new Order { Mesh = "carnage0", Shift = new[] { (7, 1), (39, 0) }, Fixed = new[] { (39, 7) }, Last = 48 },
            new Order { Mesh = "eddie_brock0", Shift = new[] { (26, 1), (47, 2) }, Fixed = new[] { (57, -1), (58, 48), (59, 26) } },
        };

        /// <summary>How far each left bone is from the mirror of its right one, on average.</summary>
        static float Unevenness(Joint[] joints)
        {
            float sum = 0; int pairs = 0;
            foreach (var l in joints)
            {
                if (!l.Name.StartsWith("L_")) continue;
                var other = joints.FirstOrDefault(j => j.Name == "R_" + l.Name.Substring(2));
                if (other == null) continue;
                V3 a = l.Bind.Pos, b = other.Bind.Pos;
                sum += (new V3(-a.X, a.Y, a.Z) - b).Len; pairs++;
            }
            return pairs == 0 ? 0 : sum / pairs;
        }

        static byte[] Item(byte[] dir, int index, int expected)
        {
            int count = Bin.I32(dir, 0);
            Need(count == expected && count <= 128 && index < count);
            int start = Bin.I32(dir, 4 + index * 4), end = dir.Length;
            Need(start >= 4 + count * 4 && start < dir.Length);
            for (int i = 0; i < count; i++) { int o = Bin.I32(dir, 4 + i * 4); if (o > start) end = Math.Min(end, o); }
            return Bin.Slice(dir, start, end - start);
        }

        static Joint[] Read(byte[] s, Mesh mesh, Func<int, int> slotOf)
        {
            int count = mesh.BoneCount;
            var joints = mesh.Bind.Select(b => new Joint { Bind = b }).ToArray();
            if (Bin.U32(s, 4) == 0x500)
            {
                // Pedestrians: 21 fixed joints, each one with its slot in the mesh.
                Need(count == 21 && Bin.U32(s, 0x60) == 0);
                int[] parents = { -1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11, 0, 13, 14, 15, 0, 17, 18, 19 };
                string[] names = { "PELVIS", "SPINE", "SPINE1", "NECK", "HEAD", "L_CLAVICLE", "L_UPPERARM", "L_FOREARM", "L_HAND", "R_CLAVICLE", "R_UPPERARM", "R_FOREARM", "R_HAND",
                    "L_THIGH", "L_CALF", "L_FOOT", "L_TOE", "R_THIGH", "R_CALF", "R_FOOT", "R_TOE" };
                var slot = Enumerable.Range(0, 21).Select(i => Bin.I32(s, 0x210 + i * 4)).ToArray();
                Need(slot.All(x => x >= 0 && x < 21) && slot.Distinct().Count() == 21);
                for (int i = 0; i < 21; i++) { joints[slot[i]].Name = names[i]; joints[slot[i]].Parent = parents[i] < 0 ? -1 : slot[parents[i]]; }
                return joints;
            }
            if (Bin.U32(s, 4) == 0x10200) return Written(s, mesh, joints, slotOf);
            Need(Bin.U32(s, 4) == 0x10003);
            int records = Bin.I32(s, 0x64), table = Bin.I32(s, 0x70), shapesAt = Bin.I32(s, 0x74), shapesEnd = Bin.I32(s, 0x78);
            Need(records > 0 && records <= 128 && table >= 0x84 && shapesAt >= table + records * 12 && shapesEnd > shapesAt);
            var shapes = Bin.Slice(s, shapesAt, shapesEnd - shapesAt);
            int shapeCount = 0;
            for (int i = 0; i < records; i++) { uint f = Bin.U32(s, table + i * 12 + 8); Need(f <= 7); if ((f & 4) != 0) shapeCount++; }

            void Attach(int bone, int parent, string name)
            {
                bone = slotOf(bone); parent = slotOf(parent);
                // Tentacle controls that move bones but are not in the mesh.
                if (parent < 0 || parent >= count) parent = None;
                if (bone >= count && bone < 0xFFFF && name.Contains("FINGER")) return;
                Need(bone >= 0 && bone < count && (parent == None || parent >= 0 && parent < count) && bone != parent && joints[bone].Name == null && name.Length > 0);
                joints[bone].Name = name;
                joints[bone].Parent = parent == None ? -1 : parent;
            }
            bool Missing(int b) => b == None || b == -1;

            int ordinal = 0;
            for (int i = 0; i < records; i++)
            {
                uint type = Bin.U32(s, table + i * 12 + 4), flags = Bin.U32(s, table + i * 12 + 8);
                if ((flags & 4) == 0) continue;
                var q = Item(shapes, ordinal++, shapeCount);
                int W(int at) => Bin.I32(q, at);
                if (type == TorsoOneNeck || type == TorsoTwoNeck)
                {
                    string[] names = { "PELVIS", "SPINE", "SPINE1", "SPINE2", "NECK", "HEAD" };
                    int parent = None;
                    for (int j = 0; j < 6; j++) { int b = W(0x58 + 4 * j); Attach(b, parent, names[j]); parent = b; }
                    if (type == TorsoTwoNeck) Attach(W(0x70), W(0x64), "NECK_AUX");
                }
                else if (type == LegsIk || type == FkArms || type == ArmsIk)
                {
                    for (int side = 0; side < 2; side++)
                    {
                        string pre = side == 0 ? "L_" : "R_";
                        if (type == LegsIk)
                        {
                            int[] b = { W(0xA0 + side * 8), W(0xA4 + side * 8), W(0x98 + side * 4), W(0x90 + side * 4) };
                            string[] n = { "THIGH", "CALF", "FOOT", "TOE" };
                            int parent = W(0xB0);
                            for (int j = 0; j < 4; j++) { Attach(b[j], parent, pre + n[j]); parent = b[j]; }
                        }
                        else
                        {
                            bool ik = type == ArmsIk;
                            int[] b = ik ? new[] { W(0xC0 + side * 4), W(0xD0 + side * 4), W(0xD8 + side * 4), W(0xC8 + side * 4) }
                                         : Enumerable.Range(0, 4).Select(j => W(0x90 + (side * 4 + j) * 4)).ToArray();
                            string[] n = { "CLAVICLE", "UPPERARM", "FOREARM", "HAND" };
                            int parent = W(ik ? 0xF0 : 0xC0);
                            for (int j = 0; j < 4; j++) { Attach(b[j], parent, pre + n[j]); parent = b[j]; }
                            parent = b[2];
                            for (int j = 0; j < 2; j++)
                            {
                                int t = W((ik ? 0xE0 : 0xB0) + (side * 2 + j) * 4);
                                if (Missing(t)) continue;
                                Attach(t, parent, pre + "FORE_TWIST_" + j);
                                parent = t;
                            }
                        }
                    }
                }
                else if (type == FingerCurl)
                {
                    for (int lane = 0; lane < 10; lane++)
                    {
                        bool right = lane == 1 || lane >= 6;
                        int finger = lane < 2 ? 0 : right ? lane - 5 : lane - 1;
                        int parent = W(right ? 0x1E4 : 0x1E0);
                        for (int j = 0; j < 3; j++)
                        {
                            int b = W(0x168 + (10 * j + lane) * 4);
                            if (Missing(b)) continue;
                            Attach(b, parent, (right ? "R_FINGER_" : "L_FINGER_") + finger + (j == 0 ? "" : j.ToString()));
                            parent = b;
                        }
                    }
                }
                else if (type == ArbitraryPO)
                {
                    int n = W(0), at = W(0x18);
                    Need(n >= 0 && n <= 4096);
                    for (int j = 0; j < n; j++)
                    {
                        int b = Bin.U16(q, at + j * 48 + 0x24);
                        if (slotOf(b) >= count || slotOf(b) < 0) continue;
                        int e = 0;
                        while (e < 28 && q[at + j * 48 + 4 + e] != 0) e++;
                        Attach(b, Bin.U16(q, at + j * 48 + 0x26), System.Text.Encoding.ASCII.GetString(q, at + j * 48 + 4, e));
                    }
                }
                else Need(false);
            }
            return Finish(joints);
        }

        /// <summary>
        /// A few mesh versions keep their bones in another order than the skeleton says. A body tells: both sides measure the same,
        /// left is left, and the toes are in front of the feet. When that fails, numbered bones are better than wrong names.
        /// </summary>
        static Joint[] Finish(Joint[] joints)
        {
            int count = joints.Length;
            int At(string n) => Array.FindIndex(joints, j => j.Name == n);
            var core = new[] { "CLAVICLE", "UPPERARM", "FOREARM", "HAND", "THIGH", "CALF", "FOOT", "TOE" };
            var l = core.Select(n => At("L_" + n)).ToArray(); var r = core.Select(n => At("R_" + n)).ToArray();
            Need(l.All(i => i >= 0) && r.All(i => i >= 0) && At("PELVIS") >= 0 && At("HEAD") >= 0);
            V3 P(int i) => joints[i].Bind.Pos;
            float size = (P(At("HEAD")) - P(l[6])).Len;
            for (int k = 1; k < core.Length; k++)
            {
                if (k == 4) continue;
                float a = (P(l[k]) - P(l[k - 1])).Len, b = (P(r[k]) - P(r[k - 1])).Len;
                Need(Math.Abs(a - b) <= size * .05f && a < size * .6f && a > size * .01f);
            }
            Need(P(l[3]).X < P(r[3]).X && P(l[4]).X < P(r[4]).X && P(l[7]).Z > P(l[6]).Z && P(l[6]).Y < P(l[4]).Y && P(At("HEAD")).Y > P(At("PELVIS")).Y);
            for (int i = 0; i < count; i++) if (joints[i].Name == null) { joints[i].Name = "bone_" + i; joints[i].Parent = Nearest(joints, i, core); }
            Need(joints.Count(j => j.Parent < 0) >= 1);
            int root = At("PELVIS");
            for (int i = 0; i < count; i++) if (joints[i].Parent < 0 && i != root) joints[i].Parent = root;
            foreach (var j in joints) { int steps = 0; for (int p = j.Parent; p >= 0; p = joints[p].Parent) Need(++steps <= count); }
            return joints;
        }

        /// <summary>A bone nobody names (hair, coat) hangs from the closest bone of the body.</summary>
        static int Nearest(Joint[] joints, int bone, string[] core)
        {
            int best = -1; float distance = float.MaxValue;
            for (int i = 0; i < joints.Length; i++)
            {
                string n = joints[i].Name;
                if (n == null || i == bone) continue;
                if (!(n == "PELVIS" || n == "HEAD" || n.StartsWith("SPINE") || n.StartsWith("NECK") || core.Any(c => n == "L_" + c || n == "R_" + c))) continue;
                float d = (joints[i].Bind.Pos - joints[bone].Bind.Pos).Len;
                if (d < distance) { distance = d; best = i; }
            }
            return best;
        }

        /// <summary>
        /// Rhino and Eddie Brock: a list of nodes with their names, and a small program that says which node feeds each bone.
        /// </summary>
        static Joint[] Written(byte[] s, Mesh mesh, Joint[] joints, Func<int, int> slotOf)
        {
            int bones = Bin.I32(s, 0x60), start = 0xE0, length = Bin.I32(s, 0x64), nodes = Bin.I32(s, 0x74);
            int at = Bin.Align(start + length + Bin.I32(s, 0x6C), 4);
            Need(bones >= mesh.BoneCount && bones <= 256 && nodes >= bones && nodes <= 4096);
            // Stream offset (moving, fixed) -> bone.
            var rotation = new Dictionary<int, int>(); var steady = new Dictionary<int, int>();
            int moving = 0, still = 0;
            for (int i = start; i + 1 < start + length;)
            {
                int op = s[i] & 0x7F; bool isFixed = (s[i] & 0x80) != 0; int arg = s[i + 1];
                i += 2;
                int size = op == 0 ? 12 : op == 1 ? 16 : op == 2 ? 28 : op == 14 ? arg : 0;
                if (op == 12) { i++; continue; }
                Need(op <= 2 || op == 14);
                if (op != 14)
                {
                    int pos = isFixed ? still : moving;
                    if (isFixed) { if (op != 1) steady[pos] = arg; }
                    else if (op != 0) rotation[pos] = arg | (op == 2 ? 0x1000 : 0);
                }
                if (isFixed) still += size; else moving += size;
            }
            var of = new Dictionary<int, int>();
            for (int k = 0; k < nodes; k++)
            {
                int n = at + k * 48, kind = Bin.I32(s, n + 0x20), p = Bin.I32(s, n + 0x24), q = Bin.I32(s, n + 0x28);
                int bone = -1;
                if (kind == 0) { if (rotation.TryGetValue(q - 0x10, out int a) && a < 0x1000) bone = a; else if (rotation.TryGetValue(q - 0x1C, out a) && a >= 0x1000) bone = a - 0x1000; }
                else if (steady.TryGetValue(p, out int b)) bone = b;
                if (bone >= 0) bone = slotOf(bone);
                if (bone >= 0 && bone < mesh.BoneCount && !of.ContainsValue(bone)) of[k] = bone;
            }
            foreach (var k in of)
            {
                int n = at + k.Key * 48, e = 0;
                while (e < 28 && s[n + 4 + e] != 0) e++;
                string name = Plain(System.Text.Encoding.ASCII.GetString(s, n + 4, e));
                Need(name.Length > 0);
                joints[k.Value].Name = joints.Any(j => j.Name == name) ? name + "_" + k.Value : name;
                int up = Bin.I32(s, n + 0x2C);
                while (up >= 0 && !of.ContainsKey(up)) { Need(up < nodes); up = Bin.I32(s, at + up * 48 + 0x2C); }
                joints[k.Value].Parent = up < 0 ? -1 : of[up];
            }
            return Finish(joints);
        }

        /// <summary>"bip01 l finger01" -> "L_FINGER_01": the same names every other skeleton gets.</summary>
        static string Plain(string n)
        {
            n = n.Trim().ToUpperInvariant();
            if (n.StartsWith("BIP01 ")) n = n.Substring(6); else return n;
            string side = "";
            if (n.StartsWith("L ") || n.StartsWith("R ")) { side = n[0] + "_"; n = n.Substring(2); }
            if (n.StartsWith("FINGER")) n = "FINGER_" + n.Substring(6);
            if (n == "TOE0") n = "TOE";
            return side + n.Replace(' ', '_');
        }
    }
}
