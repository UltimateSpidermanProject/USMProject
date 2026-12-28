// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;

namespace UsmModTool.Core
{
    /// <summary>One model of the game: a mesh inside a mesh file inside a pack.</summary>
    public sealed class ModelInfo
    {
        public string Pack;
        public uint File;
        public int Mesh, Vertices, Triangles, Bones, Lods;
        public string Name;
        public bool Importable;
    }

    /// <summary>An installed copy of the PC game: Data\packs\amalga_PC.PAK and Data\packs\pc\*.PCPACK.</summary>
    public sealed class Game
    {
        public readonly string Root, Packs, Index;
        readonly Dictionary<string, string[]> parents = new Dictionary<string, string[]>(StringComparer.OrdinalIgnoreCase);
        readonly Dictionary<uint, List<string>> skeletons = new Dictionary<uint, List<string>>(), textures = new Dictionary<uint, List<string>>(), meshes = new Dictionary<uint, List<string>>();
        readonly Dictionary<string, Pack> cache = new Dictionary<string, Pack>(StringComparer.OrdinalIgnoreCase);
        public readonly List<string> PackNames = new List<string>();

        public static string Locate(string any)
        {
            if (string.IsNullOrEmpty(any)) return null;
            var d = File.Exists(any) ? Path.GetDirectoryName(Path.GetFullPath(any)) : any;
            for (int i = 0; i < 6 && d != null; i++, d = Path.GetDirectoryName(d))
                if (File.Exists(Path.Combine(d, @"Data\packs\amalga_PC.PAK"))) return d;
            return null;
        }

        public Game(string root)
        {
            Root = Locate(root) ?? throw new ToolException(L.T("The game is not there. Choose the folder that has USM.exe and the Data folder."));
            Packs = Path.Combine(Root, @"Data\packs\pc");
            Index = Path.Combine(Root, @"Data\packs\amalga_PC.PAK");
            Names.LoadDictionary(Path.Combine(Packs, "string_hash_dictionary.txt"));
            var ix = new PackIndex(File.ReadAllBytes(Index));
            foreach (var l in ix.Rows) parents[l.Name] = l.Parents;
            var files = Directory.GetFiles(Packs, "*.PCPACK").OrderBy(f => f, StringComparer.OrdinalIgnoreCase).ToArray();
            var dirs = new Pack[files.Length];
            Parallel.For(0, files.Length, i => { try { dirs[i] = Pack.LoadDirectory(files[i]); } catch (ToolException) { } });
            foreach (var d in dirs.Where(x => x != null))
            {
                PackNames.Add(d.Name);
                Note(skeletons, d, Tl.Skeleton); Note(textures, d, Tl.Texture); Note(meshes, d, Tl.MeshFile);
            }
        }
        static void Note(Dictionary<uint, List<string>> map, Pack p, Tl t)
        {
            foreach (var e in p.Table(t))
            {
                if (e.Size == 0) continue;
                if (!map.TryGetValue(e.Hash, out var l)) map[e.Hash] = l = new List<string>();
                l.Add(p.Name);
            }
        }

        /// <summary>A pack of the game by its name, or any .PCPACK file by its path.</summary>
        public string PathOf(string pack) => pack.EndsWith(".PCPACK", StringComparison.OrdinalIgnoreCase) ? pack : Path.Combine(Packs, pack + ".PCPACK");
        public Pack Open(string pack)
        {
            lock (cache)
            {
                if (cache.TryGetValue(pack, out var p)) return p;
                if (cache.Count > 12) cache.Clear();
                return cache[pack] = Pack.Load(PathOf(pack));
            }
        }
        public void Forget() { lock (cache) cache.Clear(); }

        public IEnumerable<string> PacksWithMesh(uint file) => meshes.TryGetValue(file, out var l) ? l : new List<string>();
        public IEnumerable<string> PacksWithBones => skeletons.Keys.SelectMany(PacksWithMesh).Distinct().OrderBy(x => x, StringComparer.OrdinalIgnoreCase);

        /// <summary>The order the game looks in: the pack, then the packs it depends on. Anything else is a last resort.</summary>
        byte[] Look(Dictionary<uint, List<string>> map, Tl type, Pack from, uint hash, out string provider)
        {
            provider = from.Name;
            var own = from.Find(type, hash);
            if (own != null) return from.Data(own);
            if (!map.TryGetValue(hash, out var where)) return null;
            var order = new List<string>();
            var next = new Queue<string>(parents.TryGetValue(from.Name, out var ps) ? ps : new string[0]);
            while (next.Count > 0) { var n = next.Dequeue(); if (order.Contains(n)) continue; order.Add(n); if (parents.TryGetValue(n, out var q)) foreach (var x in q) next.Enqueue(x); }
            var pick = order.FirstOrDefault(o => where.Contains(o, StringComparer.OrdinalIgnoreCase)) ?? where[0];
            var p = Open(pick);
            provider = p.Name;
            var e = p.Find(type, hash);
            return e == null ? null : p.Data(e);
        }
        public byte[] Skeleton(Pack from, uint hash) => Look(skeletons, Tl.Skeleton, from, hash, out _);
        public bool HasSkeleton(uint hash) => skeletons.ContainsKey(hash);
        public IEnumerable<string> PacksWithTexture(uint hash) => textures.TryGetValue(hash, out var l) ? l : new List<string>();
        public byte[] Texture(Pack from, uint hash) => Texture(from, hash, out _);
        // Keep the source of the actual bytes, including shared banks. The model's pack may be different.
        public byte[] Texture(Pack from, uint hash, out string provider)
        {
            provider = null;
            return hash == 0 ? null : Look(textures, Tl.Texture, from, hash, out provider);
        }

        public static List<ModelInfo> Models(Pack p)
        {
            var r = new List<ModelInfo>();
            foreach (var f in p.Table(Tl.MeshFile))
            {
                if (f.Size == 0) continue;
                var m = MeshFile.Parse(p.Data(f));
                foreach (var x in m.Meshes)
                    r.Add(new ModelInfo
                    {
                        Pack = p.Name, File = f.Hash, Mesh = x.Index, Name = x.Name, Bones = x.BoneCount, Lods = x.LodCount, Vertices = x.Sections.Sum(s => s.VertexCount),
                        Triangles = x.Sections.Sum(s => s.Primitive == 4 ? s.IndexCount / 3 : Math.Max(0, s.IndexCount - 2)), Importable = x.Sections.Any(MeshFile.CanImport)
                    });
            }
            return r;
        }

    }

    // Solo se leen las dependencias de la tabla del juego.
    public sealed class PackIndex
    {
        public sealed class Row { public string Name; public int At; public uint Size; public string[] Parents; }
        public readonly List<Row> Rows = new List<Row>();
        readonly int maps, mapBytes;
        enum Slot { Start = 0, Hero = 1, Language = 2, Mission = 3, Common = 4, Strip = 5, District = 6 }

        public PackIndex(byte[] d)
        {
            uint[] v = { 14, 589, 301, 585, 277 };
            for (int i = 0; i < 5; i++) if (Bin.U32(d, i * 4) != v[i]) throw new ToolException(L.T("amalga_PC.PAK is not the one of the known PC version."));
            int at = Bin.I32(d, 0x1C), bytes = Bin.I32(d, 0x20), pre = Bin.I32(d, 0x2C);
            maps = Bin.I32(d, 0x24); mapBytes = Bin.I32(d, 0x28);
            if (mapBytes % 0x90 != 0 || maps + mapBytes > d.Length) throw new ToolException(L.T("amalga_PC.PAK is damaged."));
            var byHash = new Dictionary<uint, string>();
            for (int r = at; r < at + bytes; r += 0x50)
            {
                int n = 0;
                while (n < 32 && d[r + 0x30 + n] != 0) n++;
                var row = new Row { At = r, Name = System.Text.Encoding.ASCII.GetString(d, r + 0x30, n), Size = Bin.U32(d, r + 12) };
                Rows.Add(row);
                byHash[Bin.U32(d, r)] = row.Name;
            }
            foreach (var r in Rows)
                r.Parents = Enumerable.Range(Bin.I32(d, r.At + 0x20), Bin.I32(d, r.At + 0x24)).Select(k => byHash.TryGetValue(Bin.U32(d, pre + k * 8), out var s) ? s : "").Where(s => s != "").ToArray();
        }
    }
}
