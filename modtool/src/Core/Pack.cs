// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace UsmModTool.Core
{
    public enum Tl { Texture = 1, MeshFile = 2, Mesh = 3, MorphFile = 4, Morph = 5, MaterialFile = 6, Material = 7, AnimFile = 8, Anim = 9, SceneAnim = 10, Skeleton = 11 }

    public sealed class Entry
    {
        public uint Hash, Size, Offset;
        /// <summary>Generic key type (6 texture, 21 mesh file...) or Tl type.</summary>
        public uint Type;
    }

    /// <summary>
    /// A PC .PCPACK: header (0x30), a serialized resource directory and the payload.
    /// Everything can be edited and written back; an untouched pack is written byte for byte.
    ///
    /// The game binary-searches every table, so they stay sorted: generic rows by (type, hash) and the
    /// others by hash. Offsets are relative to the end of the directory.
    /// </summary>
    public sealed class Pack
    {
        const int DirAt = 0x30, ObjAt = 0x40, ObjSize = 0x2BC, TypeStart = 0x8C, TypeCount = TypeStart + 70 * 4;
        const uint GenericTexture = 6, GenericMeshFile = 21;
        static readonly int[] Stride = { 4, 16, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 32, 12 };
        static readonly int[] Alignment = { 4, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 4 };

        public string Path = "";
        public string Name => System.IO.Path.GetFileNameWithoutExtension(Path);
        byte[] head;            // header, mash header and directory object
        byte[] parents;
        byte[] gap;             // bytes between the end of the directory and the payload (18 packs have some)
        public readonly List<Entry> Generic = new List<Entry>();
        public readonly List<Entry>[] Tables = new List<Entry>[12];
        public byte[] Payload;
        /// <summary>Where the payload starts in the file.</summary>
        public int PayloadAt;

        public static Pack Load(string path)
        {
            var p = Parse(File.ReadAllBytes(path));
            p.Path = path;
            return p;
        }

        /// <summary>Reads only the directory: enough to list what is inside.</summary>
        public static Pack LoadDirectory(string path)
        {
            using (var f = File.OpenRead(path))
            {
                var h = new byte[0x30];
                if (f.Read(h, 0, h.Length) != h.Length) throw new ToolException(L.F("This is not a PC PCPACK: {0}", path));
                CheckVersion(h);
                int end = Bin.I32(h, 0x1C);
                if (end < ObjAt + ObjSize || end > f.Length || end > 64 << 20) throw new ToolException(L.F("The pack directory is damaged: {0}", path));
                var d = new byte[end];
                f.Position = 0;
                for (int n = 0; n < end;) { int k = f.Read(d, n, end - n); if (k <= 0) throw new ToolException(L.F("The file is cut short: {0}", path)); n += k; }
                var p = Parse(d);
                p.Path = path;
                p.Payload = null;
                return p;
            }
        }

        static void CheckVersion(byte[] d)
        {
            uint[] v = { 14, 589, 301, 585, 277 };
            if (d.Length < 0x30) throw new ToolException(L.F("This is not a PC PCPACK: {0}", ""));
            for (int i = 0; i < 5; i++) if (Bin.U32(d, i * 4) != v[i]) throw new ToolException(L.T("This is not a PCPACK of the PC version of the game."));
            if (Bin.U32(d, 0x18) != DirAt) throw new ToolException(L.T("Unknown PCPACK header."));
        }

        public static Pack Parse(byte[] d)
        {
            CheckVersion(d);
            var p = new Pack { head = Bin.Slice(d, 0, ObjAt + ObjSize) };
            int payload = Bin.I32(d, 0x1C), mashEnd = DirAt + Bin.I32(d, DirAt + 8);
            if (Bin.U32(d, DirAt) != SafetyKey(p.head)) throw new ToolException(L.T("The check key of the pack directory does not match."));
            if (mashEnd > payload || payload > d.Length) throw new ToolException(L.F("The pack directory is damaged: {0}", ""));
            int at = Bin.Align(ObjAt + ObjSize, 8);
            for (int v = 0; v < 15; v++)
            {
                int n = Bin.U16(d, ObjAt + v * 8 + 4);
                at = Bin.Align(at, Alignment[v]);
                if (at + n * Stride[v] > mashEnd) throw new ToolException(L.F("The pack directory is damaged: {0}", ""));
                if (v == 0) p.parents = Bin.Slice(d, at, n * 4);
                else if (v >= 13) { if (n != 0) throw new ToolException(L.T("This pack uses resource groups that the tool does not know.")); }
                else
                {
                    var list = v == 1 ? p.Generic : p.Tables[v - 1] = new List<Entry>(n);
                    for (int i = 0; i < n; i++)
                    {
                        int r = at + i * Stride[v];
                        uint a = Bin.U32(d, r), b = Bin.U32(d, r + 4), c = Bin.U32(d, r + 8);
                        list.Add(v == 1 ? new Entry { Hash = a, Type = b, Offset = c, Size = Bin.U32(d, r + 12) }
                                        : new Entry { Hash = a, Type = b & 255, Size = b >> 8, Offset = c });
                    }
                }
                at = Bin.Align(at + n * Stride[v], 4);
            }
            p.PayloadAt = payload;
            p.gap = Bin.Slice(d, mashEnd, payload - mashEnd);
            p.Payload = Bin.Slice(d, payload, d.Length - payload);
            return p;
        }

        static uint SafetyKey(byte[] h)
        {
            uint f4 = Bin.U32(h, DirAt + 4), f8 = Bin.U32(h, DirAt + 8), cls = Bin.U16(h, DirAt + 12), e = Bin.U16(h, DirAt + 14);
            return unchecked((f8 + 0x7BADBA5Du - (f4 & 0x0FFFFFFF) + cls + e) & 0x0FFFFFFF | 0x70000000);
        }

        public byte[] Write()
        {
            var h = (byte[])head.Clone();
            // Row numbers of each generic type: first row and count.
            Array.Clear(h, ObjAt + TypeStart, 140 * 4);
            for (int i = 0; i < Generic.Count; i++)
            {
                int t = (int)Generic[i].Type;
                if (t >= 70) throw new ToolException(L.T("Resource type out of range."));
                if (Bin.U32(h, ObjAt + TypeCount + t * 4) == 0) Bin.Put(h, ObjAt + TypeStart + t * 4, (uint)i);
                Bin.Put(h, ObjAt + TypeCount + t * 4, Bin.U32(h, ObjAt + TypeCount + t * 4) + 1);
            }
            var o = new MemoryStream();
            void Pad(int a) { while (o.Length % a != 0) o.WriteByte(0xE3); }
            void Word(uint v) { o.WriteByte((byte)v); o.WriteByte((byte)(v >> 8)); o.WriteByte((byte)(v >> 16)); o.WriteByte((byte)(v >> 24)); }
            o.Write(h, 0, h.Length);
            Pad(8);
            for (int v = 0; v < 15; v++)
            {
                Pad(Alignment[v]);
                int n = 0;
                if (v == 0) { o.Write(parents, 0, parents.Length); n = parents.Length / 4; }
                else if (v < 13)
                {
                    var list = v == 1 ? Generic : Tables[v - 1];
                    n = list.Count;
                    foreach (var e in list)
                    {
                        Word(e.Hash);
                        if (v == 1) { Word(e.Type); Word(e.Offset); Word(e.Size); }
                        else { if (e.Size > 0xFFFFFF) throw new ToolException("Un recurso supera el máximo de 16 MB del formato."); Word(e.Size << 8 | e.Type); Word(e.Offset); }
                    }
                }
                if (n > 65535) throw new ToolException("Demasiados recursos en el pack.");
                Bin.Put16(h, ObjAt + v * 8 + 4, (ushort)n);
                Pad(4);
            }
            Pad(16);
            int mashEnd = (int)o.Length;
            o.Write(gap, 0, gap.Length);
            int payload = (int)o.Length;
            o.Write(Payload, 0, Payload.Length);
            while (o.Length % 2048 != 0) o.WriteByte(0);
            Bin.Put(h, 0x1C, (uint)payload);
            Bin.Put(h, DirAt + 8, (uint)(mashEnd - DirAt));
            Bin.Put(h, DirAt, SafetyKey(h));
            var result = o.ToArray();
            Buffer.BlockCopy(h, 0, result, 0, h.Length);
            return result;
        }

        public Pack Clone()
        {
            var p = Parse(Write());
            p.Path = Path;
            return p;
        }

        public List<Entry> Table(Tl t) => Tables[(int)t];
        public Entry Find(Tl t, uint hash) => Table(t).FirstOrDefault(e => e.Hash == hash && (e.Size != 0 || t == Tl.Mesh || t == Tl.Material));
        public byte[] Data(Entry e) => Bin.Slice(Payload, (int)e.Offset, (int)e.Size);

        IEnumerable<Entry> All() => Tables.Where(t => t != null).SelectMany(t => t).Concat(Generic);

        /// <summary>
        /// Swaps the bytes of one resource and moves everything behind it. Resources shared by two names
        /// (texture + generic row) are the same bytes, so both rows follow.
        /// </summary>
        void Replace(Entry target, byte[] data)
        {
            uint start = target.Offset, oldEnd = target.Offset + target.Size;
            var same = All().Where(e => e.Offset == start && e.Size == target.Size && target.Size != 0).ToList();
            foreach (var e in All())
                if (e.Size != 0 && !same.Contains(e) && e.Offset < oldEnd && e.Offset + e.Size > start)
                    throw new ToolException("El recurso " + Names.Of(target.Hash) + " comparte bytes con otro y no se puede reemplazar.");
            // Keep the alignment of what follows.
            int room = (int)Math.Min((long)Payload.Length, NextOffset(oldEnd)) - (int)start;
            int need = data.Length;
            int delta = 0;
            if (need > room || room - need >= 128) { delta = need - room; delta = delta >= 0 ? Bin.Align(delta, 128) : -(-delta / 128 * 128); }
            var o = new byte[Payload.Length + delta];
            Buffer.BlockCopy(Payload, 0, o, 0, (int)start);
            Buffer.BlockCopy(data, 0, o, (int)start, need);
            Buffer.BlockCopy(Payload, (int)start + room, o, (int)start + room + delta, Payload.Length - (int)start - room);
            Payload = o;
            foreach (var e in All()) if (e.Offset >= start + room) e.Offset = (uint)(e.Offset + delta);
            foreach (var e in same) e.Size = (uint)need;
        }

        long NextOffset(uint end)
        {
            long next = Payload.Length;
            foreach (var e in All()) if (e.Offset >= end && e.Offset < next) next = e.Offset;
            return next;
        }

        /// <summary>
        /// Replaces a mesh file. The pack also lists each mesh and material inside it by address, so those rows are rebuilt.
        /// </summary>
        public void ReplaceMeshFile(Entry file, MeshFile mesh)
        {
            uint a = file.Offset, b = file.Offset + file.Size;
            Table(Tl.Mesh).RemoveAll(e => e.Offset >= a && e.Offset < b);
            Table(Tl.Material).RemoveAll(e => e.Offset >= a && e.Offset < b);
            Replace(file, mesh.Data);
            foreach (var m in mesh.Meshes) Insert(Table(Tl.Mesh), new Entry { Hash = m.NameHash, Type = (uint)Tl.Mesh, Offset = file.Offset + (uint)m.At });
            foreach (var m in mesh.Materials) Insert(Table(Tl.Material), new Entry { Hash = m.NameHash, Type = (uint)Tl.Material, Offset = file.Offset + (uint)m.At });
        }

        static void Insert(List<Entry> list, Entry e)
        {
            int i = 0;
            while (i < list.Count && (list[i].Type < e.Type || list[i].Type == e.Type && list[i].Hash <= e.Hash)) i++;
            list.Insert(i, e);
        }

        /// <summary>Adds a texture or replaces the one with that name.</summary>
        public void SetTexture(uint hash, byte[] dds)
        {
            var old = Find(Tl.Texture, hash);
            if (old != null) { Replace(old, dds); return; }
            // The last bytes of the payload are padding up to a sector; new data goes after the last resource.
            uint end = 0;
            foreach (var e in All()) end = Math.Max(end, e.Offset + e.Size);
            int at = Bin.Align((int)end, 128);
            var o = new byte[at + dds.Length];
            Buffer.BlockCopy(Payload, 0, o, 0, Math.Min(Payload.Length, at));
            Buffer.BlockCopy(dds, 0, o, at, dds.Length);
            Payload = o;
            Insert(Table(Tl.Texture), new Entry { Hash = hash, Type = (uint)Tl.Texture, Offset = (uint)at, Size = (uint)dds.Length });
            Insert(Generic, new Entry { Hash = hash, Type = GenericTexture, Offset = (uint)at, Size = (uint)dds.Length });
        }

        /// <summary>Takes a texture added by the tool out of the pack.</summary>
        public void RemoveTexture(uint hash)
        {
            var e = Find(Tl.Texture, hash);
            if (e == null) return;
            Replace(e, new byte[0]);
            Table(Tl.Texture).RemoveAll(x => x.Hash == hash);
            Generic.RemoveAll(x => x.Type == GenericTexture && x.Hash == hash);
        }

        /// <summary>Structural check used by the tests and before saving.</summary>
        public void Validate()
        {
            for (int t = 1; t < 12; t++)
                for (int i = 0; i < Tables[t].Count; i++)
                {
                    var e = Tables[t][i];
                    if ((long)e.Offset + e.Size > Payload.Length) throw new ToolException("Recurso fuera del pack: " + Names.Of(e.Hash));
                    if (i > 0 && Tables[t][i - 1].Hash > e.Hash && t != (int)Tl.MorphFile) throw new ToolException("Tabla de recursos desordenada.");
                }
            for (int i = 0; i < Generic.Count; i++)
            {
                var e = Generic[i];
                if ((long)e.Offset + e.Size > Payload.Length) throw new ToolException("Recurso fuera del pack: " + Names.Of(e.Hash));
                if (i > 0 && (Generic[i - 1].Type > e.Type || Generic[i - 1].Type == e.Type && Generic[i - 1].Hash > e.Hash)) throw new ToolException("Tabla de recursos desordenada.");
            }
            foreach (var f in Table(Tl.MeshFile))
            {
                if (f.Size == 0) continue;
                if (!Generic.Any(g => g.Type == GenericMeshFile && g.Hash == f.Hash && g.Offset == f.Offset && g.Size == f.Size)) throw new ToolException("Malla sin su fila genérica: " + Names.Of(f.Hash));
                var mesh = MeshFile.Parse(Data(f));
                foreach (var m in mesh.Meshes) if (!Table(Tl.Mesh).Any(e => e.Hash == m.NameHash && e.Offset == f.Offset + m.At)) throw new ToolException("Malla fuera del índice: " + m.Name);
                foreach (var m in mesh.Materials) if (!Table(Tl.Material).Any(e => e.Hash == m.NameHash && e.Offset == f.Offset + m.At)) throw new ToolException("Material fuera del índice: " + m.Name);
            }
        }
    }
}
