// NATIVE. Saved combinations: which mods are on, in which order and for which edition.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal sealed class ProfilesPage : Page
    {
        readonly Field name; readonly Btn keep, import, load, export, archive; readonly RowList list, order; readonly Panel card; readonly Note title, about, warning; readonly Empty empty;
        List<ModPreset> items = new List<ModPreset>(); string chosen; int broken;
        ModPreset Now => list.Index >= 0 && list.Index < items.Count ? items[list.Index] : null;
        public ProfilesPage(Shell shell) : base(shell)
        {
            name = Put(new Field(L.T("Name of the new profile"), L.T("Name of the new profile"))); name.Box.MaxLength = 48; name.Edited += () => keep.Enabled = name.Text.Trim() != "";
            name.Box.KeyDown += (s, e) => { if (e.KeyCode == Keys.Enter && keep.Enabled) { e.SuppressKeyPress = true; Shell.Guard(Save); } };
            keep = Button(Look.Primary, Ic.Save, L.T("Save the current list"), Save); keep.Enabled = false;
            import = Button(Look.Normal, Ic.Import, L.T("Import JSON…"), Import);
            list = Put(new RowList(L.T("Profiles")) { RowHeight = 58, Spacing = 6, BackColor = Window, Draw = Row, Name_ = i => items[i].Title }); list.Chosen += Show_; list.Activated += () => { if (load.Enabled) Shell.Guard(Load_); };
            card = Card(); title = Put(new Note("", Head, Ink), card); about = Put(new Note("", Small, Soft), card); warning = Put(new Note("", Body, Warn, true), card);
            order = Put(new RowList(L.T("Mods of the profile")) { RowHeight = 34, BackColor = Theme.Panel, Draw = OrderRow, Name_ = i => Now.Order[i] }, card);
            load = Button(Look.Primary, Ic.Check, L.T("Load in the library"), Load_, card); export = Button(Look.Normal, Ic.Export, L.T("Export JSON"), Export, card); archive = Button(Look.Danger, Ic.Remove, L.T("Archive"), Archive, card); Shell.Tip(archive, L.T("Archive")); Shell.Tip(export, L.T("Export JSON"));
            empty = Put(new Empty(Ic.Profiles, L.T("No saved profiles"), L.T("A profile keeps which mods are on, their order and the edition. Write a name above to save the list you have now.")));
        }
        public override string Heading => L.T("Profiles");
        public override string Sub => L.T("Combinations of mods to go back to");
        public override void Search() { name.Box.Focus(); name.Box.SelectAll(); }
        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), c = S(Theme.Control), k = keep.Want, m = import.Want, gap = S(Gap), y = c + S(14);
            int field = Math.Min(S(340), w - k - m - 3 * gap); name.SetBounds(x, 0, field, c); keep.SetBounds(x + field + gap, 0, k, c); import.SetBounds(x + w - m, 0, m, c);
            int left = Math.Max(S(250), w * 36 / 100); list.SetBounds(x, y, left, h - y); card.SetBounds(x + left + S(Pad), y, w - left - S(Pad), h - y); empty.SetBounds(x, y, w, h - y);
            int p = S(20), cw = card.Width - 2 * p, ch = card.Height, bottom = ch - p - c;
            title.SetBounds(p, p - S(2), cw, S(28)); about.SetBounds(p, p + S(26), cw, S(20));
            int warn = warning.Text == "" ? 0 : High(warning.Text, Body, cw) + S(8); warning.SetBounds(p, p + S(54), cw, warn);
            order.SetBounds(p, p + S(56) + warn, cw, bottom - S(12) - p - S(56) - warn);
            export.IconOnly = archive.IconOnly = false; if (load.Want + export.Want + archive.Want + 2 * gap > cw) archive.IconOnly = true; if (load.Want + export.Want + archive.Want + 2 * gap > cw) export.IconOnly = true;
            load.SetBounds(p, bottom, load.Want, c); export.SetBounds(load.Right + gap, bottom, export.Want, c); archive.SetBounds(p + cw - archive.Want, bottom, archive.Want, c);
        }
        void Row(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            var p = items[i]; Fill(g, r, on ? Chosen : hot ? Raised : Theme.Panel, 7);
            Theme.Text(g, p.Title, Strong, Ink, new Rectangle(r.X + S(16), r.Y + S(9), r.Width - S(32), S(21)));
            Theme.Text(g, Line_(p), Small, on ? Soft : Faint, new Rectangle(r.X + S(16), r.Y + S(30), r.Width - S(32), S(19)));
        }
        static string Line_(ModPreset p) => (p.Edition == "original" ? "Original" : "Remaster") + "  ·  " + L.F("{0} of {1} on", p.Enabled.Length, p.Order.Length);
        void OrderRow(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            var id = Now.Order[i]; var m = Shell.Data.All.FirstOrDefault(a => a.Id == id); bool live = Now.Enabled.Contains(id);
            string state = m == null ? L.T("Not installed") : L.T(live ? "On" : "Off"); var c = m == null ? (live ? Bad : Faint) : live ? Accent : Faint; int k = Wide(state, Caption) + S(16);
            Theme.Text(g, m?.Title ?? id, live ? Strong : Body, live ? Ink : Soft, new Rectangle(r.X + S(12), r.Y, r.Width - S(24) - k, r.Height)); Chip(g, state, c, r.Right - k - S(6), r.Y + r.Height / 2, Theme.Panel);
        }
        public override void Renew()
        {
            items = ModPreset.List(Shell.Ws, out broken);
            list.Set(items.Count, Math.Max(0, items.FindIndex(p => p.PathName == chosen))); empty.Visible = items.Count == 0; list.Visible = card.Visible = items.Count > 0; Show_();
            if (broken > 0) Shell.Log(L.F("{0} profile files cannot be read.", broken));
        }
        void Show_()
        {
            var p = Now; if (p == null) return;
            chosen = p.PathName; title.Text = p.Title; about.Text = Line_(p); order.Set(p.Order.Length, -1);
            var missing = p.Missing(Shell.Data).ToArray(); load.Enabled = missing.Length == 0;
            warning.Text = missing.Length > 0 ? L.F("These mods of the profile are not installed: {0}", string.Join(", ", missing)) : broken > 0 ? L.F("{0} profile files cannot be read.", broken) : ""; Arrange();
        }
        void Save() { var p = ModPreset.Capture(Shell.Data, name.Text).Save(Shell.Ws); chosen = p.PathName; name.Text = ""; Renew(); Shell.Say(L.F("Profile “{0}” saved.", p.Title)); }
        void Load_() => Shell.Loaded(Now);
        void Archive()
        {
            var p = Now; p.Archive(Shell.Ws); Renew();
            Shell.Say(L.F("Profile “{0}” archived in the backups.", p.Title), L.T("Undo"), () => { chosen = new ModPreset(p.Original).Save(Shell.Ws).PathName; Renew(); });
        }
        void Import()
        {
            using (var d = new OpenFileDialog { Filter = L.T("Mod profiles") + " (*.json)|*.json", CheckFileExists = true, RestoreDirectory = true })
                if (d.ShowDialog(Shell) == DialogResult.OK) { var p = new ModPreset(Safe.Read(d.FileName)).Save(Shell.Ws); chosen = p.PathName; Renew(); Shell.Say(L.F("Profile “{0}” saved.", p.Title)); }
        }
        void Export()
        {
            var dir = Shell.Ws.NewOutput("perfil"); Safe.New(Safe.Below(dir, "perfil.json"), Json.Utf8.GetBytes(Now.Original));
            Shell.Say(L.F("Profile “{0}” exported.", Now.Title), L.T("Open folder"), () => Shell.Open(dir));
        }
    }
}
