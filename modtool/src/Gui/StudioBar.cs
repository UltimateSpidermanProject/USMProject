using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Linq;
using System.Windows.Forms;
using static UsmModTool.Gui.Theme;

namespace UsmModTool.Gui
{
    // Two rows keep the studio tools available when switching between a
    // library, a manifest and a viewer. Only the active tab uses the red rule.
    internal sealed partial class Shell
    {
        StudioButton[] sections, tools;
        StudioButton settings;
        Picker language;
        StudioLogo logo;
        Panel[] breaks;

        sealed class StudioLogo : Control
        {
            internal StudioLogo()
            {
                DoubleBuffered = ResizeRedraw = true; TabStop = false;
                AccessibleName = "USMProject Mods";
                AccessibleRole = AccessibleRole.StaticText;
            }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g = e.Graphics;
                g.Clear(Parent.BackColor);
                g.SmoothingMode = SmoothingMode.AntiAlias;
                var red = ActionRed;
                int cut = S(14);
                using (var plate = new GraphicsPath())
                using (var ink = new SolidBrush(red))
                using (var shade = new SolidBrush(Color.FromArgb(38, 40, 0, 0)))
                {
                    plate.AddPolygon(new[]{new Point(0,0),new Point(Width,0), new Point(Width-cut,Height),new Point(0,Height)});
                    g.FillPath(ink, plate);
                    var saved = g.Save();
                    g.SetClip(plate);
                    int step = S(5);
                    for (int i = 0; i < 10; ++i)
                    for (int j = 0; j < Height / step + 1; ++j)
                    {
                        float d = (float)(.69 - .055 * i) * step;
                        g.FillEllipse(shade, Width - cut - i * step + (j%2) * step/2, j*step, d,d);
                    }
                    g.Restore(saved);
                }
                // Draw a single, scalable wordmark, without depending on an
                // external font or an installed copy of the game.
                using (var word = new GraphicsPath())
                using (var face = new FontFamily("Segoe UI"))
                using (var fit = new Matrix())
                {
                    word.AddString("USMProject",face,(int)(FontStyle.Bold|FontStyle.Italic),28f,new Point(0,0),StringFormat.GenericTypographic);
                    var box=word.GetBounds();
                    int left=S(15);
                    float ht=S(16);
                    float w=Math.Min(Width-cut-left-S(56), S(100));
                    fit.Translate(left,(Height-ht)*.5f);
                    fit.Scale(w/box.Width,ht/box.Height);
                    fit.Translate(-box.Left,-box.Top);
                    word.Transform(fit);
                    g.FillPath(Brushes.White,word);
                    using(var f = new Font(face, S(12), FontStyle.Bold, GraphicsUnit.Pixel))
                        Theme.Text(g, "MODS", f, Color.White, new Rectangle(left+(int)w+S(6),S(1),S(48),Height));
                }
            }
        }

        sealed class StudioButton : Button
        {
            internal readonly string Symbol;
            internal readonly Place? Page;
            internal readonly bool Section;
            internal bool On, Compact, Alert;
            bool hot, down;
            public StudioButton(string symbol, string title, Place? page, bool section)
            {
                Symbol=symbol; Page=page; Section=section;
                Name="tool_"+symbol; Text=AccessibleName=title; TabStop=true; UseMnemonic=false;
                AccessibleRole=section ? AccessibleRole.PageTab : AccessibleRole.PushButton;
                Cursor=Cursors.Hand; FlatStyle=FlatStyle.Flat; FlatAppearance.BorderSize=0;
                SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            }
            public int Natural => S(46) + Wide(Text, Strong) + (Symbol=="conflicts" ? S(12) : 0);
            protected override void OnMouseEnter(EventArgs e) { hot=true; Invalidate(); base.OnMouseEnter(e); }
            protected override void OnMouseLeave(EventArgs e) { hot=down=false; Invalidate(); base.OnMouseLeave(e); }
            protected override void OnMouseUp(MouseEventArgs e) { down=false; Invalidate(); base.OnMouseUp(e); }
            protected override void OnMouseDown(MouseEventArgs e) { down=e.Button==MouseButtons.Left; Invalidate(); base.OnMouseDown(e); }
            protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
            protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
            protected override void OnPaint(PaintEventArgs e)
            {
                var g=e.Graphics;
                var back=Parent.BackColor;
                g.Clear(back);
                bool tab = Section && !Compact;
                Color fg=On || hot ? Ink : Section ? Soft : Ink;
                if (On || hot || down)
                {
                    var fill=down ? Chosen : hot ? Hover : Section ? Theme.Panel : Chosen;
                    Fill(g, ClientRectangle,fill,Section ? 0 : 3);
                }
                if (On) Fill(g, new Rectangle(0, Height-S(3),Width,S(3)), ActionRed,0);
                int size=S(Section ? 19 : 24);
                var box = new Rectangle(tab ? S(10) : (Width-size)/2, (Height-size)/2, size, size);
                ToolSymbols.Draw(g,box,Symbol,fg,false);
                if (tab) Theme.Text(g,Text,Strong,fg,new Rectangle(box.Right+S(7),0,Width-box.Right-S(10), Height));
                if (Alert) Fill(g,new Rectangle(Width-S(13),tab ? (Height-S(7))/2 : S(4),S(7),S(7)),Warn,4);
                if (Focused && ShowFocusCues) Frame(g, ClientRectangle,Accent,1,3);
            }
        }

        void MakeStudioBar()
        {
            nav = new Panel { BackColor = NavBack, AccessibleRole = AccessibleRole.ToolBar };
            top = new Panel { BackColor = Window };
            host = new Panel { BackColor = Window };
            foreach (var p in new[] { nav,top,host }) Controls.Add(p);
            nav.Controls.Add(logo=new StudioLogo());
            StudioButton Add(string id, Action run, Place? target=null, bool tab=false)
            {
                string title=tab && id=="library" ? L.T("Library") : ToolLabels.Title(id);
                var b = new StudioButton(id,title,target,tab);
                b.Click += (s,e) => Guard(run);
                string text = tab ? title+"  (Ctrl+"+((int)target.Value+1)+")" : ToolLabels.Hint(id);
                b.AccessibleDescription = text;
                tips.SetToolTip(b,text);
                (tab ? top : nav).Controls.Add(b);
                return b;
            }
            StudioButton Pane(string name, Place p, bool tab=false) => Add(name,()=>Go(p),p,tab);
            tools = new[] {
                Pane("create",Place.Create), Add("import", ChooseFile), Add("folderimport",ChooseFolder), Add("library",()=>Open(Ws.Mods)),
                Pane("models",Place.Models), Pane("animations",Place.Animations), Pane("textures",Place.Textures),
                Add("backup",BackupAll), Add("restore",()=>{ Go(Place.Settings); ((SettingsPage)Current).Tab(1); }), Add("backups",()=>Open(Ws.Backups)),
                Add("reload", RefreshAll)
            };
            breaks = new Panel[3];
            for(int i=0;i<breaks.Length;i++) nav.Controls.Add(breaks[i]=new Panel {BackColor=Line,TabStop=false});
            language = new Picker(L.T("Language"),L.Names) { Index=Array.IndexOf(L.Codes,L.Code), Name="language", ShowGlobe=true };
            language.Changed += () => Guard(()=>Language(L.Codes[language.Index]));
            nav.Controls.Add(language);
            Tip(language,ToolLabels.Hint("language"));
            settings=Add("settings",()=>{ Go(Place.Settings); ((SettingsPage)Current).Tab(0); }, Place.Settings);
            sections = new[]{ Pane("library", Place.Library,true), Pane("examples", Place.Examples,true),
                              Pane("profiles", Place.Profiles,true), Pane("conflicts", Place.Conflicts,true) };
            heading = new Note("", Head, Ink); sub = new Note("", Small, Soft);
            top.Controls.Add(heading); top.Controls.Add(sub);
        }

        void StudioLayout(int w, int h)
        {
            bool compact = h < S(618);
            int bar=S(compact ? 42 : 54), strip=S(compact ? 46 : 58);
            nav.SetBounds(0,0,w,bar); top.SetBounds(0,bar,w,strip);
            int y=bar+strip+S(compact?3:8);
            host.SetBounds(0,y,w,Math.Max(1,h-y));
            int pad=S(Edge), block=S(compact?34:38), topY=(bar-block)/2;
            settings.SetBounds(w-pad-block,topY,block,block);
            int languageW = Math.Max(S(136),L.Names.Max(t=>Wide(t,Body))+S(68));
            int lh = Math.Min(S(34),block);
            language.SetBounds(settings.Left-languageW-S(10),(bar-lh)/2,languageW,lh);
            logo.SetBounds(0,0,S(w<S(1080)?164:188),bar);
            int x=logo.Right+S(12), gap=S(14);
            int stride=Math.Min(S(43),(language.Left-x-gap*3-S(9))/tools.Length);
            int group=0;
            for(int i=0;i<tools.Length;i++)
            {
                if (i==4 || i==7 || i==10)
                {
                    breaks[group++].SetBounds(x+gap/2-S(1),topY+S(7),S(1),block-S(14));
                    x+=gap;
                }
                tools[i].SetBounds(x,topY,Math.Min(block,stride-S(2)),block);
                x+=stride;
            }
            foreach (var page in pages.Values.Distinct()) page.SetBounds(0,0,host.Width,host.Height);
            TopBar(); toast.Place_();
            question?.SetBounds(0,0,w,h);
            drop.SetBounds(pad,y,w-2*pad,h-y-pad);
        }

        void TopBar()
        {
            int h=S(34), y=(top.Height-h)/2, gap=S(Gap), right=top.Width-S(Edge);
            void PlaceRight(Control c, int width) { c.SetBounds(right-width,y,width,h);right-=width+gap; }
            save.IconOnly = top.Width < S(1010) && HasIcons;
            PlaceRight(play,play.Want+S(10));PlaceRight(save,save.Want);
            discard.Visible=Dirty;
            if(Dirty) PlaceRight(discard,discard.Want);
            if (edition.Visible || !Visible) PlaceRight(edition,edition.Want);
            save.On=Dirty; save.Invalidate();
            bool onPage=sections.Any(b=>b.Page==place);
            int x=S(Edge), height=Math.Min(S(40),top.Height-S(6));
            bool compact=!onPage || sections.Sum(b=>b.Natural)+S(12)>right-x;
            foreach (var b in sections)
            {
                b.On=b.Page==place || place==Place.Editor && b.Page==Place.Library;
                b.Compact=compact;
                int width=compact ? S(42): b.Natural;
                b.SetBounds(x,(top.Height-height)/2,width,height);
                b.Invalidate(); x+=width;
            }
            foreach (var b in tools.Concat(new[]{settings})) { b.On=b.Page==place; b.Invalidate(); }
            x+=S(18);
            int remaining=right-x-S(5);
            int title=Wide(heading.Text,Head)+S(2);
            heading.Visible=(!onPage || compact) && title<=remaining;
            if(heading.Visible) {heading.SetBounds(x,0,title,top.Height); x+=title+S(12);remaining-=title+S(12);}
            sub.Visible=sub.Text.Length!=0 && Wide(sub.Text, Small)+S(4)<=remaining;
            if(sub.Visible)sub.SetBounds(x,0,remaining,top.Height);
            if(!sub.Visible && !onPage) Tip(heading,sub.Text);
        }


        // Exercise the same controls as a keyboard or pointer click. This is
        // used only by the isolated desktop test, never on a user's library.
        internal bool CheckStudio()
        {
            if (!Quiet || !Ws.Sandbox) return false;
            var before=Where;
            string current=L.Code;
            var order=Data.All.Select(m=>m.Id+"|"+m.Enabled).ToArray();
            bool changed=Dirty;
            foreach (var code in L.Codes.Where(c=>c!=current).Concat(new[]{current}))
            {
                var old=language;
                old.Index=Array.IndexOf(L.Codes,code);
                Captures.Wait(()=>old.IsDisposed,1200);
                if (!old.IsDisposed || language.Text!=L.Names[language.Index] ||
                    L.Code!=code || Ws.Settings["language"]!=code || Where!=before || Dirty!=changed ||
                    !order.SequenceEqual(Data.All.Select(m=>m.Id+"|"+m.Enabled))) return false;
                foreach (var b in tools.Concat(new[]{settings}))
                {
                    string hint=tips.GetToolTip(b);
                    if (!b.Visible || hint!=ToolLabels.Hint(b.Symbol) ||
                        HelpParts(hint).Length!=2 || !hint.StartsWith(b.AccessibleName) ||
                        HelpSize(hint).Height <= S(30)) return false;
                }
            }
            bool wasReading=Viewer.Reading;
            Viewer.Reading=true;
            try
            {
                foreach(var b in tools.Where(t=>t.Page!=null))
                {
                    b.PerformClick();
                    if (Where!=b.Page || !b.On) return false;
                }
                tools.Single(t=>t.Symbol=="restore").PerformClick();
                if (Where!=Place.Settings) return false;
                settings.PerformClick();
                foreach(var tab in sections)
                {
                    tab.PerformClick();
                    if (Where!=tab.Page || !tab.On) return false;
                }
            }
            finally { Viewer.Reading=wasReading; Go(before); }
            return Dirty==changed;
        }

        static string[] HelpParts(string text) => (text??"").Replace("\r","").Split(new[]{'\n'},2);
        static Size HelpSize(string text)
        {
            var parts=HelpParts(text);
            int width=Math.Max(S(20), Math.Min(S(380), Math.Max(Wide(parts[0],Strong),parts.Length>1?Wide(parts[1],Small):0)));
            int height=High(parts[0],Strong,width+S(3));
            if (parts.Length>1) height+=S(4)+High(parts[1],Small,width+S(3));
            return new Size(width+S(29),height+S(20));
        }
        static void PaintHelp(Graphics g, Rectangle bounds, string text)
        {
            g.Clear(Raised);
            Fill(g,new Rectangle(0,0,S(3),bounds.Height),ActionRed,0);
            var lines=HelpParts(text);
            var r=new Rectangle(S(14),S(9),bounds.Width-S(24),bounds.Height-S(16));
            Wrapped(g,lines[0],Strong,Ink,r);
            if (lines.Length==2) { int d=High(lines[0],Strong,r.Width)+S(4); r.Y+=d; r.Height-=d; Wrapped(g,lines[1],Small,Soft,r); }
        }
    }
}
