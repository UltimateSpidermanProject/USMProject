// NATIVE. Decode only the two layers of the user's PC title_s01 panel.
// File offsets and quad corners belong to the validated PC edition.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

namespace USMProject {
internal static class ComicCover {
    const int Width=1280, Height=960;
    const int Cover=0x600, Background=0x10680, PackSize=200704;

    // Returns an independent bitmap owned by the caller. Missing or unsupported
    // copies leave the launcher usable without starting a viewer or making a cache.
    internal static Bitmap Read(string root){
        if(String.IsNullOrWhiteSpace(root))return null;
        byte[] pack=new byte[PackSize];
        try{
            var path=Path.Combine(root,"Data","packs","pc","TS_S01.PCPACK");
            using(var file=File.OpenRead(path)){
                if(file.Length!=PackSize)return null;
                int used=0;
                while(used<PackSize){
                    int got=file.Read(pack,used,PackSize-used);
                    if(got==0)return null;
                    used+=got;
                }
            }
        }catch(IOException){return null;}
         catch(UnauthorizedAccessException){return null;}
         catch(ArgumentException){return null;}
         catch(NotSupportedException){return null;}
         catch(System.Security.SecurityException){return null;}

        // Exact layout of this chapter. Never use unchecked dimensions or
        // offsets from a replacement file to allocate or index into a bitmap.
        if(BitConverter.ToInt32(pack,0)!=14 ||
           System.Text.Encoding.ASCII.GetString(pack,0x594,16)!="title_cover_s01\0" ||
           !Dds(pack,Cover,256,4,0x33545844,0) ||
           !Dds(pack,Background,512,0x20,0,8))return null;

        var pixels=new byte[Width*Height*4];
        // Positions in the game's 640x480 layout, TL, TR, BL. The fourth
        // vertex closes each parallelogram. Preserve the bleed beyond the page.
        Layer(pixels,Indexed(pack),512,0,0,640,0,0,480);
        Layer(pixels,Dxt3(pack),256,127.051651f,29.445007f,456.279205f,-10.978989f,183.720795f,490.979004f);

        var bitmap=new Bitmap(Width,Height,PixelFormat.Format32bppArgb);
        try{
            var data=bitmap.LockBits(new Rectangle(0,0,Width,Height),ImageLockMode.WriteOnly,bitmap.PixelFormat);
            try{Marshal.Copy(pixels,0,data.Scan0,pixels.Length);}
            finally{bitmap.UnlockBits(data);}
            return bitmap;
        }catch{bitmap.Dispose();throw;}
    }

    static bool Dds(byte[] bytes,int at,int width,int flags,int fourCc,int bits){
        return BitConverter.ToInt32(bytes,at)==0x20534444 && BitConverter.ToInt32(bytes,at+4)==124 &&
            BitConverter.ToInt32(bytes,at+12)==256 && BitConverter.ToInt32(bytes,at+16)==width &&
            BitConverter.ToInt32(bytes,at+76)==32 && BitConverter.ToInt32(bytes,at+80)==flags &&
            BitConverter.ToInt32(bytes,at+84)==fourCc && BitConverter.ToInt32(bytes,at+88)==bits;
    }

    static byte[] Indexed(byte[] pack){
        const int palette=Background+128, indices=palette+1024;
        var rgba=new byte[512*256*4];
        for(int i=0;i<512*256;i++){
            int p=palette+4*pack[indices+i];
            for(int c=0;c<4;c++)rgba[i*4+c]=pack[p+c];
        }
        return rgba;
    }

    // BC2 (DXT3), equivalent to engine/format/dds_image.cpp. Even when the
    // first RGB565 endpoint is smaller, all four colours remain available.
    static byte[] Dxt3(byte[] pack){
        var rgba=new byte[256*256*4];
        var colours=new byte[12];
        int at=Cover+128;
        for(int y=0;y<256;y+=4)for(int x=0;x<256;x+=4,at+=16){
            for(int i=0;i<2;i++){
                int word=BitConverter.ToUInt16(pack,at+8+2*i);
                int r=word>>11,g=(word>>5)&63,b=word&31;
                colours[i*3]=(byte)((r<<3)|(r>>2));
                colours[i*3+1]=(byte)((g<<2)|(g>>4));
                colours[i*3+2]=(byte)((b<<3)|(b>>2));
            }
            for(int c=0;c<3;c++){
                colours[6+c]=(byte)((2*colours[c]+colours[c+3]+1)/3);
                colours[9+c]=(byte)((colours[c]+2*colours[c+3]+1)/3);
            }
            uint table=BitConverter.ToUInt32(pack,at+12);
            for(int i=0;i<16;i++,table>>=2){
                int p=((y+i/4)*256+x+i%4)*4;
                int source=(int)(table&3)*3;
                for(int c=0;c<3;c++)rgba[p+c]=colours[source+c];
                rgba[p+3]=(byte)(((pack[at+i/2]>>(4*(i%2)))&15)*17);
            }
        }
        return rgba;
    }

    static float Weight(float fraction){
        // Canvas::set_detailed_art_sampling. At 2x these two layers both
        // reach the minimum filter footprint of half a source texel.
        float v=fraction*2-0.5f;
        return v<0?0:v>1?1:v;
    }

    static void Layer(byte[] dst,byte[] rgba,int width,float x0,float y0,float x1,float y1,float x2,float y2){
        float ax=x1-x0,ay=y1-y0,bx=x2-x0,by=y2-y0;
        float inverse=1/(ax*by-ay*bx);
        for(int y=0;y<Height;y++){
            float dy=(y+0.5f)*0.5f-y0;
            for(int x=0;x<Width;x++){
                float dx=(x+0.5f)*0.5f-x0;
                float u=(dx*by-dy*bx)*inverse,v=(dy*ax-dx*ay)*inverse;
                if(u<0||u>=1||v<0||v>=1)continue;
                float sx=Math.Max(0,u*width-0.5f),sy=Math.Max(0,v*256-0.5f);
                int tx=(int)sx,ty=(int)sy;
                float fx=Weight(sx-tx),fy=Weight(sy-ty);
                int a=(ty*width+tx)*4,b=tx+1<width?a+4:a;
                int row=ty<255?width*4:0;
                // Alpha-weighted sampling over the opaque title_bkg layer.
                float wa=(1-fx)*(1-fy)*rgba[a+3],wb=fx*(1-fy)*rgba[b+3];
                float wc=(1-fx)*fy*rgba[a+row+3],wd=fx*fy*rgba[b+row+3];
                float behind=255-(wa+wb+wc+wd);
                int p=(y*Width+x)*4;
                for(int c=0;c<3;c++){
                    float value=wa*rgba[a+c]+wb*rgba[b+c]+wc*rgba[a+row+c]+wd*rgba[b+row+c];
                    dst[p+2-c]=(byte)((value+behind*dst[p+2-c])/255+0.5f);
                }
                dst[p+3]=255;
            }
        }
    }
}
}
