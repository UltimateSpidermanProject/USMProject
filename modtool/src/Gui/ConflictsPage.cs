// NATIVE. What stops a mod from working and which mod wins when two change the same thing.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal sealed class ConflictsPage : Page
    {
        readonly RowList list; readonly Panel card; readonly Note title, line; readonly Sheet sheet; readonly Btn win, first, second, edit; readonly Empty empty; readonly Versus versus;
        List<object> rows = new List<object>(); string chosen;
        object Now => list.Index >= 0 && list.Index < rows.Count ? rows[list.Index] : null;
        public ConflictsPage(Shell shell) : base(shell)
        {
            list = Put(new RowList(L.T("Conflicts")) { RowHeight = 62, Spacing = 6, BackColor = Window, Draw = Row, Name_ = i => Head_(rows[i]) + ". " + Line_(rows[i]) }); list.Chosen += Show_;
            card = Card(); title = Put(new Note("", Head, Ink), card); line = Put(new Note("", Small, Soft), card); versus = Put(new Versus(shell), card); sheet = Put(new Sheet(L.T("Detail")) { BackColor = Theme.Panel }, card);
            win = Button(Look.Primary, Ic.Up, "", () => Win(), card); first = Button(Look.Normal, null, "", () => TurnOff(true), card); second = Button(Look.Normal, null, "", () => TurnOff(false), card);
            edit = Button(Look.Primary, Ic.Code, L.T("Edit JSON"), () => Shell.Edit((Mod)Now), card);
            empty = Put(new Empty(Ic.Check, L.T("Everything fits"), L.T("No mod has errors and no two active mods change the same thing."), Shell.Button(Look.Normal, Ic.Library, L.T("Go to the library"), () => Shell.Go(Place.Library))));
        }
        public override string Heading => L.T("Conflicts");
        public override string Sub => rows.Count == 0 ? "" : L.T("The lowest mod on the list wins");
        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), left = Math.Max(S(300), w * 42 / 100), c = S(Theme.Control), p = S(20);
            empty.SetBounds(x, 0, w, h); list.SetBounds(x, 0, left, h); card.SetBounds(x + left + S(Pad), 0, w - left - S(Pad), h);
            int k = card.Width - 2 * p, bottom = h - p - c; title.SetBounds(p, p - S(2), k, S(28)); line.SetBounds(p, p + S(26), k, S(20));
            int two = (k - S(Gap)) / 2;
            if (Now is Library.Clash)
            {
                versus.SetBounds(p, p + S(58), k, Math.Min(S(210), Math.Max(S(110), h - S(300)))); int y = versus.Bottom + S(16);
                sheet.SetBounds(p, y, k, bottom - c - S(Gap) - S(14) - y);
                win.SetBounds(p, bottom - c - S(Gap), k, c); first.SetBounds(p, bottom, two, c); second.SetBounds(p + k - two, bottom, two, c);
            }
            else { sheet.SetBounds(p, p + S(58), k, bottom - S(14) - p - S(58)); edit.SetBounds(p, bottom, two, c); first.SetBounds(p + k - two, bottom, two, c); }
        }
        static string Head_(object o) => o is Mod m ? m.Title : ((Library.Clash)o).Target;
        static string Line_(object o) => o is Mod m ? m.Errors.First() : L.F("{0} wins over {1}", ((Library.Clash)o).Winner.Title, ((Library.Clash)o).Loser.Title);
        static string Key_(object o) => o is Mod m ? m.PathName : string.Join("|", new[] { ((Library.Clash)o).Winner.Id, ((Library.Clash)o).Loser.Id }.OrderBy(i => i, StringComparer.Ordinal)) + ((Library.Clash)o).Kind + ((Library.Clash)o).Target;
        void Row(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            var o = rows[i]; Fill(g, r, on ? Chosen : hot ? Raised : Theme.Panel, 7); var c = o is Mod ? Bad : Warn;
            Theme.Glyph(g, o is Mod ? Ic.Error : Ic.Conflicts, 18, c, new Rectangle(r.X + S(8), r.Y, S(34), r.Height));
            Theme.Text(g, Head_(o), Strong, Ink, new Rectangle(r.X + S(50), r.Y + S(11), r.Width - S(64), S(21))); Theme.Text(g, Line_(o), Small, Soft, new Rectangle(r.X + S(50), r.Y + S(32), r.Width - S(64), S(19)));
        }
        public override void Renew()
        {
            rows = Shell.Data.All.Where(m => !m.Valid).Cast<object>().Concat(Shell.Data.Clashes).ToList();
            empty.Visible = rows.Count == 0; list.Visible = card.Visible = rows.Count > 0; list.Set(rows.Count, Math.Max(0, rows.FindIndex(o => Key_(o) == chosen))); Show_();
        }
        void Show_()
        {
            var o = Now; if (o == null) return;
            chosen = Key_(o); var clash = o as Library.Clash; var mod = o as Mod;
            versus.Visible = win.Visible = second.Visible = clash != null; edit.Visible = mod != null; first.Visible = clash != null || mod.Enabled;
            title.Text = Head_(o); sheet.Clear();
            if (clash != null)
            {
                line.Text = L.F("Both change this: {0}", CreatePage.Short(clash.Kind)) + (clash.Pack == "" ? "" : "  ·  " + clash.Pack); versus.Show(clash);
                win.Text = L.F("Make “{0}” win", clash.Loser.Title); first.Text = L.F("Turn off “{0}”", clash.Winner.Title); second.Text = L.F("Turn off “{0}”", clash.Loser.Title);
                sheet.Para(L.F("The game applies “{0}” last, so its version is the one you see. The rest of the changes of “{1}” still work.", clash.Winner.Title, clash.Loser.Title));
            }
            else { line.Text = mod.Raw == null ? mod.PathName : mod.Id + "  ·  " + mod.Version; first.Text = L.T("Turn off"); edit.Enabled = mod.Raw != null; LibraryPage.Describe(sheet, mod); }
            sheet.Done(); Arrange();
        }
        void Win()
        {
            var c = (Library.Clash)Now; var all = Shell.Data.All; Shell.Place_(c.Loser, all.IndexOf(c.Winner));
        }
        void TurnOff(bool winner) => Shell.Turn(Now is Library.Clash c ? winner ? c.Winner : c.Loser : (Mod)Now, false);

        /// <summary>The two mods side by side, with the one that wins marked.</summary>
        sealed class Versus : Control
        {
            readonly Shell shell; Library.Clash clash;
            public Versus(Shell s) { shell = s; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true); AccessibleRole = AccessibleRole.Graphic; }
            public void Show(Library.Clash c) { clash = c; AccessibleName = L.F("{0} wins over {1}", c.Winner.Title, c.Loser.Title); Invalidate(); }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics; g.Clear(Theme.Panel); if (clash == null) return;
                int gap = S(16), w = (Width - gap) / 2;
                void One(Mod m, int x, bool wins)
                {
                    var r = new Rectangle(x, 0, w, Height); Fill(g, r, wins ? Chosen : Raised, 8); if (wins) Frame(g, r, Accent, 1, 8);
                    Previews.Draw(g, shell, m, new Rectangle(x + S(10), S(10), w - S(20), Height - S(66)));
                    var back = wins ? Chosen : Raised; int chip = Wide(L.T(wins ? "Wins" : "Hidden"), Caption) + S(16);
                    Theme.Text(g, m.Title, Strong, Ink, new Rectangle(x + S(12), Height - S(50), w - S(30) - chip, S(20))); Theme.Text(g, m.Id, Small, Soft, new Rectangle(x + S(12), Height - S(29), w - S(30) - chip, S(18)));
                    Chip(g, L.T(wins ? "Wins" : "Hidden"), wins ? Accent : Soft, x + w - chip - S(10), Height - S(30), back);
                }
                One(clash.Winner, 0, true); One(clash.Loser, w + gap, false);
            }
        }
    }
}
