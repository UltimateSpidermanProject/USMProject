using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace UsmModTool
{
    internal static class TexMod
    {
        internal sealed class Bundle
        {
            internal string Name, Author = "";
            internal readonly List<(uint id, byte[] png, Core.Picture thumbnail)> Textures = new List<(uint, byte[], Core.Picture)>();
        }

        const int MaxDefinition = 262144;
        static readonly Regex NamedImage = new Regex(@"(?:^|[_\- ])(?:0x)?([0-9a-f]{8})\.(?:png|bmp|tga|dds|jpe?g|jpe)$",
            RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        static bool Definition(string path)
        {
            string name = Path.GetFileName(path);
            return string.Equals(name, "texmod.def", StringComparison.OrdinalIgnoreCase) ||
                   string.Equals(name, "texmod.log", StringComparison.OrdinalIgnoreCase);
        }
        internal static bool Accepts(string path) => Definition(path) ||
            string.Equals(Path.GetExtension(path), ".tpf", StringComparison.OrdinalIgnoreCase);

        internal static string Text(byte[] data, int offset, int count)
        {
            string text;
            try { text = Json.Utf8.GetString(data, offset, count); }
            catch (DecoderFallbackException) { text = Encoding.GetEncoding(1252).GetString(data, offset, count); }
            return text.TrimStart('\ufeff').TrimEnd('\0', '\r', '\n');
        }

        static void Require(bool ok) => Json.Check(ok, L.T("Invalid or unsupported TexMod package."));

        static IEnumerable<(string id, string file)> Parse(byte[] bytes)
        {
            string body = Text(bytes, 0, bytes.Length);
            Require(!body.Contains('\0'));
            foreach (var row in body.Split('\n', '\r'))
            {
                var line = row.Trim();
                if (line == "" || line.StartsWith("#", StringComparison.Ordinal) || line.StartsWith(";", StringComparison.Ordinal)) continue;
                int split = line.IndexOf('|');
                Require(split > 0);
                yield return (line.Substring(0, split).Trim(), Safe.Relative(line.Substring(split + 1).Trim()));
            }
        }

        internal static Bundle Load(string path, CancellationToken token = default)
        {
            token.ThrowIfCancellationRequested();
            Require(Accepts(path));
            path = Path.GetFullPath(path);
            string folder = Path.GetDirectoryName(path);
            var bundle = new Bundle { Name = Path.GetFileNameWithoutExtension(path) };
            var ids = new HashSet<uint>();
            long remaining = Safe.Budget, raw = 0, packed = 0;
            void Add(string key, string file, Func<string, byte[]> read)
            {
                token.ThrowIfCancellationRequested();
                if (key.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) key = key.Substring(2);
                Require(key.Length == 8 && ids.Count < 512);
                Require(uint.TryParse(key, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint id) && ids.Add(id));
                byte[] bytes = read(file);
                Require((raw += bytes.Length) <= Safe.Budget);
                byte[] png = TexModImage.Convert(file, bytes, ref remaining, out var thumbnail);
                Require((packed += png.Length) <= Safe.Budget);
                bundle.Textures.Add((id, png, thumbnail));
            }
            if (Definition(path))
            {
                bundle.Name = Path.GetFileName(folder);
                foreach (var row in Parse(Safe.Load(path, MaxDefinition)))
                    Add(row.id, row.file, file => Safe.Load(Safe.Below(folder, file), 64 * Safe.MiB));
            }
            else
            {
                var archive = new TexModArchive(path);
                var author = archive.Comment.Split('\r','\n','\0')[0].Trim();
                if (author.Length <= 100 && !author.Any(char.IsControl)) bundle.Author = author;
                var definitions = archive.Files.Where(Definition).ToArray();
                Require(definitions.Length <= 1);
                byte[] Read(string file) => archive.Read(file, 64 * Safe.MiB);
                if (definitions.Length != 0)
                {
                    string def = definitions[0], prefix = def.Substring(0, def.LastIndexOf('/') + 1);
                    foreach (var row in Parse(archive.Read(def, MaxDefinition)))
                        Add(row.id, Safe.Relative(prefix + row.file), Read);
                }
                else
                    foreach (var file in archive.Files)
                    {
                        var match = NamedImage.Match(Path.GetFileName(file));
                        if (match.Success) Add(match.Groups[1].Value, file, Read);
                    }
            }
            Require(ids.Count > 0);
            return bundle;
        }

        static bool InPack(TexModIndex.Match match, string pack) =>
            match.Packs.Contains(pack, StringComparer.OrdinalIgnoreCase);
        static bool Is(TexModIndex.Match match, string name) => Change.Resource(match.Target) == Change.Resource(name);

        // A mixed retexture pack must stay active independently of the equipped suit.
        static int Hero(List<TexModIndex.Match>[] rows)
        {
            var certain = rows.Where(x => x.Count == 1).Select(x => x[0]).ToArray();
            if (certain.Any(x => Is(x, "US_BODY_HIGH") && InPack(x, "ULTIMATE_SPIDERMAN")) &&
                rows.All(list => list.Any(x => InPack(x, "ULTIMATE_SPIDERMAN") ||
                    new[] { "I_PM_SPIDEYHEAD", "I_HG_SPIDERMAN_ICON", "I_HG_SPIDERMAN_ICON_WHITE",
                            "US_CHAR_SPHEREMAP_NOINK_3", "US_CHAR_SPHEREMAP_INK", "SPIDEYWEBSTRING",
                            "FX_WEBSPLATB", "FX_WEB_SHOT", "FX_WEBTILE" }.Any(name => Is(x, name))))) return 1;
            if (certain.Any(x => Is(x, "VENOM_BODY") && InPack(x, "VENOM")) &&
                rows.All(list => list.Any(x => InPack(x, "VENOM") || InPack(x, "VENOM_SPIDER")))) return 2;
            return 0;
        }

        internal static Draft Prepare(Bundle bundle, TexModIndex index)
        {
            var rows = bundle.Textures.Select(t => index?.Lookup(t.id) ?? new List<TexModIndex.Match>()).ToArray();
            var draft = new Draft { Name = bundle.Name, Author = bundle.Author, FromTexMod = true, Wear = Hero(rows) };
            for (int i = 0; i < rows.Length; ++i)
            {
                var list = rows[i];
                var choices = list;
                if (list.Count > 1 && draft.Wear != 0)
                    choices = list.Where(m => InPack(m, draft.Wear == 1 ? "ULTIMATE_SPIDERMAN" : "VENOM")).ToList();
                var selected = choices.Count == 1 ? choices[0] : null;
                var texture = bundle.Textures[i];
                var item = draft.Add("texmod_0x" + texture.id.ToString("X8") + ".png",
                                     "texture", selected?.Target ?? "", selected?.Pack ?? "");
                item.Contents = texture.png;
                item.Thumbnail = texture.thumbnail;
                item.Candidates = list.Select(m => m.Target + (m.Pack == "" ? "" : " [" + m.Pack + "]"))
                    .Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(s => s, StringComparer.OrdinalIgnoreCase).ToArray();
            }
            return draft;
        }

        internal static string Summary(Draft draft, Library library, out string details)
        {
            var changes = new List<Change>();
            foreach (var item in draft.Items)
            {
                if (string.IsNullOrWhiteSpace(item.Target)) continue;
                try { changes.Add(new Change(item.Row())); }
                catch (InvalidDataException) { } // The editor displays the error on this row.
            }
            // Show potential overlap even for disabled mods. The Conflicts tab
            // separately tracks only changes that are active at the same time.
            var overlaps = library.All.Where(m => m.Valid &&
                (draft.Edition == 0 || m.Editions.Length == 0 || m.Editions.Contains(draft.Edition == 1 ? "original" : "remaster")) &&
                m.Changes.Any(other => changes.Any(other.Overlaps))).ToArray();
            string summary = L.F("{0} matched · {1} pending · {2} possible conflicts", changes.Count,
                                 draft.Items.Count - changes.Count, overlaps.Length);
            details = summary + string.Concat(overlaps.Take(12).Select(m => Environment.NewLine + m.Title));
            return summary;
        }
    }
}
