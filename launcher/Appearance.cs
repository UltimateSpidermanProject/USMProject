using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Windows.Forms;

namespace USMProject {
sealed partial class MenuWindow {
    enum Backdrop { Automatic, Rooftop, Custom }
    static readonly string StyleFile=Path.Combine(Game.Cache,"appearance.txt");
    static readonly string CustomFile=Path.Combine(Game.Cache,"background.img");
    static readonly Color[] Swatches={
        Color.FromArgb(230,23,46), Color.FromArgb(92,207,239), Color.FromArgb(38,96,212),
        Color.FromArgb(154,88,230), Color.FromArgb(248,97,166), Color.FromArgb(253,171,46),
        Color.FromArgb(59,215,157), Color.FromArgb(236,240,250), Color.FromArgb(32,40,61)
    };
    bool appearance,showingCustom;
    string appearanceError;
    Backdrop background;
    Color Selection=Swatches[0], accent=Swatches[1];
    static string Hex(Color c){return (c.ToArgb()&0xffffff).ToString("X6",CultureInfo.InvariantCulture);}
    static bool ParseColor(string value,out Color result){
        int rgb;
        result=Color.Empty;
        if(value.Length!=6 || !Int32.TryParse(value,NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture,out rgb))return false;
        result=Color.FromArgb(255,Color.FromArgb(rgb));return true;
    }
    // Use dark labels on light selections, and lift dark accent text over the navy panel.
    static double Channel(byte c){double s=c/255.0;return s<=0.04045?s/12.92:Math.Pow((s+0.055)/1.055,2.4);}
    static double Luminance(Color c){return 0.2126*Channel(c.R)+0.7152*Channel(c.G)+0.0722*Channel(c.B);}
    Color SelectedInk {get{return Luminance(Selection)>0.18?Color.FromArgb(4,10,26):White;}}
    Color SelectionEnd {get{
        if(Selection==Swatches[0])return Color.FromArgb(200,197,12,32);
        return Color.FromArgb(240,Selection);
    }}
    Color AccentInk {get{
        if(Luminance(accent)>=0.26)return accent;
        return Color.FromArgb(144+accent.R*111/255,144+accent.G*111/255,144+accent.B*111/255);
    }}
    void LoadAppearance(){
        try{
            if(!File.Exists(StyleFile))return;
            var lines=File.ReadAllLines(StyleFile);
            Backdrop mode;Color first,second;
            if(lines.Length!=3 || !Enum.TryParse(lines[0],out mode) || !Enum.IsDefined(typeof(Backdrop),mode)
                || !ParseColor(lines[1],out first) || !ParseColor(lines[2],out second))return;
            background=mode;Selection=first;accent=second;
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
    static void SaveStyle(Backdrop mode,Color first,Color second){
        Game.Save(StyleFile,mode+"\n"+Hex(first)+"\n"+Hex(second));
    }
    void ApplyAppearance(Backdrop mode,Color first,Color second){
        try{
            SaveStyle(mode,first,second);
            bool reload=mode!=background;
            background=mode;Selection=first;accent=second;
            appearanceError=null;
            if(reload)LoadArt();
        }catch(IOException){appearanceError=T(TextId.SaveFailed);}
         catch(UnauthorizedAccessException){appearanceError=T(TextId.SaveFailed);}
        Invalidate();
    }
    // Decode from the exact bytes that will be stored. Never lock the player's
    // original file or depend on its location after the import.
    static Bitmap ReadBackground(string path,out byte[] bytes){
        bytes=null;
        try{
            using(var stream=File.OpenRead(path)){
                if(stream.Length<12 || stream.Length>32*1024*1024)return null;
                using(var reader=new BinaryReader(stream))bytes=reader.ReadBytes((int)stream.Length);
            }
            using(var stream=new MemoryStream(bytes,false))
            using(var source=Image.FromStream(stream,false,false)){
                var format=source.RawFormat.Guid;
                if(format!=ImageFormat.Jpeg.Guid && format!=ImageFormat.Png.Guid && format!=ImageFormat.Bmp.Guid)return null;
                if((long)source.Width*source.Height>36000000L)return null;
                return new Bitmap(source);
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}catch(ArgumentException){}
         catch(OutOfMemoryException){}catch(System.Runtime.InteropServices.ExternalException){}
        return null;
    }
    static Bitmap ReadBackground(string path){byte[] unused;return ReadBackground(path,out unused);}
    void ImportBackground(string path){
        byte[] bytes;
        var image=ReadBackground(path,out bytes);
        if(image==null){appearanceError=T(TextId.BadImage);Invalidate();return;}
        try{
            Game.SaveBytes(CustomFile,bytes);
            SaveStyle(Backdrop.Custom,Selection,accent);
            background=Backdrop.Custom;
            SetArtwork(image,false,true);image=null;
            appearanceError=null;
        }catch(IOException){appearanceError=T(TextId.SaveFailed);}
         catch(UnauthorizedAccessException){appearanceError=T(TextId.SaveFailed);}
        finally{if(image!=null)image.Dispose();}
        Invalidate();
    }
    void OpenAppearance(bool open){
        appearanceError=null;
        if(open){
            appearance=true;updateMenu=languages=false;
            menu.Clear();
            menu.AddRange(new[]{TextId.Background,TextId.ChooseImage,TextId.SelectionColor,
                                 TextId.AccentColor,TextId.ResetAppearance,TextId.Back});
            selected=0;
        }else{
            Rebuild();selected=menu.IndexOf(TextId.Appearance);
        }
        hot=-1;Invalidate();
    }
    void ChangeColor(Color c){
        if(Choice==TextId.SelectionColor)ApplyAppearance(background,c,accent);
        else ApplyAppearance(background,Selection,c);
    }
    void StepAppearance(int direction){
        if(Choice==TextId.Background){
            int count=File.Exists(CustomFile)?3:2;
            ApplyAppearance((Backdrop)(((int)background+count+direction)%count),Selection,accent);
        }else if(Choice==TextId.SelectionColor || Choice==TextId.AccentColor){
            Color current=Choice==TextId.SelectionColor?Selection:accent;
            int index=Array.FindIndex(Swatches,c=>c.ToArgb()==current.ToArgb());
            if(index<0)index=direction>0?-1:0;
            ChangeColor(Swatches[(index+Swatches.Length+direction)%Swatches.Length]);
        }
    }
    void AppearanceAction(TextId action){
        switch(action){
            case TextId.Background:StepAppearance(1);break;
            case TextId.ChooseImage:
                using(var picker=new OpenFileDialog{Title=T(action),RestoreDirectory=true,
                    Filter="PNG, JPG, BMP|*.png;*.jpg;*.jpeg;*.bmp|PNG|*.png|JPEG|*.jpg;*.jpeg|BMP|*.bmp"}){
                    if(picker.ShowDialog(this)==DialogResult.OK)ImportBackground(picker.FileName);
                }
                break;
            case TextId.SelectionColor:case TextId.AccentColor:
                using(var picker=new ColorDialog{FullOpen=true,Color=action==TextId.SelectionColor?Selection:accent}){
                    if(picker.ShowDialog(this)==DialogResult.OK)ChangeColor(picker.Color);
                }
                break;
            case TextId.ResetAppearance:ApplyAppearance(Backdrop.Automatic,Swatches[0],Swatches[1]);break;
            case TextId.Back:OpenAppearance(false);break;
        }
    }
    string AppearanceHint(){
        switch(Choice){
            case TextId.Background:return T(TextId.BackgroundHint);
            case TextId.ChooseImage:return T(TextId.ImageHint);
            case TextId.SelectionColor:case TextId.AccentColor:return T(TextId.ColorHint);
            case TextId.ResetAppearance:return T(TextId.ResetHint);
            default:return "";
        }
    }
    void DrawAppearanceValue(Graphics g,TextId item,int y,bool active){
        var ink=active?SelectedInk:AccentInk;
        if(item==TextId.Background){
            var key=background==Backdrop.Custom?TextId.CustomImage:background==Backdrop.Rooftop?TextId.Rooftop:TextId.Automatic;
            Label(g,T(key),296,y+9,18,ink,true,123,true);
            using(var p=new Pen(ink,2)){
                g.DrawLines(p,new[]{new Point(288,y+13),new Point(281,y+20),new Point(288,y+27)});
                g.DrawLines(p,new[]{new Point(433,y+13),new Point(440,y+20),new Point(433,y+27)});
            }
        }else if(item==TextId.SelectionColor || item==TextId.AccentColor){
            var c=item==TextId.SelectionColor?Selection:accent;
            Label(g,"#"+Hex(c),296,y+9,18,ink,true,112,true);
            Fill(g,c,420,y+10,20,20);
            using(var p=new Pen(ink,1.6f))g.DrawRectangle(p,420,y+10,20,20);
        }
    }
}
}
