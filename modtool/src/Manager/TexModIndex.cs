using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using UsmModTool.Core;

namespace UsmModTool
{
    // TexMod identifies a texture by the contents of its top surface. The
    // engine addresses it by resource name and, optionally, a pack name.
    internal sealed class TexModIndex
    {
        internal sealed class Match
        {
            internal string Target, Pack;
            internal string[] Packs;
            internal int Width, Height;
        }

        sealed class Surface
        {
            internal uint Id, Resource;
            internal string Pack;
            internal int Width, Height;
        }

        readonly Dictionary<uint, List<Match>> matches = new Dictionary<uint, List<Match>>();
        internal int PackCount { get; private set; }
        internal int TextureCount { get; private set; }
        internal List<Match> Lookup(uint id) =>
            matches.TryGetValue(id, out var rows) ? new List<Match>(rows) : new List<Match>();

        static readonly uint[] Table = MakeTable();
        static uint[] MakeTable()
        {
            var table = new uint[256];
            for (uint i = 0; i < table.Length; ++i)
            {
                uint n = i;
                for (int bit = 0; bit < 8; ++bit)
                    n = (n >> 1) ^ ((n & 1) != 0 ? 0xedb88320u : 0u);
                table[i] = n;
            }
            return table;
        }

        // Reflected CRC-32, without the conventional final complement.
        internal static uint Checksum(byte[] bytes, int offset, int count)
        {
            if (bytes == null) throw new ArgumentNullException(nameof(bytes));
            if (offset < 0 || offset > bytes.Length) throw new ArgumentOutOfRangeException(nameof(offset));
            if (count < 0 || count > bytes.Length - offset) throw new ArgumentOutOfRangeException(nameof(count));
            uint crc = uint.MaxValue;
            int end = offset + count;
            for (int i = offset; i < end; ++i)
                crc = (crc >> 8) ^ Table[(crc ^ bytes[i]) & 255];
            return crc;
        }

        static uint PaletteChecksum(byte[] bytes, int palette, int pixels)
        {
            // DDS P8 carries a 256-entry RGBA palette. D3D's A8R8G8B8
            // surface stores its expanded pixels in B, G, R, A byte order.
            uint crc = uint.MaxValue;
            int start = palette + 1024;
            for (int i = start; i < start + pixels; ++i)
            {
                int color = palette + 4 * bytes[i];
                crc = (crc >> 8) ^ Table[(crc ^ bytes[color + 2]) & 255];
                crc = (crc >> 8) ^ Table[(crc ^ bytes[color + 1]) & 255];
                crc = (crc >> 8) ^ Table[(crc ^ bytes[color]) & 255];
                crc = (crc >> 8) ^ Table[(crc ^ bytes[color + 3]) & 255];
            }
            return crc;
        }

        static Surface ReadSurface(byte[] data, int length)
        {
            // Some resources have a prefix. Stay within this one directory
            // entry, including when a previous texture used a larger buffer.
            int at = 0;
            while (at <= length - 128)
            {
                at = Array.IndexOf(data, (byte)'D', at, length - 127 - at);
                if (at < 0) return null;
                if (Bin.U32(data, at) != 0x20534444 || Bin.U32(data, at + 4) != 124 ||
                    Bin.U32(data, at + 76) != 32) { ++at; continue; }
                int w = Bin.I32(data, at + 16), h = Bin.I32(data, at + 12);
                if (w < 1 || h < 1 || w > 8192 || h > 8192) return null;
                int pixels = w * h, start = at + 128, available = length - start;
                uint format = Bin.U32(data, at + 84);
                int size;
                var surface = new Surface { Width = w, Height = h };
                switch (format)
                {
                    case 0x31545844: // DXT1
                    case 0x32545844: // DXT2
                    case 0x33545844: // DXT3
                    case 0x34545844: // DXT4
                    case 0x35545844: // DXT5
                        bool bc1 = format == 0x31545844;
                        if (((w + 3) / 4) * ((h + 3) / 4) * (bc1 ? 8 : 16) > available) return null;
                        size = bc1 ? pixels / 2 : pixels;
                        break;
                    case 0:
                        int bits = Bin.I32(data, at + 88);
                        if (bits == 8 && (Bin.U32(data, at + 80) & 0x20) != 0)
                        {
                            if (available < 1024 + pixels) return null;
                            surface.Id = PaletteChecksum(data, start, pixels);
                            return surface;
                        }
                        if (bits != 16 && bits != 32) return null;
                        size = pixels * (bits / 8);
                        break;
                    default: return null;
                }
                if (size <= 0 || size > available) return null;
                surface.Id = Checksum(data, start, size);
                return surface;
            }
            return null;
        }

        static Dictionary<uint, string> ReadNames(string folder, HashSet<uint> wanted, CancellationToken token)
        {
            // Keep the lookup local. Loading an unrelated installation in the
            // viewer must not change a mod being imported in the background.
            var names = new Dictionary<uint, string>();
            string file = Path.Combine(folder, "string_hash_dictionary.txt");
            if (!File.Exists(file)) return names;
            foreach (string line in File.ReadLines(file, Encoding.GetEncoding(1252)))
            {
                token.ThrowIfCancellationRequested();
                int tab = line.IndexOf('\t');
                int start = line.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? 2 : 0;
                if (tab <= start || tab > start + 8 ||
                    !uint.TryParse(line.Substring(start, tab - start), NumberStyles.HexNumber,
                                   CultureInfo.InvariantCulture, out var hash) || !wanted.Contains(hash)) continue;
                string name = line.Substring(tab + 1).Trim();
                if (name.Length > 0 && !name.StartsWith("0x", StringComparison.OrdinalIgnoreCase) &&
                    Change.Resource(name) == hash) names[hash] = name;
            }
            return names;
        }

        internal static TexModIndex Scan(string root, Action<int, int> progress = null, CancellationToken token = default)
        {
            token.ThrowIfCancellationRequested();
            string install = Game.Locate(root);
            if (install == null) throw new ToolException(L.T("The game is not there. Choose the folder that has USM.exe and the Data folder."));
            string folder = Path.Combine(install, @"Data\packs\pc");
            var files = Directory.GetFiles(folder, "*.PCPACK");
            Array.Sort(files, StringComparer.OrdinalIgnoreCase);
            var result = new TexModIndex();
            var surfaces = new List<Surface>();
            byte[] buffer = new byte[0];
            progress?.Invoke(0, files.Length);
            for (int i = 0; i < files.Length; ++i)
            {
                token.ThrowIfCancellationRequested();
                Pack pack = Pack.LoadDirectory(files[i]);
                ++result.PackCount;
                // One reusable buffer, reading just the texture entries in
                // file order. The generic table aliases the same TL1 bytes.
                var entries = pack.Table(Tl.Texture);
                if (entries.Count != 0)
                using (var input = new FileStream(files[i], FileMode.Open, FileAccess.Read, FileShare.Read, 65536, FileOptions.SequentialScan))
                {
                    foreach (var entry in entries.OrderBy(e => e.Offset))
                    {
                        token.ThrowIfCancellationRequested();
                        // Never size a buffer from an unbounded pack entry.
                        if (entry.Size > Safe.Budget) continue;
                        int length = checked((int)entry.Size);
                        if (length < 128) continue;
                        long pos = (long)pack.PayloadAt + entry.Offset;
                        if (pos > input.Length - length) throw new ToolException(L.F("The file is cut short: {0}", files[i]));
                        if (buffer.Length < length) buffer = new byte[length];
                        if (input.Position != pos) input.Position = pos;
                        int read = 0;
                        while (read < length)
                        {
                            int n = input.Read(buffer, read, length - read);
                            if (n == 0) throw new ToolException(L.F("The file is cut short: {0}", files[i]));
                            read += n;
                        }
                        var surface = ReadSurface(buffer, length);
                        if (surface == null) continue;
                        surface.Pack = pack.Name;
                        surface.Resource = entry.Hash;
                        surfaces.Add(surface);
                    }
                }
                progress?.Invoke(i + 1, files.Length);
            }
            token.ThrowIfCancellationRequested();
            result.TextureCount = surfaces.Count;
            var names = ReadNames(folder, new HashSet<uint>(surfaces.Select(s => s.Resource)), token);
            foreach (var target in surfaces.GroupBy(s => s.Resource))
            {
                token.ThrowIfCancellationRequested();
                string name = names.TryGetValue(target.Key, out var text) ? text : "0x" + target.Key.ToString("X8");
                var variants = target.GroupBy(s => new { s.Id, s.Width, s.Height }).ToList();
                foreach (var v in variants)
                {
                    if (!result.matches.TryGetValue(v.Key.Id, out var rows))
                        result.matches.Add(v.Key.Id, rows = new List<Match>());
                    var packs = v.Select(s => s.Pack).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
                    // A wildcard is safe only if this texture has the same
                    // surface everywhere. Other resource names with this
                    // checksum must remain separate choices for the user.
                    if (variants.Count == 1)
                        rows.Add(new Match { Target = name, Pack = "", Packs = packs, Width = v.Key.Width, Height = v.Key.Height });
                    else
                        foreach (var pack in packs)
                            rows.Add(new Match { Target = name, Pack = pack, Packs = new[] { pack }, Width = v.Key.Width, Height = v.Key.Height });
                }
            }
            return result;
        }
    }
}
