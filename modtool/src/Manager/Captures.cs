// NATIVE. Every screen as an image, with a window that stays out of the desktop and never takes the focus. It uses an isolated library with the examples.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using UsmModTool.Gui;

namespace UsmModTool
{
    internal static class Captures
    {
        [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr w, IntPtr dc, uint flags);
        [DllImport("dwmapi.dll")] static extern int DwmFlush();
        internal static void Wait(Func<bool> until, int most)
        {
            var t = Stopwatch.StartNew();
            do { Application.DoEvents(); Thread.Sleep(10); } while (t.ElapsedMilliseconds < most && !until());
        }
        internal static void Settle(int ms = 120) => Wait(() => false, ms);
        internal static Shell Window(Workspace ws, int w, int h, float scale, bool viewer = true)
        {
            Shell.Quiet = true;
            var s = new Shell(ws, scale) { ShowInTaskbar = false, Location = new Point(-30000, -30000) }; s.Viewer.Reading = !viewer;
            s.MinimumSize = Size.Empty; s.ClientSize = new Size(w, h); s.Show(); s.ClientSize = new Size(w, h); Settle(); return s;
        }
        /// <summary>The desktop compositor falls behind with a window it does not show, and asking for the picture is what makes it catch up: it asks until two are equal.</summary>
        internal static void Shot(Shell s, string file)
        {
            Settle(); s.Invalidate(true); Settle();
            byte[] last = null;
            for (int i = 0; i < 12; i++)
                using (var b = new Bitmap(s.ClientSize.Width, s.ClientSize.Height)) using (var to = new MemoryStream())
                {
                    using (var g = Graphics.FromImage(b)) { var dc = g.GetHdc(); PrintWindow(s.Handle, dc, 3); g.ReleaseHdc(dc); }
                    b.Save(to, System.Drawing.Imaging.ImageFormat.Png); var now = to.ToArray();
                    if (i > 2 && last.SequenceEqual(now)) break;
                    last = now; DwmFlush(); Settle(60);
                }
            File.WriteAllBytes(file, last);
        }
        /// <summary>A library with something to see: mods on and off, two that overlap, one that needs another, profiles and a half written mod.</summary>
        internal static void Furnish(Workspace ws, params string[] without)
        {
            foreach (var p in ws.Samples.Values.OrderBy(p => p.Info.Id, StringComparer.Ordinal)) if (!without.Contains(p.Info.Id) && !ws.Library.All.Any(m => m.Id == p.Info.Id)) ws.Install(p);
            void On(params string[] ids) { foreach (var m in ws.Library.All) m.Enabled = ids.Contains(m.Id); ws.Library.Resolve(); }
            On("example.skin", "example.textura", "example.sonido"); ModPreset.Capture(ws.Library, "City at night").Save(ws);
            On("example.interfaz", "example.fuente", "example.coleccion", "example.conflicto_b"); ModPreset.Capture(ws.Library, "Menus only").Save(ws);
            On("example.skin", "example.textura", "example.sonido", "example.conflicto_a", "example.conflicto_b", "example.interfaz"); ws.Store();
        }
        internal static void All(Workspace ws, string folder, int w, int h, float scale, bool viewer, Action<string> log)
        {
            Directory.CreateDirectory(folder);
            using (var s = Window(ws, w, h, scale))
            {
                void Save(string name) { Shot(s, Path.Combine(folder, name + ".png")); foreach (var p in Check(s)) log(name + ": " + p); }
                s.SelectedPath = ws.Library.All.FirstOrDefault(m => m.Id == "example.interfaz")?.PathName;
                s.Go(Place.Library); Save("01-library"); s.SelectedSample = "example.skin"; s.Go(Place.Examples); Save("02-examples"); s.Go(Place.Profiles); Save("03-profiles"); s.Go(Place.Conflicts); Save("04-conflicts");
                s.Go(Place.Create); Save("05-create-empty");
                var a = ws.Library.All.FirstOrDefault(m => m.Id == "example.textura"); var f = ws.Library.All.FirstOrDefault(m => m.Id == "example.modelo");
                if (a != null) { s.Draft = new Draft { Name = "Night streets", Author = "Ana" }; s.Draft.Add(Path.Combine(a.PathName, "sample.png"), null, "NAT_SKY_DAY", "sky"); if (f != null) s.Draft.Add(Path.Combine(f.PathName, "model.glb"), null, "mailboxa000"); s.Go(Place.Create); Save("06-create"); }
                if (a != null) { s.Edit(a); Save("07-editor"); s.Editor.Open(a); }
                s.Go(Place.Settings); Save("08-settings"); var set = (SettingsPage)s.Current; set.Tab(1); Save("08-settings-backups"); s.Log(L.F("ZIP saved: {0}", "example.skin_1.0.0.zip")); set.Tab(2); Save("08-settings-activity"); set.Tab(3); Save("08-settings-shortcuts"); set.Tab(0);
                if (viewer)
                {
                    s.Go(Place.Models); var v = (ViewerPage)s.Current; Wait(() => s.Viewer.All.Count > 0 || s.Viewer.Failed, 180000);
                    var hero = s.Viewer.All.Where(i => i.Info.Bones > 0 && i.Name.StartsWith("us_", StringComparison.OrdinalIgnoreCase) || i.Name.StartsWith("arachno_man", StringComparison.OrdinalIgnoreCase)).OrderByDescending(i => i.Info.Vertices).FirstOrDefault() ?? s.Viewer.All.First(i => i.Info.Bones > 0);
                    v.Choose(hero.Name); Wait(() => v.Ready && v.ClipCount > 0, 60000); Save("09-models");
                    s.Go(Place.Animations); v.ChooseClip("usmrun"); Wait(() => v.Posed, 20000); v.Freeze(.4f); Save("10-animations");
                    s.Go(Place.Textures); Settle(900); Save("11-textures"); s.Viewer.Scope = 1; s.Build(); Wait(() => ((ViewerPage)s.Current).Ready, 5000); Settle(1500); Save("12-textures-pack");
                }
                s.Go(Place.Library); s.Turn(ws.Library.All.First(), true); s.Persist(); Save("13-notice"); s.Turn(ws.Library.All.First(), false);
                s.Ask(L.T("Save before closing?"), L.T("There are unsaved changes in the order or in what is on."), (L.T("Save and close"), Look.Primary, null), (L.T("Close without saving"), Look.Danger, null), (L.T("Cancel"), Look.Normal, null)); Save("14-question");
            }
        }

        /// <summary>What somebody sees the first time: no mods and no game.</summary>
        internal static void Empty(Workspace ws, string folder, int w, int h, float scale)
        {
            ws.Game = Path.Combine(folder, "nowhere");
            using (var s = Window(ws, w, h, scale)) { s.Go(Place.Library); Shot(s, Path.Combine(folder, "15-first-time.png")); s.Go(Place.Profiles); Shot(s, Path.Combine(folder, "16-no-profiles.png")); s.Go(Place.Conflicts); Shot(s, Path.Combine(folder, "17-no-conflicts.png")); s.Go(Place.Models); Shot(s, Path.Combine(folder, "18-no-game.png")); }
        }

        /// <summary>What does not fit in the screen that is open: buttons with cut text, controls out of their panel, controls on top of others.</summary>
        internal static List<string> Check(Shell s)
        {
            var bad = new List<string>();
            string Id(Control c) => c.GetType().Name + " “" + (string.IsNullOrEmpty(c.Text) ? c.AccessibleName : c.Text) + "” " + c.Bounds;
            void Look_(Control parent)
            {
                var kids = parent.Controls.Cast<Control>().Where(c => c.Visible && c.Width > 0 && c.Height > 0).ToList();
                foreach (var c in kids)
                {
                    if (c.Right > parent.ClientSize.Width + 1 || c.Bottom > parent.ClientSize.Height + 1 || c.Left < 0 || c.Top < 0) bad.Add("out of " + parent.GetType().Name + ": " + Id(c) + " in " + parent.ClientSize);
                    if (c is Btn b && !b.IconOnly && !(b is Picker) && b.Width < b.Least) bad.Add("cut: " + Id(c) + " wants " + b.Least);
                    if (c is Flip f && f.Width < f.Want) bad.Add("cut: " + Id(c));
                    if ((c is RowList || c is Sheet) && c.Height < Theme.S(60)) bad.Add("low: " + Id(c));
                    if (c is Note n && n.Text != "" && !n.IsPath && n.TextAlign != ContentAlignment.TopLeft && Theme.Wide(n.Text, n.Font) > n.Width) bad.Add("cut: " + Id(c) + " wants " + Theme.Wide(n.Text, n.Font));
                    if (c is Note l && l.Text != "" && l.TextAlign == ContentAlignment.TopLeft && Theme.High(l.Text, l.Font, l.Width) > l.Height + 1) bad.Add("low: " + Id(c) + " wants " + Theme.High(l.Text, l.Font, l.Width));
                    foreach (var o in kids) if (kids.IndexOf(o) > kids.IndexOf(c) && !(parent is Field) && !(parent is Shell)) { var both = Rectangle.Intersect(c.Bounds, o.Bounds); if (both.Width > 1 && both.Height > 1) bad.Add("overlap: " + Id(c) + " and " + Id(o)); }
                    Look_(c);
                }
                foreach (Control c in parent.Controls) if (c.Visible && (c.Width <= 0 || c.Height <= 0) && !(c is Note)) bad.Add("empty: " + Id(c));
            }
            Look_(s); return bad.Distinct().ToList();
        }
    }
}
