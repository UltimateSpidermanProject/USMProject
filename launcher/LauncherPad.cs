using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Microsoft.Win32;

namespace USMProject {
// Only menu controls are sampled here. Gameplay and its bindings belong to the engine.
internal sealed class LauncherPad {
    internal enum Layout { Xbox, PlayStation, Nintendo, Generic }
    const int XboxCount=4, JoyCount=16;
    readonly Stopwatch clock=Stopwatch.StartNew();
    readonly Keys?[] reading=new Keys?[XboxCount+JoyCount], previous=new Keys?[XboxCount+JoyCount];
    readonly bool[] armed=new bool[XboxCount+JoyCount];
    readonly Layout[] layouts=new Layout[XboxCount+JoyCount];
    readonly JoyCaps[] caps=new JoyCaps[JoyCount];
    int active=-1,joyCount;
    long scanAt,repeatAt,mirrorUntil;
    bool lastXbox;
    internal Layout LastLayout {get;private set;}

    [StructLayout(LayoutKind.Sequential)]
    struct XboxState {
        public uint packet;
        public ushort buttons;
        public byte lt,rt;
        public short x,y,rx,ry;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct JoyState {
        public uint size,flags,x,y,z,r,u,v,buttons,number,pov,reserved1,reserved2;
    }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct JoyCaps {
        public ushort manufacturer,product;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string name;
        public uint xMin,xMax,yMin,yMax,zMin,zMax,buttons,minPeriod,maxPeriod;
        public uint rMin,rMax,uMin,uMax,vMin,vMax,flags,maxAxes,axes,maxButtons;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string registry;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string driver;
    }
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("xinput9_1_0.dll")] static extern uint XInputGetState(uint index,out XboxState state);
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("winmm.dll")] static extern uint joyGetNumDevs();
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("winmm.dll")] static extern uint joyGetPosEx(uint id,ref JoyState state);
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("winmm.dll",ExactSpelling=true)] static extern uint joyGetDevCapsW(UIntPtr id,out JoyCaps info,uint size);

    internal static Layout Identify(ushort vendor,ushort product,string device,string name){
        string id=(device??"").ToUpperInvariant(),label=(name??"").ToUpperInvariant();
        if(id.Contains("VID_057E") || vendor==0x057e || label.Contains("NINTENDO"))return Layout.Nintendo;
        if(id.Contains("VID_054C") || vendor==0x054c || label.Contains("DUALSENSE") ||
           label.Contains("DUALSHOCK") || label.Contains("PLAYSTATION") ||
           (!id.Contains("VID_") && label=="WIRELESS CONTROLLER"))return Layout.PlayStation;
        if(label.Contains("F310") || id.Contains("VID_046D&PID_C216") ||
           (vendor==0x046d && product==0xc216))return Layout.PlayStation;
        return Layout.Generic;
    }
    static Layout Detect(int index,JoyCaps joy){
        // JOYCAPS often contains a generic driver name. WinMM's OEM key can
        // identify the controller even when the driver's name is localized.
        string id=null;
        if(!String.IsNullOrEmpty(joy.registry)){
            try{
                var path=@"HKEY_CURRENT_USER\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\Joystick\"+
                    joy.registry+@"\CurrentJoystickSettings";
                id=Registry.GetValue(path,"Joystick"+(index+1)+"OEMName",null) as string;
            }catch(System.Security.SecurityException){}catch(UnauthorizedAccessException){}catch(System.IO.IOException){}
        }
        return Identify(joy.manufacturer,joy.product,id,joy.name);
    }
    internal static int Axis(uint value,uint min,uint max){
        return max<=min?0:(int)Math.Max(-32767,Math.Min(32767,65534.0*((double)value-min)/(max-min)-32767));
    }
    internal static Keys Decode(Layout type,uint buttons,uint pov,int x,int y){
        uint accept=type==Layout.Xbox?0x1000u:type==Layout.PlayStation?2u:1u,back=accept<<1;
        if((buttons&back)!=0)return Keys.Escape;
        if((buttons&accept)!=0)return Keys.Enter;
        if(type==Layout.Xbox){
            if((buttons&1)!=0)return Keys.Up;
            if((buttons&2)!=0)return Keys.Down;
            if((buttons&4)!=0)return Keys.Left;
            if((buttons&8)!=0)return Keys.Right;
        }else if(pov<36000){
            if(pov<=4500 || pov>=31500)return Keys.Up;
            if(pov>=13500 && pov<=22500)return Keys.Down;
            return pov<18000?Keys.Right:Keys.Left;
        }
        if(Math.Abs(y)>=Math.Abs(x) && Math.Abs(y)>17000)return y>0?Keys.Up:Keys.Down;
        if(Math.Abs(x)>17000)return x>0?Keys.Right:Keys.Left;
        return Keys.None;
    }
    Keys? ReadJoy(int index){
        var s=new JoyState{size=52,flags=0xc3,pov=0xffff}; // X, Y, POV and buttons
        if(joyGetPosEx((uint)index,ref s)!=0)return null;
        int slot=XboxCount+index;
        if(!reading[slot].HasValue){
            if(joyGetDevCapsW((UIntPtr)(uint)index,out caps[index],(uint)Marshal.SizeOf(typeof(JoyCaps)))!=0)return null;
            layouts[slot]=Detect(index,caps[index]);
        }
        var c=caps[index];
        return Decode(layouts[slot],s.buttons,(c.flags&16)!=0?s.pov:0xffff,
                      Axis(s.x,c.xMin,c.xMax),-Axis(s.y,c.yMin,c.yMax));
    }
    internal void Reset(){
        Array.Clear(reading,0,reading.Length);
        Array.Clear(armed,0,armed.Length);
        active=-1;scanAt=mirrorUntil=0;
    }
    internal Keys Poll(){
        long now=clock.ElapsedMilliseconds;
        bool scan=now>=scanAt;
        if(scan){
            scanAt=now+600;
            joyCount=(int)Math.Min(joyGetNumDevs(),JoyCount);
        }
        for(int i=0;i<XboxCount;i++){
            if(!scan && !reading[i].HasValue)continue;
            XboxState s;
            reading[i]=XInputGetState((uint)i,out s)==0?
                Decode(Layout.Xbox,s.buttons,0xffff,s.x,s.y):(Keys?)null;
        }
        for(int i=0;i<JoyCount;i++){
            int slot=i+XboxCount;
            if(scan || reading[slot].HasValue)reading[slot]=i<joyCount?ReadJoy(i):null;
        }
        return Step(reading,now);
    }
    // null = absent, None = neutral. Each device must first report neutral
    // after connecting or regaining focus. An idle slot never claims input.
    internal Keys Step(Keys?[] samples,long now){
        int fresh=-1;
        for(int i=0;i<samples.Length;i++){
            var key=samples[i];
            if(!key.HasValue || key==Keys.None){
                armed[i]=key.HasValue;
                if(active==i)active=-1;
            }else{
                // Either API may report the same press a tick before the other.
                bool mirror=now<mirrorUntil && lastXbox!=(i<XboxCount);
                if(armed[i] && key!=previous[i] && fresh<0 && !mirror)fresh=i;
                if(key==Keys.Enter || key==Keys.Escape)armed[i]=false;
            }
            previous[i]=key;
        }
        if(fresh>=0){
            lastXbox=fresh<XboxCount;mirrorUntil=now+120;
            active=fresh;repeatAt=now+400;LastLayout=layouts[fresh];
            return samples[active].Value;
        }
        if(active>=0 && armed[active] && now>=repeatAt && (samples[active]==Keys.Up || samples[active]==Keys.Down)){
            repeatAt=now+130;
            return samples[active].Value;
        }
        return Keys.None;
    }
}
}
