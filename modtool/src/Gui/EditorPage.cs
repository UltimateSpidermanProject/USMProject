// NATIVE. The mod.json as text, with its line numbers, the check and what the file may say.
using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal sealed class EditorState
    {
        public Mod Mod; public string Saved = "", Text = "";
        public bool Edited => Mod != null && !Mod.Example && Text != Saved;
        public void Open(Mod m) { Mod = m; Saved = Text = (m.Raw ?? "").Replace("\r\n", "\n"); }
    }

    internal sealed class EditorPage : Page
    {
        readonly Panel frame; readonly Code code; readonly Gutter gutter; readonly Sheet side; readonly Btn save, check, back, undo; readonly Panel card; bool setting; Mod shown; int wrong; string verdict; bool good;
        EditorState State => Shell.Editor;
        public EditorPage(Shell shell) : base(shell)
        {
            frame = Card(); code = Put(new Code { AccessibleName = "mod.json" }, frame); gutter = Put(new Gutter(code), frame);
            card = Card(); side = Put(new Sheet(L.T("Check")) { BackColor = Theme.Panel }, card);
            back = Button(Look.Ghost, Ic.Back, L.T("Back"), () => Shell.Go(State.Mod?.Example == true ? Place.Examples : Place.Library));
            undo = Button(Look.Ghost, Ic.Undo, L.T("Discard changes"), () => { State.Text = State.Saved; Refill(true); }); check = Button(Look.Normal, Ic.Check, L.T("Check"), () => Try(true)); save = Button(Look.Primary, Ic.Save, L.T("Save mod.json"), Save);
            code.TextChanged += (s, e) => { if (setting) return; State.Text = code.Text.Replace("\r\n", "\n"); wrong = 0; verdict = null; Buttons(); gutter.Wrong = 0; if (verdict != shownVerdict) Side(); };
        }
        string shownVerdict;
        public override string Heading => State.Mod == null ? "mod.json" : State.Mod.Title;
        public override string Sub => State.Mod == null ? "" : State.Mod.Example ? L.T("Read-only. Install it to edit your copy.") : "mod.json  ·  " + State.Mod.Id;
        public override void Search() => code.Focus();
        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), c = S(Theme.Control), right = Math.Max(S(270), Math.Min(S(380), w * 32 / 100)), body = h - c - S(16), g = S(46), p = S(10);
            frame.SetBounds(x, 0, w - right - S(Pad), body); gutter.SetBounds(p / 2, p, g, body - 2 * p); code.SetBounds(p / 2 + g, p, frame.Width - g - p, body - 2 * p);
            card.SetBounds(x + w - right, 0, right, body); side.SetBounds(S(18), S(16), right - S(26), body - S(26));
            int y = h - c - S(2); back.SetBounds(x, y, back.Want, c); int at = x + w; foreach (var b in new[] { save, check, undo }) { at -= b.Want; b.SetBounds(at, y, b.Want, c); at -= S(Gap); }
        }
        public override void Renew() { if (State.Mod != shown) Refill(true); else Buttons(); }
        void Refill(bool fresh)
        {
            shown = State.Mod; setting = true; code.ReadOnly = shown == null || shown.Example || shown.Raw == null; code.Text = State.Text.Replace("\n", "\r\n"); code.Select(0, 0); setting = false;
            verdict = null; wrong = 0; gutter.Wrong = 0; if (shown != null && !shown.Example) Try(false); else Side(); Buttons(); gutter.Invalidate();
        }
        void Buttons() { bool own = shown != null && !shown.Example; save.Visible = check.Visible = undo.Visible = own; save.Enabled = undo.Enabled = State.Edited; }
        void Try(bool loud)
        {
            wrong = 0;
            try
            {
                var m = Shell.Data.All.FirstOrDefault(a => a.PathName == State.Mod.PathName) ?? State.Mod;
                Shell.Ws.Edit(m, State.Text, false); good = true; verdict = L.T("The JSON is valid and every file it names is there.");
            }
            catch (Exception e) when (e is InvalidDataException || e is IOException || e is UnauthorizedAccessException) { good = false; verdict = e.Message; if (e.Data["line"] is int line) { wrong = line; if (loud) code.Line(line); } }
            gutter.Wrong = wrong; Side();
        }
        public void Save()
        {
            if (!State.Edited) return;
            Try(true); if (!good) { Shell.Say(L.T("Not saved: the mod.json has a problem.")); return; }
            Shell.SaveManifest(State.Text); shown = State.Mod; Shell.Changed(); Buttons(); Side(); Shell.Say(L.T("mod.json saved. The previous version is in the backups."));
        }
        void Side()
        {
            shownVerdict = verdict; side.Clear(); var m = State.Mod; if (m == null) { side.Done(); return; }
            if (verdict != null) side.Call(good ? Ic.Check : Ic.Error, good ? Accent : Bad, verdict); else if (!m.Example) side.Call(Ic.Info, Soft, L.T("Edited. Check it or save it: saving also checks."));
            side.Head(L.T("Files it names"));
            if (m.Changes.Count == 0) side.Para(L.T("None yet."));
            foreach (var c in m.Changes.Take(40)) { bool here = m.Example || File.Exists(Path.Combine(m.PathName, c.File)); side.Pair(c.Kind, c.File + (here ? "" : "  — " + L.T("missing"))); }
            side.Space(8).Head(L.T("Fields")).Pair("format", L.T("Always 1.")).Pair("id, name", L.T("The ID is unique and does not change.")).Pair("version, author, type", L.T("Required.")).Pair("description", L.T("Text, or one per language: es, en, de, fr, it."))
                .Pair("changes", L.T("Each one has kind, target, file and, if it is only for one pack, pack.")).Pair("editions", "original, remaster").Pair("requires, load_after, incompatible", L.T("IDs of other mods.")).Pair("mode, character", L.T("For suits: add or replace, and spiderman or venom.")).Pair("tags", L.T("Words to find it."));
            side.Done();
        }

        sealed class Code : TextBox
        {
            public event Action Scrolled; int first = -1;
            [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr w, int m, IntPtr a, IntPtr b);
            public Code() { Multiline = true; WordWrap = false; AcceptsTab = true; MaxLength = 262144; BorderStyle = BorderStyle.None; Font = Mono; BackColor = Theme.Panel; ForeColor = Ink; ScrollBars = ScrollBars.Both; Theme.ScrollBars(this); }
            public int First => IsHandleCreated ? (int)SendMessage(Handle, 0xCE, IntPtr.Zero, IntPtr.Zero) : 0;
            public int Now => GetLineFromCharIndex(SelectionStart);
            public void Line(int n) { int at = GetFirstCharIndexFromLine(Math.Max(0, n - 1)); if (at < 0) return; Focus(); Select(at, 0); ScrollToCaret(); }
            int last = -1;
            protected override void WndProc(ref Message m)
            {
                base.WndProc(ref m);
                if (m.Msg == 0xF || m.Msg == 0x115 || m.Msg == 0x20A || m.Msg == 0x101 || m.Msg == 0x202) { int f = First, l = Now; if (f != first || l != last) { first = f; last = l; Scrolled?.Invoke(); } }
            }
            protected override bool ProcessCmdKey(ref Message msg, Keys k) { if (k == (Keys.Control | Keys.A)) { SelectAll(); return true; } return base.ProcessCmdKey(ref msg, k); }
        }
        sealed class Gutter : Control
        {
            readonly Code code; int wrong; public int Wrong { set { wrong = value; Invalidate(); } }
            public Gutter(Code c) { code = c; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); c.Scrolled += Invalidate; TabStop = false; AccessibleRole = AccessibleRole.None; }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics; g.Clear(Theme.Panel); int step = code.Font.Height, first = code.First, total = Math.Max(1, code.Lines.Length), now = code.Now;
                // The box says where a line is; from there they are all the same height.
                int at = code.GetFirstCharIndexFromLine(first), top = at < 0 ? 0 : code.GetPositionFromCharIndex(at).Y;
                int next = code.GetFirstCharIndexFromLine(first + 1); if (at >= 0 && next > 0) { int d = code.GetPositionFromCharIndex(next).Y - top; if (d > 0) step = d; }
                for (int i = first; i < total && top + (i - first) * step < Height; i++)
                {
                    var r = new Rectangle(0, top + (i - first) * step, Width - S(12), step); if (i + 1 == wrong) Fill(g, r, Mix(Theme.Panel, Bad, .25f), 3);
                    Theme.Text(g, (i + 1).ToString(), Mono, i + 1 == wrong ? Bad : i == now ? Soft : Mix(Theme.Panel, Faint, .75f), r, 1);
                }
            }
        }
    }
}
