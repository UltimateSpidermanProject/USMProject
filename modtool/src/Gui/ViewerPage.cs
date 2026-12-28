// NATIVE. Models, animations and textures of the original game: three screens over the same choice. The readers come from USM Mod Tool (MIT).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using UsmModTool.Core;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    /// <summary>What was read from the game and what is chosen. It outlives the controls.</summary>
    internal sealed class ViewerState
    {
        public sealed class Item { public string Name; public ModelInfo Info; public List<string> Packs = new List<string>(); public override string ToString() => Name; }
        public Game Game; public List<Item> All = new List<Item>(), Packs = new List<Item>(); public Item Chosen; public string Find = "", Clip; public int Kind, Order, Scope; public bool Down, Reading, Failed;
        public bool Solid = true, Bones, Shaders = true, Outline = true, Loop = true, Alpha = true; public int Speed = 2;
        // The animations of the whole game are read once.
        Task<Animations> clips; public Task<Animations> Clips { get { if (clips == null || clips.IsFaulted) { var g = Game; clips = Task.Run(() => new Animations(g)); } return clips; } }
        public void Reset(Game g) { Game = g; clips = null; All = new List<Item>(); Packs = new List<Item>(); Chosen = null; Clip = null; Failed = false; }
        public readonly Dictionary<uint, Bitmap> Thumbs = new Dictionary<uint, Bitmap>();

        public static void Pick(Pack p, string name, out Entry file, out MeshFile mf, out Mesh mesh)
        {
            foreach (var f in p.Table(Tl.MeshFile))
            {
                if (f.Size == 0) continue;
                var m = MeshFile.Parse(p.Data(f)); var hit = m.Meshes.FirstOrDefault(x => string.Equals(x.Name, name, StringComparison.OrdinalIgnoreCase));
                if (hit != null) { file = f; mf = m; mesh = hit; return; }
            }
            throw new ToolException(L.F("The pack {0} has no mesh called {1}.", p.Name, name));
        }
    }

    internal sealed class ViewerPage : Page
    {
        sealed class Row_ { public uint Hash; public string Name, Info, Source, Shading; public byte[] Data; }
        readonly ViewerState st; Place mode = Place.Models;
        // Left: what to look at.
        readonly Picker kind; readonly Field search; readonly RowList list; List<ViewerState.Item> shown = new List<ViewerState.Item>();
        // Middle: the model and its switches.
        readonly Viewport view; readonly Flip solid, bones, shaders, outline, loop, alpha; readonly Btn fit, play, rest; readonly Slider time; readonly Note at; readonly Segments speed;
        // Right: the model, its animations or its textures.
        readonly Panel card; readonly Note title, line; readonly Sheet sheet; readonly Btn make, export, skeleton, textures; readonly Field findClip; readonly RowList clips; readonly Note count;
        readonly Segments scope; readonly RowList pictures; readonly Canvas canvas; readonly Note picture, material; readonly Btn savePicture, makePicture, wiki; readonly Empty missing;
        readonly System.Windows.Forms.Timer clock = new System.Windows.Forms.Timer { Interval = 15 }; readonly Stopwatch watch = new Stopwatch();
        Scene scene; Pack pack; uint file; MeshFile meshFile; Mesh mesh; List<Clip> allClips = new List<Clip>(), shownClips = new List<Clip>(); Clip clip; Pose pose; float seconds; bool moving, setting; int working, ticket, clipTicket; List<Row_> rows = new List<Row_>(); ViewerState.Item loaded;

        ViewerState.Item Now => st.Chosen;
        public ViewerPage(Shell shell) : base(shell)
        {
            st = shell.Viewer;
            kind = Put(new Picker(L.T("Show"), L.T("All models"), L.T("Characters (with bones)"), L.T("Packs (all their textures)"))); kind.Index = st.Kind; kind.Changed += () => { st.Kind = kind.Index; Filter(); };
            search = Put(new Field(L.T("Search"), L.T("Search by name or pack"), Ic.Search)); search.Text = st.Find; search.Edited += () => { st.Find = search.Text; Filter(); };
            list = Put(new RowList(L.T("Models")) { RowHeight = 28, BackColor = Theme.Panel, Draw = ModelRow, Name_ = i => shown[i].Name, SortBy = st.Order, SortDown = st.Down });
            list.Columns = new List<RowList.Column> { new RowList.Column { Text = L.T("Name") }, Number(L.T("Vertices"), 60), Number(L.T("Bones"), 50) };
            list.HeaderClick += c => { if (st.Order == c) st.Down = !st.Down; else { st.Order = c; st.Down = c > 0; } list.SortBy = st.Order; list.SortDown = st.Down; Filter(); };
            list.Chosen += () => { if (setting || list.Index < 0) return; st.Chosen = shown[list.Index]; Preview(); };
            view = Put(new Viewport { BackColor = Well, AccessibleName = L.T("Model in 3D. Arrow keys turn it, + and − zoom, Home centers it.") });
            solid = Switch_(L.T("Model"), st.Solid, v => view.ShowModel = st.Solid = v); bones = Switch_(L.T("Bones"), st.Bones, v => view.ShowBones = st.Bones = v); shaders = Switch_(L.T("Game look"), st.Shaders, v => { view.GameShaders = st.Shaders = v; outline.Enabled = v; }); outline = Switch_(L.T("Outline"), st.Outline, v => view.Outline = st.Outline = v); loop = Switch_(L.T("Repeat"), st.Loop, v => st.Loop = v); alpha = Switch_(L.T("Transparency"), st.Alpha, v => { st.Alpha = v; if (canvas != null) { canvas.Alpha = v; canvas.Invalidate(); } });
            view.ShowModel = st.Solid; view.ShowBones = st.Bones; view.GameShaders = st.Shaders; view.Outline = st.Outline; outline.Enabled = st.Shaders;
            fit = Button(Look.Normal, Ic.Fit, L.T("Center the view"), () => view.Center(), null, true); play = Button(Look.Primary, Ic.Play, L.T("Play or pause (Space)"), PlayPause, null, true); rest = Button(Look.Normal, Ic.Stop, L.T("Back to the rest pose"), Stop, null, true);
            time = Put(new Slider(L.T("Moment of the animation"))); time.Dragged += () => { if (pose == null) return; Run(false); seconds = time.Value / 1000f; Draw(); }; at = Put(new Note("", Small, Soft)); at.TextAlign = ContentAlignment.MiddleRight;
            speed = Put(new Segments(L.T("Speed"), "¼×", "½×", "1×", "2×") { Index = st.Speed }); speed.Changed += () => st.Speed = speed.Index;

            card = Card(); title = Put(new Note("", Head, Ink), card); line = Put(new Note("", Small, Soft), card); sheet = Put(new Sheet(L.T("Detail")) { BackColor = Theme.Panel }, card);
            make = Button(Look.Primary, Ic.Create, L.T("Replace it in a mod…"), ModelMod, card); export = Button(Look.Normal, Ic.Export, L.T("Export model (GLB)"), () => Export(false), card); skeleton = Button(Look.Normal, null, L.T("Export only the bones"), () => Export(true), card); textures = Button(Look.Normal, null, L.T("Export the pack's textures"), AllTextures, card);
            findClip = Put(new Field(L.T("Search animation"), L.T("Search animation"), Ic.Search), card); findClip.Edited += () => FilterClips(); count = Put(new Note("", Small, Faint), card);
            clips = Put(new RowList(L.T("Animations")) { RowHeight = 28, BackColor = Theme.Panel, Draw = ClipRow, Name_ = i => shownClips[i].Name }, card); clips.Chosen += () => { if (!setting && clips.Index >= 0) Start(shownClips[clips.Index]); }; clips.Activated += PlayPause;
            scope = Put(new Segments(L.T("Textures"), L.T("Of the model"), L.T("Of the pack")) { Index = st.Scope }); scope.Changed += () => { st.Scope = scope.Index; Pictures(); };
            pictures = Put(new RowList(L.T("Textures")) { RowHeight = 56, Spacing = 2, BackColor = Theme.Panel, Draw = PictureRow, Name_ = i => rows[i].Name }); pictures.Chosen += ShowPicture;
            canvas = Put(new Canvas { Alpha = st.Alpha, AccessibleName = L.T("Texture") }); picture = Put(new Note("", Small, Soft)); savePicture = Button(Look.Normal, Ic.Export, L.T("Save as PNG"), SavePicture); makePicture = Button(Look.Primary, Ic.Create, L.T("Replace it in a mod…"), PictureMod);
            missing = Put(new Empty(Ic.Model, L.T("The original game is not here"), L.T("To see its models, animations and textures, choose the folder where the PC version is installed. It is read-only."), Shell.Button(Look.Primary, Ic.Folder, L.T("Choose the folder…"), shell.ChooseGame)));
            material = Put(new Note("", Small, Ink));
            wiki = Button(Look.Normal, Ic.Info, ToolLabels.Title("materials"), OpenMaterials);
            Shell.Tip(wiki, ToolLabels.Hint("materials"));
            clock.Tick += (s, e) => Step();
        }
        protected override void Dispose(bool all) { if (all) { clock.Dispose(); ticket++; clipTicket++; } base.Dispose(all); }
        static RowList.Column Number(string text, int least) => new RowList.Column { Text = text, Width = Math.Max(least, (int)Math.Ceiling(Wide(text+"  ↓", Caption) / Theme.Scale) + 18), Align = 1 };
        Flip Switch_(string text, bool on, Action<bool> run) { var f = Put(new Flip(text, on)); f.CheckedChanged += (s, e) => { run(f.Checked); f.Invalidate(); }; return f; }
        public Place Mode { set { mode = value; } }
        public override string Heading => L.T(mode == Place.Models ? "Models" : mode == Place.Animations ? "Animations" : "Textures");
        public override string Sub => st.Reading ? L.T("Reading the game…") : st.All.Count == 0 ? "" : L.F("{0} models and {1} packs, read-only", st.All.Count.ToString("N0"), st.Packs.Count);
        public override void Search() { search.Box.Focus(); search.Box.SelectAll(); }

        protected override void Arrange(int w, int h)
        {
            bool pics = mode == Place.Textures; int x = S(Edge), c = S(Theme.Control), gap = S(12), left = Math.Max(S(256), Math.Min(S(350), w * 27 / 100)), y = 0;
            missing.SetBounds(x, 0, w, h);
            kind.SetBounds(x, 0, left, c); search.SetBounds(x, c + S(8), left, c); y = 2 * c + S(18); list.SetBounds(x, y, left, h - y);
            int mx = x + left + gap, room = w - left - gap;
            if (pics)
            {
                int second = Math.Max(S(220), Math.Min(S(320), room * 38 / 100)); scope.SetBounds(mx, 0, second, c); pictures.SetBounds(mx, c + S(8), second, h - c - S(8));
                int cx = mx + second + gap, cw = room - second - gap;
                bool separate = savePicture.Want + makePicture.Want + S(8) > cw;
                int fy = h - (separate ? 3 : 2) * (c + S(8)) - S(26);
                canvas.SetBounds(cx, 0, cw, fy - S(6));
                alpha.SetBounds(cx + cw - alpha.Want, fy, alpha.Want, S(26));
                picture.SetBounds(cx, fy, cw - alpha.Want - S(8), S(26));
                fy += S(26);
                wiki.SetBounds(cx + cw - wiki.Want, fy, wiki.Want, c);
                material.SetBounds(cx, fy, cw - wiki.Want - S(8), c);
                fy += c + S(8);
                makePicture.SetBounds(cx, fy, separate ? cw : makePicture.Want, c);
                savePicture.SetBounds(separate ? cx : makePicture.Right + S(8), separate ? fy + c + S(8) : fy, separate ? cw : savePicture.Want, c);
            }
            else
            {
                int side = Math.Max(S(230), Math.Min(S(330), w * 27 / 100)), vw = room - side - gap; bool anim = mode == Place.Animations; card.SetBounds(mx + vw + gap, 0, side, h);
                // The switches go in as many rows as they need.
                var line_ = new List<Control>(); if (anim) line_.Add(loop); line_.AddRange(new Control[] { solid, bones, shaders, outline }); int fx = 0, rowsHigh = S(28);
                foreach (var f in line_.Cast<Flip>()) { if (fx + f.Want > vw - S(46) && fx > 0) { fx = 0; rowsHigh += S(28); } fx += f.Want + S(12); }
                // The speed goes on the line of the time when there is room for both.
                bool apart = vw < S(88 + 66 + 130) + speed.Want; int bar = anim ? (c + S(8)) * (apart ? 2 : 1) : 0, vh = h - rowsHigh - bar - S(8); view.SetBounds(mx, 0, vw, vh); y = vh + S(8);
                if (anim) { play.SetBounds(mx, y, S(38), c); rest.SetBounds(mx + S(44), y, S(38), c); int sp = speed.Want, tx = mx + S(88), end = mx + vw - (apart ? 0 : sp + S(8)); speed.SetBounds(apart ? mx : mx + vw - sp, apart ? y + c + S(8) : y, apart ? vw : sp, c); at.SetBounds(end - S(62), y, S(62), c); time.SetBounds(tx, y, at.Left - tx, c); y += bar; }
                fx = 0; int fy = y; foreach (var f in line_.Cast<Flip>()) { if (fx + f.Want > vw - S(46) && fx > 0) { fx = 0; fy += S(28); } f.SetBounds(mx + fx, fy, f.Want, S(28)); fx += f.Want + S(12); }
                fit.SetBounds(mx + vw - S(36), y, S(36), S(28));
                int p = S(18), k = side - 2 * p; title.SetBounds(p, S(14), k, S(26)); line.SetBounds(p, S(40), k, S(20));
                findClip.SetBounds(p, S(70), k, c); count.SetBounds(p, S(70) + c + S(4), k, S(22)); clips.SetBounds(p - S(8), S(70) + c + S(28), k + S(14), h - S(70) - c - S(40));
                var stack = new[] { textures, skeleton, export, make }; int by = h - p; foreach (var b in stack) { by -= c; b.SetBounds(p, by, k, c); by -= S(7); } sheet.SetBounds(p, S(70), k + S(8), by - S(74));
            }
        }
        void Visible_()
        {
            bool gone = st.Game == null && st.Failed, pics = mode == Place.Textures, anim = mode == Place.Animations; missing.Visible = gone;
            foreach (var c in new Control[] { kind, search, list }) c.Visible = !gone;
            foreach (var c in new Control[] { view, solid, bones, shaders, outline, fit, card }) c.Visible = !gone && !pics;
            foreach (var c in new Control[] { play, rest, time, at, speed, loop }) c.Visible = !gone && anim;
            foreach (var c in new Control[] { scope, pictures, canvas, picture, material, wiki, savePicture, makePicture, alpha }) c.Visible = !gone && pics;
            foreach (var c in new Control[] { findClip, count, clips }) c.Visible = anim; foreach (var c in new Control[] { sheet, make, export, skeleton, textures }) c.Visible = !anim;
        }
        public override void Renew()
        {
            Visible_(); Arrange();
            if (st.Game == null && !st.Reading && !st.Failed) Read();
            else if (list.Count == 0 && st.All.Count > 0) Filter();
            if (st.Chosen != null && loaded != st.Chosen) Preview(); else if (mode == Place.Textures && rows.Count == 0 && pack != null) Pictures();
            Enable();
        }

        // ---- Reading the game.
        async Task<bool> Work(Action slow)
        {
            working++; Enable();
            try { await Task.Run(slow); return true; }
            catch (Exception e) when (!(e is OutOfMemoryException)) { if (!Shell.IsDisposed) Shell.Fail(e); return false; }
            finally { working--; if (!IsDisposed) Enable(); }
        }
        async void Read()
        {
            st.Reading = true; list.Empty = L.T("Reading the game…"); list.Invalidate();
            Game g = null; var found = new List<ViewerState.Item>(); string from = Shell.Ws.Game;
            if (Game.Locate(from) == null) { st.Reading = false; st.Failed = true; Renew(); return; }
            bool ok = await Work(() =>
            {
                g = new Game(from); var by = new Dictionary<string, ViewerState.Item>();
                // A few at a time: packs are big and this has to run on small computers too.
                var lists = g.PackNames.AsParallel().AsOrdered().WithDegreeOfParallelism(Math.Min(4, Environment.ProcessorCount)).Select(n => Game.Models(Pack.Load(g.PathOf(n))));
                foreach (var m in lists.SelectMany(l => l)) { string key = m.File + "/" + m.Name; if (!by.TryGetValue(key, out var it)) { by[key] = it = new ViewerState.Item { Name = m.Name, Info = m }; found.Add(it); } it.Packs.Add(m.Pack); }
            });
            st.Reading = false;
            if (ok) { st.Reset(g); st.All = found.OrderBy(i => i.Name, StringComparer.OrdinalIgnoreCase).ToList(); st.Packs = g.PackNames.Select(n => new ViewerState.Item { Name = n, Packs = { n } }).ToList(); } else st.Failed = true;
            // The controls may have been made again meanwhile (another language, another scale).
            if (Shell.IsDisposed) return;
            if (IsDisposed) { Shell.Changed(); return; }
            Filter(); if (Visible) Shell.Changed();
        }
        void Filter()
        {
            var words = st.Find.ToLowerInvariant().Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries); var from = st.Kind == 2 ? st.Packs : st.All;
            var some = from.Where(i => (st.Kind != 1 || i.Info.Bones > 0) && words.All(w => i.Name.ToLowerInvariant().Contains(w) || i.Packs.Any(p => p.ToLowerInvariant().Contains(w))));
            if (st.Order > 0 && st.Kind != 2) { Func<ViewerState.Item, int> by = i => st.Order == 1 ? i.Info.Vertices : i.Info.Bones; some = st.Down ? some.OrderByDescending(by) : some.OrderBy(by); } else if (st.Down) some = some.Reverse();
            shown = some.ToList(); list.Empty = st.Reading ? L.T("Reading the game…") : L.T("Nothing matches the search.");
            int i0 = Now == null ? -1 : shown.IndexOf(Now); setting = true; list.Set(shown.Count, i0); setting = false; Enable();
        }
        void ModelRow(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            if (i >= shown.Count) return; var o = shown[i]; var w = list.Widths(); if (on || hot) Fill(g, r, on ? Chosen : Raised, 5);
            var ink = on ? Ink : o.Info == null || o.Info.Importable ? Mix(Soft, Ink, .5f) : Faint;
            Theme.Text(g, o.Name, Body, ink, new Rectangle(r.X + S(10), r.Y, w[0] - S(14), r.Height));
            if (o.Info == null) return;
            Theme.Text(g, o.Info.Vertices.ToString("N0"), Small, on ? Soft : Faint, new Rectangle(r.X + w[0], r.Y, w[1] - S(6), r.Height), 1);
            if (o.Info.Bones > 0) Theme.Text(g, o.Info.Bones.ToString(), Small, on ? Soft : Faint, new Rectangle(r.X + w[0] + w[1], r.Y, w[2] - S(6), r.Height), 1);
        }
        async void Preview()
        {
            var i = Now; int mine = ++ticket; loaded = i; Enable(); if (i == null) return;
            if (i.Info == null && mode != Place.Textures) { Shell.Go(Place.Textures); return; }
            var g = st.Game;
            try
            {
                if (i.Info == null)
                {
                    var p = await Task.Run(() => g.Open(i.Name)); if (mine != ticket || IsDisposed) return;
                    Forget(); pack = p; meshFile = null; mesh = null; if (st.Scope == 0) scope.Index = st.Scope = 1; Pictures(); return;
                }
                var made = await Task.Run(() => { var p = g.Open(i.Info.Pack); ViewerState.Pick(p, i.Info.Name, out var f, out var mf, out var m); return (S: Scene.From(g, p, f, mf, m), P: p, F: f.Hash, M: mf, X: m); });
                if (mine != ticket || IsDisposed) return;
                bool same = file == made.F && allClips.Count > 0; Forget(same); scene = made.S; pack = made.P; file = made.F; meshFile = made.M; mesh = made.X; view.Show(scene); Draw(); Tell(); if (mode == Place.Textures) Pictures(); else rows = new List<Row_>();
                if (same) { if (clip != null) Start(clip, true); return; }
                if (!g.HasSkeleton(file)) { FilterClips(); return; }
                count.Text = L.T("Reading the animations…"); var l = await st.Clips; if (mine != ticket || IsDisposed) return;
                allClips = l.For(file); FilterClips(); var again = st.Clip == null ? null : allClips.FirstOrDefault(c => c.Name == st.Clip); if (again != null) Start(again);
            }
            catch (Exception e) when (e is DllNotFoundException || e is BadImageFormatException) { count.Text = ""; Shell.Say(L.T("usm_anim.dll is missing next to the program: animations cannot be shown.")); }
            catch (Exception e) when (e is ToolException || e is IOException || e is AggregateException) { if (mine == ticket && !IsDisposed) { Forget(); view.Show(null); Shell.Fail(e); } }
            finally { if (!IsDisposed) Enable(); }
        }
        void Forget(bool keepClips = false) { Run(false); pose = null; scene = null; seconds = 0; if (!keepClips) { clip = null; allClips = new List<Clip>(); shownClips = new List<Clip>(); setting = true; clips.Set(0, -1); setting = false; } rows = new List<Row_>(); }
        void Tell()
        {
            var i = Now; title.Text = i?.Name ?? L.T("Choose a model"); sheet.Clear(); line.Text = "";
            if (i?.Info == null) { sheet.Para(st.Reading ? L.T("Reading the game…") : L.T("The list on the left has every model of the game. Drag over the model to turn it, use the wheel to zoom and the right button to move it.")).Done(); return; }
            line.Text = i.Info.Importable ? L.T("It can be replaced") : L.T("It can only be exported"); var n = i.Info;
            sheet.Pair(L.T("Vertices"), n.Vertices.ToString("N0")).Pair(L.T("Triangles"), n.Triangles.ToString("N0")).Pair(L.T("Bones"), n.Bones == 0 ? "—" : n.Bones.ToString()).Pair("LOD", n.Lods.ToString()).Pair(i.Packs.Count == 1 ? "Pack" : L.F("{0} packs", i.Packs.Count), string.Join("\n", i.Packs.Take(30)) + (i.Packs.Count > 30 ? "\n…" : "")).Done();
        }
        void Enable()
        {
            bool free = working == 0; var i = Now?.Info; make.Enabled = free && i != null && i.Importable; export.Enabled = free && i != null; skeleton.Enabled = free && i != null && i.Bones > 0; textures.Enabled = free && Now != null;
            play.Enabled = rest.Enabled = time.Enabled = pose != null; wiki.Enabled = savePicture.Enabled = makePicture.Enabled = free && Picked != null; if (Now?.Info == null || scene == null) Tell();
        }

        // ---- Animations.
        void ClipRow(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            if (i >= shownClips.Count) return; var c = shownClips[i]; if (on || hot) Fill(g, r, on ? Chosen : Raised, 5);
            Theme.Text(g, c.Name, Body, on ? Ink : Mix(Soft, Ink, .5f), new Rectangle(r.X + S(10), r.Y, r.Width - S(66), r.Height)); Theme.Text(g, c.Seconds.ToString("0.0") + " s", Small, on ? Soft : Faint, new Rectangle(r.Right - S(56), r.Y, S(48), r.Height), 1);
        }
        void FilterClips()
        {
            var words = findClip.Text.ToLowerInvariant().Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries); shownClips = allClips.Where(c => words.All(w => c.Name.ToLowerInvariant().Contains(w))).ToList();
            clips.Empty = Now == null ? L.T("Choose a character on the left to see its animations.") : allClips.Count == 0 ? L.T("This model has no animations. Characters do: choose “Characters” on the left.") : L.T("Nothing matches the search.");
            setting = true; clips.Set(shownClips.Count, clip == null ? -1 : shownClips.IndexOf(clip)); setting = false; count.Text = allClips.Count == 0 ? "" : L.F("{0} of {1} animations", shownClips.Count, allClips.Count);
        }
        async void Start(Clip c, bool keep = false)
        {
            int mine = ++clipTicket; var p = pack; var m = meshFile; uint f = file; int k = mesh.Index; Pose made = null;
            try { var l = await st.Clips; made = await Task.Run(() => l.Open(c, p, f, m.Data, k)); } catch (Exception e) when (e is ToolException || e is IOException) { if (!IsDisposed) Shell.Fail(e); }
            if (mine != clipTicket || IsDisposed || scene == null || p != pack) return;
            if (made == null) { Shell.Say(L.F("This model cannot play “{0}”.", c.Name)); Stop(); return; }
            clip = c; st.Clip = c.Name; pose = made; seconds = keep ? Math.Min(seconds, made.Seconds) : 0; time.Max = Math.Max(1, (int)(made.Seconds * 1000)); Run(!keep || moving); Draw();
        }
        void PlayPause() { if (pose == null) return; if (!moving && !st.Loop && seconds >= pose.Seconds) seconds = 0; Run(!moving); }
        void Stop() { clipTicket++; pose = null; clip = null; st.Clip = null; seconds = 0; Run(false); setting = true; clips.Index = -1; setting = false; Draw(); }
        void Run(bool on) { moving = on && pose != null; watch.Restart(); clock.Enabled = moving; play.Glyph = moving ? Ic.Pause : Ic.Play; play.Invalidate(); play.Enabled = rest.Enabled = time.Enabled = pose != null; }
        void Step()
        {
            float passed = (float)watch.Elapsed.TotalSeconds * new[] { .25f, .5f, 1, 2 }[Math.Max(0, st.Speed)]; watch.Restart(); if (pose == null || !Visible || mode == Place.Textures) return;
            seconds += passed; if (seconds > pose.Seconds) { if (st.Loop && pose.Seconds > 0) seconds %= pose.Seconds; else { seconds = pose.Seconds; Run(false); } }
            Draw();
        }
        /// <summary>For the captures: a fixed moment.</summary>
        internal void Freeze(float part) { if (pose == null) return; Run(false); seconds = pose.Seconds * part; Draw(); }
        internal bool Ready => !st.Reading && working == 0 && (Now == null || scene != null || Now.Info == null); internal int ClipCount => allClips.Count; internal bool Posed => pose != null;
        internal void Choose(string name, string clipName = null) { kind.Index = st.Kind = 1; Filter(); int i = shown.FindIndex(x => x.Name.Equals(name, StringComparison.OrdinalIgnoreCase)); st.Clip = clipName; list.Index = i < 0 ? 0 : i; }
        internal void ChooseClip(string part) { int i = shownClips.FindIndex(c => c.Name == part); if (i < 0) i = shownClips.FindIndex(c => c.Name.IndexOf(part, StringComparison.OrdinalIgnoreCase) >= 0); clips.Index = i < 0 ? Math.Min(3, shownClips.Count - 1) : i; }
        internal void ChoosePicture(int i) { pictures.Index = Math.Min(i, rows.Count - 1); }
        void Draw()
        {
            if (scene == null) { at.Text = ""; return; } float frame = pose == null || pose.Seconds <= 0 ? 0 : seconds / pose.Seconds * (pose.Frames - 1);
            scene.Move(pose, frame); time.Value = pose == null ? 0 : (int)(seconds * 1000); at.Text = pose == null ? "" : ((int)frame + 1) + " / " + pose.Frames; view.Invalidate();
        }

        // ---- Textures.
        Row_ Picked => pictures != null && pictures.Index >= 0 && pictures.Index < rows.Count ? rows[pictures.Index] : null;
        void Pictures()
        {
            var keep = Picked?.Hash; rows = new List<Row_>();
            if (pack != null)
            {
                var used = mesh == null ? new List<Material>() : mesh.Sections.Select(meshFile.MaterialOf).Where(m => m != null).Distinct().ToList();
                var hashes = st.Scope == 1 ? pack.Table(Tl.Texture).Where(e => e.Size > 0).Select(e => e.Hash) : used.SelectMany(m => new[] { m.TextureHash, m.SphereHash }).Where(h => h != 0).Distinct();
                foreach (var h in hashes)
                {
                    var d = st.Game.Texture(pack, h, out var source);
                    if (d == null || !Dds.Is(d)) continue;
                    var names = used.Where(m => m.TextureHash == h || m.SphereHash == h).Select(m => m.Shader)
                        .Where(t => !string.IsNullOrWhiteSpace(t)).Distinct(StringComparer.OrdinalIgnoreCase);
                    rows.Add(new Row_ { Hash = h, Name = Names.Of(h), Source = source,
                        Shading = string.Join(", ", names),
                        Info = Dds.Width(d) + " × " + Dds.Height(d) + "  ·  " + Dds.Format(d), Data = d });
                }
                if (st.Scope == 1) rows = rows.OrderBy(r => r.Name, StringComparer.OrdinalIgnoreCase).ToList();
            }
            pictures.Empty = Now == null ? L.T("Choose a model or a pack on the left.") : L.T("No textures here. Look in “Of the pack”."); pictures.Set(rows.Count, Math.Max(0, rows.FindIndex(r => r.Hash == keep))); ShowPicture();
        }
        readonly HashSet<uint> asked = new HashSet<uint>(); static readonly SemaphoreSlim two = new SemaphoreSlim(2);
        void PictureRow(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            if (i >= rows.Count) return; var o = rows[i]; if (on || hot) Fill(g, r, on ? Chosen : Raised, 6); var shot = new Rectangle(r.X + S(6), r.Y + S(5), r.Height - S(10), r.Height - S(10)); Fill(g, shot, Well, 4);
            if (st.Thumbs.TryGetValue(o.Hash, out var b)) { if (b != null) Picture_.Fit(g, b, shot); } else Thumb(o);
            Theme.Text(g, o.Name, Strong, on ? Ink : Mix(Soft, Ink, .6f), new Rectangle(shot.Right + S(12), r.Y + S(8), r.Right - shot.Right - S(16), S(21))); Theme.Text(g, o.Info, Small, on ? Soft : Faint, new Rectangle(shot.Right + S(12), r.Y + S(29), r.Right - shot.Right - S(16), S(18)));
        }
        async void Thumb(Row_ o)
        {
            if (!asked.Add(o.Hash)) return; Bitmap b = null; await two.WaitAsync();
            try { b = await Task.Run(() => { var p = Dds.Decode(o.Data); int m = Math.Max(p.W, p.H); if (m > 96) p = p.Resize(Math.Max(1, p.W * 96 / m), Math.Max(1, p.H * 96 / m)); return p.ToBitmap(false); }); } catch (ToolException) { } finally { two.Release(); }
            if (st.Thumbs.Count > 1500) st.Thumbs.Clear(); st.Thumbs[o.Hash] = b; asked.Remove(o.Hash); if (!IsDisposed) pictures.Invalidate();
        }
        void ShowPicture()
        {
            var r = Picked; Bitmap b = null; picture.Text = ""; if (r != null) try { b = Dds.Decode(r.Data).ToBitmap(false); picture.Text = r.Info + "  ·  " + L.F("{0} mipmaps", Dds.Mips(r.Data)); } catch (ToolException e) { picture.Text = e.Message; }
            canvas.Show(b);
            wiki.Enabled = savePicture.Enabled = makePicture.Enabled = working == 0 && r != null;
            string id = r == null ? "" : r.Source + "  ·  0x" + r.Hash.ToString("X8");
            material.Text = r == null || r.Shading.Length == 0 ? id : "Shader  ·  " + r.Shading;
            Shell.Tip(material, r == null ? "" : r.Shading.Length == 0 ? id : material.Text + Environment.NewLine + id);
        }
        internal static string WikiLink(string path, uint hash, string provider)
        {
            var page = "https://ultimatespidermanproject.github.io/modding/";
            if (File.Exists(path))
            {
                Safe.Direct(path);
                page = new Uri(Path.GetFullPath(path)).AbsoluteUri;
            }
            return page + "#q=0x" + hash.ToString("X8") +
                "&type=Textures" + (string.IsNullOrEmpty(provider) ? "" : "&pack=" + Uri.EscapeDataString(provider.ToUpperInvariant()));
        }
        void OpenMaterials()
        {
            var r = Picked;
            if (r == null || working != 0 || Shell.Ws.Sandbox) return;
            var path = Path.Combine(Path.GetDirectoryName(Shell.Ws.Launcher), "docs", "modding", "index.html");
            Process.Start(new ProcessStartInfo(WikiLink(path, r.Hash, r.Source)) { UseShellExecute = true })?.Dispose();
        }

        // ---- Taking things out and starting mods.
        async void Export(bool onlyBones)
        {
            var i = Now; if (i?.Info == null) return; string path = null; var g = st.Game; var ws = Shell.Ws;
            if (await Work(() => { var p = g.Open(i.Info.Pack); ViewerState.Pick(p, i.Info.Name, out var f, out var mf, out var m); byte[] data = onlyBones ? Exporter.Template(Rig.Build(m, g.Skeleton(p, f.Hash)), m.Name) : Exporter.Glb(g, p, f, mf, m); path = ws.Export(Names.Safe(i.Info.Name) + (onlyBones ? "_huesos" : "") + ".glb", data); })) Saved(path);
        }
        void Saved(string path) { if (!Shell.IsDisposed) Shell.Say(L.F("Exported: {0}", Path.GetFileName(path)), L.T("Open folder"), () => Shell.Open(Path.GetDirectoryName(path))); }
        async void AllTextures()
        {
            var i = Now; if (i == null) return; int n = 0; string path = null; var g = st.Game; var ws = Shell.Ws;
            if (await Work(() => { path = ws.NewOutput("texturas"); n = Exporter.Textures(g.Open(i.Info?.Pack ?? i.Name), path, true); }) && !Shell.IsDisposed) Shell.Say(L.F("{0} textures exported.", n), L.T("Open folder"), () => Shell.Open(path));
        }
        async void SavePicture() { var r = Picked; if (r == null) return; string path = null; var ws = Shell.Ws; if (await Work(() => path = ws.Export(Names.Safe(r.Name) + ".png", Dds.Decode(r.Data).ToPng()))) Saved(path); }
        void PictureMod() { if (Picked != null) Start("texture", "0x" + Picked.Hash.ToString("X8"), "", "PNG, DDS|*.png;*.dds"); }
        void ModelMod() { if (Now?.Info != null) Start("model", Now.Info.Name, Now.Info.Pack, "GLB|*.glb"); }
        void Start(string what, string target, string bank, string filter)
        {
            using (var d = new OpenFileDialog { Filter = filter, Title = L.F("Your own file to replace {0}", target), RestoreDirectory = true })
                if (d.ShowDialog(Shell) == DialogResult.OK) { Shell.Draft.Add(d.FileName, what, target, bank); Shell.Go(Place.Create); }
        }
        public override bool Key(Keys k) { if (k == Keys.Space && mode == Place.Animations && !search.Box.Focused && !findClip.Box.Focused && !(Shell.ActiveControl is ButtonBase) && pose != null) { PlayPause(); return true; } return false; }

        /// <summary>A texture: wheel to zoom, drag to move, double click to fit.</summary>
        sealed class Canvas : Control
        {
            Bitmap picture; public bool Alpha = true; float zoom = 1; PointF move; Point last;
            public Canvas() { SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true); TabStop = true; AccessibleRole = AccessibleRole.Graphic; }
            public void Show(Bitmap b) { picture?.Dispose(); picture = b; Fit(); }
            void Fit() { zoom = 1; move = PointF.Empty; Invalidate(); }
            protected override void Dispose(bool all) { if (all) { picture?.Dispose(); picture = null; } base.Dispose(all); }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics; g.Clear(Well); if (picture == null) return;
                float k = Math.Min((Width - S(20f)) / picture.Width, (Height - S(20f)) / picture.Height) * zoom; var at = new RectangleF(Width / 2f - picture.Width * k / 2 + move.X, Height / 2f - picture.Height * k / 2 + move.Y, picture.Width * k, picture.Height * k);
                g.InterpolationMode = k > 2.5f ? InterpolationMode.NearestNeighbor : InterpolationMode.HighQualityBicubic; g.PixelOffsetMode = PixelOffsetMode.Half;
                using (var ia = new System.Drawing.Imaging.ImageAttributes())
                {
                    ia.SetWrapMode(WrapMode.TileFlipXY);
                    if (Alpha) { int c = S(10); using (var t = new Bitmap(2 * c, 2 * c)) { using (var q = Graphics.FromImage(t)) { q.Clear(Color.FromArgb(96, 100, 108)); using (var d = new SolidBrush(Color.FromArgb(120, 124, 132))) { q.FillRectangle(d, 0, 0, c, c); q.FillRectangle(d, c, c, c, c); } } using (var b = new TextureBrush(t)) g.FillRectangle(b, at); } }
                    else ia.SetColorMatrix(new System.Drawing.Imaging.ColorMatrix { Matrix33 = 0, Matrix43 = 1 });
                    g.DrawImage(picture, new[] { at.Location, new PointF(at.Right, at.Top), new PointF(at.Left, at.Bottom) }, new RectangleF(0, 0, picture.Width, picture.Height), GraphicsUnit.Pixel, ia);
                }
                if (Focused) { g.PixelOffsetMode = PixelOffsetMode.Default; using (var p = new Pen(Accent)) g.DrawRectangle(p, 0, 0, Width - 1, Height - 1); }
            }
            static float S(float v) => v * Theme.Scale; static int S(int v) => Theme.S(v);
            void Zoom(float by) { zoom = Math.Max(.25f, Math.Min(40, zoom * by)); Invalidate(); }
            protected override bool IsInputKey(Keys k) => k == Keys.Left || k == Keys.Right || k == Keys.Up || k == Keys.Down || base.IsInputKey(k);
            protected override void OnKeyDown(KeyEventArgs e)
            {
                base.OnKeyDown(e); int d = Theme.S(24);
                switch (e.KeyCode) { case Keys.Left: move.X += d; break; case Keys.Right: move.X -= d; break; case Keys.Up: move.Y += d; break; case Keys.Down: move.Y -= d; break; case Keys.Add: case Keys.Oemplus: Zoom(1.2f); break; case Keys.Subtract: case Keys.OemMinus: Zoom(1 / 1.2f); break; case Keys.Home: Fit(); break; default: return; }
                e.Handled = true; Invalidate();
            }
            protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
            protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
            protected override void OnMouseDown(MouseEventArgs e) { Focus(); last = e.Location; base.OnMouseDown(e); }
            protected override void OnMouseMove(MouseEventArgs e) { if (e.Button != MouseButtons.None) { move.X += e.X - last.X; move.Y += e.Y - last.Y; Invalidate(); } last = e.Location; base.OnMouseMove(e); }
            protected override void OnMouseWheel(MouseEventArgs e) { Zoom((float)Math.Pow(1.2, e.Delta / 120.0)); base.OnMouseWheel(e); }
            protected override void OnDoubleClick(EventArgs e) { Fit(); base.OnDoubleClick(e); }
        }
    }
}
