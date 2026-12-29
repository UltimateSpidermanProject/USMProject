using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using UsmModTool.Core;
using UsmModTool.Gui;

namespace UsmModTool
{
    // Small, generated fixtures run without an installed game or any downloaded mods.
    internal static class TexModTests
    {
        static void Add(ZipArchive zip, string name, byte[] content)
        {
            using (var output = zip.CreateEntry(name).Open())
                output.Write(content, 0, content.Length);
        }

        static string Archive(string folder, string name, Action<ZipArchive> fill)
        {
            string path = Safe.Below(folder, name + ".tpf");
            using (var stream = new MemoryStream())
            {
                using (var zip = new ZipArchive(stream, ZipArchiveMode.Create, true)) fill(zip);
                Safe.New(path, stream.ToArray());
            }
            return path;
        }

        internal static void Queue(Shell shell, string root, Action<bool, string> pass)
        {
            var folder = Safe.Below(root, "texmod");
            var paths = new[] { Safe.Below(folder, "sample.tpf"), Safe.Below(folder, "TexMod.log") };
            var original = shell.Draft;
            shell.Dropped(paths);
            pass(!shell.TexModBusy && shell.TexModWaiting == 2 && shell.Draft == original,
                "Dropping TexMod files keeps an existing draft");
            shell.CancelTexMods();
            var game = shell.Ws.Game;
            try
            {
                shell.Ws.Game = "";
                shell.Draft = new Draft();
                shell.Dropped(paths);
                Captures.Wait(() => !shell.TexModBusy, 10000);
                pass(shell.Where == Place.Create && shell.Draft.FromTexMod && shell.TexModWaiting == 1,
                    "The queue opens one TexMod for review");
                shell.Draft.Author = "Test";
                shell.Draft.Items.Single().Target = "US_BODY_HIGH";
                string id = shell.Draft.FinalId;
                shell.Create(shell.Draft.Build());
                Captures.Wait(() => !shell.TexModBusy, 10000);
                pass(!shell.Data.All.Single(m => m.Id == id).Enabled && shell.TexModWaiting == 0 &&
                     shell.Draft.FromTexMod && shell.Draft.Name == "texmod", "Create advances to the next file and installs disabled");
            }
            finally { shell.Ws.Game = game; shell.CancelTexMods(); }
        }

        internal static void Check(string root, Action<bool, string> pass, Action<Action, string> reject)
        {
            var vector = new byte[1024 + 11];
            for (int i = 0; i < 1024; ++i) vector[i + 7] = (byte)(i & 255);
            pass(TexModIndex.Checksum(vector, 7, 1024) == 0x48F4B3D9u,
                "TexMod CRC uses only the selected surface and omits the final complement");

            string folder = Safe.Below(root, "texmod");
            Safe.Ensure(folder);
            const string source = "USM.EXE_0x48F4B3D9.png";
            const string row = "0x48F4B3D9|" + source + "\r\n";
            var image = new Picture(4, 4);
            for (int i = 0; i < image.Px.Length; i += 4)
            {
                image.Px[i] = (byte)i;
                image.Px[i + 2] = 180;
                image.Px[i + 3] = 255;
            }
            byte[] png = image.ToPng();
            var archive = Archive(folder, "sample", zip => {
                Add(zip, "texmod.def", Json.Utf8.GetBytes(row));
                Add(zip, source, png);
            });
            var log = Safe.Below(folder, "TexMod.log");
            Safe.New(log, Json.Utf8.GetBytes(row));
            Safe.New(Safe.Below(folder, source), png);
            pass(TexMod.Accepts(archive) && TexMod.Accepts(log) && TexMod.Accepts(Path.Combine(folder, "texmod.def")) &&
                !TexMod.Accepts("other.log") && !TexMod.Accepts("sample.zip") && !TexMod.Accepts("other.def"),
                "TexMod recognizes packages and specific definition filenames");

            Draft Read(string path) => TexMod.Prepare(TexMod.Load(path), null);
            var draft = Read(archive);
            var item = draft.Items.Single();
            pass(draft.FromTexMod && item.Kind == "texture" && item.Target == "" &&
                item.Contents != null && Picture.FromBytes(item.Contents).Px.SequenceEqual(image.Px),
                "A TexMod package without a game yields an editable texture with no guessed target");
            draft.Name = "Test texture";
            draft.Author = "Test";
            reject(() => draft.Build(), "An unresolved TexMod ID cannot become a game resource name");
            item.Target = "US_BODY_HIGH";
            draft.Wear = 1;
            var package = draft.Build().Ready();
            var change = package.Info.Changes.Single();
            pass(package.Info.Variant && package.Info.Type == "skin" && change.Target == item.Target &&
                change.Hash == Names.Hash(item.Target) && package.Files[change.File].SequenceEqual(item.Contents),
                "A manually mapped texture builds a native suit with the selected game resource");
            pass(item.Thumbnail != null && item.Thumbnail.W == 4 && item.Thumbnail.H == 4,
                "TexMod keeps a preview for the review list");
            var lib = new Library();
            lib.All.Add(package.Info);
            TexMod.Summary(draft, lib, out string conflicts);
            pass(conflicts.Contains(package.Info.Title) && !package.Info.Enabled,
                "The review warns about overlapping resources without enabling mods");
            var same = draft.Add("another.png", "texture", "0x" + change.Hash.ToString("X8"));
            same.Contents = item.Contents;
            reject(() => draft.Build(), "A game name and its numeric hash cannot target the same texture twice");
            draft.Items.Clear();
            reject(() => draft.Build(), "An empty TexMod draft cannot be installed");
            var unnamed = Archive(folder, "no-manifest", zip => Add(zip, "nested/" + source, png));
            pass(Read(unnamed).Items.Single().Contents.SequenceEqual(item.Contents),
                "Texture IDs can be read from file names without a definition");
            var loose = Read(log);
            pass(loose.FromTexMod && loose.Items.Count == 1 && loose.Items[0].Target == "" &&
                Picture.FromBytes(loose.Items[0].Contents).Px.SequenceEqual(image.Px),
                "TexMod.log resolves a texture relative to the log");

            string duplicate = Archive(folder, "duplicate", zip => {
                Add(zip, "texmod.def", Json.Utf8.GetBytes(row + "0x48F4B3D9|second.png\r\n"));
                Add(zip, source, png);
                Add(zip, "second.png", png);
            });
            reject(() => Read(duplicate), "TexMod rejects two replacements for the same ID");
            string unsafePath = Archive(folder, "unsafe", zip => {
                Add(zip, "texmod.def", Json.Utf8.GetBytes(row));
                Add(zip, source, png);
                Add(zip, "../outside.png", png);
            });
            reject(() => Read(unsafePath), "TexMod rejects archive entries that leave the folder");
            pass(!File.Exists(Path.Combine(root, "outside.png")), "Rejected TexMod paths do not write files");

            var outside = Safe.Below(folder, "texmod.def");
            Safe.New(outside, Json.Utf8.GetBytes("0x48F4B3D9|../outside.png"));
            reject(() => Read(outside), "Loose definitions cannot read outside their folder");
            string broken = Archive(folder, "broken", zip => {
                Add(zip, "texmod.def", Json.Utf8.GetBytes(row));
                Add(zip, source, png.Take(png.Length - 5).ToArray());
            });
            reject(() => Read(broken), "TexMod rejects a truncated PNG inside a valid package");
            string cut = Safe.Below(folder, "truncated.tpf");
            Safe.New(cut, new byte[] { 0x50, 0x4B, 3, 4, 0, 0 });
            reject(() => Read(cut), "TexMod rejects a truncated archive");
        }
    }
}
