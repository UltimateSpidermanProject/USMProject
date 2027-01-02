// NATIVE. This is data, never a .NET type or an executable plugin.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using Obj = System.Collections.Generic.Dictionary<string, object>;

namespace UsmModTool
{
    // A single strict grammar for the editor, packages, and saved preferences.
    // The only number in either format is the integer version.
    internal sealed class Json
    {
        public static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        readonly string source;
        int pos;
        Json(string s)
        {
            source = s.TrimStart('\ufeff');
            if (Utf8.GetByteCount(s) > 262144) throw new InvalidDataException(L.T("The JSON is over 256 KiB."));
        }
        internal static Obj Parse(string text)
        {
            var p = new Json(text);
            var value = p.Read(0);
            if (p.Peek() != '\0' || p.pos != p.source.Length || !(value is Obj)) throw p.Error(L.T("one complete object"));
            return (Obj)value;
        }
        InvalidDataException Error(string want)
        {
            int line = 1 + source.Take(pos).Count(c => c == '\n');
            var e = new InvalidDataException(L.F("Line {0}: expected {1}.", line, want));
            e.Data["line"] = line;
            return e;
        }
        char Peek()
        {
            while (pos < source.Length && " \t\r\n".IndexOf(source[pos]) >= 0) pos++;
            return pos < source.Length ? source[pos] : '\0';
        }
        bool Accept(char token) { if (Peek() != token) return false; pos++; return true; }
        void Need(char c) { if (!Accept(c)) throw Error("“" + c + "”"); }
        string Quoted()
        {
            Need('"');
            var s = new StringBuilder();
            while (pos < source.Length)
            {
                var c = source[pos++];
                if (c == '"') { var value = s.ToString(); Utf8.GetByteCount(value); return value; }
                if (c < 32) throw Error(L.T("a text character"));
                if (c == '\\')
                {
                    if (pos == source.Length) throw Error(L.T("an escape sequence"));
                    c = source[pos++];
                    if (c == 'u')
                    {
                        if (pos + 4 > source.Length || !ushort.TryParse(source.Substring(pos, 4), NumberStyles.AllowHexSpecifier, null, out var code))
                            throw Error(L.T("four hexadecimal digits"));
                        c = (char)code; pos += 4;
                    }
                    else
                    {
                        var i = "\"\\/bfnrt".IndexOf(c);
                        if (i < 0) throw Error(L.T("an escape sequence"));
                        c = "\"\\/\b\f\n\r\t"[i];
                    }
                }
                s.Append(c);
            }
            throw Error(L.T("a closing quote"));
        }
        object Read(int depth)
        {
            if (depth > 32) throw Error(L.T("at most 32 levels"));
            if (Peek() == '"') return Quoted();
            if (Accept('{'))
            {
                var obj = new Obj();
                if (Accept('}')) return obj;
                do
                {
                    var k = Quoted();
                    if (obj.ContainsKey(k)) throw Error(L.F("the key “{0}” only once", k));
                    Need(':'); obj.Add(k, Read(depth + 1));
                } while (Accept(','));
                Need('}'); return obj;
            }
            if (Accept('['))
            {
                var rows = new List<object>();
                if (Accept(']')) return rows;
                do { rows.Add(Read(depth + 1)); } while (Accept(','));
                Need(']'); return rows;
            }
            if (Accept('1')) return 1;
            foreach (var b in new[] { "true", "false" })
                if (source.IndexOf(b, pos, StringComparison.Ordinal) == pos) { pos += b.Length; return b == "true"; }
            throw Error(L.T("text, a list, an object, true, false or 1"));
        }
        internal static string Print(object value) => new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(value);
        internal static string Pretty(object value)
        {
            var body = Print(value); var result = new StringBuilder();
            int indent = 0;
            bool text = false, escaped = false;
            void Next() { result.AppendLine().Append(' ', indent * 2); }
            foreach (var c in body)
            {
                if (text)
                {
                    result.Append(c);
                    if (escaped) escaped = false;
                    else if (c == '"') text = false;
                    else if (c == '\\') escaped = true;
                }
                else if (c == '{' || c == '[') { result.Append(c); ++indent; Next(); }
                else if (c == '}' || c == ']') { --indent; Next(); result.Append(c); }
                else if (c == ',') { result.Append(c); Next(); }
                else if (c == ':') result.Append(": ");
                else { result.Append(c); text = c == '"'; }
            }
            return result.AppendLine().ToString();
        }
        internal static void Check(bool pass, string reason) { if (!pass) throw new InvalidDataException(reason); }
        internal static string Str(object o)
        {
            var s = o as string;
            Check(!string.IsNullOrWhiteSpace(s) && !s.Contains("\0") && Utf8.GetByteCount(s) <= 4096, L.T("A text is empty, invalid or too long."));
            return s;
        }
        internal static string Field(Obj o, string key, string fallback = null)
        {
            if (o.TryGetValue(key, out var v)) return Str(v);
            if (fallback == null) throw new InvalidDataException(L.F("The field “{0}” is missing.", key));
            return fallback;
        }
        internal static void Keys(Obj o, string keys)
        {
            foreach (var k in o.Keys) Check(keys.Split(' ').Contains(k), L.F("Unknown field “{0}”.", k));
        }
        internal static bool Id(string s) => Regex.IsMatch(s, @"\A[a-z0-9._-]{1,100}\z") && s != "." && s != "..";
        internal static string[] List(Obj o, string field, int max = 128)
        {
            if (!o.TryGetValue(field, out var value)) return Array.Empty<string>();
            var raw = value as List<object>;
            Check(raw != null && raw.Count <= max, L.F("Invalid list in “{0}”.", field));
            var list = raw.Select(Str).ToArray();
            Check(list.Distinct().Count() == list.Length && list.All(x => field == "tags" ||
              (field == "editions" ? x == "original" || x == "remaster" : Id(x))), L.F("Invalid or repeated items in “{0}”.", field));
            return list;
        }
    }

    internal sealed class Change
    {
        public string Kind, Target, File, Pack;
        public uint Hash;
        public long Limit;
        static string PackName(string s)
        {
            s = s.ToLowerInvariant();
            if (s.EndsWith(".pcpack", StringComparison.Ordinal)) s = s.Substring(0, s.Length - 7);
            Json.Check(!Safe.Relative(s).Contains("/"), L.T("A pack name was expected."));
            return s;
        }
        internal static uint Resource(string name)
        {
            if (name.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            {
                if (name.Length != 10 || !uint.TryParse(name.Substring(2), NumberStyles.AllowHexSpecifier, null, out var h))
                    throw new InvalidDataException(L.T("Invalid hash. Use 0x and eight hexadecimal digits."));
                return h;
            }
            uint v = 0;
            foreach (var c in Json.Utf8.GetBytes(name))
                v = unchecked(v * 33 + (uint)(c >= 65 && c <= 90 ? c + 32 : c));
            return v;
        }
        internal Change(Obj o)
        {
            Json.Keys(o, "kind target file pack");
            Kind = Json.Field(o, "kind"); Target = Json.Field(o, "target");
            File = Safe.Relative(Json.Field(o, "file"));
            Pack = o.ContainsKey("pack") ? PackName(Json.Field(o, "pack")) : "";
            if (Kind == "pack")
            {
                var target = PackName(Target);
                Json.Check(Pack == "" || Pack == target, L.T("The pack differs from the target."));
                Pack = target;
            }
            Hash = Resource(Kind == "pack" ? Pack : Target);
            var ext = Path.GetExtension(File).ToLowerInvariant();
            Json.Check(Kind switch {
                "texture" => ext == ".png" || ext == ".dds", "ui" => ext == ".png",
                "font" => ext == ".png" || ext == ".ttf" || ext == ".otf",
                "model" => ext == ".glb", "text" => ext == ".json", "pack" => ext == ".pcpack",
                "music" => ext == ".wav" && Pack == "", "sound" => ext == ".wav",
                "gameplay" => ext == ".json" && Pack == "" && Json.Id(Target), _ => false
            }, L.F("“{0}” does not take the file {1} or that pack.", Kind, File));
            Json.Check(!File.Equals("mod.json", StringComparison.OrdinalIgnoreCase), L.T("mod.json is the manifest of the mod, not a resource."));
            Limit = Kind == "gameplay" ? 64 * 1024 : (Kind == "pack" ? 256 : Kind == "text" ? 2 : Kind == "font" ? 16 : 64) * Safe.MiB;
        }
        internal bool Overlaps(Change b) => Kind != "gameplay" && b.Kind != "gameplay" && !(Pack != "" && b.Pack != "" && Pack != b.Pack)
            && (Kind == "pack" || b.Kind == "pack" || (Kind == b.Kind && Hash == b.Hash));
        internal bool Atlas => Kind == "font" && File.EndsWith(".png", StringComparison.OrdinalIgnoreCase);
    }

    internal sealed class Mod
    {
        public string Id = "", Name, Type = "", Version = "", Author = "", Raw, PathName;
        Obj descriptions = new Obj();
        /// <summary>In the language of the window; else in English, in Spanish or in the first one there is.</summary>
        public string Description => descriptions.Count == 0 ? "" : Shown(Json.Field(descriptions, L.Code, Json.Field(descriptions, "en", Json.Field(descriptions, "es", (string)descriptions.Values.First()))));
        public string Title => Shown(Name);
        // The bundled examples are written in Spanish; their files stay as they are and only the screen translates them.
        string Shown(string text) => Id.StartsWith("example.", StringComparison.Ordinal) ? L.Sample(text) : text;
        public bool Enabled, Worn, Variant, Example;
        public string[] Editions = {}, Requires = {}, After = {}, Incompatible = {}, Tags = {};
        public List<Change> Changes = new List<Change>();
        public readonly List<string> Fixed = new List<string>(), Errors = new List<string>(), Notes = new List<string>(), Conflicts = new List<string>();
        public bool Valid => Errors.Count == 0;
        public bool Applied => Valid && Enabled && (!Variant || Worn);
        public void Problem(string s) { if (Errors.Count < 128) Errors.Add(s); }
        /// <summary>In English: the window translates it, as it does with Category.</summary>
        public string Status => !Valid ? "Error" : Conflicts.Count > 0 ? "Conflict" : !Enabled ? "Off" :
            Worn ? "Wearing" : Variant ? "In Suits" : "On";
        public string Category => Type switch { "skin" => "Suits", "model" => "Models", "texture" => "Textures", "ui" => "Interface", "font" => "Fonts", "text" => "Texts", "music" => "Music", "sound" => "Sounds", "pack" => "Packs", _ => "Other" };
        internal static Mod Parse(string raw)
        {
            var o = Json.Parse(raw);
            Json.Keys(o, "format id name author version type description tags editions changes requires incompatible load_after mode character");
            Json.Check(o.TryGetValue("format", out var version) && Equals(version, 1), L.T("“format” has to be 1."));
            var m = new Mod { Raw = raw, Id = Json.Field(o, "id"), Name = Json.Field(o,"name"),
                Type = Json.Field(o,"type"), Version = Json.Field(o,"version"), Author = Json.Field(o,"author"),
                Editions = Json.List(o,"editions"), Tags = Json.List(o,"tags"), Requires = Json.List(o,"requires"),
                After = Json.List(o,"load_after"), Incompatible = Json.List(o,"incompatible") };
            Json.Check(Json.Id(m.Id), L.T("Invalid ID. Use lowercase letters, digits, dot, dash or underscore."));
            if (o.TryGetValue("description", out var desc))
            {
                if (desc is Obj tr) {
                    Json.Keys(tr, "es en de fr it");
                    foreach (var value in tr.Values) Json.Str(value);
                    m.descriptions = tr;
                } else m.descriptions["en"] = Json.Str(desc);
            }
            Json.Check(o.TryGetValue("changes", out var arr) && arr is List<object> rows && rows.Count <= 512,
                L.T("The list “changes” is required, with 512 entries at most."));
            foreach (var item in (List<object>)arr)
                m.Changes.Add(new Change(item as Obj ?? throw new InvalidDataException(L.T("Each change has to be an object."))));
            var character = Json.Field(o,"character","").ToLowerInvariant();
            Json.Check(new[] { "", "spiderman", "spider-man", "ultimate_spiderman", "venom" }.Contains(character), L.T("Unknown character."));
            var mode = Json.Field(o,"mode","");
            Json.Check(mode == "" || ((m.Type == "skin" || m.Type == "model") && (mode == "add" || mode == "replace")), L.T("Invalid suit mode."));
            m.Variant = mode == "add" || mode == "" && (m.Type == "skin" || m.Type == "model" &&
                (character != "" || m.Changes.Any(c => c.Pack == "venom" || c.Pack == "ultimate_spiderman" ||
                 Regex.IsMatch(c.Target, "^(venom|ven_|ultimate_spiderman|us_body|us_head)", RegexOptions.IgnoreCase))));
            return m;
        }
    }
}
