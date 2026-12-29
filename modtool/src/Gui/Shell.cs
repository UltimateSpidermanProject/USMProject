// Desktop mod manager. The toolbar, workspace and page actions share one window.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal enum Place { Library, Examples, Profiles, Conflicts, Create, Models, Animations, Textures, Settings, Editor }

    /// <summary>One screen. It lays itself out by hand so that it can follow the scale and the width.</summary>
    internal abstract class Page : Panel
    {
        protected readonly Shell Shell;
        protected Page(Shell shell) { Shell = shell; DoubleBuffered = true; BackColor = Window; Visible = false; }
        public abstract string Heading { get; }
        public virtual string Sub => "";
        /// <summary>Reads the data again. It runs when the screen opens and after every change.</summary>
        public virtual void Renew() { }
        protected abstract void Arrange(int w, int h);
        public void Arrange() { if (Width > 0 && Height > 0) Arrange(Width - S(Edge) * 2, Height - S(Pad)); }
        protected override void OnResize(EventArgs e) { base.OnResize(e); Arrange(); }
        public virtual bool Key(Keys k) => false;
        public virtual void Search() { }
        protected T Put<T>(T c, Control parent = null) where T : Control { (parent ?? this).Controls.Add(c); return c; }
        protected Btn Button(Look look, string glyph, string text, Action run, Control parent = null, bool icon = false) => Put(Shell.Button(look, glyph, text, run, icon), parent);
        protected Panel Card() => Put(new Card_());
        sealed class Card_ : Panel
        {
            public Card_() { DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Panel; }
            protected override void OnPaintBackground(PaintEventArgs e) { e.Graphics.Clear(Parent?.BackColor ?? Window); Fill(e.Graphics, ClientRectangle, BackColor, 8); }
        }
    }

    internal sealed partial class Shell : Form
    {
        internal static Shell Now;
        /// <summary>For the captures and the tests: the window never takes the focus and may be bigger than the screen.</summary>
        internal static bool Quiet;

        internal readonly Workspace Ws;
        internal Library Data => Ws.Library;
        internal bool Dirty { get; private set; }
        internal Draft Draft = new Draft();
        internal readonly ViewerState Viewer = new ViewerState();
        internal readonly EditorState Editor = new EditorState();
        internal readonly List<string> Activity = new List<string>();
        internal string SelectedPath, SelectedSample;

        Panel nav, top, host; Btn save, discard, play; Segments edition; Note heading, sub; ToolTip tips;
        Dictionary<Place, Page> pages; Toast toast; Question question; DropHere drop;
        Place place; bool leaving; float forced;

        internal Shell(Workspace workspace, float scale = 0)
        {
            Ws = workspace; Now = this; forced = scale;
            AutoScaleMode = AutoScaleMode.None; StartPosition = Quiet ? FormStartPosition.Manual : FormStartPosition.CenterScreen; KeyPreview = true;
            Icon = System.Drawing.Icon.ExtractAssociatedIcon(typeof(Shell).Assembly.Location);
            Theme.Dark = Ws.Settings["theme"] != "light";
            Theme.Scale = scale > 0 ? scale : Dpi() / 96f;
            Text = "USMProject Mods"; AllowDrop = true; BackColor = Window;
            var room = Screen.PrimaryScreen.WorkingArea;
            ClientSize = new Size(Math.Min(S(1280), room.Width - S(40)), Math.Min(S(780), room.Height - S(60)));
            Smallest();
            if (Ws.Settings["maximized"] == "yes" && !Quiet) WindowState = FormWindowState.Maximized;
            place = Data.All.Count == 0 ? Place.Examples : Place.Library;
            Build();
            Disposed += (s, e) => CancelTexMods();
            DragEnter += (s, e) => { if (e.Data.GetDataPresent(DataFormats.FileDrop) && question == null) { e.Effect = DragDropEffects.Copy; drop.Visible = true; drop.BringToFront(); } };
            DragLeave += (s, e) => drop.Visible = false;
            DragDrop += (s, e) => { drop.Visible = false; var files = e.Data.GetData(DataFormats.FileDrop) as string[]; BeginInvoke(new Action(() => Guard(() => Dropped(files ?? new string[0])))); };
        }
        protected override bool ShowWithoutActivation => Quiet;
        protected override CreateParams CreateParams { get { var p = base.CreateParams; if (!Quiet) p.ExStyle |= 0; return p; } }
        [DllImport("user32.dll")] static extern int GetDpiForWindow(IntPtr w);
        [DllImport("user32.dll")] static extern int GetDpiForSystem();
        static float Dpi() { try { return Math.Max(96, GetDpiForSystem()); } catch (EntryPointNotFoundException) { using (var g = Graphics.FromHwnd(IntPtr.Zero)) return g.DpiX; } }
        void Smallest()
        {
            var room = Quiet ? new Rectangle(0, 0, 9999, 9999) : Screen.FromControl(this).WorkingArea;
            MinimumSize = new Size(Math.Min(S(980), room.Width), Math.Min(S(560), room.Height));
        }
        protected override void WndProc(ref Message m)
        {
            const int DpiChanged = 0x02E0, MinMax = 0x0024;
            if (m.Msg == DpiChanged && forced == 0)
            {
                Theme.Scale = ((int)m.WParam & 0xFFFF) / 96f;
                var r = (int[])new int[4]; Marshal.Copy(m.LParam, r, 0, 4);
                MinimumSize = Size.Empty; SetBounds(r[0], r[1], r[2] - r[0], r[3] - r[1]); Smallest(); Build(); return;
            }
            base.WndProc(ref m);
            if (m.Msg == MinMax && Quiet) { Marshal.WriteInt32(m.LParam, 32, 9000); Marshal.WriteInt32(m.LParam, 36, 9000); Marshal.WriteInt32(m.LParam, 8, 9000); Marshal.WriteInt32(m.LParam, 12, 9000); }
        }
        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e); Theme.Caption_(this);
            if (forced == 0) try { float k = GetDpiForWindow(Handle) / 96f; if (k >= 1 && Math.Abs(k - Theme.Scale) > .01f) { Theme.Scale = k; BeginInvoke(new Action(() => { Smallest(); Build(); })); } } catch (EntryPointNotFoundException) { }
        }

        // ---- Building. A new language, theme or scale makes every control again; what the user was doing lives in the fields above.
        internal void Build()
        {
            var filters=pages?.Values.OfType<LibraryPage>().Select(p=>p.Filters).ToArray();
            SuspendLayout();
            foreach (Control c in Controls.Cast<Control>().ToArray()) { Controls.Remove(c); c.Dispose(); }
            tips?.Dispose(); question = null;
            BackColor = Window; Font = Body;
            if (IsHandleCreated) Theme.Caption_(this);
            tips = new ToolTip { OwnerDraw = true, InitialDelay = 320, ReshowDelay = 70, AutoPopDelay = 12000, ShowAlways = true };
            tips.Popup += (s,e) => e.ToolTipSize = HelpSize(tips.GetToolTip(e.AssociatedControl));
            tips.Draw += (s,e) => PaintHelp(e.Graphics,e.Bounds,e.ToolTipText);
            MakeStudioBar();
            edition = new Segments(L.T("Edition"), "Remaster", "Original") { Index = Data.Edition == "original" ? 1 : 0, Visible = Ws.HasRemaster };
            edition.Changed += () => { Data.Edition = edition.Index == 1 ? "original" : "remaster"; Ws.Settings["edition"] = Data.Edition; Changed(); };
            discard = Button(Look.Ghost, Ic.Undo, L.T("Discard changes"), Discard, true);
            save = Button(Look.Normal, Ic.Save, L.T("Save"), Persist);
            play = Button(Look.Primary, Ic.Play, L.T("Play"), Play);
            foreach (var c in new Control[] { edition, discard, save, play }) top.Controls.Add(c);
            Tip(save,ToolLabels.Hint("save")); Tip(play,ToolLabels.Hint("play")); Tip(edition,L.T("Edition"));

            var viewer = new ViewerPage(this);
            pages = new Dictionary<Place, Page> {
                { Place.Library, new LibraryPage(this, false) }, { Place.Examples, new LibraryPage(this, true) }, { Place.Profiles, new ProfilesPage(this) }, { Place.Conflicts, new ConflictsPage(this) },
                { Place.Create, new CreatePage(this) }, { Place.Models, viewer }, { Place.Animations, viewer }, { Place.Textures, viewer }, { Place.Settings, new SettingsPage(this) }, { Place.Editor, new EditorPage(this) } };
            if (filters!=null) {
                int i=0;
                foreach (var library in pages.Values.OfType<LibraryPage>()) library.Filters=filters[i++];
            }
            foreach (var p in pages.Values.Distinct()) host.Controls.Add(p);
            toast = new Toast(this) { Visible = false }; Controls.Add(toast);
            drop = new DropHere { Visible = false }; Controls.Add(drop);
            ResumeLayout();
            Arrange(); Go(place);
        }
        internal Btn Button(Look look, string glyph, string text, Action run, bool icon = false)
        {
            var b = new Btn(look, glyph, text) { IconOnly = icon };
            b.Click += (s, e) => Guard(run);
            if (icon) tips.SetToolTip(b, text);
            return b;
        }
        internal void Tip(Control c, string text) => tips.SetToolTip(c, text);

        protected override void OnResize(EventArgs e)
        {
            base.OnResize(e);
            if (nav == null || WindowState == FormWindowState.Minimized) return;
            if (!Quiet) Ws.Settings["maximized"] = WindowState == FormWindowState.Maximized ? "yes" : "no";
            Arrange();
        }
        void Arrange()
        {
            int w = ClientSize.Width, h = ClientSize.Height; if (w == 0 || h == 0) return;
            StudioLayout(w,h);
        }

        // ---- Moving around.
        internal Page Current => pages[place];
        internal Place Where => place;
        internal void Go(Place to)
        {
            place = to;
            var page = pages[to];
            if (page is ViewerPage v) v.Mode = to;
            foreach (var p in pages.Values.Distinct()) if (p != page) p.Visible = false;
            page.Visible = true; page.Arrange(); Changed();
        }
        /// <summary>Something changed: the counters, the bar on top and the open screen show it.</summary>
        internal void Changed()
        {
            Data.Resolve();
            sections[(int)Place.Conflicts].Alert = Data.All.Any(m=>!m.Valid) || Data.Clashes.Count>0;
            edition.Index = Data.Edition == "original" ? 1 : 0;
            Current.Renew();
            heading.Text = Current.Heading; sub.Text = Current.Sub; tips.SetToolTip(sub, sub.Text);
            TopBar();
        }
        internal string Summary()
        {
            if (Data.All.Count == 0) return "";
            int on = Data.All.Count(m => m.Enabled);
            return L.F("{0} of {1} on", on, Data.All.Count) + (Dirty ? "   ·   " + L.T("Not saved") : "");
        }
        protected override bool ProcessCmdKey(ref Message msg, Keys key)
        {
            if (question != null) { if (key == Keys.Escape) { question.Cancel(); return true; } return base.ProcessCmdKey(ref msg, key); }
            if (Current.Key(key)) return true;
            switch (key)
            {
                case Keys.Control | Keys.S: Guard(Persist); return true;
                case Keys.F5: Guard(RefreshAll); return true;
                case Keys.Control | Keys.P: Go(Place.Profiles); return true;
                case Keys.Control | Keys.F: Current.Search(); return true;
                case Keys.Control | Keys.N: Go(Place.Create); return true;
                case Keys.Control | Keys.O: Guard(ChooseFile); return true;
                case Keys.Escape: if (toast.Visible) { toast.Close(); return true; } break;
            }
            if ((key & Keys.Modifiers) == Keys.Control && (key & Keys.KeyCode) >= Keys.D1 && (key & Keys.KeyCode) <= Keys.D9) { Go((Place)((key & Keys.KeyCode) - Keys.D1)); return true; }
            return base.ProcessCmdKey(ref msg, key);
        }

        /// <summary>For the tests: the same path as a key.</summary>
        internal bool Press(Keys key) { var m = new Message(); return ProcessCmdKey(ref m, key); }

        // ---- Notices.
        internal static void Guard(Action run)
        {
            try { run?.Invoke(); }
            catch (Exception e) when (!(e is OutOfMemoryException) && Now != null) { Now.Fail(e); }
        }
        internal void Fail(Exception e)
        {
            bool known = e is Core.ToolException || e is InvalidDataException || e is IOException || e is UnauthorizedAccessException;
            Log("✖ " + (known ? e.Message : e.ToString())); toast.Show(e.Message, true, null, null);
        }
        internal void Say(string text, string action = null, Action run = null) { Log(text); toast.Show(text, false, action, run); }
        internal void Log(string text) { Activity.Add(DateTime.Now.ToString("HH:mm:ss") + "   " + text); if (Activity.Count > 200) Activity.RemoveAt(0); }
        internal void Ask(string title, string text, params (string text, Look look, Action run)[] options)
        {
            question?.Dispose(); toast.Visible = false;
            question = new Question(this, title, text, options, Behind(), () => { question = null; nav.Enabled = top.Enabled = host.Enabled = true; });
            Controls.Add(question); question.SetBounds(0, 0, ClientSize.Width, ClientSize.Height); question.BringToFront();
            nav.Enabled = top.Enabled = host.Enabled = false; question.Start();
        }
        Bitmap Behind()
        {
            var b = new Bitmap(Math.Max(1, ClientSize.Width), Math.Max(1, ClientSize.Height));
            foreach (var p in new[] { nav, top, host }) if (p.Width > 0 && p.Height > 0) p.DrawToBitmap(b, p.Bounds);
            using (var g = Graphics.FromImage(b)) using (var veil = new SolidBrush(Color.FromArgb(170, Dark ? Color.Black : Color.FromArgb(60, 66, 76)))) g.FillRectangle(veil, 0, 0, b.Width, b.Height);
            return b;
        }

        // ---- The library. An action that reads the folder again keeps the switches and the order that are still not saved.
        T Keeping<T>(Func<T> run)
        {
            if (!Dirty) return run();
            Json.Check(Ws.Fresh, L.T("The game or another window changed the mod list. Press F5 to read it again."));
            var order = Data.All.Select(m => m.PathName).ToList(); var on = new HashSet<string>(Data.All.Where(m => m.Enabled).Select(m => m.PathName));
            Ws.Reload();
            try { return run(); }
            finally
            {
                Data.All = Data.All.OrderBy(m => order.Contains(m.PathName) ? order.IndexOf(m.PathName) : int.MaxValue).ToList();
                foreach (var m in Data.All) if (order.Contains(m.PathName)) m.Enabled = on.Contains(m.PathName);
                Data.Resolve();
            }
        }
        internal void Persist()
        {
            if (place == Place.Editor && Editor.Edited) { ((EditorPage)pages[Place.Editor]).Save(); return; }
            Ws.Store(); Dirty = false; Changed();
            Say(L.T("Saved. If the game is open, restart it to see the changes."));
        }
        internal void Discard() { Ws.Reload(); Dirty = false; Changed(); Say(L.T("Back to the last saved list.")); }
        internal void RefreshAll()
        {
            void Read() { Ws.Reload(); Dirty = false; Changed(); Say(L.T("Library read again.")); }
            if (!Dirty) { Read(); return; }
            Ask(L.T("Read the library again?"), L.T("There are unsaved changes in the order or in what is on."),
                (L.T("Save and read"), Look.Primary, () => { Ws.Store(); Read(); }), (L.T("Discard them"), Look.Danger, Read), (L.T("Cancel"), Look.Normal, null));
        }
        internal void Turn(Mod m, bool on)
        {
            Json.Check(!on || m.Fixed.Count == 0, m.Title + ": " + (m.Fixed.FirstOrDefault() ?? ""));
            m.Enabled = on; Dirty = true; Changed();
        }
        internal void AllOff() { foreach (var m in Data.All) m.Enabled = false; Dirty = true; Changed(); }
        internal void Place_(Mod m, int to)
        {
            var before = Data.All.ToList(); int from = before.IndexOf(m);
            Data.Move(m, to - from);
            if (Data.All.SequenceEqual(before)) { if (to >= 0 && to < before.Count && to != from) Say(L.T("Its requirements fix that position.")); return; }
            Dirty = true; Changed();
        }
        internal void Loaded(ModPreset p)
        {
            p.Apply(Data); Ws.Settings["edition"] = Data.Edition; Dirty = true; Go(Place.Library);
            Say(L.F("Profile “{0}” loaded. Save to use it in the game.", p.Title), L.T("Save"), Persist);
        }
        internal void Select(Mod m) { if (m.Example) SelectedSample = m.Id; else SelectedPath = m.PathName; }
        void Import(string[] paths)
        {
            Mod last = null; int done = 0; var bad = new List<string>();
            foreach (var p in paths)
                try { last = Keeping(() => Ws.Install(Package.Import(p))); done++; }
                catch (Exception e) when (e is InvalidDataException || e is IOException || e is UnauthorizedAccessException) { bad.Add(Path.GetFileName(p) + ": " + e.Message); Log("✖ " + bad.Last()); }
            if (last != null) { Select(last); Go(Place.Library); }
            if (bad.Count > 0) { toast.Show(string.Join("\n", bad.Take(3)) + (bad.Count > 3 ? "\n…" : ""), true, null, null); return; }
            if (done == 1) Say(L.F("“{0}” imported. It starts off.", last.Title), L.T("Turn on"), () => Turn(Data.All.Single(m => m.PathName == last.PathName), true));
            else if (done > 1) Say(L.F("{0} mods imported. They start off.", done));
        }
        internal void ChooseFile()
        {
            using (var d = new OpenFileDialog { Title = L.T("Import a mod"), Filter = L.T("USMProject mods") + " / TexMod|*.zip;mod.json;*.tpf;texmod.def;texmod.log|TexMod|*.tpf;texmod.def;texmod.log", RestoreDirectory = true, Multiselect = true })
                if (d.ShowDialog(this) == DialogResult.OK) Dropped(d.FileNames);
        }
        internal void ChooseFolder()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Choose the folder that has the mod.json"), ShowNewFolderButton = false })
                if (d.ShowDialog(this) == DialogResult.OK) Import(new[] { d.SelectedPath });
        }
        internal void Dropped(string[] files)
        {
            bool Package_(string f) => Directory.Exists(f) || f.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) || Path.GetFileName(f).Equals("mod.json", StringComparison.OrdinalIgnoreCase);
            var mods = files.Where(Package_).ToArray();
            var other = files.Except(mods).ToArray();
            var tex = other.Where(TexMod.Accepts).ToArray();
            var loose = other.Except(tex).ToArray();
            if (mods.Length > 0) Import(mods);
            if (loose.Length > 0) { foreach (var f in loose) Draft.Add(f); Go(Place.Create); }
            if (tex.Length > 0) QueueTexMods(tex);
        }
        internal void Install(Mod sample)
        {
            var have = Data.All.FirstOrDefault(m => m.Id == sample.Id);
            if (have == null) have = Keeping(() => Ws.Install(Ws.Samples[sample.Id])); else { Select(have); Go(Place.Library); return; }
            string path = have.PathName; Select(have); Changed();
            Say(L.F("“{0}” is in the library. It starts off.", have.Title), L.T("Turn on"), () => { Turn(Data.All.Single(m => m.PathName == path), true); Go(Place.Library); });
        }
        internal void Create(Package p)
        {
            var made = Keeping(() => Ws.Install(p)); Draft = new Draft(); Select(made);
            if (TexModWaiting > 0)
            {
                Log(L.F("“{0}” created. It starts off.", made.Title));
                Go(Place.Create);
                NextTexMod();
                return;
            }
            Go(Place.Library);
            Say(L.F("“{0}” created. It starts off.", made.Title), L.T("Edit JSON"), () => Edit(Data.All.Single(m => m.Id == made.Id)));
        }
        internal void Remove(Mod m)
        {
            string path = m.PathName, name = m.Title;
            string to = Keeping(() => Ws.Retire(Data.All.Single(x => x.PathName == path)));
            Changed(); Say(L.F("“{0}” removed. Its folder is kept in the backups.", name), L.T("Undo"), () => Restore(to));
        }
        internal void Restore(string folder)
        {
            var m = Keeping(() => Ws.Return(folder)); Select(m); Go(Place.Library); Say(L.F("“{0}” is back in the library, off.", m.Title));
        }
        internal void ExportZip(Mod m) { var path = Ws.Zip(m, false); Say(L.F("ZIP saved: {0}", Path.GetFileName(path)), L.T("Open folder"), () => Open(Path.GetDirectoryName(path))); }
        internal void BackupAll() { var dir = Ws.BackupAll(); Say(L.T("Copy of the library and of the mod list saved."), L.T("Open folder"), () => Open(dir)); }
        internal void Edit(Mod m)
        {
            if (Editor.Mod != null && Editor.Edited && Editor.Mod.PathName != m.PathName)
            {
                Ask(L.F("Close “{0}” without saving?", Editor.Mod.Title), L.T("Its mod.json has changes that are not saved."),
                    (L.T("Go back to it"), Look.Primary, () => Go(Place.Editor)), (L.T("Discard them"), Look.Danger, () => { Editor.Open(m); Go(Place.Editor); }), (L.T("Cancel"), Look.Normal, null));
                return;
            }
            if (!Editor.Edited) Editor.Open(m);
            Go(Place.Editor);
        }
        internal void SaveManifest(string raw)
        {
            string path = Editor.Mod.PathName;
            Keeping(() => { Ws.Edit(Data.All.Single(x => x.PathName == path), raw, true); return 0; });
            Editor.Open(Data.All.Single(x => x.PathName == path));
        }
        internal void ChooseGame()
        {
            using (var d = new OpenFileDialog { Title = L.T("Choose USM.exe or a pack of the PC version"), Filter = "USM.exe, *.PCPACK|USM.exe;*.PCPACK", CheckFileExists = true, RestoreDirectory = true })
            {
                if (Directory.Exists(Ws.Game)) d.InitialDirectory = Ws.Game;
                if (d.ShowDialog(this) != DialogResult.OK) return;
                var root = Core.Game.Locate(d.FileName) ?? throw new Core.ToolException(L.T("The game is not there. Choose the folder that has USM.exe and the Data folder."));
                Ws.Game = root; Ws.Settings["game"] = root; Viewer.Reset(null); TexModGameChanged(); Build();
            }
        }
        internal void Open(string path)
        {
            if (Ws.Sandbox) return;
            Safe.Ensure(path); Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });
        }
        void Play()
        {
            if (Ws.Sandbox) return;
            Json.Check(File.Exists(Ws.Launcher), L.F("{0} was not found next to this program's folder.", Path.GetFileName(Ws.Launcher)));
            Safe.Direct(Ws.Launcher);
            Ws.Store(); Dirty = false; Changed();
            Process.Start(Ws.PlayCommand())?.Dispose();
            Say(L.F("Opening the game ({0})…", Data.Edition == "original" ? "Original" : "Remaster"));
        }
        internal void Language(string code)
        {
            if (code==L.Code || !L.Codes.Contains(code)) return;
            if (Dirty && !Ws.Fresh)
            {
                language.Index=Array.IndexOf(L.Codes,L.Code);
                Say(L.T("The game or another window changed the mod list. Press F5 to read it again."));
                return;
            }
            L.Code = code;
            Ws.Settings["language"]=code;
            Again();
        }
        internal void Look_(bool dark) { Theme.Dark = dark; Ws.Settings["theme"] = dark ? "dark" : "light"; Again(); }
        // The control that asked for it still has work to do in its own click, so this waits for it. The messages of each mod are written again too.
        void Again() => BeginInvoke(new Action(() => Guard(() => { if (Dirty) Keeping(() => 0); else Ws.Reload(); Build(); })));

        protected override void OnActivated(EventArgs e)
        {
            base.OnActivated(e);
            // The game writes the suit that is worn: with nothing pending, the list follows it.
            Guard(() =>
            {
                if (pages == null || question != null || Ws.Fresh) return;
                if (!Dirty) { Ws.Reload(); Changed(); }
                else toast.Show(L.T("The game or another window changed the mod list. Press F5 to read it again."), true, null, null);
            });
        }
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            base.OnFormClosing(e);
            if (leaving || Quiet || e.CloseReason != CloseReason.UserClosing || !Dirty && !Editor.Edited) return;
            e.Cancel = true;
            if (question != null) return;
            if (Editor.Edited)
                Ask(L.F("Close “{0}” without saving?", Editor.Mod.Title), L.T("Its mod.json has changes that are not saved."),
                    (L.T("Go back to it"), Look.Primary, () => Go(Place.Editor)), (L.T("Discard them"), Look.Danger, () => { Editor.Open(Editor.Mod); BeginInvoke(new Action(Close)); }), (L.T("Cancel"), Look.Normal, null));
            else
                Ask(L.T("Save before closing?"), L.T("There are unsaved changes in the order or in what is on."),
                    (L.T("Save and close"), Look.Primary, () => { Ws.Store(); leaving = true; Close(); }), (L.T("Close without saving"), Look.Danger, () => { leaving = true; Close(); }), (L.T("Cancel"), Look.Normal, null));
        }

        /// <summary>A notice at the bottom. A good one leaves by itself; a problem stays until it is closed.</summary>
        sealed class Toast : Panel
        {
            readonly Shell shell; readonly Timer clock = new Timer { Interval = 7000 }; Btn action, close; string text = ""; bool bad;
            public Toast(Shell s)
            {
                shell = s; DoubleBuffered = true; BackColor = Raised; AccessibleRole = AccessibleRole.Alert;
                clock.Tick += (o, e) => { if (ClientRectangle.Contains(PointToClient(MousePosition))) return; Close(); };
                close = new Btn(Look.Ghost, Ic.Close, L.T("Close")) { IconOnly = true }; close.Click += (o, e) => Close(); Controls.Add(close);
            }
            protected override void Dispose(bool all) { if (all) clock.Dispose(); base.Dispose(all); }
            public void Close() { clock.Stop(); Visible = false; }
            public void Show(string message, bool problem, string label, Action run)
            {
                text = message; bad = problem; AccessibleName = message;
                if (action != null) { Controls.Remove(action); action.Dispose(); action = null; }
                if (label != null) { action = new Btn(Look.Normal, null, label); action.Click += (o, e) => { Close(); Guard(run); }; Controls.Add(action); }
                Place_(); Visible = true; BringToFront(); Invalidate();
                clock.Stop(); if (!problem && !Quiet) clock.Start();
                if (IsHandleCreated) AccessibilityNotifyClients(AccessibleEvents.SystemAlert, -1);
            }
            public void Place_()
            {
                if (shell.host == null || text == "") return;
                int buttons = S(44) + (action == null ? 0 : action.Want + S(8)), most = Math.Min(S(640), shell.host.Width - S(48)), w = Math.Min(most, Wide(text.Split('\n').OrderByDescending(l => l.Length).First(), Body) + S(62) + buttons);
                int h = Math.Max(S(50), High(text, Body, w - S(58) - buttons) + S(28));
                SetBounds(shell.host.Left + (shell.host.Width - w) / 2, shell.ClientSize.Height - h - S(20), w, h);
                close.SetBounds(w - S(42), (h - S(32)) / 2, S(32), S(32)); action?.SetBounds(w - S(48) - action.Want, (h - S(32)) / 2, action.Want, S(32));
            }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics; g.Clear(Raised); var c = bad ? Bad : Accent; int buttons = S(44) + (action == null ? 0 : action.Want + S(8));
                using (var p = new Pen(Mix(Raised, c, .45f))) g.DrawRectangle(p, 0, 0, Width - 1, Height - 1);
                Fill(g, new Rectangle(0, 0, S(4), Height), c, 0);
                Theme.Glyph(g, bad ? Ic.Error : Ic.Check, 16, c, new Rectangle(S(14), 0, S(22), Height));
                int t = High(text, Body, Width - S(58) - buttons); Wrapped(g, text, Body, Ink, new Rectangle(S(48), (Height - t) / 2, Width - S(58) - buttons, t + S(2)));
            }
        }

        /// <summary>A question inside the window, over what was there.</summary>
        sealed class Question : Panel
        {
            readonly string title, text; readonly Btn[] buttons; readonly Action cancel, end; Bitmap behind; Rectangle card;
            public Question(Shell s, string title, string text, (string text, Look look, Action run)[] options, Bitmap behind, Action end)
            {
                this.title = title; this.text = text; this.behind = behind; this.end = end; DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Panel;
                AccessibleRole = AccessibleRole.Dialog; AccessibleName = title + ". " + text;
                buttons = options.Select(o => { var b = new Btn(o.look, null, o.text); b.Click += (x, e) => Finish(o.run); Controls.Add(b); return b; }).ToArray();
                cancel = options.Last().run;
            }
            public void Start() { buttons[0].Focus(); }
            public void Cancel() => Finish(cancel);
            void Finish(Action run) { end(); Parent?.Controls.Remove(this); Guard(run); BeginInvokeDispose(); }
            void BeginInvokeDispose() { if (Now != null && Now.IsHandleCreated && !Now.IsDisposed) Now.BeginInvoke(new Action(Dispose)); }
            protected override void Dispose(bool all) { if (all) { behind?.Dispose(); behind = null; } base.Dispose(all); }
            protected override void OnLayout(LayoutEventArgs e)
            {
                base.OnLayout(e); if (buttons == null) return;
                int row = buttons.Sum(b => b.Want + S(10)) + S(8), w = Math.Min(Width - S(40), Math.Max(S(480), row + S(48))), h = S(96) + High(text, Body, w - S(56)) + S(66);
                card = new Rectangle((Width - w) / 2, (Height - h) / 2, w, h);
                int x = card.Right - S(24); foreach (var b in buttons) { int k = b.Want + S(6); b.SetBounds(x - k, card.Bottom - S(60), k, S(38)); x -= k + S(8); }
            }
            protected override void OnPaintBackground(PaintEventArgs e)
            {
                var g = e.Graphics; if (behind != null && behind.Size == ClientSize) g.DrawImageUnscaled(behind, 0, 0); else g.Clear(Window);
                Fill(g, card, BackColor, 10); Frame(g, card, Line, 1, 10);
                Theme.Text(g, title, Theme.Head, Ink, new Rectangle(card.X + S(28), card.Y + S(24), card.Width - S(56), S(30)));
                Wrapped(g, text, Body, Soft, new Rectangle(card.X + S(28), card.Y + S(64), card.Width - S(56), card.Height - S(130)));
            }
        }

        sealed class DropHere : Panel
        {
            public DropHere() { DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Panel; }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics; g.Clear(Window); Fill(g, ClientRectangle, Chosen, 10);
                using (var p = new Pen(Accent, S(2)) { DashStyle = System.Drawing.Drawing2D.DashStyle.Dash }) using (var path = Rounded(Rectangle.Inflate(ClientRectangle, -S(8), -S(8)), 8)) g.DrawPath(p, path);
                Theme.Glyph(g, Ic.Import, 40, Accent, new Rectangle(0, Height / 2 - S(70), Width, S(50)));
                Theme.Text(g, L.T("Drop to add"), Theme.Head, Ink, new Rectangle(0, Height / 2, Width, S(30)), 0);
                Theme.Text(g, L.T("Drop a TexMod file to review its textures, or a ZIP or folder to import a mod."), Body, Soft, new Rectangle(S(20), Height / 2 + S(34), Width - S(40), S(24)), 0);
            }
        }
    }
}
