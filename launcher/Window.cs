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

namespace OpenUSM {
sealed class MenuWindow:Form {
    const int W=1120,H=630;
    const int First=174,Row=47;
    readonly string family=ChooseFamily();
    readonly string initial;
    Inspection copy;
    CancellationTokenSource checkTask;
    Bitmap art;
    bool preview;
    readonly List<TextId> menu=new List<TextId>();
    int selected,hot=-1,completed;
    bool checking,starting,languages;
    string status="",examining="";
    static readonly Color Red=Color.FromArgb(230,23,46),Blue=Color.FromArgb(92,207,239),White=Color.FromArgb(246,249,255);
    [DllImport("user32.dll")] static extern bool ReleaseCapture();
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,int msg,IntPtr a,IntPtr b);
    static string ChooseFamily(){
        foreach(string name in new[]{"Barlow Semi Condensed","Bahnschrift SemiCondensed","Bahnschrift","Segoe UI"}){
            using(var f=new Font(name,15))if(f.Name.Equals(name,StringComparison.OrdinalIgnoreCase))return name;
        }
        return "Segoe UI";
    }
    internal MenuWindow(string input){
        initial=input;
        Text="OpenUSM";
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
        LoadArt();
        DragEnter+=(s,e)=>{if(!starting&&e.Data.GetDataPresent(DataFormats.FileDrop))e.Effect=DragDropEffects.Copy;};
        DragDrop+=(s,e)=>{string[] paths=e.Data.GetData(DataFormats.FileDrop) as string[];if(paths!=null&&paths.Length>0)Inspect(paths[0],false,null);};
        Shown+=(s,e)=>{if(String.IsNullOrWhiteSpace(initial))Rebuild();else Inspect(initial,false,null);};
        FormClosed+=(s,e)=>{if(checkTask!=null)checkTask.Cancel();};
        Rebuild();
    }
    protected override void Dispose(bool disposing){
        if(disposing && art!=null){art.Dispose();art=null;}
        base.Dispose(disposing);
    }
    TextId Choice {get{return menu[selected];}}
    bool Ready {get{return copy!=null && copy.Valid && !checking;}}
    bool Disabled(TextId item){
        return (item==TextId.Original || item==TextId.Remaster) && (!Ready || !Game.Built);
    }
    void Rebuild(){
        menu.Clear();
        menu.Add(TextId.Original);
        if(Game.HasRemaster)menu.Add(TextId.Remaster);
        menu.Add(TextId.Browse);
        menu.Add(TextId.Language);
        if(copy!=null && copy.Root!=null && !Ready && File.Exists(Game.Report))menu.Add(TextId.Details);
        else if(Ready)menu.Add(TextId.Verify);
        menu.Add(TextId.Exit);
        selected=Disabled(TextId.Original)?menu.IndexOf(TextId.Browse):0;
        hot=-1;languages=false;Invalidate();
    }
    void LoadArt(){
        // The first-run screenshot must not hide the comic after verification.
        if(!Ready && preview && art!=null)return;
        var cover=Game.Background(Ready?copy.Root:null);
        var next=cover ?? Game.EmbeddedArt("rooftop.jpg");
        if(art!=null)art.Dispose();
        art=next;
        preview=cover==null;
    }
    static string T(TextId key){return Words.Get(key);}
    async void Inspect(string input,bool full,TextId? launch){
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
                    starting=true;
                    using(var p=Process.Start(info)){if(p==null)throw new InvalidOperationException(T(TextId.LaunchError));}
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
        switch(menu[i]){
            case TextId.Browse:Choose();return;
            case TextId.Language:OpenLanguages(true);return;
            case TextId.Verify:Inspect(copy.Root,true,null);return;
            case TextId.Original:case TextId.Remaster:Inspect(copy.Root,false,menu[i]);return;
            case TextId.Details:if(File.Exists(Game.Report))Process.Start(new ProcessStartInfo(Game.Report){UseShellExecute=true});return;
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
        int over=Pick(Logical(e.Location));if(hot==over)return;hot=over;
        Cursor=hot==-1?Cursors.Default:Cursors.Hand;if(hot>=0)selected=hot;Invalidate();
    }
    protected override void OnMouseLeave(EventArgs e){hot=-1;Invalidate();}
    protected override void OnMouseDown(MouseEventArgs e){
        if(e.Button!=MouseButtons.Left)return;
        var p=Logical(e.Location);int i=Pick(p);
        if(i==-1 && p.Y<150){ReleaseCapture();SendMessage(Handle,0xA1,(IntPtr)2,IntPtr.Zero);}
        else ActionAt(i);
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys key){
        if(key==Keys.Escape){if(languages)OpenLanguages(false);else Close();return true;}
        if(!checking){
            if(key==Keys.Up||key==Keys.Down||key==Keys.Tab||key==(Keys.Shift|Keys.Tab)){
                int delta=(key==Keys.Up||key==(Keys.Shift|Keys.Tab))?-1:1;
                do{selected=(selected+delta+Rows)%Rows;}while(!languages && Disabled(Choice));
                hot=-1;Invalidate();return true;
            }
            if(key==Keys.Enter||key==Keys.Space){ActionAt(selected);return true;}
            if(!languages && Choice==TextId.Language && (key==Keys.Left||key==Keys.Right)){
                int n=Words.Names.Length;
                SetLanguage((Words.Current+n+(key==Keys.Left?-1:1))%n);return true;
            }
        }
        return base.ProcessCmdKey(ref msg,key);
    }
    static void Fill(Graphics g,Color color,float x,float y,float w,float h){using(var b=new SolidBrush(color))g.FillRectangle(b,x,y,w,h);}
    void Label(Graphics g,string text,float x,float y,float size,Color color,bool bold,float max=800){
        using(var font=new Font(family,size,bold?FontStyle.Bold:FontStyle.Regular,GraphicsUnit.Pixel))
        using(var b=new SolidBrush(color))
        using(var format=new StringFormat(StringFormat.GenericTypographic)){
            format.FormatFlags|=StringFormatFlags.NoWrap;
            format.Trimming=StringTrimming.EllipsisCharacter;
            g.DrawString(text,font,b,new RectangleF(x,y,max,size*1.6f),format);
        }
    }
    static void Skyline(Graphics g){
        using(var b=new LinearGradientBrush(new Rectangle(0,0,W,H),Color.FromArgb(12,21,60),Color.FromArgb(206,73,55),90f))g.FillRectangle(b,0,0,W,H);
        var rand=new Random(53);
        using(var sun=new SolidBrush(Color.FromArgb(250,179,103)))g.FillEllipse(sun,722,115,228,228);
        using(var dot=new SolidBrush(Color.FromArgb(49,36,21,51)))
            for(int y=0;y<410;y+=6)for(int x=(y%12==0?0:3);x<W;x+=6)g.FillEllipse(dot,x,y,2.3f,2.3f);
        for(int d=0;d<3;d++){
            Color wall=new[]{Color.FromArgb(89,53,81),Color.FromArgb(38,36,67),Color.FromArgb(14,21,45)}[d];
            for(int x=-20;x<W;){
                int w=rand.Next(50,122),y=rand.Next(217,381)+d*79;
                if(d==1&&x>830&&x<966)y=146;
                Fill(g,wall,x,y,w,H-y);Fill(g,wall,x+w*.21f,y-12,w*.45f,15);
                if(y==146){Fill(g,wall,x+w*.32f,y-46,w*.28f,53);Fill(g,wall,x+w*.45f,y-113,2,74);}
                Fill(g,Color.FromArgb(72,245,137,77),x,y,2,H-y);
                for(int ay=y+11;ay<H;ay+=14)for(int ax=x+7;ax<x+w-7;ax+=11)
                    Fill(g,rand.Next(10)<2?Color.FromArgb(110,255,184,94):Color.FromArgb(62,5,13,30),ax,ay,4,7);
                x+=w+rand.Next(3,12);
            }
        }
        using(var p=new Pen(Color.FromArgb(11,17,37),5)){
            for(int y=0;y<=69;y+=23)g.DrawBezier(p,551,H+y,763,481+y,941,517+y,1162,227+y);
            for(int x=999;x<=1054;x+=55)g.DrawLine(p,x,254,x,H);
            for(int y=263;y<570;y+=33)g.DrawLine(p,997,y,1056,y);
        }
    }
    void Draw(Graphics g,float w,float h){
        g.ScaleTransform(w/W,h/H);
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;
        if(preview && art!=null){
            // Keep the hero to the right of the menu at the original aspect ratio.
            const int left=310;
            int height=(W-left)*art.Height/art.Width;
            g.DrawImage(art,left,(H-height)/2,W-left,height);
        }else if(art!=null){
            g.DrawImage(art,0,-108,W,840);
            g.DrawImage(art,307,-15,880,660);
        }else Skyline(g);
        using(var b=new LinearGradientBrush(new Rectangle(0,0,739,H),Color.Black,Color.Transparent,0f)){
            // Keep the transparent edge from wrapping to the dark end of the gradient.
            b.WrapMode=WrapMode.TileFlipX;
            b.InterpolationColors=new ColorBlend{
                Colors=new[]{Color.FromArgb(244,4,10,26),Color.FromArgb(245,8,18,40),Color.FromArgb(187,10,19,43),Color.FromArgb(0,9,19,43)},
                Positions=new[]{0f,0.42f,0.62f,1f}};
            g.FillRectangle(b,0,0,739,H);
        }
        using(var b=new LinearGradientBrush(new Rectangle(0,435,W,197),Color.Transparent,Color.FromArgb(208,4,7,18),90f))
            g.FillRectangle(b,0,435,W,197);
        using(var pen=new Pen(Blue,1.7f))g.DrawLine(pen,54,49,54,128);
        Label(g,"ULTIMATE",69,39,24,White,false);
        Label(g,"SPIDER-MAN",66,60,55,White,true);
        Label(g,"OPENUSM",69,125,17,Blue,true);
        Label(g," /  PC",157,125,17,Color.FromArgb(192,210,237),false);
        if(checking){
            Label(g,T(TextId.Checking),68,236,29,White,true);
            Fill(g,Color.FromArgb(77,158,189,224),69,294,377,5);
            Fill(g,Red,69,294,377f*completed/Game.Files.Length,5);
            Label(g,completed+" / "+Game.Files.Length,69,316,20,Blue,false);
            Label(g,examining,69,350,17,White,false,434);
        }else{
            Fill(g,Color.FromArgb(133,99,189,228),54,First,1,Row*Rows-4);
            for(int i=0;i<Rows;i++){
                int y=First+i*Row;
                bool active=i==selected;
                bool disabled=!languages && Disabled(menu[i]);
                if(active){
                    using(var bar=new LinearGradientBrush(new Rectangle(55,y,412,42),Red,Color.FromArgb(200,197,12,32),0f))
                        g.FillPolygon(bar,new[]{new Point(55,y+1),new Point(449,y+1),new Point(464,y+16),new Point(464,y+42),new Point(55,y+42)});
                    Fill(g,Blue,52,y+1,4,41);
                }
                string label=languages?(i==Words.Names.Length?T(TextId.Back):Words.Names[i]):T(menu[i]);
                Color ink=disabled?Color.FromArgb(139,157,184):White;
                Label(g,label,75,y+8,24,ink,active,370);
                if(!languages && menu[i]==TextId.Language){
                    Label(g,Words.Names[Words.Current],297,y+11,20,active?White:Blue,true,128);
                    using(var p=new Pen(active?White:Blue,2.1f))g.DrawLines(p,new[]{new Point(431,y+15),new Point(438,y+22),new Point(431,y+29)});
                }
                if(languages && i==Words.Current){
                    using(var p=new Pen(active?White:Blue,2.7f))g.DrawLines(p,new[]{new Point(418,y+21),new Point(424,y+27),new Point(436,y+14)});
                }
                if(disabled){
                    using(var pen=new Pen(ink,1.8f)){
                        g.DrawArc(pen,421,y+13,10,14,180,180);
                        g.DrawRectangle(pen,419,y+20,14,11);
                    }
                }
            }
            string note,detail;Color tint=Blue;
            if(languages){note=T(TextId.SelectLang);detail=T(TextId.Hint);}
            else if(!String.IsNullOrWhiteSpace(status)){note=T(TextId.Error);detail=status;tint=Color.LightSalmon;}
            else if(copy==null){note=T(TextId.SelectPC);detail=T(TextId.NoCopy);}
            else if(!Ready){
                tint=Color.FromArgb(255,181,147);
                note=copy.Root==null?T(TextId.InvalidFolder):copy.Errors.Count==1?T(TextId.OneFile):Words.Count(TextId.BadFiles,copy.Errors.Count);
                detail=copy.Errors.Count==0?T(TextId.Choose):copy.Errors[0];
            }else if(!Game.Built){note=T(TextId.NotBuilt);detail=T(TextId.Build);}
            else{note=Words.Count(TextId.Verified,copy.Count);detail=copy.Root;}
            Label(g,note,68,482,20,tint,true,545);
            Label(g,detail,68,511,17,White,false,550);
            KeyHint(g,68,575,54,"Enter",T(TextId.Accept));
            KeyHint(g,235,575,42,"Esc",T(languages?TextId.Back:TextId.Exit));
        }
        if(hot!=-3)Fill(g,Color.FromArgb(155,5,12,28),W-54,0,54,45);
        if(hot!=-2)Fill(g,Color.FromArgb(155,5,12,28),W-104,0,50,45);
        if(hot==-3)Fill(g,Red,W-54,0,54,45);
        if(hot==-2)Fill(g,Color.FromArgb(92,85,104,145),W-104,0,50,45);
        using(var p=new Pen(White,1.7f)){
            g.DrawLine(p,W-85,23,W-72,23);
            g.DrawLine(p,W-33,16,W-21,28);g.DrawLine(p,W-33,28,W-21,16);
        }
    }
    void KeyHint(Graphics g,int x,int y,int width,string key,string label){
        Fill(g,Color.FromArgb(211,2,7,19),x,y,width,26);
        using(var pen=new Pen(Color.FromArgb(188,213,57,70),1.3f))g.DrawRectangle(pen,x,y,width,26);
        Fill(g,Blue,x+1,y+3,1.5f,20);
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
