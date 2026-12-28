// NATIVE. A new mod: who it is on the left, its files on the right. Everything lives in the Draft, so going to another screen loses nothing.
using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    internal sealed class CreatePage : Page
    {
        const string Accepted = "*.png;*.dds;*.wav;*.glb;*.json;*.ttf;*.otf;*.pcpack";
        readonly Panel who, what; readonly Field name, author, id, target, pack; readonly Picker edition, wear, kind, blank; readonly Btn add, browse, drop, make, clear; readonly RowList list; readonly Empty empty;
        readonly Note headWho, headWhat, lName, lAuthor, lId, lEdition, lWear, lWearHelp, lKind, lTarget, lPack, lBlank, problem, source, foot; bool setting;
        Draft Draft => Shell.Draft;
        Draft.Item Now => list.Index >= 0 && list.Index < Draft.Items.Count ? Draft.Items[list.Index] : null;
        Note Tagged(string text, Control parent) => Put(new Note(text, Small, Soft), parent);
        /// <summary>The kind of a change in one word.</summary>
        internal static string Short(string k) => KindName(k).Split('(')[0].Trim();
        static string KindName(string k) => L.T(k switch { "texture" => "Texture (PNG, DDS)", "ui" => "Interface (PNG)", "model" => "Model (GLB)", "font" => "Font (TTF, OTF, PNG)", "text" => "Texts (JSON)", "music" => "Music (WAV)", "sound" => "Sound (WAV)", _ => "Whole pack (PCPACK)" });
        public CreatePage(Shell shell) : base(shell)
        {
            who = Card(); what = Card();
            headWho = Put(new Note(L.T("The mod"), Head, Ink), who); lName = Tagged(L.T("Name"), who); name = Put(new Field(L.T("Name"), L.T("My mod")), who); lAuthor = Tagged(L.T("Author"), who); author = Put(new Field(L.T("Author"), L.T("Your name")), who);
            lId = Tagged(L.T("ID (it cannot change later)"), who); id = Put(new Field(L.T("ID (it cannot change later)"), "author.my_mod"), who);
            lEdition = Tagged(L.T("Edition"), who); edition = Put(new Picker(L.T("Edition"), L.T("Both editions"), "Original", "Remaster"), who);
            lWear = Tagged(L.T("Is it a suit?"), who); wear = Put(new Picker(L.T("Is it a suit?"), L.T("Decide from the target"), L.T("New suit for Spider-Man"), L.T("New suit for Venom"), L.T("It replaces the original")), who);
            lWearHelp = Put(new Note(L.T("A new suit is added to Suits inside the game. A replacement changes the original one."), Small, Faint, true), who);
            headWhat = Put(new Note(L.T("Files"), Head, Ink), what); add = Button(Look.Normal, Ic.Create, L.T("Add files…"), Browse, what);
            list = Put(new RowList(L.T("Files")) { RowHeight = 52, Spacing = 4, BackColor = Theme.Panel, Draw = Row, Name_ = i => Path.GetFileName(Draft.Items[i].Source) }, what); list.Chosen += Load_;
            lKind = Tagged(L.T("Type"), what); kind = Put(new Picker(L.T("Type"), Draft.Kinds.Select(KindName).ToArray()), what);
            lTarget = Tagged(L.T("What it replaces (name or 0x hash)"), what); target = Put(new Field(L.T("What it replaces (name or 0x hash)"), "NAT_SKY_DAY"), what);
            lPack = Tagged(L.T("Only in this pack"), what); pack = Put(new Field(L.T("Only in this pack"), L.T("All packs")), what);
            browse = Button(Look.Normal, Ic.Folder, L.T("Choose another file"), Change, what, true); drop = Button(Look.Danger, Ic.Remove, L.T("Take it out of the list"), Remove, what, true);
            source = Put(new Note("", Small, Faint) { IsPath = true }, what); problem = Put(new Note("", Small, Bad), what);
            empty = Put(new Empty(Ic.Import, L.T("Drop your files here"), L.T("Textures, models, sounds, fonts or texts of your own. You can also create the mod empty and fill in its mod.json."), Shell.Button(Look.Primary, Ic.Create, L.T("Add files…"), Browse)), what);
            lBlank = Tagged(L.T("Type of the empty mod"), what); blank = Put(new Picker(L.T("Type of the empty mod"), Draft.Kinds.Select(KindName).ToArray()), what);
            foot = Put(new Note("", Small, Soft)); make = Button(Look.Primary, Ic.Check, L.T("Create mod"), () => { Shell.Create(Draft.Build()); }); clear = Button(Look.Ghost, null, L.T("Start over"), () => { var old = Shell.Draft; Shell.Draft = new Draft(); Refill(); Shell.Say(L.T("The form is empty again."), L.T("Undo"), () => { Shell.Draft = old; Refill(); }); });
            name.Edited += () => Set(() => Draft.Name = name.Text); author.Edited += () => Set(() => Draft.Author = author.Text); id.Edited += () => Set(() => Draft.Id = id.Text);
            edition.Changed += () => Set(() => Draft.Edition = edition.Index); wear.Changed += () => Set(() => Draft.Wear = wear.Index); blank.Changed += () => Set(() => Draft.Type = Draft.Kinds[blank.Index]);
            kind.Changed += () => Set(() => { if (Now == null) return; bool guessed = Now.Target == Draft.Guess(Now); Now.Kind = Draft.Kinds[kind.Index]; if (guessed) { setting = true; target.Text = Now.Target = Draft.Guess(Now); setting = false; } });
            target.Edited += () => Set(() => { if (Now != null) Now.Target = target.Text; }); pack.Edited += () => Set(() => { if (Now != null) Now.Pack = pack.Text; });
        }
        public override string Heading => L.T("New mod");
        public override string Sub => L.T("Your files are copied, not moved");
        public override void Search() { name.Box.Focus(); }
        void Set(Action change) { if (setting) return; change(); Check(); }
        protected override void Arrange(int w, int h)
        {
            int x = S(Edge), c = S(Theme.Control), left = Math.Max(S(270), Math.Min(S(380), w * 36 / 100)), p = S(20), gap = S(Gap), body = h - c - S(24);
            who.SetBounds(x, 0, left, body); what.SetBounds(x + left + S(Pad), 0, w - left - S(Pad), body);
            int k = left - 2 * p, y = p, tag = S(20); bool tight = body < S(440); int step = c + (tight ? S(6) : S(12));
            headWho.SetBounds(p, y - S(4), k, S(28)); y += S(tight ? 26 : 34);
            foreach (var row in new[] { (lName, (Control)name), (lAuthor, author), (lId, id), (lEdition, edition), (lWear, wear) }) { row.Item1.SetBounds(p, y, k, tag); y += tag; row.Item2.SetBounds(p, y, k, c); y += step; }
            int help = High(lWearHelp.Text, Small, k); lWearHelp.Visible = y - S(4) + help <= body - S(6); lWearHelp.SetBounds(p, y - S(4), k, help); Shell.Tip(wear, lWearHelp.Text);
            k = what.Width - 2 * p; headWhat.SetBounds(p, p - S(4), S(200), S(28)); add.SetBounds(p + k - add.Want, p - S(8), add.Want, c);
            bool some = Draft.Items.Count > 0; int form = tag + c + S(12) + tag + c + S(8) + S(20);
            y = p + S(38); int bottom = body - p;
            list.SetBounds(p, y, k + S(6), bottom - form - S(12) - y); empty.SetBounds(p, y, k, bottom - c - S(16) - y);
            lBlank.SetBounds(p, bottom - c, k / 2, c); blank.SetBounds(p + k / 2, bottom - c, k - k / 2, c);
            y = bottom - form; int half = (k - S(12)) / 2;
            lKind.SetBounds(p, y, half, tag); source.SetBounds(p + half + S(12), y, half, tag); kind.SetBounds(p, y + tag, half, c);
            browse.SetBounds(p + half + S(12), y + tag, S(38), c); drop.SetBounds(browse.Right + S(6), y + tag, S(38), c);
            y += tag + c + S(12); lTarget.SetBounds(p, y, half, tag); target.SetBounds(p, y + tag, half, c); lPack.SetBounds(p + half + S(12), y, half, tag); pack.SetBounds(p + half + S(12), y + tag, half, c); problem.SetBounds(p, y + tag + c + S(6), k, S(20));
            int by = h - c - S(4); make.SetBounds(x + w - make.Want - S(12), by, make.Want + S(12), c + S(4)); clear.SetBounds(make.Left - clear.Want - gap, by, clear.Want, c + S(4)); foot.SetBounds(x, by, clear.Left - x - gap, c + S(4));
        }
        void Row(Graphics g, Rectangle r, int i, bool on, bool hot)
        {
            var o = Draft.Items[i]; var back = on ? Chosen : hot ? Raised : Mix(Theme.Panel, Raised, .5f); Fill(g, r, back, 6); var bad = Draft.Problem(o);
            Theme.Glyph(g, bad != null ? Ic.Error : Ic.Check, 15, bad != null ? Bad : Accent, new Rectangle(r.X + S(8), r.Y, S(28), r.Height));
            Theme.Text(g, Path.GetFileName(o.Source), Strong, Ink, new Rectangle(r.X + S(44), r.Y + S(7), r.Width - S(56), S(20)));
            Theme.Text(g, KindName(o.Kind) + "  →  " + o.Target + (o.Pack == "" ? "" : "  [" + o.Pack + "]"), Small, Soft, new Rectangle(r.X + S(44), r.Y + S(26), r.Width - S(56), S(18)));
        }
        public override void Renew() => Refill(Draft.Items.Count - 1);
        void Refill(int at = 0)
        {
            setting = true;
            name.Text = Draft.Name; author.Text = Draft.Author; id.Text = Draft.Id; edition.Index = Draft.Edition; wear.Index = Draft.Wear; blank.Index = Array.IndexOf(Draft.Kinds, Draft.Type);
            setting = false; list.Set(Draft.Items.Count, at); Load_(); Arrange();
        }
        void Load_()
        {
            var o = Now; bool some = o != null; empty.Visible = lBlank.Visible = blank.Visible = !some; add.Visible = list.Visible = some;
            foreach (var c in new Control[] { lKind, kind, lTarget, target, lPack, pack, browse, drop, source, problem }) c.Visible = some;
            if (some) { setting = true; kind.Index = Array.IndexOf(Draft.Kinds, o.Kind); target.Text = o.Target; pack.Text = o.Pack; source.Text = o.Source; setting = false; }
            Check();
        }
        void Check()
        {
            id.Cue = Draft.Suggested == "" ? "author.my_mod" : Draft.Suggested;
            string final = Draft.FinalId; bool fine = final == "" || Json.Id(final), taken = Shell.Data.All.Any(m => m.Id == final); id.Wrong = !fine || taken;
            var bad = Now == null ? null : Draft.Problem(Now); problem.Text = bad ?? ""; target.Wrong = bad != null; pack.Enabled = Now == null || Now.Kind != "music" && Now.Kind != "pack";
            bool named = Draft.Name.Trim() != "" && Draft.Author.Trim() != "" && final != "", files = Draft.Items.All(i => Draft.Problem(i) == null);
            foot.Text = !named ? L.T("Write the name and the author.") : !fine ? L.T("Invalid ID. Use lowercase letters, digits, dot, dash or underscore.") : taken ? L.F("The ID “{0}” is already installed.", final) : !files ? L.T("Some files need attention.") : L.F("It will be created as “{0}”.", final);
            foot.ForeColor = named && (!fine || taken || !files) ? Bad : Soft; make.Enabled = named && fine && !taken && files; clear.Enabled = !Draft.Blank; list.Invalidate();
        }
        string[] Ask(bool many)
        {
            using (var d = new OpenFileDialog { RestoreDirectory = true, Title = L.T("Your own files"), Filter = L.T("Files for a mod") + "|" + Accepted, Multiselect = many }) return d.ShowDialog(Shell) == DialogResult.OK ? d.FileNames : new string[0];
        }
        void Browse() { var files = Ask(true); foreach (var f in files) Draft.Add(f); if (files.Length > 0) Refill(Draft.Items.Count - 1); }
        void Change() { var f = Ask(false).FirstOrDefault(); if (f == null) return; Now.Source = f; Refill(list.Index); }
        void Remove() { int i = list.Index; if (i < 0) return; Draft.Items.RemoveAt(i); Refill(Math.Max(0, i - 1)); }
        public override bool Key(Keys k) { if (k != Keys.Delete || !list.Focused) return false; Remove(); return true; }
    }
}
