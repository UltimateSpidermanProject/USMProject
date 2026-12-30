using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace USMProject {
// Query the same Vulkan loader and driver layers that will render the game.
// Windows display outputs can refer to a different adapter on hybrid laptops.
internal sealed class GpuAdapter {
    internal readonly string Id;
    readonly string type;
    readonly uint vendor;
    string label;

    GpuAdapter(string id,string kind,uint vendorId,string name){
        Id=id;
        type=kind;
        vendor=vendorId;
        label=name;
    }
    public override string ToString(){return label;}

    internal static bool IsDeviceId(string value){
        return value!=null && Regex.IsMatch(value,
            @"\A(?:vk-[0-9a-f]{32}|pci-[0-9a-f]{8}-[0-9a-f]{8}-(?:0|[1-9][0-9]?|1[01][0-9]|12[0-7]))\z");
    }

    internal static List<GpuAdapter> Enumerate(){
        if(!File.Exists(Game.Viewer))return new List<GpuAdapter>();
        var start=new ProcessStartInfo(Game.Viewer,"--list-gpus"){
            WorkingDirectory=Game.Bin,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,StandardOutputEncoding=Encoding.UTF8
        };
        using(var probe=Process.Start(start)){
            var output=probe.StandardOutput.ReadToEndAsync();
            if(!probe.WaitForExit(10000)){
                try{probe.Kill();}catch(InvalidOperationException){}
                return new List<GpuAdapter>();
            }
            if(probe.ExitCode!=0 || !output.Wait(1000))return new List<GpuAdapter>();
            return Parse(output.Result);
        }
    }

    internal static List<GpuAdapter> Parse(string output){
        var devices=new List<GpuAdapter>();
        var seen=new HashSet<string>(StringComparer.Ordinal);
        foreach(string line in output.Split('\n')){
            var fields=line.TrimEnd('\r').Split('\t');
            if(fields.Length!=5 || fields[0]!="USMPROJECT_GPU")continue;
            string id=fields[1].ToLowerInvariant(), name=fields[4].Trim();
            uint vendorId;
            if(!IsDeviceId(id) || fields[2]=="cpu" || name.Length==0 || name.Length>255 ||
               name.Any(Char.IsControl) || !UInt32.TryParse(fields[3],NumberStyles.AllowHexSpecifier,
                   CultureInfo.InvariantCulture,out vendorId) || !seen.Add(id))continue;
            devices.Add(new GpuAdapter(id,fields[2],vendorId,name));
        }
        // Keep the same number on each identical model if enumeration order changes.
        foreach(var group in devices.GroupBy(d=>d.label,StringComparer.OrdinalIgnoreCase)){
            if(group.Count()<2)continue;
            int number=1;
            foreach(var device in group.OrderBy(d=>d.Id,StringComparer.Ordinal))
                device.label+=" ("+(number++)+")";
        }
        return devices;
    }

    // Only the model picker uses this migration. Opening Diagnostics never
    // replaces a saved ID when a removable GPU is temporarily disconnected.
    internal static int SelectedIndex(List<GpuAdapter> devices,string saved){
        if(saved=="auto" || devices.Count==0)return 0;
        if(IsDeviceId(saved))return devices.FindIndex(d=>d.Id==saved)+1;
        if(saved=="system")return 1;
        if(saved=="integrated")return devices.FindIndex(d=>d.type=="integrated")+1;
        uint vendorId=saved=="nvidia"?0x10deu:saved=="amd"?0x1002u:0x8086u;
        var preferred=devices.Where(d=>d.vendor==vendorId)
            .OrderBy(d=>d.type=="discrete"?0:d.type=="integrated"?1:2).FirstOrDefault();
        return preferred==null?0:devices.IndexOf(preferred)+1;
    }
}
}
