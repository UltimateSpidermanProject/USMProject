// Read classic TexMod packages in memory. No archive path is ever extracted.
// Format reference: https://github.com/Depth118/retex/blob/main/docs/texmod-format.md
using ICSharpCode.SharpZipLib.Checksum;
using ICSharpCode.SharpZipLib.Encryption;
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using UsmModTool.Core;

namespace UsmModTool
{
    // TPF uses the 32-bit ZIP directory, one standard format credential and
    // a package-wide byte mask. Only the classic TexMod format is supported.
    internal sealed class TexModArchive
    {
        sealed class Entry
        {
            internal int Start, Length, Size, Method, Check;
            internal uint Crc;
        }
        readonly Dictionary<string, Entry> entries = new Dictionary<string, Entry>(StringComparer.OrdinalIgnoreCase);
        readonly byte[] data;
        internal IEnumerable<string> Files => entries.Keys;
        internal string Comment { get; }
        static readonly byte[] FormatKey = PkzipClassic.GenerateKeys(new byte[] {
            0x73,0x2a,0x63,0x7d,0x5f,0x0a,0xa6,0xbd,0x7d,0x65,0x7e,0x67,0x61,0x2a,
            0x7f,0x7f,0x74,0x61,0x67,0x5b,0x60,0x70,0x45,0x74,0x5c,0x22,0x74,0x5d,
            0x6e,0x6a,0x73,0x41,0x77,0x6e,0x46,0x47,0x77,0x49,0x0c,0x4b,0x46,0x6f
        });

        static void Require(bool ok)
        {
            if (!ok) throw new InvalidDataException(L.T("Invalid or unsupported TexMod package."));
        }
        int Short(int p) => Bin.U16(data, p);
        int Number(int p) => Bin.I32(data, p);
        internal TexModArchive(string file)
        {
            data = Safe.Load(file, Safe.Budget);
            Require(data.Length >= 22);
            bool classic = Number(0) != 0x04034b50;
            if (classic)
                for (int i = 0; i < data.Length; ++i) data[i] ^= (byte)((i & 1) == 0 ? 0xa4 : 0x3f);
            Require(Number(0) == 0x04034b50);
            int end = data.Length - 22, low = Math.Max(0, end - 65535);
            for (; end >= low; --end)
                if (Number(end) == 0x06054b50 && end + 22 + Short(end + 20) == data.Length) break;
            Require(end >= low && Number(end + 4) == 0);
            int count = Short(end + 10), directory = Number(end + 16);
            Require(count > 0 && count <= 1024 && count == Short(end + 8) &&
                    directory >= 0 && directory <= end && Number(end + 12) == end - directory);
            Comment = TexMod.Text(data, end + 22, Short(end + 20));
            int pos = directory;
            long total = 0;
            var regions = new List<(int start,int end)>();
            for (int i = 0; i < count; ++i)
            {
                Require(pos <= end - 46 && Number(pos) == 0x02014b50 && Short(pos + 34) == 0);
                int flags = Short(pos + 8), method = Short(pos + 10), local = Number(pos + 42);
                int n = Short(pos + 28), next = pos + 46 + n + Short(pos + 30) + Short(pos + 32);
                Require(n > 0 && n <= 512 && next <= end && (flags & ~0x080f) == 0 && (method == 0 || method == 8));
                bool encrypted = (flags & 1) != 0;
                Require(!encrypted || classic);
                var encoding = (flags & 2048) != 0 ? Json.Utf8 : Encoding.GetEncoding(1252);
                string path = encoding.GetString(data, pos + 46, n).Replace('\\','/');
                Require(local >= 0 && local <= directory - 30 && Number(local) == 0x04034b50 &&
                        Short(local + 6) == flags && Short(local + 8) == method && Short(local + 26) == n);
                int start = local + 30 + n + Short(local + 28);
                int size = Number(pos + 24), length = Number(pos + 20);
                Require(start <= directory && length >= 0 && length <= directory - start && size >= 0 &&
                        size <= 64 * Safe.MiB && (total += size) <= Safe.Budget);
                for (int j = 0; j < n; ++j) Require(data[local + 30 + j] == data[pos + 46 + j]);
                regions.Add((local,start + length));
                if (path.EndsWith("/",StringComparison.Ordinal))
                {
                    Require(size == 0);
                    Safe.Relative(path.Substring(0, path.Length - 1));
                }
                else
                {
                    path = Safe.Relative(path);
                    Json.Check(!entries.ContainsKey(path), L.F("Repeated file “{0}”.", path));
                    uint crc = Bin.U32(data, pos + 16);
                    entries.Add(path, new Entry {
                        Start = start, Length = length, Size = size, Crc = crc, Method = method,
                        Check = !encrypted ? -1 : (flags & 8) != 0 ? Short(pos + 12) >> 8 : (int)(crc >> 24)
                    });
                }
                pos = next;
            }
            Require(pos == end);
            int previous = 0;
            foreach (var region in regions.OrderBy(r => r.start))
            {
                Require(region.start >= previous);
                previous = region.end;
            }
        }

        internal byte[] Read(string path, int max)
        {
            Json.Check(entries.TryGetValue(path, out var e) && e.Size > 0 && e.Size <= max,
                       L.F("The file “{0}” is missing or too big.", path));
            byte[] buffer = data;
            int start = e.Start, length = e.Length;
            if (e.Check >= 0)
            {
                Require(length > 12 && length <= 65 * Safe.MiB);
                using (var codec = new PkzipClassicManaged())
                using (var reader = codec.CreateDecryptor(FormatKey, null))
                    buffer = reader.TransformFinalBlock(data, start, length);
                Require(buffer.Length == length && buffer[11] == e.Check);
                start = 12;
                length -= 12;
            }
            byte[] bytes;
            using (var source = new MemoryStream(buffer, start, length, false))
            {
                if (e.Method == 0) bytes = Safe.Bytes(source, e.Size);
                else using (var decoded = new DeflateStream(source, CompressionMode.Decompress))
                    bytes = Safe.Bytes(decoded, e.Size);
            }
            var crc = new Crc32();
            crc.Update(bytes);
            Require(crc.Value == e.Crc);
            return bytes;
        }
    }
}
