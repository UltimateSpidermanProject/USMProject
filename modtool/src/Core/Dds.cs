// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

namespace UsmModTool.Core
{
    /// <summary>32-bit picture, top row first, bytes B G R A.</summary>
    public sealed class Picture
    {
        public int W, H;
        public byte[] Px;
        public Picture(int w, int h) { W = w; H = h; Px = new byte[w * h * 4]; }

        public static Picture FromBytes(byte[] file)
        {
            if (file.Length > 4 && file[0] == 'D' && file[1] == 'D' && file[2] == 'S') return Dds.Decode(file);
            try { using (var ms = new MemoryStream(file)) using (var b = new Bitmap(ms)) return FromBitmap(b); }
            catch (ArgumentException) { throw new ToolException(L.T("Unsupported image format. Use PNG, JPG, BMP or DDS (DXT1, DXT3, DXT5).")); }
        }
        public static Picture FromBitmap(Bitmap b)
        {
            var p = new Picture(b.Width, b.Height);
            using (var c = new Bitmap(b.Width, b.Height, PixelFormat.Format32bppArgb))
            {
                using (var g = Graphics.FromImage(c)) { g.CompositingMode = CompositingMode.SourceCopy; g.DrawImage(b, new Rectangle(0, 0, b.Width, b.Height)); }
                var d = c.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                for (int y = 0; y < p.H; y++) Marshal.Copy(d.Scan0 + y * d.Stride, p.Px, y * p.W * 4, p.W * 4);
                c.UnlockBits(d);
            }
            return p;
        }
        public Bitmap ToBitmap(bool opaque)
        {
            var b = new Bitmap(W, H, PixelFormat.Format32bppArgb);
            var d = b.LockBits(new Rectangle(0, 0, W, H), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            var px = Px;
            if (opaque) { px = (byte[])Px.Clone(); for (int i = 3; i < px.Length; i += 4) px[i] = 255; }
            for (int y = 0; y < H; y++) Marshal.Copy(px, y * W * 4, d.Scan0 + y * d.Stride, W * 4);
            b.UnlockBits(d);
            return b;
        }
        public byte[] ToPng(bool opaque = false)
        {
            using (var b = ToBitmap(opaque)) using (var ms = new MemoryStream()) { b.Save(ms, ImageFormat.Png); return ms.ToArray(); }
        }
        /// <summary>Area average, in premultiplied alpha so transparent borders do not bleed.</summary>
        public Picture Resize(int w, int h)
        {
            if (w == W && h == H) return this;
            var o = new Picture(w, h);
            for (int y = 0; y < h; y++)
            {
                double y0 = (double)y * H / h, y1 = Math.Max((double)(y + 1) * H / h, y0 + 1e-9);
                if (y1 - y0 < 1) { double m = Math.Min(Math.Max((y0 + y1) / 2 - 0.5, 0), H - 1); y0 = m; y1 = m + 1; }
                for (int x = 0; x < w; x++)
                {
                    double x0 = (double)x * W / w, x1 = (double)(x + 1) * W / w;
                    if (x1 - x0 < 1) { double m = Math.Min(Math.Max((x0 + x1) / 2 - 0.5, 0), W - 1); x0 = m; x1 = m + 1; }
                    double b = 0, g = 0, r = 0, a = 0, n = 0;
                    for (int sy = (int)y0; sy < y1; sy++)
                    {
                        double wy = Math.Min(y1, sy + 1) - Math.Max(y0, sy);
                        if (wy <= 1e-9) continue;
                        int cy = Math.Min(sy, H - 1);
                        for (int sx = (int)x0; sx < x1; sx++)
                        {
                            double wt = (Math.Min(x1, sx + 1) - Math.Max(x0, sx)) * wy;
                            if (wt <= 1e-12) continue;
                            int i = (cy * W + Math.Min(sx, W - 1)) * 4;
                            double al = Px[i + 3] / 255.0 * wt;
                            b += Px[i] * al; g += Px[i + 1] * al; r += Px[i + 2] * al; a += al; n += wt;
                        }
                    }
                    int k = (y * w + x) * 4;
                    if (a > 1e-9) { o.Px[k] = Byte(b / a); o.Px[k + 1] = Byte(g / a); o.Px[k + 2] = Byte(r / a); }
                    o.Px[k + 3] = Byte(a / n * 255);
                }
            }
            return o;
        }
        static byte Byte(double v) => (byte)Math.Max(0, Math.Min(255, v + 0.5));
        public void Tint(float r, float g, float b)
        {
            for (int i = 0; i < Px.Length; i += 4) { Px[i] = Byte(Px[i] * b); Px[i + 1] = Byte(Px[i + 1] * g); Px[i + 2] = Byte(Px[i + 2] * r); }
        }
        public bool HasAlpha() { for (int i = 3; i < Px.Length; i += 4) if (Px[i] < 250) return true; return false; }
        /// <summary>True when both show the same thing (a texture that came back from an editor untouched).</summary>
        public bool Same(Picture o)
        {
            if (o == null || o.W != W || o.H != H) return false;
            long sum = 0;
            for (int i = 0; i < Px.Length; i++) if (i % 4 != 3) { int d = Math.Abs(Px[i] - o.Px[i]); if (d > 12) return false; sum += d; }
            return sum <= (long)W * H * 3;
        }
    }

    public static class Dds
    {
        public static bool Is(byte[] d) => d.Length >= 128 && Bin.U32(d, 0) == 0x20534444;
        public static int Width(byte[] d) => Bin.I32(d, 16);
        public static int Height(byte[] d) => Bin.I32(d, 12);
        public static int Mips(byte[] d) => Math.Max(1, Bin.I32(d, 28));
        public static string Format(byte[] d)
        {
            uint cc = Bin.U32(d, 84);
            return cc == 0x31545844 ? "DXT1" : cc == 0x33545844 ? "DXT3" : cc == 0x35545844 ? "DXT5" : Bin.U32(d, 88) + " bits";
        }

        public static Picture Decode(byte[] d)
        {
            if (!Is(d)) throw new ToolException(L.T("This is not a DDS texture."));
            int w = Width(d), h = Height(d);
            if (w <= 0 || h <= 0 || w > 8192 || h > 8192) throw new ToolException(L.T("The DDS has an invalid size."));
            var p = new Picture(w, h);
            string f = Format(d);
            int at = 128;
            if (f.StartsWith("DXT"))
            {
                int size = f == "DXT1" ? 8 : 16;
                for (int by = 0; by < (h + 3) / 4; by++) for (int bx = 0; bx < (w + 3) / 4; bx++, at += size)
                {
                    if (at + size > d.Length) throw new ToolException(L.T("The DDS is cut short."));
                    int c = at + size - 8;
                    int c0 = Bin.U16(d, c), c1 = Bin.U16(d, c + 2);
                    var pal = new int[4][];
                    pal[0] = C565(c0); pal[1] = C565(c1);
                    bool four = f != "DXT1" || c0 > c1;
                    pal[2] = Mix(pal[0], pal[1], four ? 2 : 1, 1, 255);
                    pal[3] = four ? Mix(pal[0], pal[1], 1, 2, 255) : new[] { 0, 0, 0, 0 };
                    uint bits = Bin.U32(d, c + 4);
                    for (int i = 0; i < 16; i++)
                    {
                        int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                        if (x >= w || y >= h) continue;
                        var q = pal[bits >> (i * 2) & 3];
                        int k = (y * w + x) * 4, a = q[3];
                        if (f == "DXT3") a = (d[at + i / 2] >> (i % 2 * 4) & 15) * 17;
                        else if (f == "DXT5") a = Alpha5(d, at, i);
                        p.Px[k] = (byte)q[0]; p.Px[k + 1] = (byte)q[1]; p.Px[k + 2] = (byte)q[2]; p.Px[k + 3] = (byte)a;
                    }
                }
                return p;
            }
            int bpp = Bin.I32(d, 88) / 8;
            if (bpp < 1 || bpp > 4) throw new ToolException(L.T("Unsupported DDS format."));
            uint mr = Bin.U32(d, 92), mg = Bin.U32(d, 96), mb = Bin.U32(d, 100), ma = Bin.U32(d, 104);
            for (int i = 0; i < w * h; i++, at += bpp)
            {
                if (at + bpp > d.Length) throw new ToolException(L.T("The DDS is cut short."));
                uint v = 0;
                for (int k = 0; k < bpp; k++) v |= (uint)d[at + k] << (8 * k);
                p.Px[i * 4 + 2] = Mask(v, mr, 0); p.Px[i * 4 + 1] = mg == 0 && mb == 0 ? p.Px[i * 4 + 2] : Mask(v, mg, 0);
                p.Px[i * 4] = mg == 0 && mb == 0 ? p.Px[i * 4 + 2] : Mask(v, mb, 0); p.Px[i * 4 + 3] = Mask(v, ma, 255);
            }
            return p;
        }
        static byte Mask(uint v, uint m, byte none)
        {
            if (m == 0) return none;
            int s = 0; while ((m >> s & 1) == 0) s++;
            return (byte)((ulong)((v & m) >> s) * 255 / (m >> s));
        }
        static int[] C565(int c) { int r = c >> 11, g = c >> 5 & 63, b = c & 31; return new[] { b << 3 | b >> 2, g << 2 | g >> 4, r << 3 | r >> 2, 255 }; }
        static int[] Mix(int[] a, int[] b, int wa, int wb, int al) => new[] { (a[0] * wa + b[0] * wb) / (wa + wb), (a[1] * wa + b[1] * wb) / (wa + wb), (a[2] * wa + b[2] * wb) / (wa + wb), al };
        static int Alpha5(byte[] d, int at, int i)
        {
            int a0 = d[at], a1 = d[at + 1];
            ulong bits = 0;
            for (int k = 0; k < 6; k++) bits |= (ulong)d[at + 2 + k] << (8 * k);
            int c = (int)(bits >> (i * 3) & 7);
            if (c == 0) return a0;
            if (c == 1) return a1;
            if (a0 > a1) return ((8 - c) * a0 + (c - 1) * a1) / 7;
            return c == 6 ? 0 : c == 7 ? 255 : ((6 - c) * a0 + (c - 1) * a1) / 5;
        }

        /// <summary>
        /// DXT1 (or DXT5 with transparency) with mipmaps. The header is the one of a texture of the game, with the new size,
        /// because the game only accepts the flags it was made with.
        /// </summary>
        public static byte[] Encode(Picture p, byte[] gameHeader, int maxSize)
        {
            int w = Pow2(p.W, maxSize), h = Pow2(p.H, maxSize);
            p = p.Resize(w, h);
            bool alpha = p.HasAlpha();
            int mips = 1;
            while (Math.Max(w, h) >> mips >= 16 && Math.Min(w, h) >> mips >= 4) mips++;
            var ms = new MemoryStream();
            var head = new byte[128];
            if (gameHeader != null && Is(gameHeader) && Format(gameHeader).StartsWith("DXT")) Buffer.BlockCopy(gameHeader, 0, head, 0, 128);
            else { Bin.Put(head, 0, 0x20534444u); Bin.Put(head, 4, 124u); Bin.Put(head, 76, 32u); }
            Bin.Put(head, 8, 0x000A1007u);
            Bin.Put(head, 12, (uint)h); Bin.Put(head, 16, (uint)w);
            Bin.Put(head, 20, (uint)(((w + 3) / 4) * ((h + 3) / 4) * (alpha ? 16 : 8)));
            Bin.Put(head, 28, (uint)mips);
            Bin.Put(head, 80, 4u);
            Bin.Put(head, 84, alpha ? 0x35545844u : 0x31545844u);
            Bin.Put(head, 108, 0x00401008u);
            ms.Write(head, 0, 128);
            for (int m = 0; m < mips; m++)
            {
                var q = m == 0 ? p : p.Resize(Math.Max(1, w >> m), Math.Max(1, h >> m));
                EncodeLevel(q, alpha, ms);
            }
            return ms.ToArray();
        }
        static int Pow2(int v, int max) { int r = 4; while (r < v && r < max) r *= 2; if (r > 4 && r * 3 / 4 > v) r /= 2; return Math.Min(r, max); }

        static void EncodeLevel(Picture p, bool alpha, Stream o)
        {
            int bw = (p.W + 3) / 4, bh = (p.H + 3) / 4, size = alpha ? 16 : 8;
            var all = new byte[bw * bh * size];
            System.Threading.Tasks.Parallel.For(0, bh, by =>
            {
                var px = new byte[64];
                for (int bx = 0; bx < bw; bx++)
                {
                    for (int i = 0; i < 16; i++) Buffer.BlockCopy(p.Px, (Math.Min(by * 4 + i / 4, p.H - 1) * p.W + Math.Min(bx * 4 + i % 4, p.W - 1)) * 4, px, i * 4, 4);
                    int at = (by * bw + bx) * size;
                    if (alpha) { AlphaBlock(px, all, at); at += 8; }
                    ColorBlock(px, all, at);
                }
            });
            o.Write(all, 0, all.Length);
        }
        static void AlphaBlock(byte[] px, byte[] o, int at)
        {
            int lo = 255, hi = 0;
            for (int i = 0; i < 16; i++) { lo = Math.Min(lo, px[i * 4 + 3]); hi = Math.Max(hi, px[i * 4 + 3]); }
            o[at] = (byte)hi; o[at + 1] = (byte)lo;
            if (hi == lo) return;
            ulong bits = 0;
            for (int i = 0; i < 16; i++)
            {
                int s = (int)Math.Round((hi - px[i * 4 + 3]) * 7.0 / (hi - lo));
                bits |= (ulong)(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (i * 3);
            }
            for (int k = 0; k < 6; k++) o[at + 2 + k] = (byte)(bits >> (8 * k));
        }
        static void ColorBlock(byte[] px, byte[] o, int at)
        {
            // Principal axis of the colors, then two rounds of least squares on the endpoints.
            double[] mean = new double[3], axis = { 1, 1, 1 };
            for (int i = 0; i < 16; i++) for (int c = 0; c < 3; c++) mean[c] += px[i * 4 + c] / 16.0;
            var cov = new double[3, 3];
            for (int i = 0; i < 16; i++) for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) cov[a, b] += (px[i * 4 + a] - mean[a]) * (px[i * 4 + b] - mean[b]);
            for (int it = 0; it < 6; it++)
            {
                var n = new double[3];
                for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) n[a] += cov[a, b] * axis[b];
                double l = Math.Sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (l < 1e-9) break;
                for (int a = 0; a < 3; a++) axis[a] = n[a] / l;
            }
            double al = Math.Sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
            double lo = 0, hi = 0;
            for (int i = 0; i < 16; i++) { double t = 0; for (int c = 0; c < 3; c++) t += (px[i * 4 + c] - mean[c]) * axis[c] / al; lo = Math.Min(lo, t); hi = Math.Max(hi, t); }
            double[] e0 = new double[3], e1 = new double[3];
            for (int c = 0; c < 3; c++) { e0[c] = mean[c] + axis[c] / al * hi; e1[c] = mean[c] + axis[c] / al * lo; }
            long best = long.MaxValue; int b0 = 0, b1 = 0; uint bb = 0;
            double[] wt = { 1, 0, 2 / 3.0, 1 / 3.0 };
            for (int round = 0; round < 3; round++)
            {
                int c0 = To565(e0), c1 = To565(e1);
                if (c0 < c1) { int t = c0; c0 = c1; c1 = t; }
                var pal = new int[4][];
                pal[0] = C565(c0); pal[1] = C565(c1);
                if (c0 == c1) { pal[2] = pal[0]; pal[3] = pal[0]; } else { pal[2] = Mix(pal[0], pal[1], 2, 1, 0); pal[3] = Mix(pal[0], pal[1], 1, 2, 0); }
                long err = 0; uint bits = 0;
                for (int i = 0; i < 16; i++)
                {
                    int bi = 0, bd = int.MaxValue;
                    for (int k = 0; k < (c0 == c1 ? 1 : 4); k++)
                    {
                        int db = px[i * 4] - pal[k][0], dg = px[i * 4 + 1] - pal[k][1], dr = px[i * 4 + 2] - pal[k][2], dd = db * db + dg * dg * 2 + dr * dr;
                        if (dd < bd) { bd = dd; bi = k; }
                    }
                    err += bd; bits |= (uint)bi << (i * 2);
                }
                if (err < best) { best = err; b0 = c0; b1 = c1; bb = bits; }
                double aa = 0, ab = 0, bb2 = 0; double[] ax = new double[3], bx = new double[3];
                for (int i = 0; i < 16; i++)
                {
                    double w = wt[bits >> (i * 2) & 3], v = 1 - w;
                    aa += w * w; ab += w * v; bb2 += v * v;
                    for (int c = 0; c < 3; c++) { ax[c] += w * px[i * 4 + c]; bx[c] += v * px[i * 4 + c]; }
                }
                double det = aa * bb2 - ab * ab;
                if (Math.Abs(det) < 1e-6) break;
                for (int c = 0; c < 3; c++) { e0[c] = (ax[c] * bb2 - bx[c] * ab) / det; e1[c] = (bx[c] * aa - ax[c] * ab) / det; }
            }
            Bin.Put16(o, at, (ushort)b0); Bin.Put16(o, at + 2, (ushort)b1); Bin.Put(o, at + 4, bb);
        }
        static int To565(double[] c)
        {
            int b = (int)Math.Round(Math.Max(0, Math.Min(255, c[0])) * 31 / 255), g = (int)Math.Round(Math.Max(0, Math.Min(255, c[1])) * 63 / 255), r = (int)Math.Round(Math.Max(0, Math.Min(255, c[2])) * 31 / 255);
            return r << 11 | g << 5 | b;
        }
    }
}
