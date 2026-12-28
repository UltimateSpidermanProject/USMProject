// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;

namespace UsmModTool.Core
{
    using Obj = Dictionary<string, object>;

    /// <summary>Small glTF 2.0 writer: one buffer, one .glb file.</summary>
    public sealed class GlbWriter
    {
        readonly MemoryStream bin = new MemoryStream();
        readonly List<object> views = new List<object>(), accessors = new List<object>();
        public readonly List<object> Nodes = new List<object>(), Meshes = new List<object>(), Materials = new List<object>(), Skins = new List<object>(), Textures = new List<object>(), Images = new List<object>();
        public readonly List<int> Roots = new List<int>();
        public Obj Extras = new Obj();

        int View(byte[] data, int target)
        {
            while (bin.Length % 4 != 0) bin.WriteByte(0);
            var v = new Obj { { "buffer", 0 }, { "byteOffset", (int)bin.Length }, { "byteLength", data.Length } };
            if (target != 0) v["target"] = target;
            bin.Write(data, 0, data.Length);
            views.Add(v);
            return views.Count - 1;
        }
        public int Floats(float[] v, string type, int width, bool bounds = false, int target = 34962)
        {
            var b = new byte[v.Length * 4];
            Buffer.BlockCopy(v, 0, b, 0, b.Length);
            var a = new Obj { { "bufferView", View(b, target) }, { "componentType", 5126 }, { "count", v.Length / width }, { "type", type } };
            if (bounds)
            {
                var lo = new float[width]; var hi = new float[width];
                for (int k = 0; k < width; k++) { lo[k] = float.MaxValue; hi[k] = float.MinValue; }
                for (int i = 0; i < v.Length; i++) { lo[i % width] = Math.Min(lo[i % width], v[i]); hi[i % width] = Math.Max(hi[i % width], v[i]); }
                a["min"] = lo; a["max"] = hi;
            }
            accessors.Add(a);
            return accessors.Count - 1;
        }
        public int Shorts(ushort[] v, string type, int width)
        {
            var b = new byte[v.Length * 2];
            Buffer.BlockCopy(v, 0, b, 0, b.Length);
            accessors.Add(new Obj { { "bufferView", View(b, 34962) }, { "componentType", 5123 }, { "count", v.Length / width }, { "type", type } });
            return accessors.Count - 1;
        }
        public int Bytes(byte[] v, string type, int width, bool normalized)
        {
            accessors.Add(new Obj { { "bufferView", View(v, 34962) }, { "componentType", 5121 }, { "normalized", normalized }, { "count", v.Length / width }, { "type", type } });
            return accessors.Count - 1;
        }
        public int Indices(int[] v)
        {
            var b = new byte[v.Length * 4];
            Buffer.BlockCopy(v, 0, b, 0, b.Length);
            accessors.Add(new Obj { { "bufferView", View(b, 34963) }, { "componentType", 5125 }, { "count", v.Length }, { "type", "SCALAR" } });
            return accessors.Count - 1;
        }
        public int Texture(string name, byte[] png)
        {
            Images.Add(new Obj { { "name", name }, { "mimeType", "image/png" }, { "bufferView", View(png, 0) } });
            Textures.Add(new Obj { { "source", Images.Count - 1 }, { "name", name } });
            return Textures.Count - 1;
        }
        public byte[] Finish()
        {
            while (bin.Length % 4 != 0) bin.WriteByte(0);
            var doc = new Obj
            {
                { "asset", new Obj { { "version", "2.0" }, { "generator", "USM Mod Tool" }, { "extras", Extras } } },
                { "scene", 0 }, { "scenes", new object[] { new Obj { { "nodes", Roots } } } }, { "nodes", Nodes }
            };
            void Add(string k, List<object> l) { if (l.Count > 0) doc[k] = l; }
            Add("meshes", Meshes); Add("materials", Materials); Add("skins", Skins); Add("textures", Textures); Add("images", Images); Add("accessors", accessors); Add("bufferViews", views);
            if (bin.Length > 0) doc["buffers"] = new object[] { new Obj { { "byteLength", (int)bin.Length } } };
            var json = Encoding.UTF8.GetBytes(new JavaScriptSerializer { MaxJsonLength = int.MaxValue, RecursionLimit = 200 }.Serialize(doc));
            int jl = Bin.Align(json.Length, 4);
            var o = new byte[12 + 8 + jl + (bin.Length > 0 ? 8 + (int)bin.Length : 0)];
            Bin.Put(o, 0, 0x46546C67u); Bin.Put(o, 4, 2u); Bin.Put(o, 8, (uint)o.Length);
            Bin.Put(o, 12, (uint)jl); Bin.Put(o, 16, 0x4E4F534Au);
            for (int i = 0; i < jl; i++) o[20 + i] = i < json.Length ? json[i] : (byte)' ';
            if (bin.Length > 0)
            {
                Bin.Put(o, 20 + jl, (uint)bin.Length); Bin.Put(o, 24 + jl, 0x004E4942u);
                Buffer.BlockCopy(bin.GetBuffer(), 0, o, 28 + jl, (int)bin.Length);
            }
            return o;
        }
    }
}
