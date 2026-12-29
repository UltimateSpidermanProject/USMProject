using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Threading;
using System.IO;
using System.Diagnostics;

namespace USMProject {
sealed partial class MenuWindow:Form {
    const int W=1120,H=630;
    int Row {get{return Rows>8?36:Rows>7?40:43;}}
    int First {get{return updateMenu?276:Rows>8?150:Rows>7?155:166;}}
    const string Brand="USMProject";
    readonly UpdateService updates=new UpdateService();
    readonly LauncherPad pad=new LauncherPad();
    readonly System.Windows.Forms.Timer padTimer=new System.Windows.Forms.Timer{Interval=25};
    bool padHints;
    readonly string family=ChooseFamily();
    readonly string initial;
    Inspection copy;
    CancellationTokenSource checkTask;
    Bitmap art;
    bool preview;
    internal bool HasArtwork {get{return art!=null;}}
    readonly List<TextId> menu=new List<TextId>();
    int selected,hot=-1,completed;
    bool checking,starting,languages,updateMenu;
    string status="",examining="";
    static readonly Color White=Color.FromArgb(246,249,255);
    [DllImport("user32.dll")] static extern bool ReleaseCapture();
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,int msg,IntPtr a,IntPtr b);
    static string ChooseFamily(){
        foreach(string name in new[]{"Barlow Semi Condensed","Bahnschrift SemiCondensed","Bahnschrift","Segoe UI"}){
            using(var f=new Font(name,15))if(f.Name.Equals(name,StringComparison.OrdinalIgnoreCase))return name;
        }
        return "Segoe UI";
    }
    internal MenuWindow(string input):this(input,null){}
    internal MenuWindow(string input,bool? playOnStart){
        initial=input;
        Text=Brand;
        AutoScaleMode=AutoScaleMode.None;
        FormBorderStyle=FormBorderStyle.None;
        StartPosition=FormStartPosition.CenterScreen;
        var area=Screen.FromPoint(Cursor.Position).WorkingArea;
        float scale=Math.Min(1.35f,Math.Min(area.Width*0.91f/W,area.Height*0.91f/H));
        ClientSize=new Size((int)(W*scale),(int)(H*scale));
        DoubleBuffered=true;
        BackColor=Color.FromArgb(9,18,37);
        KeyPreview=true; AllowDrop=true;
        Icon=System.Drawing.Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        LoadAppearance();
        LoadArt();
        padTimer.Tick+=(s,e)=>PollPad();
        Deactivate+=(s,e)=>pad.Reset();
        DragEnter+=(s,e)=>{if(!starting&&e.Data.GetDataPresent(DataFormats.FileDrop))e.Effect=DragDropEffects.Copy;};
        DragDrop+=(s,e)=>{
            var paths=e.Data.GetData(DataFormats.FileDrop) as string[];
            if(paths==null || paths.Length==0 || starting || checking)return;
            if(appearance && File.Exists(paths[0]))ImportBackground(paths[0]);
            else Inspect(paths[0],false,null);
        };
        Shown+=(s,e)=>{
            UpdateService.AcknowledgeStartup();
#if MOVIE_MIGRATION
            MovieMigration.Finish();
#endif
            padTimer.Start();
            updates.Changed+=OnUpdateChanged;
            updates.Start();
            if(String.IsNullOrWhiteSpace(initial))Rebuild();
            else Inspect(initial,false,playOnStart.HasValue?
                (playOnStart.Value?TextId.Remaster:TextId.Original):(TextId?)null);
        };
        FormClosed+=(s,e)=>{
            if(checkTask!=null)checkTask.Cancel();
        };
        Rebuild();
    }
    protected override void Dispose(bool disposing){
        if(disposing && !IsDisposed){
            padTimer.Dispose();
            updates.Changed-=OnUpdateChanged;
            updates.Dispose();
            if(art!=null){art.Dispose();art=null;}
        }
        base.Dispose(disposing);
    }
    TextId Choice {get{return menu[selected];}}
    bool Ready {get{return copy!=null && copy.Valid && !checking;}}
    bool Disabled(TextId item){
        if(item==TextId.Restart)return updates.Phase!=UpdatePhase.Ready;
        if(item==TextId.CheckNow)return updates.Phase==UpdatePhase.Checking ||
            updates.Phase==UpdatePhase.Downloading || updates.Phase==UpdatePhase.Ready;
        return (item==TextId.Original || item==TextId.Remaster) && (!Ready || !Game.Built);
    }
    void OnUpdateChanged(){
        if(updateMenu && Disabled(Choice)){
            // A completed download must not turn a repeated Enter into a restart.
            selected=menu.IndexOf(TextId.Back);
            hot=-1;
        }
        Invalidate();
    }
    void OpenUpdates(bool open){
        if(open){
            updateMenu=true;
            menu.Clear();
            menu.Add(TextId.CheckNow);
            menu.Add(TextId.AutoDownload);
            menu.Add(TextId.Restart);
            menu.Add(TextId.Back);
            selected=updates.Phase==UpdatePhase.Ready?menu.IndexOf(TextId.Restart):
                Disabled(TextId.CheckNow)?menu.IndexOf(TextId.AutoDownload):0;
        }else{
            Rebuild();
            selected=menu.IndexOf(TextId.Updates);
        }
        hot=-1;
        Invalidate();
    }
    void Rebuild(){
        updateMenu=appearance=false;
        menu.Clear();
        menu.Add(TextId.Original);
        if(Game.HasRemaster)menu.Add(TextId.Remaster);
        menu.Add(TextId.Browse);
        menu.Add(TextId.Language);
        menu.Add(TextId.Appearance);
        if(copy!=null && copy.Root!=null && !Ready && File.Exists(Game.Report))menu.Add(TextId.Details);
        else if(Ready)menu.Add(TextId.Verify);
        menu.Add(TextId.Updates);
        menu.Add(TextId.Diagnostics);
        menu.Add(TextId.Exit);
        selected=Disabled(TextId.Original)?menu.IndexOf(TextId.Browse):0;
        hot=-1;languages=false;Invalidate();
    }
    void LoadArt(){
        if(background==Backdrop.Custom){
            if(showingCustom && art!=null)return;
            var image=ReadBackground(CustomFile);
            if(image!=null){SetArtwork(image,false,true);return;}
            background=Backdrop.Automatic;
        }
        var cover=background==Backdrop.Rooftop?null:Game.Background(Ready?copy.Root:null);
        var next=cover ?? Game.EmbeddedArt("rooftop.jpg");
        SetArtwork(next,cover==null,false);
    }
    void SetArtwork(Bitmap next,bool rooftop,bool custom){
        if(art!=null)art.Dispose();
        art=next;
        preview=rooftop;
        showingCustom=custom;
    }
    static string T(TextId key){return Words.Get(key);}
    async void Inspect(string input,bool full,TextId? launch){
        // Snapshot Shift before validation runs asynchronously. This applies to one session only.
        bool safeGraphics=launch.HasValue && (ModifierKeys & Keys.Shift)!=0;
        if(starting)return;
        if(checkTask!=null)checkTask.Cancel();
        var c=checkTask=new CancellationTokenSource();
        checking=true;completed=0;examining="";status="";
        copy=null;
        Rebuild();
        var progress=new Progress<Tuple<int,string>>(p=>{
            if(checking && checkTask==c && p.Item1>=completed){completed=p.Item1;examining=p.Item2;Invalidate();}
        }) as IProgress<Tuple<int,string>>;
        try{
            Inspection result=await Task.Run(()=>Game.Check(input,full,(n,f)=>progress.Report(Tuple.Create(n,f)),c.Token));
            if(c.IsCancellationRequested||IsDisposed)return;
            copy=result;checking=false;
            if(Ready){
                if(!String.Equals(Game.Find(),copy.Root,StringComparison.OrdinalIgnoreCase))
                    Game.Save(Game.Config,copy.Root);
                if(launch!=null){
                    var info=Game.StartInfo(copy,launch==TextId.Remaster);
                    if(safeGraphics)info.EnvironmentVariables["USMPROJECT_SAFE_GRAPHICS"]="1";
                    starting=true;
                    Game.Running=Process.Start(info);
                    if(Game.Running==null)throw new InvalidOperationException(T(TextId.LaunchError));
                    Close();return;
                }
            }
            LoadArt();Rebuild();
        } catch(OperationCanceledException){} catch(Exception e){
            if(c.IsCancellationRequested||IsDisposed)return;
            starting=checking=false;status=e.GetBaseException().Message;Rebuild();
        } finally {if(checkTask==c)checkTask=null;c.Dispose();}
    }
    void Choose(){
        string path=FolderPick.Show(this,copy==null?null:copy.Root,T(TextId.Choose));
        if(!String.IsNullOrWhiteSpace(path))Inspect(path,false,null);
    }
    void OpenLanguages(bool open){
        languages=open;hot=-1;
        selected=open?Words.Current:menu.IndexOf(TextId.Language);
        Invalidate();
    }
    void SetLanguage(int index){
        try{Words.Save(index);status="";}
        catch(Exception){status=T(TextId.SaveFailed);}
        OpenLanguages(false);
        if(copy!=null && !copy.Valid)Inspect(copy.Root,false,null);
    }
    void ActionAt(int i){
        if(i==-3){Close();return;}if(i==-2){WindowState=FormWindowState.Minimized;return;}
        if(i<0||starting||checking)return;
        if(languages){
            if(i==Words.Names.Length)OpenLanguages(false);
            else if(i<Words.Names.Length)SetLanguage(i);
            return;
        }
        if(i>=menu.Count||Disabled(menu[i]))return;
        if(appearance){selected=i;AppearanceAction(menu[i]);return;}
        switch(menu[i]){
            case TextId.Browse:Choose();return;
            case TextId.Language:OpenLanguages(true);return;
            case TextId.Appearance:OpenAppearance(true);return;
            case TextId.Updates:OpenUpdates(true);return;
            case TextId.Back:OpenUpdates(false);return;
            case TextId.CheckNow:updates.CheckNow();return;
            case TextId.AutoDownload:updates.SetAutomatic(!updates.Automatic);return;
            case TextId.Restart:
                if(updates.Apply())Close();
                return;
            case TextId.Verify:Inspect(copy.Root,true,null);return;
            case TextId.Original:case TextId.Remaster:Inspect(copy.Root,false,menu[i]);return;
            case TextId.Details:if(File.Exists(Game.Report))Process.Start(new ProcessStartInfo(Game.Report){UseShellExecute=true});return;
            case TextId.Diagnostics:
                try{
                    Directory.CreateDirectory(Game.Diagnostics);
                    Process.Start(new ProcessStartInfo(Game.Diagnostics){UseShellExecute=true});
                }catch(Exception error){status=error.GetBaseException().Message;Invalidate();}
                return;
            case TextId.Exit:Close();return;
        }
    }
    int Rows {get{return languages?Words.Names.Length+1:menu.Count;}}
    Point Logical(Point q){return new Point(q.X*W/ClientSize.Width,q.Y*H/ClientSize.Height);}
    int Pick(Point p){
        if(p.Y<=45 && p.X>=W-54)return -3;
        if(p.Y<=45 && p.X>=W-104)return -2;
        if(!checking && p.X>48 && p.X<466 && p.Y>=First && p.Y<First+Rows*Row){
            int i=(p.Y-First)/Row;
            if(languages||!Disabled(menu[i]))return i;
        }
        return -1;
    }
    protected override void OnMouseMove(MouseEventArgs e){
        if(padHints){padHints=false;Invalidate();}
        int over=Pick(Logical(e.Location));if(hot==over)return;hot=over;
        Cursor=hot==-1?Cursors.Default:Cursors.Hand;if(hot>=0)selected=hot;Invalidate();
    }
    protected override void OnMouseLeave(EventArgs e){hot=-1;Invalidate();}
    protected override void OnMouseDown(MouseEventArgs e){
        // The menu may have changed under the pointer since the first click.
        if(e.Button!=MouseButtons.Left || e.Clicks>1)return;
        var p=Logical(e.Location);int i=Pick(p);
        if(i==-1 && p.Y<150){ReleaseCapture();SendMessage(Handle,0xA1,(IntPtr)2,IntPtr.Zero);}
        else if(appearance && i>=0 && menu[i]==TextId.Background && p.X>=260 && p.X<310){
            selected=i;StepAppearance(-1);
        }else ActionAt(i);
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys key){
        // Keep arrow navigation repeatable, but require a fresh keypress for actions.
        if((key==Keys.Enter || key==Keys.Space || key==Keys.Escape) &&
           (msg.LParam.ToInt64() & (1L<<30))!=0)return true;
        if(padHints){padHints=false;Invalidate();}
        return Navigate(key,false) || base.ProcessCmdKey(ref msg,key);
    }
    void PollPad(){
        if(ActiveForm!=this || !ContainsFocus || !Enabled || WindowState==FormWindowState.Minimized ||
           checking || starting){pad.Reset();return;}
        var key=pad.Poll();
        if(key==Keys.None)return;
        padHints=true;hot=-1;Invalidate();
        // Windows' folder and color pickers run nested message loops.
        padTimer.Stop();
        try{Navigate(key,true);}
        finally{if(!IsDisposed && !Disposing)padTimer.Start();}
    }
    bool Navigate(Keys key,bool fromPad){
        if(key==Keys.Escape){
            if(languages)OpenLanguages(false);
            else if(appearance)OpenAppearance(false);
            else if(updateMenu)OpenUpdates(false);
            else if(!fromPad)Close();
            return true;
        }
        if(!checking){
            if(key==Keys.Up||key==Keys.Down||key==Keys.Tab||key==(Keys.Shift|Keys.Tab)){
                int delta=(key==Keys.Up||key==(Keys.Shift|Keys.Tab))?-1:1;
                do{selected=(selected+delta+Rows)%Rows;}while(!languages && Disabled(Choice));
                hot=-1;Invalidate();return true;
            }
            if(key==Keys.Enter||key==Keys.Space){ActionAt(selected);return true;}
            if(appearance && (key==Keys.Left||key==Keys.Right)){
                StepAppearance(key==Keys.Left?-1:1);return true;
            }
            if(updateMenu && Choice==TextId.AutoDownload && (key==Keys.Left||key==Keys.Right)){
                if(updates.Automatic!=(key==Keys.Right))updates.SetAutomatic(key==Keys.Right);
                return true;
            }
            if(!languages && Choice==TextId.Language && (key==Keys.Left||key==Keys.Right)){
                int n=Words.Names.Length;
                SetLanguage((Words.Current+n+(key==Keys.Left?-1:1))%n);return true;
            }
        }
        return false;
    }
    static void Fill(Graphics g,Color color,float x,float y,float w,float h){using(var b=new SolidBrush(color))g.FillRectangle(b,x,y,w,h);}
    void Label(Graphics g,string text,float x,float y,float size,Color color,bool bold,float max=800,bool right=false){
        using(var font=new Font(family,size,bold?FontStyle.Bold:FontStyle.Regular,GraphicsUnit.Pixel))
        using(var b=new SolidBrush(color))
        using(var format=new StringFormat(StringFormat.GenericTypographic)){
            format.FormatFlags|=StringFormatFlags.NoWrap;
            format.Trimming=StringTrimming.EllipsisCharacter;
            if(right)format.Alignment=StringAlignment.Far;
            g.DrawString(text,font,b,new RectangleF(x,y,max,size*1.6f),format);
        }
    }
    TextId UpdateStatus {
        get {
            switch(updates.Phase){
                case UpdatePhase.Checking:return TextId.Searching;
                case UpdatePhase.Downloading:return TextId.Downloading;
                case UpdatePhase.Ready:return TextId.Ready;
                case UpdatePhase.Current:return TextId.Current;
                case UpdatePhase.Ahead:return TextId.Ahead;
                case UpdatePhase.Offline:return TextId.Offline;
                case UpdatePhase.Failed:return TextId.Failed;
                case UpdatePhase.Busy:return TextId.Busy;
                default:return TextId.Idle;
            }
        }
    }
    Color UpdateColor {
        get {
            switch(updates.Phase){
                case UpdatePhase.Offline:case UpdatePhase.Failed:case UpdatePhase.Busy:return Color.LightSalmon;
                case UpdatePhase.Current:return Color.FromArgb(122,234,187);
                case UpdatePhase.Ready:return Color.FromArgb(255,206,109);
                case UpdatePhase.Idle:case UpdatePhase.Disabled:return Color.FromArgb(192,210,237);
                default:return AccentInk;
            }
        }
    }
    string UpdateHint(){
        switch(updates.Phase){
            case UpdatePhase.Ready:return T(TextId.RestartHint);
            case UpdatePhase.Offline:return T(TextId.OfflineHint);
            case UpdatePhase.Busy:return T(TextId.BusyHint);
            case UpdatePhase.Failed:return T(TextId.FailedHint);
            case UpdatePhase.Downloading:case UpdatePhase.Checking:return T(TextId.PlayHint);
            case UpdatePhase.Current:case UpdatePhase.Ahead:return T(updates.Automatic?TextId.AutoHint:TextId.ManualMode);
            default:return T(updates.Automatic?TextId.AutoHint:TextId.ManualHint);
        }
    }
    static string VersionText(string value){return String.IsNullOrWhiteSpace(value)?"":"v"+value.TrimStart('v','V');}
    string Percent {get{return updates.Percent+"%";}}
    void DrawVersion(Graphics g){
        Label(g,Brand,69,125,17,AccentInk,true);
        using(var font=new Font(family,17,FontStyle.Bold,GraphicsUnit.Pixel))
        using(var format=StringFormat.GenericTypographic){
            float x=80+g.MeasureString(Brand,font,PointF.Empty,format).Width;
            if(updateMenu || appearance){
                Label(g,"/  PC    /    "+T(appearance?TextId.Appearance:TextId.Updates),x,125,17,White,false);
                return;
            }
            string version="/  PC    "+VersionText(updates.Version);
            Label(g,version,x,125,17,White,true);
            x+=g.MeasureString(version,font,PointF.Empty,format).Width+15;
            using(var brush=new SolidBrush(UpdateColor)){
                if(updates.Phase==UpdatePhase.Current){
                    g.FillEllipse(brush,x,126,15,15);
                    using(var pen=new Pen(Color.FromArgb(8,18,40),2))
                        g.DrawLines(pen,new[]{new PointF(x+3.5f,133),new PointF(x+6.5f,136),new PointF(x+11.5f,130)});
                    x+=22;
                }else{
                    g.FillEllipse(brush,x,131,6,6);
                    x+=14;
                }
            }
            Label(g,T(UpdateStatus),x,125,17,UpdateColor,true,540-x);
        }
    }
    void DrawUpdateHeader(Graphics g){
        bool loading=updates.Phase==UpdatePhase.Downloading;
        bool ready=updates.Phase==UpdatePhase.Ready;
        bool compared=updates.Phase==UpdatePhase.Current || updates.Phase==UpdatePhase.Ahead;
        string target=compared||loading||ready?VersionText(updates.AvailableVersion):"";
        TextId title=updates.Phase==UpdatePhase.Current?TextId.Latest:ready?TextId.ReadyToInstall:UpdateStatus;
        Label(g,T(title),68,163,27,UpdateColor,true,loading?300:445);
        if(loading)Label(g,Percent,320,168,22,AccentInk,true,127,true);
        Color muted=Color.FromArgb(192,210,237);
        Label(g,T(TextId.Installed),69,199,17,muted,false,180);
        Label(g,T(loading||ready?TextId.Available:TextId.Published),265,199,17,muted,false,190);
        Label(g,VersionText(updates.Version),68,219,23,White,true,180);
        Label(g,target==""?"—":target,264,219,23,target==""?muted:UpdateColor,true,190);
        Fill(g,Color.FromArgb(77,158,189,224),69,255,378,loading?4:1);
        if(loading)Fill(g,UpdateColor,69,255,3.78f*updates.Percent,4);
    }
    void DrawRowValue(Graphics g,TextId item,int y,bool active){
        bool toggle=item==TextId.AutoDownload;
        bool loading=item==TextId.Updates && updates.Phase==UpdatePhase.Downloading;
        string value=toggle?T(updates.Automatic?TextId.On:TextId.Off):
            item==TextId.Language?Words.Names[Words.Current]:loading?Percent:
            updates.Phase==UpdatePhase.Ready?VersionText(updates.AvailableVersion):"";
        Color ink=active?SelectedInk:item==TextId.Updates?UpdateColor:AccentInk;
        Label(g,value,280,y+(loading?4:9),18,ink,true,140,true);
        if(loading){
            Fill(g,Color.FromArgb(96,211,228,255),318,y+29,101,3);
            Fill(g,ink,318,y+29,1.01f*updates.Percent,3);
        }
        if(toggle){
            Fill(g,updates.Automatic?ink:Color.FromArgb(155,180,204),430,y+14,21,13);
            Fill(g,Color.FromArgb(12,21,49),updates.Automatic?441:432,y+16,8,9);
        }else{
            using(var p=new Pen(ink,2.1f))g.DrawLines(p,new[]{new Point(433,y+13),new Point(440,y+20),new Point(433,y+27)});
        }
    }
    void Draw(Graphics g,float w,float h){
        g.ScaleTransform(w/W,h/H);
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;
        g.Clear(BackColor);
        if(art!=null){
            // One aspect-preserving image, centered to the right of the menu.
            // Keep the upper part of the rooftop shot and center the comic vertically.
            float scale=Math.Max((preview||showingCustom?W:880f)/art.Width,(float)H/art.Height);
            float width=art.Width*scale,height=art.Height*scale;
            g.DrawImage(art,(showingCustom?W/2:747)-width/2,(H-height)*(preview?0.2f:0.5f),width,height);
        }
        using(var b=new LinearGradientBrush(new Rectangle(0,0,739,H),Color.Black,Color.Transparent,0f)){
            // Keep the transparent edge from wrapping to the dark end of the gradient.
            b.WrapMode=WrapMode.TileFlipX;
            b.InterpolationColors=new ColorBlend{
                Colors=new[]{Color.FromArgb(4,10,26),Color.FromArgb(8,18,40),Color.FromArgb(187,10,19,43),Color.FromArgb(0,9,19,43)},
                Positions=new[]{0f,0.42f,0.62f,1f}};
            g.FillRectangle(b,0,0,739,H);
        }
        using(var b=new LinearGradientBrush(new Rectangle(0,435,W,197),Color.Transparent,Color.FromArgb(208,4,7,18),90f))
            g.FillRectangle(b,0,435,W,197);
        using(var pen=new Pen(accent,1.7f))g.DrawLine(pen,54,49,54,128);
        Label(g,"ULTIMATE",69,39,24,White,false);
        Label(g,"SPIDER-MAN",66,60,55,White,true);
        DrawVersion(g);
        if(checking){
            Label(g,T(TextId.Checking),68,236,29,White,true);
            Fill(g,Color.FromArgb(77,158,189,224),69,294,377,5);
            Fill(g,Selection,69,294,377f*completed/Game.Files.Length,5);
            Label(g,completed+" / "+Game.Files.Length,69,316,20,AccentInk,false);
            Label(g,examining,69,350,17,White,false,434);
        }else{
            if(updateMenu)DrawUpdateHeader(g);
            int barHeight=Math.Min(Row-1,39);
            Fill(g,Color.FromArgb(133,accent),54,First,1,Row*(Rows-1)+barHeight);
            for(int i=0;i<Rows;i++){
                int y=First+i*Row;
                bool active=i==selected;
                bool disabled=!languages && Disabled(menu[i]);
                if(active){
                    using(var bar=new LinearGradientBrush(new Rectangle(55,y,412,barHeight),Selection,SelectionEnd,0f))
                        g.FillPolygon(bar,new[]{new Point(55,y+1),new Point(449,y+1),new Point(464,y+16),new Point(464,y+barHeight),new Point(55,y+barHeight)});
                    Fill(g,accent,52,y+1,4,barHeight-1);
                }
                string label=languages?(i==Words.Names.Length?T(TextId.Back):Words.Names[i]):T(menu[i]);
                Color ink=disabled?Color.FromArgb(139,157,184):active?SelectedInk:White;
                bool value=!languages && (menu[i]==TextId.Language || menu[i]==TextId.Updates || menu[i]==TextId.AutoDownload);
                Label(g,label,75,y+6,24,ink,active,value?(menu[i]==TextId.AutoDownload?282:201):appearance?265:disabled?330:370);
                if(value)DrawRowValue(g,menu[i],y,active);
                if(appearance)DrawAppearanceValue(g,menu[i],y,active);
                if(languages && i==Words.Current){
                    using(var p=new Pen(active?SelectedInk:AccentInk,2.7f))g.DrawLines(p,new[]{new Point(418,y+21),new Point(424,y+27),new Point(436,y+14)});
                }
                if(disabled){
                    using(var pen=new Pen(ink,1.8f)){
                        g.DrawArc(pen,421,y+13,10,14,180,180);
                        g.DrawRectangle(pen,419,y+20,14,11);
                    }
                }
            }
            string note,detail;Color tint=AccentInk;
            if(languages){note=T(TextId.SelectLang);detail=T(TextId.Hint);}
            else if(appearance){
                note=T(Choice);detail=AppearanceHint();
                if(appearanceError!=null){note=T(TextId.Error);detail=appearanceError;tint=Color.LightSalmon;}
            }
            else if(updateMenu){
                note=updates.CheckedAt.HasValue && (updates.Phase==UpdatePhase.Current || updates.Phase==UpdatePhase.Ahead)?
                    T(TextId.LastCheck)+"   "+updates.CheckedAt.Value.ToString("t"):T(TextId.Updates);
                switch(updates.BuildStatus){
                    case RepairResult.Repaired:note=T(TextId.BuildRepaired);break;
                    case RepairResult.Preserved:note=T(TextId.BuildPreserved);break;
                    case RepairResult.Retry:note=T(TextId.BuildRetry);tint=Color.LightSalmon;break;
                }
                if(updates.Phase==UpdatePhase.Busy && !String.IsNullOrEmpty(updates.BusyFile))
                    note=updates.BusyFile;
                detail=UpdateHint();
            }
            else if(!String.IsNullOrWhiteSpace(status)){note=T(TextId.Error);detail=status;tint=Color.LightSalmon;}
            else if(copy==null){note=T(TextId.SelectPC);detail=T(TextId.NoCopy);}
            else if(!Ready){
                tint=Color.FromArgb(255,181,147);
                note=copy.Root==null?T(TextId.InvalidFolder):copy.Errors.Count==1?T(TextId.OneFile):Words.Count(TextId.BadFiles,copy.Errors.Count);
                detail=copy.Errors.Count==0?T(TextId.Choose):copy.Errors[0];
            }else{
                string missing=Game.MissingRuntime;
                if(missing==null){note=Words.Count(TextId.Verified,copy.Count);detail=copy.Root;}
                else if(Game.Packaged){note=T(TextId.Missing)+" "+missing;detail=T(TextId.PortableHint);tint=Color.LightSalmon;}
                else{note=T(TextId.NotBuilt);detail=T(TextId.Build);}
            }
            Label(g,note,68,482,20,tint,true,545);
            Label(g,detail,68,511,17,White,false,550);
            bool submenu=languages||updateMenu||appearance;
            bool sony=pad.LastLayout==LauncherPad.Layout.PlayStation;
            bool nintendo=pad.LastLayout==LauncherPad.Layout.Nintendo;
            KeyHint(g,68,575,54,padHints?(sony?"×":nintendo?"B":"A"):"Enter",T(TextId.Accept));
            KeyHint(g,235,575,42,padHints && submenu?(sony?"○":nintendo?"A":"B"):"Esc",T(submenu?TextId.Back:TextId.Exit));
        }
        if(hot!=-3)Fill(g,Color.FromArgb(155,5,12,28),W-54,0,54,45);
        if(hot!=-2)Fill(g,Color.FromArgb(155,5,12,28),W-104,0,50,45);
        if(hot==-3)Fill(g,Color.Crimson,W-54,0,54,45);
        if(hot==-2)Fill(g,Color.FromArgb(92,85,104,145),W-104,0,50,45);
        using(var p=new Pen(White,1.7f)){
            g.DrawLine(p,W-85,23,W-72,23);
            g.DrawLine(p,W-33,16,W-21,28);g.DrawLine(p,W-33,28,W-21,16);
        }
    }
    void KeyHint(Graphics g,int x,int y,int width,string key,string label){
        if(padHints && key!="Esc"){
            float cx=x+width*0.5f,cy=y+13;
            bool sony=pad.LastLayout==LauncherPad.Layout.PlayStation;
            Color ink=sony?(key=="\u00d7"?Color.FromArgb(112,188,255):Color.FromArgb(255,103,119)):
                      pad.LastLayout==LauncherPad.Layout.Nintendo?White:
                      key=="A"?Color.FromArgb(128,229,80):Color.FromArgb(255,94,80);
            using(var fill=new SolidBrush(Color.FromArgb(10,17,33)))g.FillEllipse(fill,cx-14,cy-14,28,28);
            using(var pen=new Pen(ink,2.1f)){
                g.DrawEllipse(pen,cx-14,cy-14,28,28);
                if(sony && key=="\u00d7"){
                    g.DrawLine(pen,cx-5,cy-5,cx+5,cy+5);
                    g.DrawLine(pen,cx+5,cy-5,cx-5,cy+5);
                }else if(sony)g.DrawEllipse(pen,cx-6,cy-6,12,12);
                else using(var face=new Font("Segoe UI",16,FontStyle.Bold,GraphicsUnit.Pixel))
                    using(var brush=new SolidBrush(ink))
                    using(var fmt=new StringFormat{Alignment=StringAlignment.Center,LineAlignment=StringAlignment.Center})
                        g.DrawString(key,face,brush,new PointF(cx,cy),fmt);
            }
            Label(g,label,x+width+9,y+3,17,White,false);
            return;
        }
        Fill(g,Color.FromArgb(211,2,7,19),x,y,width,26);
        using(var pen=new Pen(Color.FromArgb(210,Selection),1.3f))g.DrawRectangle(pen,x,y,width,26);
        Fill(g,accent,x+1,y+3,1.5f,20);
        Label(g,key,x+8,y+4,15,White,false);Label(g,label,x+width+9,y+3,17,White,false);
    }
    protected override void OnPaint(PaintEventArgs e){Draw(e.Graphics,ClientSize.Width,ClientSize.Height);}
    internal void Snapshot(string path,Inspection data,bool showLanguages){
        copy=data.Root==null?null:data;Rebuild();LoadArt();if(showLanguages)OpenLanguages(true);
        using(var b=new Bitmap(W,H)){
            using(var g=Graphics.FromImage(b))Draw(g,W,H);
            b.Save(path,ImageFormat.Png);
        }
    }
}
}
