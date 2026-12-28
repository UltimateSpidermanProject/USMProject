// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace UsmModTool.Core
{
    /// <summary>One animation of the game and where it is.</summary>
    public sealed class Clip
    {
        public string Name, Pack, Bank;
        public uint Skeleton;
        public int Index, Frames;
        public float Seconds;
        public bool Loops;
        internal long At; internal int Size;
        public override string ToString() => Name;
    }

    /// <summary>A clip ready to draw: for every frame, how each bone moves the mesh away from its rest pose (game space, row vectors).</summary>
    public sealed class Pose
    {
        public int Frames, Bones;
        public float Seconds;
        public float[] Matrices;
        public Mat At(int frame, int bone) { var m = new float[16]; Array.Copy(Matrices, (frame * Bones + bone) * 16, m, 0, 16); return new Mat(m); }
    }

    /// <summary>The animations of the whole game. usm_anim.dll (the decoder of USMProject, sources in src/Anim) reads the compressed data.</summary>
    public sealed class Animations
    {
        const string Dll = "usm_anim.dll";
        [StructLayout(LayoutKind.Sequential)]
        struct Raw { [MarshalAs(UnmanagedType.ByValArray, SizeConst = 28)] public byte[] Name; public uint Hash, Skeleton, Version, Frames; public float Seconds; public uint Loops; }
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)] static extern int usma_clips(byte[] bank, int size, [Out] Raw[] o, int room);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)] static extern IntPtr usma_shared(uint model);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        static extern IntPtr usma_open(byte[] bank, int bankSize, int clip, byte[] skeleton, int skeletonSize, byte[] source, int sourceSize, byte[] mesh, int meshSize, int meshIndex, out int error);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)] static extern void usma_info(IntPtr p, out int frames, out int bones, out float seconds, out int roots);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)] static extern void usma_read(IntPtr p, [Out] float[] matrices, [Out] float[] root);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)] static extern void usma_close(IntPtr p);

        readonly Game game;
        readonly Dictionary<uint, List<Clip>> of = new Dictionary<uint, List<Clip>>();
        public int Count => of.Values.Sum(l => l.Count);

        /// <summary>Reads every animation bank of the game once (the packs repeat many of them).</summary>
        public Animations(Game game)
        {
            this.game = game;
            var seen = new HashSet<string>();
            var banks = new List<(string Pack, Entry E, long At)>();
            foreach (var n in game.PackNames)
            {
                Pack d;
                try { d = Pack.LoadDirectory(game.PathOf(n)); } catch (ToolException) { continue; }
                foreach (var e in d.Table(Tl.AnimFile)) if (e.Size > 0 && seen.Add(e.Hash + "/" + e.Size)) banks.Add((n, e, d.PayloadAt + e.Offset));
            }
            var found = new List<Clip>[banks.Count];
            Parallel.For(0, banks.Count, new ParallelOptions { MaxDegreeOfParallelism = 4 }, i =>
            {
                var b = banks[i];
                var data = Read(b.Pack, b.At, (int)b.E.Size);
                var raw = new Raw[Math.Max(0, usma_clips(data, data.Length, null, 0))];
                if (raw.Length == 0) return;
                usma_clips(data, data.Length, raw, raw.Length);
                found[i] = raw.Select((r, k) => new Clip
                {
                    Name = Encoding.ASCII.GetString(r.Name).TrimEnd('\0'), Pack = b.Pack, Bank = Names.Of(b.E.Hash), Skeleton = r.Skeleton, Index = k,
                    Frames = (int)Math.Min(r.Frames, 100000), Seconds = r.Seconds, Loops = r.Loops != 0, At = b.At, Size = (int)b.E.Size
                }).Where(c => c.Frames > 0).ToList();
            });
            foreach (var c in found.Where(f => f != null).SelectMany(f => f))
            {
                if (!of.TryGetValue(c.Skeleton, out var l)) of[c.Skeleton] = l = new List<Clip>();
                l.Add(c);
            }
        }

        byte[] Read(string pack, long at, int size)
        {
            using (var f = new FileStream(game.PathOf(pack), FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16))
            {
                f.Position = at;
                var d = new byte[size];
                for (int n = 0; n < size;) { int k = f.Read(d, n, size - n); if (k <= 0) throw new ToolException(L.F("The file is cut short: {0}", pack)); n += k; }
                return d;
            }
        }

        /// <summary>
        /// The clips a character can play: its own, the ones of the rig its kind borrows (gangs, passers-by) and, for Spider-Man's suits,
        /// Spider-Man's.
        /// </summary>
        public List<Clip> For(uint model)
        {
            var sources = new List<uint> { model };
            void Shared(uint m) { var name = Marshal.PtrToStringAnsi(usma_shared(m)); if (!string.IsNullOrEmpty(name)) sources.Add(Names.Hash(name)); }
            Shared(model);
            foreach (var k in Kin) if (Names.Hash(k[0]) == model) { sources.Add(Names.Hash(k[1])); Shared(Names.Hash(k[1])); }
            // Many packs repeat the same clip.
            return sources.Distinct().SelectMany(s => of.TryGetValue(s, out var l) ? l : new List<Clip>())
                .GroupBy(c => c.Name.ToLowerInvariant() + "/" + c.Frames + "/" + c.Seconds).Select(g => g.First())
                .OrderBy(c => c.Name, StringComparer.OrdinalIgnoreCase).ThenBy(c => c.Pack, StringComparer.OrdinalIgnoreCase).ToList();
        }
        static readonly string[][] Kin =
        {
            new[] { "arachno_man", "ultimate_spiderman" }, new[] { "usm_blacksuit", "ultimate_spiderman" }, new[] { "usm_wrestling", "ultimate_spiderman" }, new[] { "peter_parker", "ultimate_spiderman" },
            new[] { "peter_hooded", "ultimate_spiderman" }, new[] { "venom_spider", "venom" }, new[] { "gmu_cop_thin_igc", "gmu_cop_thin" }, new[] { "gmu_lab_fem_v09", "gmu_medic_fem" }
        };

        /// <summary>Null when this mesh cannot play the clip.</summary>
        public Pose Open(Clip clip, Pack pack, uint file, byte[] mesh, int meshIndex)
        {
            var skeleton = game.Skeleton(pack, file);
            if (skeleton == null) return null;
            var source = clip.Skeleton == file ? null : game.Skeleton(pack, clip.Skeleton);
            var bank = Read(clip.Pack, clip.At, clip.Size);
            var p = usma_open(bank, bank.Length, clip.Index, skeleton, skeleton.Length, source, source?.Length ?? 0, mesh, mesh.Length, meshIndex, out _);
            if (p == IntPtr.Zero) return null;
            try
            {
                usma_info(p, out int frames, out int bones, out float seconds, out int roots);
                var pose = new Pose { Frames = frames, Bones = bones, Seconds = seconds, Matrices = new float[frames * bones * 16] };
                usma_read(p, pose.Matrices, new float[Math.Max(1, roots) * 16]);
                return pose;
            }
            finally { usma_close(p); }
        }
    }
}
