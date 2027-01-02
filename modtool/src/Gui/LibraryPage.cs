// NATIVE. The mods that are installed, in the order in which they apply, and the examples. Both share the list and the detail.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    /// <summary>Previews of the mods: the preview.png, else the first PNG that the mod brings. Read once and kept small.</summary>
    internal static class Previews
    {
        static readonly Dictionary<string, Image> kept = new Dictionary<string, Image>();
        public static Image Of(Shell shell, Mod m)
        {
            string key = (m.Example ? "" : m.PathName) + "|" + m.Id + "|" + (m.Raw ?? "").GetHashCode();
            if (kept.TryGetValue(key, out var image)) return image;
            if (kept.Count > 300) kept.Clear();
            foreach (var name in new[] { "preview.png" }.Concat(m.Changes.Where(c => (c.Kind == "texture" || c.Kind == "ui") && c.File.EndsWith(".png", StringComparison.OrdinalIgnoreCase)).Select(c => c.File)).Take(3))
                if ((image = Read(shell, m, name)) != null) break;
            return kept[key] = image;
        }
        static Image Read(Shell shell, Mod m, string name)
        {
            try
            {
                byte[] data;
                if (m.Example) shell.Ws.Samples[m.Id].Files.TryGetValue(name, out data);
                else { var path = Safe.Below(m.PathName, name); if (!File.Exists(path)) return null; data = Safe.Load(path, 4 * Safe.MiB); }
                // The header is checked before Windows decodes anything.
                if (data == null || data.Length < 33 || !data.Take(8).SequenceEqual(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 })) return null;
                int N(int i) => System.Net.IPAddress.NetworkToHostOrder(BitConverter.ToInt32(data, i));
                if (N(8) != 13 || N(12) != 0x49484452 || N(16) < 1 || N(20) < 1 || N(16) > 4096 || N(20) > 4096 || (long)N(16) * N(20) > 4194304) return null;
                using (var ms = new MemoryStream(data, false)) using (var full = Image.FromStream(ms, false, true))
                {
                    float k = Math.Min(1, 900f / Math.Max(full.Width, full.Height));
                    return new Bitmap(full, Math.Max(1, (int)(full.Width * k)), Math.Max(1, (int)(full.Height * k)));
                }
            }
            catch (Exception) { return null; }
        }
        public static string Glyph(Mod m) => m.Type switch { "skin" => Ic.Suit, "model" => Ic.Model, "texture" => Ic.Texture, "ui" => Ic.Screen, "font" => Ic.Font, "text" => Ic.Words, "music" => Ic.Music, "sound" => Ic.Sound, "pack" => Ic.Pack, _ => Ic.Other };
        public static Color Tint(Mod m) => !m.Valid ? Bad : m.Conflicts.Count > 0 ? Warn : m.Enabled ? Accent : Faint;
        public static void Draw(Graphics g, Shell shell, Mod m, Rectangle r)
        {
            Fill(g, r, Well, 5);
            var i = Of(shell, m);
            if (i != null) Picture_.Fit(g, i, Rectangle.Inflate(r, -S(2), -S(2))); else Theme.Glyph(g, Glyph(m), 18, Color.FromArgb(150, 160, 176), r);
        }
    }

    internal sealed class LibraryPage : Page
    {
        static readonly string[] categories = { "Suits", "Textures", "Models", "Interface", "Fonts", "Texts", "Music", "Sounds", "Packs", "Other" };
        readonly bool samples;
        readonly Field search; readonly Picker filter; readonly RowList list; readonly Empty empty; readonly Btn up, down, off; readonly Note hint;
        readonly Panel card; readonly Picture_ picture; readonly Note title, line; readonly Sheet sheet; readonly Btn main, edit, zip, folder, remove;
        List<Mod> shown = new List<Mod>(); bool setting;
        Mod Now => list.Index >= 0 && list.Index < shown.Count ? shown[list.Index] : null;

        public LibraryPage(Shell shell, bool examples) : base(shell)
        {
            samples = examples;
            search = Put(new Field(L.T("Search"), L.T("Search by name, author, ID or target"), Ic.Search)); search.Edited += Fill;
            filter = Put(new Picker(L.T("Show"), new[] { L.T("All"), L.T("Only on"), L.T("Only off") }.Concat(categories.Select(L.T)).ToArray())); filter.Changed += Fill;
            list = Put(new RowList(L.T(examples ? "Examples" : "Library")) { RowHeight = 66, Spacing = 6, BackColor = Window, Draw = Row, Name_ = i => shown[i].Title + ", " + L.T(shown[i].Status), Empty = L.T("Nothing matches the search.") });
            list.Hit = (i, r, p) => { var m = shown[i < 0 ? -1 - i : i]; if (samples || !Switch(r).Contains(p)) return false; if (i >= 0) Shell.Guard(() => Shell.Turn(m, !m.Enabled)); return true; };
            list.Chosen += Inspect; list.Activated += () => Shell.Guard(Main);
            if (!examples) { list.Grab = i => !Filtered; list.Reordered += (a, b) => Shell.Guard(() => Shell.Place_(shown[a], b)); }
            up = Button(Look.Normal, Ic.Up, L.T("Move up") + "  (Alt+↑)", () => Step(-1), null, true); down = Button(Look.Normal, Ic.Down, L.T("Move down") + "  (Alt+↓)", () => Step(1), null, true);
            off = Button(Look.Ghost, null, L.T("Turn everything off"), Shell.AllOff);
            hint = Put(new Note(L.T("The lowest one wins. Drag to reorder."), Small, Faint));
            up.Visible = down.Visible = off.Visible = hint.Visible = !examples;
            empty = Put(examples ? new Empty(Ic.Examples, L.T("No examples"), L.T("This build does not include examples.")) :
                new Empty(Ic.Library, L.T("There are no mods yet"), L.T("Drop a ZIP or a folder here, install one of the examples or start your own mod."),
                    Shell.Button(Look.Primary, Ic.Import, L.T("Import a ZIP…"), Shell.ChooseFile), Shell.Button(Look.Normal, Ic.Examples, L.T("See the examples"), () => Shell.Go(Place.Examples)), Shell.Button(Look.Normal, Ic.Create, L.T("New mod"), () => Shell.Go(Place.Create))));

            card = Card();
            picture = Put(new Picture_(), card); title = Put(new Note("", Head, Ink), card); line = Put(new Note("", Small, Faint), card);
            main = Button(Look.Primary, null, "", Main, card); edit = Button(Look.Normal, Ic.Code, L.T("Edit JSON"), () => Shell.Edit(Now), card);
            zip = Button(Look.Normal, Ic.Export, L.T("Export .usmmod"), () => Shell.ExportPackage(Now), card, true); folder = Button(Look.Normal, Ic.Folder, L.T("Open folder"), () => Shell.Open(Now.PathName), card, true);
            remove = Button(Look.Danger, Ic.Remove, L.T("Remove from the library"), () => Shell.Remove(Now), card, true);
            folder.Visible = remove.Visible = !examples;
            sheet = Put(new Sheet(L.T("Detail")) { BackColor = Theme.Panel }, card);
        }
        public override string Heading => L.T(samples ? "Examples" : "Library");
        public override string Sub => samples ? L.T("Small mods to learn from") : Shell.Summary();
        public override void Search() { search.Box.Focus(); search.Box.SelectAll(); }
        internal (string word,int category) Filters
        {
            get => (search.Text,filter.Index);
            set
            {
                setting=true;
                try { search.Text=value.word;filter.Index=value.category; }
                finally { setting=false; }
            }
        }
        bool Filtered => search.Text.Trim() != "" || filter.Index != 0;

        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), gap = S(Pad), detail = Math.Max(S(296), Math.Min(S(430), w * 34 / 100)), left = w - detail - gap, c = S(Theme.Control), pick = S(170);
            search.SetBounds(x, 0, left - pick - S(Gap), c); filter.SetBounds(x + left - pick, 0, pick, c);
            int bottom = samples ? 0 : S(46), y = c + S(12);
            list.SetBounds(x, y, left, h - y - bottom); empty.SetBounds(x, 0, w, h);
            up.SetBounds(x, h - c, S(38), c); down.SetBounds(x + S(44), h - c, S(38), c);
            off.SetBounds(x + left - off.Want, h - c, off.Want, c); hint.SetBounds(x + S(94), h - c, left - S(100) - off.Want, c);
            card.SetBounds(x + left + gap, 0, detail, h);
            int p = S(16), k = detail - 2 * p, shot = Math.Max(S(84), Math.Min(k * 9 / 16, h * 30 / 100));
            picture.SetBounds(p, p, k, shot); y = p + shot + S(12);
            title.SetBounds(p, y, k, S(26)); line.SetBounds(p, y + S(26), k, S(20)); y += S(56);
            int icons = S(38) + S(6), three = samples ? icons : 3 * icons;
            // The main action goes beside the others when its text fits, and above them when it does not.
            edit.IconOnly = false; edit.IconOnly = main.Want + edit.Want + S(6) + three > k;
            bool above = main.Least + edit.Want + S(6) + three > k; if (above) edit.IconOnly = false;
            int e = above ? k - three : edit.Want, at = p; main.SetBounds(p, y, above ? k : k - e - S(6) - three, c);
            if (above) y += c + S(6); else at = main.Right + S(6);
            edit.SetBounds(at, y, e, c); at += e + S(6);
            foreach (var b in samples ? new[] { zip } : new[] { zip, folder, remove }) { b.SetBounds(at, y, S(38), c); at += icons; }
            y += c + S(14); sheet.SetBounds(p, y, k + S(8), h - y - S(10));
        }
        static Rectangle Switch(Rectangle r) => new Rectangle(r.Right - S(54), r.Y + (r.Height - S(20)) / 2, S(38), S(20));
        void Row(Graphics g, Rectangle r, int i, bool chosen, bool hot)
        {
            var m = shown[i]; var back = chosen ? Chosen : hot ? Raised : Theme.Panel;
            Theme.Fill(g, r, back, 3);
            if (chosen) Theme.Fill(g,new Rectangle(r.Left,r.Top+S(2),S(4),r.Height-S(4)),ActionRed,1);
            int x = r.X + S(14);
            var shot = new Rectangle(x, r.Y + S(9), S(72), r.Height - S(18)); Previews.Draw(g, Shell, m, shot); x = shot.Right + S(14);
            int right = r.Right - S(14);
            if (!samples)
            {
                var s = Switch(r); Flip.Draw(g, s, m.Enabled, m.Enabled || m.Fixed.Count == 0, back); right = s.X - S(12);
                if (!m.Valid || m.Conflicts.Count > 0 || m.Worn && m.Enabled) { string t = L.T(m.Status); int k = Wide(t, Caption) + S(16); right -= k; Chip(g, t, Previews.Tint(m), right, r.Y + r.Height / 2, back); right -= S(10); }
            }
            else if (Shell.Data.All.Any(a => a.Id == m.Id)) { string t = L.T("Installed"); int k = Wide(t, Caption) + S(16); right -= k; Chip(g, t, Accent, right, r.Y + r.Height / 2, back); right -= S(10); }
            Theme.Text(g, m.Title, Strong, m.Enabled || samples ? Ink : Soft, new Rectangle(x, r.Y + S(12), right - x, S(22)));
            Theme.Text(g, L.T(m.Category) + (string.IsNullOrEmpty(m.Author) ? "" : "  ·  " + m.Author + "  ·  " + m.Version), Small, chosen ? Soft : Faint, new Rectangle(x, r.Y + S(34), right - x, S(20)));
        }

        public override void Renew() => Fill();
        void Fill()
        {
            if (setting) return;
            var from = samples ? Shell.Ws.Samples.Values.Select(p => p.Info).OrderBy(m => m.Title, StringComparer.CurrentCultureIgnoreCase).ToList() : Shell.Data.All;
            string word = search.Text.Trim();
            bool Has(string v) => v != null && v.IndexOf(word, StringComparison.OrdinalIgnoreCase) >= 0;
            shown = from.Where(m => (filter.Index <= 0 || filter.Index == 1 && m.Enabled || filter.Index == 2 && !m.Enabled || filter.Index > 2 && m.Category == categories[filter.Index - 3])
                && (Has(m.Title) || Has(m.Name) || Has(m.Id) || Has(m.Author) || m.Tags.Any(Has) || m.Changes.Any(c => Has(c.Target) || Has(c.Pack) || Has(c.File)))).ToList();
            bool none = from.Count == 0;
            empty.Visible = none; list.Visible = search.Visible = filter.Visible = !none; card.Visible = shown.Count > 0;
            up.Visible = down.Visible = off.Visible = hint.Visible = !none && !samples;
            int at = shown.FindIndex(m => samples ? m.Id == Shell.SelectedSample : m.PathName == Shell.SelectedPath);
            setting = true; list.Set(shown.Count, Math.Max(0, at)); setting = false; Inspect();
        }
        void Inspect()
        {
            if (setting) return;
            var m = Now; card.Visible = m != null;
            int i = m == null ? -1 : Shell.Data.All.IndexOf(m); up.Enabled = i > 0; down.Enabled = i >= 0 && i < Shell.Data.All.Count - 1; off.Enabled = Shell.Data.All.Any(x => x.Enabled);
            if (m == null) return;
            if (samples) Shell.SelectedSample = m.Id; else Shell.SelectedPath = m.PathName;
            bool have = samples && Shell.Data.All.Any(x => x.Id == m.Id);
            picture.Show(Previews.Of(Shell, m), Previews.Glyph(m), L.T(m.Category));
            title.Text = m.Title; line.Text = m.Raw == null ? "" : m.Id + "  ·  " + m.Version + "  ·  " + m.Author;
            main.Text = samples ? L.T(have ? "See it in the library" : "Install") : L.T(m.Enabled ? "Turn off" : "Turn on"); main.AccessibleName = main.Text;
            main.Look = samples && have || m.Enabled ? Look.Normal : Look.Primary; main.Enabled = samples || m.Enabled || m.Fixed.Count == 0;
            edit.Text = L.T(samples ? "See JSON" : "Edit JSON"); edit.Enabled = m.Raw != null; zip.Enabled = m.Fixed.Count == 0;
            sheet.Clear(); Describe(sheet, m); sheet.Done(); Arrange();
        }
        internal static void Describe(Sheet s, Mod m)
        {
            foreach (var e in m.Errors) s.Call(Ic.Error, Bad, e);
            foreach (var c in m.Conflicts.Take(12)) s.Call(Ic.Conflicts, Warn, c);
            if (m.Description != "") s.Para(m.Description, Ink).Space(4);
            foreach (var n in m.Notes.Take(12)) s.Call(Ic.Info, Soft, n);
            if (m.Changes.Count > 0)
            {
                s.Head(m.Changes.Count == 1 ? L.T("1 change") : L.F("{0} changes", m.Changes.Count));
                foreach (var c in m.Changes.Take(60)) s.Pair(CreatePage.Short(c.Kind), c.Target + (c.Pack == "" ? "" : "  [" + c.Pack + "]") + "\n" + c.File);
                s.Space(6);
            }
            s.Head(L.T("About it"));
            s.Pair(L.T("Type"), L.T(m.Category));
            s.Pair(L.T("Editions"), m.Editions.Length == 0 ? L.T("Both") : string.Join(", ", m.Editions.Select(e => e == "original" ? "Original" : "Remaster")));
            if (m.Requires.Length > 0) s.Pair(L.T("Needs"), string.Join("\n", m.Requires));
            if (m.After.Length > 0) s.Pair(L.T("Loads after"), string.Join("\n", m.After));
            if (m.Incompatible.Length > 0) s.Pair(L.T("Incompatible"), string.Join("\n", m.Incompatible));
            if (m.Tags.Length > 0) s.Pair(L.T("Tags"), string.Join(", ", m.Tags));
        }
        void Main()
        {
            var m = Now; if (m == null || !main.Enabled) return;
            if (samples) Shell.Install(m); else Shell.Turn(m, !m.Enabled);
        }
        void Step(int d) { var m = Now; if (m == null || samples) return; Shell.Place_(m, Shell.Data.All.IndexOf(m) + d); }
        public override bool Key(Keys k)
        {
            if (samples) return false;
            if (k == (Keys.Alt | Keys.Up)) { Shell.Guard(() => Step(-1)); return true; }
            if (k == (Keys.Alt | Keys.Down)) { Shell.Guard(() => Step(1)); return true; }
            return false;
        }
    }
}
