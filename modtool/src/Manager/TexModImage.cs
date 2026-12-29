using System;
using System.Drawing;
using System.IO;
using ICSharpCode.SharpZipLib.Checksum;
using UsmModTool.Core;

namespace UsmModTool
{
    // Decode in memory and give the normal mod editor a single, static PNG.
    internal static class TexModImage
    {
        public static byte[] Convert(string filename, byte[] data, ref long remaining, out Picture thumbnail)
        {
            try
            {
                Check(data != null && data.Length >= 18);
                Picture picture;
                switch (Path.GetExtension(filename).ToLowerInvariant())
                {
                    case ".bmp": picture = Bmp(data, ref remaining); break;
                    case ".tga": picture = Tga(data, ref remaining); break;
                    case ".dds": picture = Surface(data, ref remaining); break;
                    case ".png": picture = Png(data, ref remaining); break;
                    case ".jpg":
                    case ".jpeg":
                    case ".jpe": picture = Jpeg(data, ref remaining); break;
                    default: throw new InvalidDataException();
                }
                byte[] png = picture.ToPng();
                Check(png.Length > 0 && png.Length <= 64 * Safe.MiB);
                // Keep a small managed preview. The main editor only creates
                // GDI objects for the visible rows, never for full-size textures.
                int edge = Math.Max(picture.W, picture.H);
                thumbnail = edge <= 80 ? picture :
                    picture.Resize(Math.Max(1, picture.W * 80 / edge), Math.Max(1, picture.H * 80 / edge));
                return png;
            }
            catch (Exception ex)
            {
                throw new InvalidDataException(L.F("Cannot import this texture: {0}", filename), ex);
            }
        }

        static void Check(bool valid)
        {
            if (!valid) throw new InvalidDataException();
        }

        // Charge decoded pixels, even for a very small compressed input.
        static void Reserve(int w, int h, ref long remaining)
        {
            Check(w > 0 && h > 0 && w <= 8192 && h <= 8192);
            long size = 4L * w * h;
            Check(size <= remaining);
            remaining -= size;
        }

        static Picture Bmp(byte[] d, ref long remaining)
        {
            Check(d.Length >= 54 && d[0] == 'B' && d[1] == 'M');
            int start = Bin.I32(d, 10), dib = Bin.I32(d, 14);
            int w = Bin.I32(d, 18), height = Bin.I32(d, 22), h = Math.Abs(height);
            int bits = Bin.U16(d, 28), compression = Bin.I32(d, 30);
            Check(dib >= 40 && start >= 14L + dib && start <= d.Length);
            Check(Bin.U16(d, 26) == 1 && (bits == 24 || bits == 32));
            bool explicitAlpha = false;
            if (compression == 3 || compression == 6) // BGRA bitfields
            {
                Check(bits == 32 && start >= 66 && Bin.U32(d, 54) == 0xff0000 &&
                      Bin.U32(d, 58) == 0xff00 && Bin.U32(d, 62) == 0xff);
                explicitAlpha = start >= 70 && Bin.U32(d, 66) == 0xff000000;
                Check(compression != 6 || explicitAlpha);
            }
            else Check(compression == 0);

            Reserve(w, h, ref remaining);
            int stride = (w * (bits / 8) + 3) & ~3;
            Check(stride * h <= d.Length - start);
            var picture = new Picture(w, h);
            byte[] px = picture.Px;
            for (int y = 0; y < h; y++)
            {
                int src = start + (height < 0 ? y : h - 1 - y) * stride;
                int dst = y * w * 4;
                if (bits == 32) Buffer.BlockCopy(d, src, px, dst, w * 4);
                else for (int x = 0; x < w; x++, src += 3, dst += 4)
                {
                    px[dst] = d[src]; px[dst + 1] = d[src + 1]; px[dst + 2] = d[src + 2];
                    px[dst + 3] = 255;
                }
            }
            // BI_RGB exporters often reserve an unused fourth byte. Preserve
            // real transparency when any alpha is present or a mask declares it.
            if (bits == 32 && !explicitAlpha)
            {
                for (int i = 3; i < px.Length; i += 4) if (px[i] != 0) return picture;
                for (int i = 3; i < px.Length; i += 4) px[i] = 255;
            }
            return picture;
        }

        static Picture Tga(byte[] d, ref long remaining)
        {
            int w = Bin.U16(d, 12), h = Bin.U16(d, 14), descriptor = d[17];
            bool rle = d[2] == 10;
            Check(d[1] == 0 && (d[2] == 2 || rle) && (descriptor & 0xc0) == 0);
            Check(d[16] == 24 || d[16] == 32);
            Reserve(w, h, ref remaining);
            int src = 18 + d[0], bytes = d[16] / 8, pixels = w * h;
            Check(src <= d.Length && (rle ? ((pixels + 127) / 128) * (bytes + 1) : pixels * bytes) <= d.Length - src);
            var picture = new Picture(w, h);
            byte[] px = picture.Px;
            for (int i = 0; i < pixels;)
            {
                int count = pixels;
                bool repeat = false;
                if (rle)
                {
                    Check(src < d.Length);
                    int packet = d[src++];
                    count = (packet & 127) + 1;
                    repeat = (packet & 128) != 0;
                }
                Check(count <= pixels - i && (repeat ? 1 : count) * bytes <= d.Length - src);
                for (int j = 0; j < count; j++, i++)
                {
                    int x = i % w, y = i / w;
                    if ((descriptor & 16) != 0) x = w - 1 - x;
                    if ((descriptor & 32) == 0) y = h - 1 - y;
                    int dst = (y * w + x) * 4;
                    px[dst] = d[src]; px[dst + 1] = d[src + 1]; px[dst + 2] = d[src + 2];
                    px[dst + 3] = bytes == 4 ? d[src + 3] : (byte)255;
                    if (!repeat) src += bytes;
                }
                if (repeat) src += bytes;
            }
            return picture;
        }

        static Picture Surface(byte[] d, ref long remaining)
        {
            Check(Dds.Is(d) && Bin.U32(d, 4) == 124 && Bin.U32(d, 76) == 32);
            int w = Dds.Width(d), h = Dds.Height(d);
            Reserve(w, h, ref remaining);
            if (Bin.U32(d, 84) != 0)
            {
                string format = Dds.Format(d);
                Check(format == "DXT1" || format == "DXT3" || format == "DXT5");
                int blocks = ((w + 3) / 4) * ((h + 3) / 4);
                Check(blocks * (format == "DXT1" ? 8 : 16) <= d.Length - 128);
            }
            else
            {
                int bits = Bin.I32(d, 88);
                Check((Bin.U32(d, 80) & 4) == 0 && (bits == 8 || bits == 16 || bits == 24 || bits == 32));
                Check((Bin.U32(d, 92) | Bin.U32(d, 96) | Bin.U32(d, 100) | Bin.U32(d, 104)) != 0);
                int row = w * (bits / 8);
                int pitch = (Bin.U32(d, 8) & 8) == 0 ? row : Bin.I32(d, 20);
                Check(pitch >= row && (long)pitch * h <= d.Length - 128);
                if (pitch != row) // Core reads tightly packed rows.
                {
                    var tight = new byte[128 + row * h];
                    Buffer.BlockCopy(d, 0, tight, 0, 128);
                    for (int y = 0; y < h; y++)
                        Buffer.BlockCopy(d, 128 + y * pitch, tight, 128 + y * row, row);
                    d = tight;
                }
            }
            return Dds.Decode(d);
        }

        static int Big16(byte[] d, int i) => (d[i] << 8) | d[i + 1];
        static uint Big32(byte[] d, int i) => ((uint)Big16(d, i) << 16) | (uint)Big16(d, i + 2);

        static Picture Png(byte[] d, ref long remaining)
        {
            Check(d.Length >= 45 && Big32(d, 0) == 0x89504e47 && Big32(d, 4) == 0x0d0a1a0a);
            Check(Big32(d, 8) == 13 && Big32(d, 12) == 0x49484452); // IHDR
            int w = (int)Big32(d, 16), h = (int)Big32(d, 20);
            Reserve(w, h, ref remaining);
            var crc = new Crc32();
            bool pixels = false;
            for (int at = 8; at <= d.Length - 12;)
            {
                int n = (int)Big32(d, at);
                Check(n >= 0 && n <= d.Length - at - 12);
                uint type = Big32(d, at + 4);
                Check(at == 8 || type != 0x49484452);
                crc.Reset();
                crc.Update(new ArraySegment<byte>(d, at + 4, n + 4));
                Check(crc.Value == Big32(d, at + 8 + n));
                at += n + 12;
                if (type == 0x49444154 && n != 0) pixels = true; // IDAT
                if (type == 0x49454e44) // IEND
                {
                    Check(pixels && n == 0 && at == d.Length);
                    return Raster(d, w, h);
                }
            }
            throw new InvalidDataException();
        }

        static Picture Jpeg(byte[] d, ref long remaining)
        {
            Check(Big16(d, 0) == 0xffd8 && Big16(d, d.Length - 2) == 0xffd9);
            int w = 0, h = 0;
            for (int at = 2; at < d.Length;)
            {
                Check(d[at] == 0xff);
                while (at < d.Length && d[at] == 0xff) at++;
                Check(at <= d.Length - 3);
                int marker = d[at++], size = Big16(d, at);
                Check(size >= 2 && size <= d.Length - at);
                if (marker == 0xda) // Start of scan
                {
                    Check(w > 0 && at + size < d.Length - 2);
                    return Raster(d, w, h);
                }
                if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xcc)
                {
                    Check(w == 0 && marker <= 0xc2 && size >= 8 && d[at + 2] == 8);
                    h = Big16(d, at + 3);
                    w = Big16(d, at + 5);
                    Reserve(w, h, ref remaining);
                }
                at += size;
            }
            throw new InvalidDataException();
        }

        static Picture Raster(byte[] d, int w, int h)
        {
            using (var stream = new MemoryStream(d, false))
            using (var image = Image.FromStream(stream, false, true))
            {
                Check(image.Width == w && image.Height == h);
                return Picture.FromBitmap((Bitmap)image);
            }
        }
    }
}
