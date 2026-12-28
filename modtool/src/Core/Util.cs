// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace UsmModTool.Core
{
    /// <summary>An error the user can act on. Its message is shown as is.</summary>
    public sealed class ToolException : Exception
    {
        public ToolException(string message) : base(message) { }
    }

    public static class Bin
    {
        public static uint U32(byte[] d, int at)
        {
            if (at < 0 || at > d.Length - 4) throw new ToolException(L.F("Damaged file: it was read past its end (0x{0}).", at.ToString("X")));
            return (uint)(d[at] | d[at + 1] << 8 | d[at + 2] << 16 | d[at + 3] << 24);
        }
        public static int I32(byte[] d, int at) => unchecked((int)U32(d, at));
        public static ushort U16(byte[] d, int at)
        {
            if (at < 0 || at > d.Length - 2) throw new ToolException(L.F("Damaged file: it was read past its end (0x{0}).", at.ToString("X")));
            return (ushort)(d[at] | d[at + 1] << 8);
        }
        public static float F32(byte[] d, int at)
        {
            if (at < 0 || at > d.Length - 4) throw new ToolException(L.F("Damaged file: it was read past its end (0x{0}).", at.ToString("X")));
            return BitConverter.ToSingle(d, at);
        }
        public static void Put(byte[] d, int at, uint v)
        {
            d[at] = (byte)v; d[at + 1] = (byte)(v >> 8); d[at + 2] = (byte)(v >> 16); d[at + 3] = (byte)(v >> 24);
        }
        public static void Put(byte[] d, int at, float v) => Buffer.BlockCopy(BitConverter.GetBytes(v), 0, d, at, 4);
        public static void Put16(byte[] d, int at, ushort v) { d[at] = (byte)v; d[at + 1] = (byte)(v >> 8); }
        public static int Align(int v, int a) => (v + a - 1) / a * a;
        public static byte[] Slice(byte[] d, int at, int n)
        {
            if (at < 0 || n < 0 || at > d.Length - n) throw new ToolException(L.F("Damaged file: it was read past its end (0x{0}).", at.ToString("X")));
            var r = new byte[n];
            Buffer.BlockCopy(d, at, r, 0, n);
            return r;
        }
    }

    public static class Names
    {
        /// <summary>The game's string hash: case-insensitive, h = c + 33 * h.</summary>
        public static uint Hash(string s)
        {
            uint h = 0;
            foreach (char ch in s)
            {
                char c = ch >= 'A' && ch <= 'Z' ? (char)(ch + 32) : ch;
                h = unchecked((byte)c + 33u * h);
            }
            return h;
        }
        static Dictionary<uint, string> known = new Dictionary<uint, string>();
        /// <summary>Optional names: string_hash_dictionary.txt ("hash&lt;TAB&gt;text"), when the user has one.</summary>
        public static void LoadDictionary(string path)
        {
            if (!File.Exists(path)) return;
            var map = new Dictionary<uint, string>();
            foreach (var line in File.ReadLines(path, Encoding.GetEncoding(1252)))
            {
                int tab = line.IndexOf('\t');
                if (tab < 3) continue;
                var h = line.Substring(0, tab);
                if (h.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) h = h.Substring(2);
                if (uint.TryParse(h, System.Globalization.NumberStyles.HexNumber, null, out var key)) map[key] = line.Substring(tab + 1).Trim();
            }
            known = map;
        }
        public static void Learn(uint hash, string name) { if (!string.IsNullOrEmpty(name) && Hash(name) == hash) lock (known) known[hash] = name; }
        public static string Of(uint hash) { lock (known) return known.TryGetValue(hash, out var s) ? s : "0x" + hash.ToString("X8"); }
        public static string Safe(string s)
        {
            var b = new StringBuilder();
            foreach (char c in s) b.Append(char.IsLetterOrDigit(c) || c == '_' || c == '-' || c == '.' ? c : '_');
            return b.Length == 0 ? "sin_nombre" : b.ToString();
        }
    }

    public struct V3
    {
        public float X, Y, Z;
        public V3(float x, float y, float z) { X = x; Y = y; Z = z; }
        public static V3 operator +(V3 a, V3 b) => new V3(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
        public static V3 operator -(V3 a, V3 b) => new V3(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
        public static V3 operator *(V3 a, float s) => new V3(a.X * s, a.Y * s, a.Z * s);
        public static float Dot(V3 a, V3 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;
        public static V3 Cross(V3 a, V3 b) => new V3(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);
        public float Len => (float)Math.Sqrt(Dot(this, this));
        public V3 Unit { get { float l = Len; return l > 1e-12f ? this * (1 / l) : new V3(0, 1, 0); } }
    }

    /// <summary>
    /// 4x4 matrix in the game's row-vector convention (v' = v * M, translation in 12..14).
    /// The same 16 numbers read column by column are a glTF matrix.
    /// </summary>
    public sealed class Mat
    {
        public readonly float[] M;
        public Mat() { M = new float[16]; M[0] = M[5] = M[10] = M[15] = 1; }
        public Mat(float[] m) { M = m; }
        public V3 Pos { get => new V3(M[12], M[13], M[14]); set { M[12] = value.X; M[13] = value.Y; M[14] = value.Z; } }
        public static Mat operator *(Mat a, Mat b)
        {
            var r = new float[16];
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
            {
                double s = 0;
                for (int k = 0; k < 4; k++) s += (double)a.M[i * 4 + k] * b.M[k * 4 + j];
                r[i * 4 + j] = (float)s;
            }
            return new Mat(r);
        }
        public V3 Point(V3 v) => new V3(
            v.X * M[0] + v.Y * M[4] + v.Z * M[8] + M[12],
            v.X * M[1] + v.Y * M[5] + v.Z * M[9] + M[13],
            v.X * M[2] + v.Y * M[6] + v.Z * M[10] + M[14]);
        public V3 Dir(V3 v) => new V3(
            v.X * M[0] + v.Y * M[4] + v.Z * M[8],
            v.X * M[1] + v.Y * M[5] + v.Z * M[9],
            v.X * M[2] + v.Y * M[6] + v.Z * M[10]);
        public float Det => V3.Dot(new V3(M[0], M[1], M[2]), V3.Cross(new V3(M[4], M[5], M[6]), new V3(M[8], M[9], M[10])));
        public Mat Inverse()
        {
            V3 x = new V3(M[0], M[1], M[2]), y = new V3(M[4], M[5], M[6]), z = new V3(M[8], M[9], M[10]);
            V3 a = V3.Cross(y, z), b = V3.Cross(z, x), c = V3.Cross(x, y);
            float d = V3.Dot(x, a);
            if (Math.Abs(d) < 1e-12f) throw new ToolException(L.T("A bone or an object has a scale of zero."));
            var r = new Mat(new[] { a.X / d, b.X / d, c.X / d, 0, a.Y / d, b.Y / d, c.Y / d, 0, a.Z / d, b.Z / d, c.Z / d, 0, 0, 0, 0, 1 });
            r.Pos = r.Dir(Pos * -1);
            return r;
        }
        /// <summary>
        /// The game is left-handed and glTF is right-handed: the X axis changes sign on the way out and on the way in,
        /// so "L_" bones stay on the character's left in Blender. This also turns the game's clockwise faces into glTF's.
        /// </summary>
        public Mat Mirror()
        {
            var r = (float[])M.Clone();
            r[1] = -r[1]; r[2] = -r[2]; r[4] = -r[4]; r[8] = -r[8]; r[12] = -r[12];
            return new Mat(r);
        }
        public static Mat Trs(float[] t, float[] q, float[] s)
        {
            float x = q[0], y = q[1], z = q[2], w = q[3];
            return new Mat(new[] {
                (1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0,
                2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0,
                2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0,
                t[0], t[1], t[2], 1 });
        }
        /// <summary>Shortest rotation that takes one direction to another.</summary>
        public static Mat Arc(V3 from, V3 to)
        {
            V3 a = from.Unit, b = to.Unit;
            float d = V3.Dot(a, b);
            if (d > 0.999999f) return new Mat();
            V3 axis = V3.Cross(a, b);
            if (d < -0.999999f) axis = V3.Cross(a, Math.Abs(a.X) < 0.8f ? new V3(1, 0, 0) : new V3(0, 0, 1));
            axis = axis.Unit;
            float half = (float)Math.Acos(Math.Max(-1, Math.Min(1, d))) / 2, sn = (float)Math.Sin(half);
            return Trs(new float[3], new[] { axis.X * sn, axis.Y * sn, axis.Z * sn, (float)Math.Cos(half) }, new[] { 1f, 1f, 1f });
        }
    }
}
