// NATIVE. The controls of the window. They draw themselves with Theme, work with the keyboard and keep the accessible role of the WinForms control they come from.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal enum Look { Normal, Primary, Ghost, Danger }

    internal class Btn : Button
    {
        public Look Look; public string Glyph; public bool On, IconOnly;
        bool hot, down;
        public Btn(Look look, string glyph, string text)
        {
            Look = look; Glyph = glyph; Text = text; AccessibleName = text;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            FlatStyle = FlatStyle.Flat; FlatAppearance.BorderSize = 0; UseMnemonic = false; Cursor = Cursors.Hand; TabStop = true;
        }
        /// <summary>The width the whole text needs.</summary>
        public int Want => IconOnly && HasIcons ? S(Theme.Control + 2) : S(28) + Wide(Text, Strong) + (Glyph != null && HasIcons ? S(24) : 0);
        /// <summary>The width that still shows the text, without its icon.</summary>
        public int Least => IconOnly && HasIcons ? Want : Want - (Glyph != null && HasIcons ? S(24) : 0) - S(8);
        protected override void OnMouseEnter(EventArgs e) { hot = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hot = down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = e.Button == MouseButtons.Left; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnTextChanged(EventArgs e) { Invalidate(); base.OnTextChanged(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; var back = Parent?.BackColor ?? Window; g.Clear(back);
            var r = ClientRectangle;
            Color fill = back, ink = Ink;
            switch (Look)
            {
                case Look.Primary: fill = down ? Mix(ActionRed, Color.Black, .14f) : hot ? AccentHot : ActionRed; ink = OnAccent; break;
                case Look.Normal: fill = On ? Chosen : hot ? Hover : Raised; ink = On ? Accent : Ink; break;
                case Look.Danger: fill = hot ? Mix(Raised, Bad, .18f) : Raised; ink = Bad; break;
                case Look.Ghost: fill = On ? Chosen : hot ? Hover : back; ink = On ? Accent : Soft; break;
            }
            if (!Enabled) { fill = Look == Look.Ghost ? back : Mix(back, Raised, .55f); ink = Mix(back, Faint, .72f); }
            if (fill != back) Fill(g, r, fill);
            bool icon = Glyph != null && HasIcons;
            if (IconOnly && icon) Theme.Glyph(g, Glyph, 15, ink, r);
            else
            {
                if (Width < Want - S(8)) icon = false;
                int side = S(10), extra = (icon ? S(24) : 0), room = Width - 2 * side - extra, w = Math.Min(room, Wide(Text, Strong)), x = (Width - w - extra) / 2;
                if (icon) { Theme.Glyph(g, Glyph, 15, ink, new Rectangle(x, 0, S(17), Height)); x += S(24); }
                Theme.Text(g, Text, Strong, ink, new Rectangle(x, 0, w + 1, Height));
            }
            if (Focused && ShowFocusCues) Frame(g, r, Look == Look.Primary ? Ink : Accent, 2);
        }
    }

    /// <summary>One of a few choices, side by side. Arrow keys move between them, as in any group of radio buttons.</summary>
    internal sealed class Segments : Control
    {
        sealed class Cell : RadioButton
        {
            bool hot;
            public Cell() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); Appearance = Appearance.Button; FlatStyle = FlatStyle.Flat; Cursor = Cursors.Hand; UseMnemonic = false; }
            protected override void OnMouseEnter(EventArgs e) { hot = true; Invalidate(); base.OnMouseEnter(e); }
            protected override void OnMouseLeave(EventArgs e) { hot = false; Invalidate(); base.OnMouseLeave(e); }
            protected override void OnPaint(PaintEventArgs e)
            {
                e.Graphics.Clear(Raised);
                if (Checked || hot) Fill(e.Graphics, Rectangle.Inflate(ClientRectangle, 0, 0), Checked ? ActionRed : Hover, 3);
                Theme.Text(e.Graphics, Text, Checked ? Strong : Body, Checked ? OnAccent : Soft, ClientRectangle, 0);
                if (Focused && ShowFocusCues) Frame(e.Graphics, ClientRectangle, Accent, 2, 5);
            }
        }
        readonly List<Cell> cells = new List<Cell>();
        public event Action Changed;
        bool quiet;
        public Segments(string name, params string[] options)
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.ContainerControl, true);
            AccessibleName = name; AccessibleRole = AccessibleRole.Grouping; TabStop = false;
            foreach (var o in options)
            {
                var c = new Cell { Text = o, AccessibleName = o, Checked = cells.Count == 0 };
                c.CheckedChanged += (s, e) => { c.Invalidate(); if (c.Checked && !quiet) Changed?.Invoke(); };
                cells.Add(c); Controls.Add(c);
            }
        }
        public int Index { get => cells.FindIndex(c => c.Checked); set { if (value < 0 || value >= cells.Count) return; quiet = true; cells[value].Checked = true; quiet = false; } }
        public void Rename(int i, string text) { cells[i].Text = text; cells[i].AccessibleName = text; cells[i].Invalidate(); }
        public int Want => S(6) + cells.Sum(c => Wide(c.Text, Strong) + S(26));
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            if (cells.Count == 0) return;
            int pad = S(3), x = pad, spare = Width - Want;
            for (int i = 0; i < cells.Count; i++)
            {
                int w = i == cells.Count - 1 ? Width - pad - x : Wide(cells[i].Text, Strong) + S(26) + spare / cells.Count;
                cells[i].SetBounds(x, pad, w, Height - 2 * pad); x += w;
            }
        }
        protected override void OnPaint(PaintEventArgs e) { e.Graphics.Clear(Parent?.BackColor ?? Window); Fill(e.Graphics, ClientRectangle, Raised); }
    }

    /// <summary>A switch with its text.</summary>
    internal sealed class Flip : CheckBox
    {
        public Flip(string text, bool on)
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            Text = text; AccessibleName = text; Checked = on; Cursor = Cursors.Hand; UseMnemonic = false;
        }
        public int Want => S(46) + Wide(Text, Body);
        public static void Draw(Graphics g, Rectangle r, bool on, bool live, Color back)
        {
            Fill(g, r, !live ? Mix(back, Raised, .7f) : on ? ActionRed : Mix(Raised, Soft, .28f), 12);
            int d = r.Height - S(6);
            Fill(g, new Rectangle(on ? r.Right - d - S(3) : r.X + S(3), r.Y + S(3), d, d), !live ? Mix(back, Faint, .6f) : on ? OnAccent : Dark ? Ink : Color.White, 12);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var back = Parent?.BackColor ?? Window; e.Graphics.Clear(back);
            Draw(e.Graphics, new Rectangle(S(2), (Height - S(18)) / 2, S(32), S(18)), Checked, Enabled, back);
            Theme.Text(e.Graphics, Text, Body, Enabled ? Ink : Faint, new Rectangle(S(42), 0, Width - S(42), Height));
            if (Focused && ShowFocusCues) Frame(e.Graphics, ClientRectangle, Accent, 2);
        }
    }

    /// <summary>A list that opens. The arrow keys change the choice without opening it.</summary>
    internal sealed class Picker : Btn
    {
        internal bool ShowGlobe;
        public readonly string[] Options; int index = -1;
        public event Action Changed;
        ContextMenuStrip menu;
        public Picker(string name, params string[] options) : base(Look.Normal, null, "") { Options = options; AccessibleName = name; AccessibleRole = AccessibleRole.ComboBox; Index = 0; Click += (s, e) => Open(); }
        public int Index { get => index; set { if (value < 0 || value >= Options.Length || value == index) return; index = value; Text = Options[value]; AccessibleDescription = Text; Changed?.Invoke(); } }
        void Open()
        {
            menu?.Dispose();
            menu = Menus.Make();
            for (int i = 0; i < Options.Length; i++) { int k = i; Menus.Add(menu, Options[i], null, () => Index = k).Checked = i == index; }
            menu.MinimumSize = new Size(Width, 0);
            menu.Show(this, 0, Height + S(4));
            if (index >= 0) menu.Items[index].Select();
        }
        protected override bool IsInputKey(Keys key) => key == Keys.Up || key == Keys.Down || base.IsInputKey(key);
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (!e.Alt && (e.KeyCode == Keys.Up || e.KeyCode == Keys.Down)) { Index += e.KeyCode == Keys.Up ? -1 : 1; e.Handled = true; }
            else if (e.KeyCode == Keys.F4 || e.Alt && e.KeyCode == Keys.Down) { Open(); e.Handled = true; }
            else base.OnKeyDown(e);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(Parent?.BackColor ?? Window);
            bool hot = Enabled && ClientRectangle.Contains(PointToClient(MousePosition));
            Fill(g, ClientRectangle, hot ? Hover : Raised);
            if (ShowGlobe) ToolSymbols.Draw(g,new Rectangle(S(10),(Height-S(19))/2,S(19),S(19)), "language", Ink,false);
            int left = S(ShowGlobe ? 37 : 12);
            Theme.Text(g, Text, Body, Enabled ? Ink : Faint, new Rectangle(left, 0, Width-left-S(28), Height));
            Theme.Glyph(g, Ic.More, 10, Soft, new Rectangle(Width - S(28), 0, S(16), Height));
            if (Focused && ShowFocusCues) Frame(g, ClientRectangle, Accent, 2);
        }
        protected override void Dispose(bool all) { if (all) menu?.Dispose(); base.Dispose(all); }
    }

    internal static class Menus
    {
        public static ContextMenuStrip Make() => new ContextMenuStrip { Font = Body, BackColor = Raised, ForeColor = Ink, Renderer = new ToolStripProfessionalRenderer(new Theme.MenuColors()) { RoundedEdges = false }, ShowImageMargin = false, ShowCheckMargin = true };
        public static ToolStripMenuItem Add(ContextMenuStrip m, string text, string shortcut, Action run)
        {
            var i = new ToolStripMenuItem(text) { ForeColor = Ink, Padding = new Padding(0, S(5), 0, S(5)), ShortcutKeyDisplayString = shortcut };
            i.Click += (s, e) => Shell.Guard(run);
            m.Items.Add(i); return i;
        }
    }

    /// <summary>A text box with its border, an icon and a hint while it is empty.</summary>
    internal sealed class Field : Control
    {
        sealed class Hint : Label { protected override void WndProc(ref Message m) { if (m.Msg == 0x84) { m.Result = (IntPtr)(-1); return; } base.WndProc(ref m); } protected override void OnPaint(PaintEventArgs e) { e.Graphics.Clear(BackColor); Theme.Text(e.Graphics, Text, Font, ForeColor, ClientRectangle); } }
        public readonly TextBox Box; readonly Hint hint; readonly string glyph; bool wrong;
        public event Action Edited;
        public Field(string name, string cue = "", string glyph = null)
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.ContainerControl, true);
            this.glyph = glyph; TabStop = false; Cursor = Cursors.IBeam;
            Box = new TextBox { BorderStyle = BorderStyle.None, Font = Body, BackColor = Raised, ForeColor = Ink, AccessibleName = name };
            hint = new Hint { Text = cue, Font = Body, ForeColor = Faint, BackColor = Raised, AutoSize = false, UseMnemonic = false, TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true };
            Controls.Add(hint); Controls.Add(Box);
            Box.TextChanged += (s, e) => { hint.Visible = Box.TextLength == 0; Edited?.Invoke(); };
            Box.GotFocus += (s, e) => Invalidate(); Box.LostFocus += (s, e) => Invalidate();
            Click += (s, e) => Box.Focus(); hint.Click += (s, e) => Box.Focus();
        }
        public override string Text { get => Box?.Text; set => Box.Text = value ?? ""; }
        public string Cue { set => hint.Text = value; }
        public bool Wrong { set { if (wrong == value) return; wrong = value; Invalidate(); } }
        protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); hint.ForeColor = Enabled ? Faint : Mix(Raised, Faint, .5f); }
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            if (Box == null) return;
            int x = S(12) + (glyph != null && HasIcons ? S(24) : 0), h = Box.PreferredHeight;
            Box.SetBounds(x, (Height - h) / 2, Width - x - S(10), h);
            hint.SetBounds(x, S(4), Width - x - S(10), Height - S(8));
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(Parent?.BackColor ?? Window);
            Fill(g, ClientRectangle, Raised);
            if (glyph != null) Theme.Glyph(g, glyph, 14, Soft, new Rectangle(S(10), 0, S(18), Height));
            if (wrong) Frame(g, ClientRectangle, Bad); else if (Box.Focused) Frame(g, ClientRectangle, Accent);
        }
    }

    /// <summary>Text that is only read. It ends in "…" when it does not fit.</summary>
    internal sealed class Note : Label
    {
        public bool IsPath;
        public Note(string text, Font font, Color color, bool wrap = false)
        {
            Text = text; Font = font; ForeColor = color; AutoSize = false; UseMnemonic = false; AutoEllipsis = !wrap; TextAlign = wrap ? ContentAlignment.TopLeft : ContentAlignment.MiddleLeft;
            Margin = Padding = Padding.Empty; BackColor = Color.Transparent; UseCompatibleTextRendering = false;
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Parent?.BackColor ?? Window);
            if (TextAlign == ContentAlignment.TopLeft) Wrapped(e.Graphics, Text, Font, ForeColor, ClientRectangle);
            else Theme.Text(e.Graphics, Text, Font, ForeColor, ClientRectangle, TextAlign == ContentAlignment.MiddleRight ? 1 : TextAlign == ContentAlignment.MiddleCenter ? 0 : -1, IsPath);
        }
    }

    /// <summary>Something taller than its room, with the wheel, the keys and a slim bar.</summary>
    internal abstract class Scroller : Control
    {
        int offset, grab = -1; bool overBar;
        protected Scroller()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
            TabStop = true;
        }
        protected abstract int Total { get; }
        protected virtual int Top_ => 0;
        protected int Room => Math.Max(1, Height - Top_);
        protected int Wheel_ = 72;
        protected int Offset { get => offset; set { int v = Math.Max(0, Math.Min(Math.Max(0, Total - Room), value)); if (v != offset) { offset = v; Moved(); } Invalidate(); } }
        protected virtual void Moved() { }
        protected bool Scrolls => Total > Room;
        protected int Inner => Width - (Scrolls ? S(ScrollWidth) : 0);
        Rectangle Thumb
        {
            get
            {
                int h = Math.Max(S(32), (int)((long)Room * Room / Math.Max(1, Total))), y = Top_ + (int)((long)(Room - h) * offset / Math.Max(1, Total - Room));
                return new Rectangle(Width - S(ScrollWidth) + S(4), y, S(6), h);
            }
        }
        protected void DrawBar(Graphics g) { if (Scrolls) Fill(g, Thumb, grab >= 0 || overBar ? Soft : Mix(BackColor, Soft, .45f), 3); }
        protected bool BarDown(MouseEventArgs e)
        {
            if (!Scrolls || e.X < Width - S(ScrollWidth) || e.Y < Top_ || e.Button != MouseButtons.Left) return false;
            var t = Thumb;
            if (e.Y < t.Top) Offset -= Room; else if (e.Y > t.Bottom) Offset += Room; else { grab = e.Y - t.Top; Invalidate(); }
            return true;
        }
        protected bool BarMove(MouseEventArgs e)
        {
            bool over = Scrolls && e.X >= Width - S(ScrollWidth);
            if (over != overBar) { overBar = over; Invalidate(); }
            if (grab < 0) return false;
            int free = Room - Thumb.Height;
            if (free > 0) Offset = (int)((long)(e.Y - grab - Top_) * (Total - Room) / free);
            return true;
        }
        protected bool BarUp() { if (grab < 0) return false; grab = -1; Invalidate(); return true; }
        protected override void OnMouseLeave(EventArgs e) { overBar = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseWheel(MouseEventArgs e) { Offset -= e.Delta * S(Wheel_) / 120; if (e is HandledMouseEventArgs h) h.Handled = true; base.OnMouseWheel(e); }
        protected override void OnResize(EventArgs e) { base.OnResize(e); Offset = offset; }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
    }

    /// <summary>Rows drawn on demand: it holds the 22,000 models of the game as well as three mods.</summary>
    internal sealed class RowList : Scroller
    {
        public sealed class Column { public string Text; public int Width, Align = -1; }
        public delegate void Painter(Graphics g, Rectangle r, int i, bool chosen, bool hot);
        public int RowHeight = 30, Spacing = 0; public Painter Draw; public Func<int, string> Name_ = i => ""; public Func<int, Rectangle, Point, bool> Hit; public Func<int, bool> Grab;
        public List<Column> Columns; public int SortBy = -1; public bool SortDown; public string Empty = "";
        public event Action Chosen, Activated; public event Action<int> HeaderClick; public event Action<int, int> Reordered;
        int count, index = -1, hot = -1, from = -1, to = -1; Point press;
        public RowList(string name) { AccessibleRole = AccessibleRole.List; label = AccessibleName = name; }
        readonly string label;
        protected override int Top_ => Columns == null ? 0 : S(30);
        int Step => S(RowHeight) + S(Spacing);
        protected override int Total => count * Step;
        public int Count => count;
        public int Index { get => index; set => Choose(value, false); }
        public void Set(int n, int choose) { count = n; hot = -1; index = -1; Offset = Offset; Choose(n == 0 ? -1 : choose, true); }
        void Choose(int i, bool always)
        {
            if (i >= count) i = count - 1;
            if (i == index && !always) return;
            index = i;
            if (i >= 0) Show(i);
            AccessibleName = i < 0 ? label : label + ": " + Name_(i);
            if (IsHandleCreated) AccessibilityNotifyClients(AccessibleEvents.NameChange, -1);
            Invalidate(); Chosen?.Invoke();
        }
        void Show(int i) { int y = i * Step; if (y < Offset) Offset = y; else if (y + Step > Offset + Room) Offset = y + Step - Room; }
        public Rectangle RowAt(int i) => new Rectangle(0, Top_ + i * Step - Offset, Inner, S(RowHeight));
        int At(Point p) { if (p.Y < Top_ || p.X >= Inner) return -1; int i = (p.Y - Top_ + Offset) / Step; return i < count ? i : -1; }
        public int[] Widths()
        {
            var w = Columns.Select(c => S(c.Width)).ToArray();
            w[0] = Math.Max(S(60), Inner - w.Skip(1).Sum());
            return w;
        }
        protected override bool IsInputKey(Keys k) => (k & Keys.KeyCode) == Keys.Up || (k & Keys.KeyCode) == Keys.Down || base.IsInputKey(k);
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (e.Handled || e.Alt || e.Control || count == 0) return;
            int page = Math.Max(1, Room / Step), i = index;
            switch (e.KeyCode)
            {
                case Keys.Up: i--; break; case Keys.Down: i++; break; case Keys.PageUp: i -= page; break; case Keys.PageDown: i += page; break;
                case Keys.Home: i = 0; break; case Keys.End: i = count - 1; break;
                case Keys.Space: case Keys.Enter: e.Handled = e.SuppressKeyPress = true; Activated?.Invoke(); return;
                default: return;
            }
            e.Handled = true; Index = Math.Max(0, Math.Min(count - 1, i));
        }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e); Focus();
            if (BarDown(e)) return;
            if (Columns != null && e.Y < Top_) { var w = Widths(); int x = 0; for (int c = 0; c < w.Length; c++) { if (e.X >= x && e.X < x + w[c]) HeaderClick?.Invoke(c); x += w[c]; } return; }
            int i = At(e.Location); if (i < 0) return;
            Index = i;
            if (e.Button == MouseButtons.Left && Hit != null && Hit(i, RowAt(i), e.Location)) return;
            if (e.Button == MouseButtons.Left && Reordered != null && (Grab == null || Grab(i))) { from = i; press = e.Location; }
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (BarMove(e)) return;
            if (from >= 0 && (to >= 0 || Math.Abs(e.Y - press.Y) > S(8)))
            {
                if (e.Y < Top_ + S(20)) Offset -= S(12); else if (e.Y > Height - S(20)) Offset += S(12);
                to = Math.Max(0, Math.Min(count, (e.Y - Top_ + Offset + Step / 2) / Step)); Cursor = Cursors.SizeNS; Invalidate(); return;
            }
            int i = At(e.Location); if (i != hot) { hot = i; Invalidate(); }
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (BarUp()) return;
            int a = from, b = to; from = to = -1; Cursor = Cursors.Default; Invalidate();
            if (a >= 0 && b >= 0 && b != a && b != a + 1) Reordered(a, b > a ? b - 1 : b);
        }
        protected override void OnMouseLeave(EventArgs e) { hot = -1; base.OnMouseLeave(e); }
        protected override void OnMouseDoubleClick(MouseEventArgs e) { base.OnMouseDoubleClick(e); int i = At(e.Location); if (i >= 0 && !(Hit != null && Hit(-1 - i, RowAt(i), e.Location))) Activated?.Invoke(); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(BackColor);
            if (count == 0 && Empty != "") Wrapped(g, Empty, Body, Soft, new Rectangle(S(20), Top_ + S(28), Width - S(40), Math.Max(1, Height - Top_ - S(28))), true);
            for (int i = Math.Max(0, Offset / Step); i < count; i++)
            {
                var r = RowAt(i);
                if (r.Top > Height) break;
                var state = g.Save(); g.SetClip(r); Draw(g, r, i, i == index, i == hot); g.Restore(state);
                if (i == index && Focused) Frame(g, r, Accent);
            }
            if (Columns != null)
            {
                Fill(g, new Rectangle(0, 0, Width, Top_), BackColor, 0);
                var w = Widths(); int x = 0;
                for (int c = 0; c < w.Length; c++)
                {
                    string mark = SortBy == c ? (SortDown ? "  ↓" : "  ↑") : "";
                    Theme.Text(g, Columns[c].Text + mark, Caption, SortBy == c ? Accent : Faint, new Rectangle(x + S(10), 0, w[c] - S(16), Top_ - S(2)), Columns[c].Align); x += w[c];
                }
                Fill(g, new Rectangle(0, Top_ - 1, Width, 1), Line, 0);
            }
            if (to >= 0) Fill(g, new Rectangle(0, Math.Max(0, Top_ + to * Step - Offset - S(Spacing) / 2 - S(1)), Inner, S(3)), Accent, 1);
            DrawBar(g);
        }
    }

    /// <summary>A column of text blocks: headings, paragraphs, pairs and warnings.</summary>
    internal sealed class Sheet : Scroller
    {
        sealed class Block { public Func<int, int> Measure; public Action<Graphics, Rectangle> Paint; public int Height; }
        readonly List<Block> blocks = new List<Block>(); int total; readonly List<string> spoken = new List<string>();
        public Sheet(string name) { AccessibleName = name; AccessibleRole = AccessibleRole.StaticText; Wheel_ = 60; }
        protected override int Total => total;
        public Sheet Clear() { blocks.Clear(); spoken.Clear(); total = 0; Offset = 0; return this; }
        Sheet Add(string say, Func<int, int> h, Action<Graphics, Rectangle> p) { blocks.Add(new Block { Measure = h, Paint = p }); if (say != null) spoken.Add(say); return this; }
        public Sheet Space(int px) => Add(null, w => S(px), (g, r) => { });
        public Sheet Head(string text, Color? c = null) => Add(text, w => S(28), (g, r) => Theme.Text(g, text, Strong, c ?? Ink, r));
        public Sheet Para(string text, Color? c = null, Font f = null) => Add(text, w => High(text, f ?? Body, w) + S(6), (g, r) => Wrapped(g, text, f ?? Body, c ?? Soft, r));
        public Sheet Pair(string name, string value, bool mono = false)
        {
            if (value.Length > 640) value = value.Substring(0, 640) + "…";
            int Left(int w) => Math.Min(S(130), w * 2 / 5);
            Font face = mono ? Mono : Body;
            return Add(name + ": " + value, w => Math.Max(S(24), Math.Max(High(name, Small, Left(w) - S(8)), High(value, face, w - Left(w))) + S(5)), (g, r) => { int k = Left(r.Width); Wrapped(g, name, Small, Faint, new Rectangle(r.X, r.Y + S(2), k - S(8), r.Height)); Wrapped(g, value, face, Ink, new Rectangle(r.X + k, r.Y, r.Width - k, r.Height)); });
        }
        public Sheet Call(string icon, Color c, string text) => Add(text, w => High(text, Body, w - S(48)) + S(26), (g, r) =>
        {
            r.Height -= S(8); Fill(g, r, Mix(BackColor, c, .12f));
            Theme.Glyph(g, icon, 15, c, new Rectangle(r.X + S(10), r.Y + S(8), S(18), S(20)));
            Wrapped(g, text, Body, Ink, new Rectangle(r.X + S(36), r.Y + S(8), r.Width - S(46), r.Height - S(10)));
        });
        public Sheet Done() { Measure(); AccessibleDescription = string.Join("\n", spoken); return this; }
        void Measure()
        {
            total = 0; int w = Math.Max(S(60), Width - S(ScrollWidth) - S(4));
            foreach (var b in blocks) total += b.Height = b.Measure(w);
            Offset = Offset; Invalidate();
        }
        protected override void OnResize(EventArgs e) { Measure(); base.OnResize(e); }
        protected override bool IsInputKey(Keys k) => k == Keys.Up || k == Keys.Down || base.IsInputKey(k);
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (e.Handled || e.Alt || e.Control) return;
            switch (e.KeyCode) { case Keys.Up: Offset -= S(40); break; case Keys.Down: Offset += S(40); break; case Keys.PageUp: Offset -= Room; break; case Keys.PageDown: Offset += Room; break; case Keys.Home: Offset = 0; break; case Keys.End: Offset = total; break; default: return; }
            e.Handled = true;
        }
        protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); Focus(); BarDown(e); }
        protected override void OnMouseMove(MouseEventArgs e) { base.OnMouseMove(e); BarMove(e); }
        protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); BarUp(); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(BackColor);
            int y = -Offset, w = Math.Max(S(60), Width - S(ScrollWidth) - S(4));
            foreach (var b in blocks) { if (y > Height) break; if (y + b.Height > 0) b.Paint(g, new Rectangle(0, y, w, b.Height)); y += b.Height; }
            DrawBar(g);
            if (Focused && Scrolls) Fill(g, new Rectangle(Width - S(1), 0, S(1), Height), Accent, 0);
        }
    }

    /// <summary>The time line of an animation.</summary>
    internal sealed class Slider : Control
    {
        int max = 1, value; public event Action Dragged;
        public Slider(string name)
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
            AccessibleName = name; AccessibleRole = AccessibleRole.Slider; TabStop = true; Cursor = Cursors.Hand;
        }
        public int Max { get => max; set { max = Math.Max(1, value); Value = this.value; } }
        public int Value { get => value; set { int v = Math.Max(0, Math.Min(max, value)); if (v == this.value) return; this.value = v; Invalidate(); } }
        void To(int x) { int side = S(8); Value = (int)((long)(x - side) * max / Math.Max(1, Width - 2 * side)); Dragged?.Invoke(); }
        protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); Focus(); if (Enabled) To(e.X); }
        protected override void OnMouseMove(MouseEventArgs e) { base.OnMouseMove(e); if (e.Button == MouseButtons.Left && Enabled) To(e.X); }
        protected override bool IsInputKey(Keys k) => k == Keys.Left || k == Keys.Right || base.IsInputKey(k);
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            int d = e.KeyCode == Keys.Left ? -1 : e.KeyCode == Keys.Right ? 1 : 0;
            if (d != 0) { Value += d * Math.Max(1, max / 50); Dragged?.Invoke(); e.Handled = true; }
        }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(Parent?.BackColor ?? Window);
            int side = S(8), w = Width - 2 * side, x = side + (int)((long)w * value / max), y = Height / 2;
            Fill(g, new Rectangle(side, y - S(2), w, S(4)), Raised, 2);
            if (!Enabled) return;
            Fill(g, new Rectangle(side, y - S(2), x - side, S(4)), Accent, 2);
            Fill(g, new Rectangle(x - S(7), y - S(7), S(14), S(14)), Focused ? AccentHot : Accent, 7);
        }
    }

    /// <summary>What a screen shows while it has nothing: what it is for and what to do.</summary>
    internal sealed class Empty : Panel
    {
        readonly string glyph, title, text; readonly Btn[] buttons;
        public Empty(string glyph, string title, string text, params Btn[] actions)
        {
            this.glyph = glyph; this.title = title; this.text = text; buttons = actions; DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Panel;
            Controls.AddRange(actions); AccessibleName = title + ". " + text; AccessibleRole = AccessibleRole.StaticText;
        }
        int Wide_ => Math.Min(Width - S(48), S(460));
        int Start => Math.Max(S(12), (Height - S(100) - High(text, Body, Wide_) - S(60)) / 2);
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            if (buttons == null || buttons.Length == 0) return;
            int gap = S(Gap), w = buttons.Sum(b => b.Want) + gap * (buttons.Length - 1), x = (Width - w) / 2, y = Start + S(100) + High(text, Body, Wide_) + S(18);
            foreach (var b in buttons) { b.SetBounds(x, y, b.Want, S(Theme.Control + 4)); x += b.Want + gap; }
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; int w = Wide_, x = (Width - w) / 2, y = Start;
            Theme.Glyph(g, glyph, 34, Faint, new Rectangle(0, y, Width, S(46)));
            Theme.Text(g, title, Theme.Head, Ink, new Rectangle(x, y + S(58), w, S(30)), 0);
            Wrapped(g, text, Body, Soft, new Rectangle(x, y + S(96), w, High(text, Body, w) + 4), true);
        }
    }

    /// <summary>The preview of a mod, or the icon of what it changes.</summary>
    internal sealed class Picture_ : Control
    {
        Image image; string glyph = "", words = "";
        public Picture_() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true); AccessibleRole = AccessibleRole.Graphic; }
        public void Show(Image i, string icon, string text) { image = i; glyph = icon; words = text; AccessibleName = text; Invalidate(); }
        public static void Fit(Graphics g, Image i, Rectangle r)
        {
            float k = Math.Min((float)r.Width / i.Width, (float)r.Height / i.Height); int w = Math.Max(1, (int)(i.Width * k)), h = Math.Max(1, (int)(i.Height * k));
            g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic; g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.HighQuality;
            using (var a = new System.Drawing.Imaging.ImageAttributes()) { a.SetWrapMode(System.Drawing.Drawing2D.WrapMode.TileFlipXY); g.DrawImage(i, new Rectangle(r.X + (r.Width - w) / 2, r.Y + (r.Height - h) / 2, w, h), 0, 0, i.Width, i.Height, GraphicsUnit.Pixel, a); }
            g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.Default;
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics; g.Clear(Parent?.BackColor ?? Window); Fill(g, ClientRectangle, Theme.Well);
            if (image != null) { Fit(g, image, Rectangle.Inflate(ClientRectangle, -S(6), -S(6))); return; }
            Theme.Glyph(g, glyph, 30, Color.FromArgb(130, 141, 158), new Rectangle(0, Height / 2 - S(34), Width, S(40)));
            Theme.Text(g, words, Small, Color.FromArgb(150, 160, 176), new Rectangle(S(8), Height / 2 + S(10), Width - S(16), S(22)), 0);
        }
    }
}
