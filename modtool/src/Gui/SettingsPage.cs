// NATIVE. Language, look, folders, backups, the record of what happened and the shortcuts.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal sealed class SettingsPage : Page
    {
        static int tab;
        readonly Segments tabs; readonly Panel look, places, copies, more; readonly Note hLook, hPlaces, lLanguage, lTheme, lGame, gamePath, hCopies, copiesText, hRemoved; readonly Picker language; readonly Segments theme;
        readonly Btn change, backup, openCopies, restore; readonly (Note name, Note path, Btn open)[] folders; readonly RowList removed; readonly Sheet sheet; List<(string path, string name)> gone = new List<(string, string)>();
        public SettingsPage(Shell shell) : base(shell)
        {
            tabs = Put(new Segments(L.T("Settings"), L.T("General"), L.T("Backups"), L.T("Activity"), L.T("Shortcuts and credits")) { Index = tab }); tabs.Changed += () => { tab = tabs.Index; Show_(); };
            look = Card(); hLook = Put(new Note(L.T("Look"), Head, Ink), look); lLanguage = Put(new Note(L.T("Language"), Body, Soft), look); language = Put(new Picker(L.T("Language"), L.Names), look); language.Index = Array.IndexOf(L.Codes, L.Code); language.Changed += () => Shell.Language(L.Codes[language.Index]);
            lTheme = Put(new Note(L.T("Theme"), Body, Soft), look); theme = Put(new Segments(L.T("Theme"), L.T("Dark"), L.T("Light")) { Index = Theme.Dark ? 0 : 1 }, look); theme.Changed += () => Shell.Look_(theme.Index == 0);
            places = Card(); hPlaces = Put(new Note(L.T("Folders"), Head, Ink), places); var ws = shell.Ws;
            folders = new[] { (L.T("Library"), ws.Mods), (L.T("Exports"), ws.Output), (L.T("Backups"), ws.Backups), (L.T("Profiles"), ws.Profiles) }.Select(f =>
                (Put(new Note(f.Item1, Strong, Ink), places), Put(new Note(f.Item2, Small, Soft) { IsPath = true }, places), Button(Look.Normal, Ic.Folder, L.T("Open folder") + ": " + f.Item1, () => Shell.Open(f.Item2), places, true))).ToArray();
            lGame = Put(new Note(L.T("Original game (read-only)"), Strong, Ink), places); gamePath = Put(new Note("", Small, Soft) { IsPath = true }, places); change = Button(Look.Normal, null, L.T("Change…"), shell.ChooseGame, places);
            copies = Card(); hCopies = Put(new Note(L.T("Back up everything"), Head, Ink), copies); copiesText = Put(new Note(L.T("One ZIP per mod and a copy of the mod list. Each time makes a new folder."), Body, Soft, true), copies);
            backup = Button(Look.Primary, Ic.Save, L.T("Back up now"), Shell.BackupAll, copies); openCopies = Button(Look.Normal, Ic.Folder, L.T("Open the backups"), () => Shell.Open(ws.Backups), copies);
            hRemoved = Put(new Note(L.T("Removed mods"), Head, Ink), copies);
            removed = Put(new RowList(L.T("Removed mods")) { RowHeight = 46, BackColor = Theme.Panel, Draw = Row, Name_ = i => gone[i].name, Empty = L.T("There are none. When you remove a mod, it waits here with all its files.") }, copies);
            restore = Button(Look.Normal, Ic.Undo, L.T("Put it back in the library"), Restore, copies); removed.Activated += () => Shell.Guard(Restore);
            more = Card(); sheet = Put(new Sheet(L.T("Settings")) { BackColor = Theme.Panel }, more);
        }
        /// <summary>For the captures.</summary>
        internal void Tab(int i) { tabs.Index = tab = i; Show_(); }
        public override string Heading => L.T("Settings");
        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), c = S(Theme.Control), p = S(22), y = c + S(20); tabs.SetBounds(x, 0, Math.Min(w, tabs.Want), c + S(2)); int body = h - y;
            int left = Math.Max(S(300), w * 38 / 100); look.SetBounds(x, y, left, S(162)); int k = left - 2 * p, half = S(110);
            hLook.SetBounds(p, S(14), k, S(28)); lLanguage.SetBounds(p, S(56), half, c); language.SetBounds(p + half, S(56), k - half, c); lTheme.SetBounds(p, S(102), half, c); theme.SetBounds(p + half, S(102), k - half, c);
            places.SetBounds(x + left + S(Pad), y, w - left - S(Pad), Math.Min(body, S(56 + 5 * 56 + 12))); k = places.Width - 2 * p; hPlaces.SetBounds(p, S(14), k, S(28)); int at = S(52), step = Math.Min(S(56), (places.Height - S(60)) / 5);
            foreach (var f in folders) { f.name.SetBounds(p, at, k - S(50), S(20)); f.path.SetBounds(p, at + S(21), k - S(50), S(18)); f.open.SetBounds(p + k - S(38), at + S(3), S(38), c); at += step; }
            lGame.SetBounds(p, at, k - change.Want - S(10), S(20)); gamePath.SetBounds(p, at + S(21), k - change.Want - S(10), S(18)); change.SetBounds(p + k - change.Want, at + S(3), change.Want, c);
            copies.SetBounds(x, y, w, body); k = w - 2 * p; hCopies.SetBounds(p, S(14), k, S(28)); copiesText.SetBounds(p, S(46), k, S(22)); backup.SetBounds(p, S(78), backup.Want, c); openCopies.SetBounds(backup.Right + S(8), S(78), openCopies.Want, c);
            hRemoved.SetBounds(p, S(134), k, S(28)); removed.SetBounds(p, S(168), k, Math.Max(S(46), body - S(168) - c - S(34))); restore.SetBounds(p, body - c - S(20), restore.Want, c);
            more.SetBounds(x, y, w, body); sheet.SetBounds(p, S(18), Math.Min(w - 2 * p + S(10), S(900)), body - S(30));
        }
        void Row(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            if (on || hot) Fill(g, r, on ? Chosen : Raised, 6); Theme.Text(g, gone[i].name, Strong, Ink, new Rectangle(r.X + S(14), r.Y + S(4), r.Width - S(28), S(20)));
            Theme.Text(g, Path.GetFileName(gone[i].path), Small, Soft, new Rectangle(r.X + S(14), r.Y + S(23), r.Width - S(28), S(18)));
        }
        void Restore() { if (removed.Index >= 0 && removed.Index < gone.Count) Shell.Restore(gone[removed.Index].path); }
        public override void Renew() { gamePath.Text = Shell.Ws.Game; Show_(); }
        void Show_()
        {
            look.Visible = places.Visible = tab == 0; copies.Visible = tab == 1; more.Visible = tab >= 2;
            if (tab == 1) { gone = Shell.Ws.RetiredMods(); removed.Set(gone.Count, 0); restore.Enabled = gone.Count > 0; }
            if (tab == 2) { sheet.Clear(); if (Shell.Activity.Count == 0) sheet.Para(L.T("Nothing has happened yet. Exports, imports and problems are listed here.")); foreach (var a in Enumerable.Reverse(Shell.Activity)) sheet.Para(a, a.Contains("✖") ? Bad : Ink); sheet.Done(); }
            if (tab == 3)
            {
                sheet.Clear().Head(L.T("Keyboard shortcuts"));
                foreach (var s in new[] { ("Ctrl+S", L.T("Save the order and what is on")), ("Ctrl+F", L.T("Search")), ("Ctrl+P", L.T("Profiles")), ("F5", L.T("Read the library again")), ("Alt+↑   Alt+↓", L.T("Change the priority of the mod")), (L.T("Space"), L.T("Turn the mod on or off; play or pause an animation")),
                    ("Ctrl+O", L.T("Import a mod")), ("Ctrl+N", L.T("New mod")), ("Ctrl+1 … Ctrl+9", L.T("Go to a screen")), ("Esc", L.T("Close a notice")) }) sheet.Pair(s.Item1, s.Item2);
                sheet.Space(12).Head(L.T("Credits")).Para(L.T("Adapted from USM Mod Tool, © 2026 USM Mod Tool contributors, under the MIT license (see the LICENSE file).")).Para(L.T("This program only reads the original game. It does not include any of its files."));
                sheet.Done();
            }
            Arrange();
        }
    }
}
