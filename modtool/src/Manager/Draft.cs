// NATIVE. A new mod while it is being put together. The screen (Gui/CreatePage.cs) only edits this.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using Obj = System.Collections.Generic.Dictionary<string, object>;

namespace UsmModTool
{
    internal sealed class Draft
    {
        internal sealed class Item
        {
            public string Source = "", Kind = "texture", Target = "", Pack = "";
            public byte[] Contents;
            public Core.Picture Thumbnail;
            public string[] Candidates = Array.Empty<string>();
            public string File => "recursos/" + Path.GetFileName(Source);
            internal Obj Row()
            {
                var row = new Obj { { "kind", Kind }, { "target", Target.Trim() }, { "file", File } };
                if (!string.IsNullOrWhiteSpace(Pack)) row["pack"] = Pack.Trim();
                return row;
            }
        }
        internal static readonly string[] Kinds = { "texture", "ui", "model", "font", "text", "music", "sound", "pack", "gameplay" };
        public string Id = "", Name = "", Author = "";
        /// <summary>What kind of mod an empty template declares.</summary>
        public string Type = "texture";
        public int Edition, Wear;
        internal bool FromTexMod;
        public readonly List<Item> Items = new List<Item>();
        public bool Blank => Id == "" && Name == "" && Author == "" && Items.Count == 0;

        internal static string Slug(string s)
        {
            var b = new StringBuilder();
            foreach (char c in (s ?? "").Trim().ToLowerInvariant().Normalize(NormalizationForm.FormD))
                if (c >= 'a' && c <= 'z' || c >= '0' && c <= '9') b.Append(c);
                else if ((c == ' ' || c == '-' || c == '_' || c == '.') && b.Length > 0 && b[b.Length - 1] != '_') b.Append('_');
            var r = b.ToString().Trim('_');
            return r.Length > 48 ? r.Substring(0, 48) : r;
        }
        /// <summary>The ID the mod gets when nobody writes one.</summary>
        internal string Suggested { get { string a = Slug(Author), n = Slug(Name); return a == "" ? n : n == "" ? "" : a + "." + n; } }
        internal string FinalId => Id.Trim() == "" ? Suggested : Id.Trim();

        /// <summary>Adds a file and guesses what it replaces from its extension and its name.</summary>
        internal Item Add(string source, string kind = null, string target = null, string pack = null)
        {
            var ext = Path.GetExtension(source).ToLowerInvariant();
            var item = new Item
            {
                Source = source, Pack = pack ?? "",
                Kind = kind ?? ext switch { ".glb" => "model", ".json" => "text", ".ttf" => "font", ".otf" => "font", ".pcpack" => "pack", ".wav" => "music", _ => "texture" }
            };
            item.Target = target ?? Guess(item);
            Items.Add(item); return item;
        }
        internal static string Guess(Item i) => i.Kind == "font" ? "remaster" : i.Kind == "music" ? "FE_MUSIC_MAINMENU" :
            i.Kind == "gameplay" ? "menu" : Path.GetFileNameWithoutExtension(i.Source);

        /// <summary>What is wrong with a file, or null.</summary>
        internal string Problem(Item item)
        {
            try
            {
                Json.Check(item.Target.Trim() != "", L.T("Write what it replaces: the name of the resource or its hash."));
                var c = new Change(item.Row());
                if (item.Contents != null)
                    Json.Check(item.Kind == "texture" && item.Contents.Length > 0 && item.Contents.Length <= c.Limit,
                        L.F("Cannot import this texture: {0}", item.Source));
                else using (Safe.Open(item.Source, c.Limit)) { }
                if (c.Atlas) using (Safe.Open(Path.ChangeExtension(item.Source, ".txt"), 262144)) { }
                Json.Check(!Items.Any(x => x != item && string.Equals(x.File, item.File, StringComparison.OrdinalIgnoreCase) && !string.Equals(x.Source, item.Source, StringComparison.OrdinalIgnoreCase)),
                    L.T("There is another file with the same name. Rename one of them."));
                Json.Check(!(Wear == 1 || Wear == 2) || item.Kind == "texture" || item.Kind == "model", L.T("A suit only takes textures and models."));
                return null;
            }
            catch (Exception e) when (e is IOException || e is InvalidDataException || e is UnauthorizedAccessException) { return e.Message; }
        }

        internal Package Build()
        {
            Json.Check(Name.Trim() != "", L.T("Give the mod a name."));
            Json.Check(Author.Trim() != "", L.T("Write who made the mod."));
            Json.Check(!FromTexMod || Items.Count > 0, L.T("Keep at least one texture."));
            foreach (var i in Items) { var bad = Problem(i); Json.Check(bad == null, Path.GetFileName(i.Source) + ": " + bad); }
            string type = Items.Any(x => x.Kind == "model") ? "model" : Items.Count == 0 ? Type : Items[0].Kind;
            var manifest = new Obj {
                { "id", FinalId }, { "name", Name.Trim() }, { "version", "1.0.0" }, { "author", Author.Trim() }, { "format", 1 }, { "type", type },
                { "editions", Edition == 0 ? new[] { "original", "remaster" } : new[] { Edition == 1 ? "original" : "remaster" } },
                { "changes", Items.Select(x => x.Row()).ToArray() }
            };
            if (Wear == 1 || Wear == 2) { manifest["type"] = "skin"; manifest["mode"] = "add"; manifest["character"] = Wear == 1 ? "spiderman" : "venom"; }
            else if (Wear == 3 && type == "model") manifest["mode"] = "replace";
            var body = Json.Pretty(manifest);
            var m = Mod.Parse(body);
            if (FromTexMod)
            {
                for (int i = 0; i < m.Changes.Count; ++i)
                    for (int k = 0; k < i; ++k)
                        if (m.Changes[i].Kind == "texture" && m.Changes[k].Kind == "texture")
                            Json.Check(!m.Changes[i].Overlaps(m.Changes[k]), L.T("Two textures replace the same resource."));
            }
            var pkg = new Package();
            pkg.Add("mod.json", Json.Utf8.GetBytes(body));
            for (int i = 0; i < m.Changes.Count; ++i)
            {
                var c = m.Changes[i]; var file = Items[i].Source;
                if (!pkg.Files.ContainsKey(c.File)) pkg.Add(c.File, Items[i].Contents ?? Safe.Load(file, c.Limit));
                if (c.Atlas && !pkg.Files.ContainsKey(Path.ChangeExtension(c.File, ".txt"))) pkg.Add(Path.ChangeExtension(c.File, ".txt"), Safe.Load(Path.ChangeExtension(file, ".txt"), 262144));
            }
            return pkg;
        }
    }
}
