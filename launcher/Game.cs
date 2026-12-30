// NATIVE. The launcher's only input from a PC installation is read-only data.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

[assembly: AssemblyTitle("USMProject")]
[assembly: AssemblyProduct("USMProject")]

namespace USMProject {
internal sealed class Inspection {
    internal string Root;
    internal int Count;
    internal int Hashed;
    internal readonly List<string> Errors=new List<string>();
    internal bool Valid { get { return Root!=null && Count>0 && Errors.Count==0; } }
}
internal static class Game {
    internal static readonly string Home=AppDomain.CurrentDomain.BaseDirectory;
    internal static readonly string Bin=Path.Combine(Home,"build","windows");
    internal static readonly string Viewer=Path.Combine(Bin,"asset_viewer_win32.exe");
    internal static readonly string Config=Path.Combine(Home,"game_folder.txt");
    internal static readonly string Cache=Path.Combine(Home,".launcher");
    internal static readonly string Diagnostics=Path.Combine(Home,"Diagnostics");
    internal static readonly string PerformanceReport=Path.Combine(Diagnostics,"USMProject-Performance.jsonl");
    internal static readonly string PerformanceOptIn=Path.Combine(Cache,"capture-performance");
    static readonly string GpuFile=Path.Combine(Cache,"gpu-preference.txt");
    internal static string GpuChoice(){
        try {
            if(File.Exists(GpuFile) && new FileInfo(GpuFile).Length<=128){
                var choice=File.ReadAllText(GpuFile).Trim().ToLowerInvariant();
                if(GpuAdapter.IsDeviceId(choice))return choice;
                // Continue to honor preferences saved by 1.10.1 on direct launches.
                switch(choice){
                    case "nvidia":case "amd":case "intel":case "integrated":case "system":return choice;
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return "auto";
    }
    internal static void SaveGpuChoice(string id){
        if(id!="auto" && !GpuAdapter.IsDeviceId(id))throw new ArgumentException("Invalid GPU selection.");
        Save(GpuFile,id);
    }
    internal static Process Running;
    // Windows can terminate a process before its exception filter runs (e.g. heap corruption).
    // Keep only the child handle after the window closes. Never upload reports.
    static string WindowsBuild(){
        try {
            return Convert.ToString(Microsoft.Win32.Registry.GetValue(
                @"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion","CurrentBuildNumber","unknown"));
        } catch(Exception) {return "unknown";}
    }
    internal static void RecordExit(){
        using(var child=Running){
            if(child==null)return;
            child.WaitForExit();
            int code=child.ExitCode;
            if(code==0)return;
            try{
                Directory.CreateDirectory(Diagnostics);
                string reason=code==unchecked((int)0xC0000005)?"Invalid memory access":
                    code==unchecked((int)0xC0000374)?"Heap corruption":
                    code==unchecked((int)0xC000001D)?"Illegal instruction":
                    code==unchecked((int)0xC0000135)?"A required library is missing":"Unexpected exit";
                string path=Path.Combine(Diagnostics,"USMProject-"+child.Id+".txt");
                string details=String.Format("Launcher {0} | Windows build {1} | exit 0x{2:X8} | {3}",
                    UpdatePackage.Version,WindowsBuild(),code,reason);
                File.AppendAllText(path,details+Environment.NewLine);
                File.Copy(path,Path.Combine(Diagnostics,"LastFailure.txt"),true);
            }catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
    internal static readonly string Report=Path.Combine(Cache,"validacion.txt");
    internal static readonly string Mods=ProjectPaths.Mods(Home);
#if ORIGINAL
    internal static readonly bool HasRemaster=false;
#else
    internal static readonly bool HasRemaster=true;
#endif
    // The player and its x64 libraries are installed together. Never look for
    // a missing decoder on PATH or in the player's retail installation.
    internal static string MissingRuntime {
        get { return Path.GetFileName(File.Exists(Viewer)?UpdatePackage.MissingLibrary(Home):Viewer); }
    }
    internal static bool Built { get { return MissingRuntime==null; } }
    internal static bool Packaged { get { return File.Exists(Path.Combine(Home,"USMProject.edition")); } }
    internal static Bitmap EmbeddedArt(string name) {
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name)){
            if(stream!=null)using(var image=new Bitmap(stream))return new Bitmap(image);
        }
        return null;
    }
    internal static Bitmap Background(string root) {
        // An explicit build-time cover takes precedence over the installed comic.
        return EmbeddedArt("loading.png") ?? ComicCover.Read(root);
    }
    internal static readonly string[] Files=Load();
    static string[] Load(){
        var assembly=Assembly.GetExecutingAssembly();
        var manifest=assembly.GetManifestResourceStream("pc.tsv") ??
                     assembly.GetManifestResourceStream("pc-files.tsv");
        if(manifest==null)throw new InvalidDataException("Launcher is missing the embedded PC file list (pc.tsv).");
        using(var reader=new StreamReader(manifest,Encoding.UTF8))
            return reader.ReadToEnd().Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
    }
    static bool LooksLike(string path) {
        return Directory.Exists(Path.Combine(path,"Data","packs","pc")) || File.Exists(Path.Combine(path,"Data","packs","amalga_PC.PAK"));
    }
    internal static string Resolve(string input) {
        if(String.IsNullOrWhiteSpace(input))return null;
        string path=Path.GetFullPath(input.Trim().Trim('"'));
        if(File.Exists(path))path=Path.GetDirectoryName(path);
        if(!Directory.Exists(path))return null;
        var dir=new DirectoryInfo(path);
        for(int i=0;i<6 && dir!=null;i++,dir=dir.Parent)if(LooksLike(dir.FullName))return dir.FullName;
        return Directory.EnumerateDirectories(path).FirstOrDefault(LooksLike);
    }
    internal static string Find() {
        // Automatic startup is only for a folder the player has already selected.
        try{return File.Exists(Config)?File.ReadAllText(Config).Trim():null;}
        catch(IOException){return null;}catch(UnauthorizedAccessException){return null;}
    }
    internal static void Save(string file,string contents){
        SaveBytes(file,new UTF8Encoding(false).GetBytes(contents));
    }
    internal static void SaveBytes(string file,byte[] contents){
        Directory.CreateDirectory(Path.GetDirectoryName(file));
        string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.WriteAllBytes(temp,contents);
            if(File.Exists(file))File.Replace(temp,file,null);else File.Move(temp,file);
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
    static string Hash(string path) {
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read,131072,FileOptions.SequentialScan))
        using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(f)).Replace("-","").ToLowerInvariant();
    }
    // Each path has one or more (byte count, SHA-256) pairs. A null digest
    // checks size only, before the file is opened for content verification.
    static bool MatchesFile(string[] row,long length,string digest){
        for(int i=1;i+1<row.Length;i+=2)
            if(long.Parse(row[i])==length && (digest==null || row[i+1]==digest))return true;
        return false;
    }
    internal static Inspection Check(string input,bool full,Action<int,string> progress,CancellationToken token) {
        var result=new Inspection();
        try {
            string dir=Resolve(input);
            result.Root=dir;
            if(dir==null) {
                result.Errors.Add(Words.Get(TextId.Choose));
                return result;
            }
            string state=Path.Combine(Cache,"archivos.tsv");
            var known=new HashSet<string>();
            if(!full && File.Exists(state)){
                string[] lines=File.ReadAllLines(state);
                if(lines.Length>0 && lines[0]==dir)known=new HashSet<string>(lines.Skip(1));
            }
            var next=new StringBuilder().AppendLine(dir);
            int done=0, hashed=0;
            var errors=new string[Files.Length];
            var stamps=new string[Files.Length];
            Parallel.For(0,Files.Length,new ParallelOptions {MaxDegreeOfParallelism=3,CancellationToken=token},i=>{
                string[] f=Files[i].Split('\t');string file=f[0].Replace('/',Path.DirectorySeparatorChar);
                try{
                    var info=new FileInfo(Path.Combine(dir,file));
                    if(!info.Exists)errors[i]=Words.Get(TextId.Missing)+" "+file;
                    else if(!MatchesFile(f,info.Length,null))errors[i]=Words.Get(TextId.Size)+" "+file;
                    else {
                        string k=file+"\t"+f[1]+"\t"+f[2]+"\t"+info.LastWriteTimeUtc.Ticks+"\t"+info.CreationTimeUtc.Ticks;
                        // Always hash files with known variants, even if timestamps were preserved.
                        bool cacheable=f.Length==3 && !file.EndsWith(".dll",StringComparison.OrdinalIgnoreCase);
                        if(full || !cacheable || !known.Contains(k)) {
                            Interlocked.Increment(ref hashed);
                            if(!MatchesFile(f,info.Length,Hash(info.FullName)))errors[i]=Words.Get(TextId.Changed)+" "+file;
                        }
                        if(cacheable)stamps[i]=k;
                    }
                }catch(Exception ex){errors[i]=file+" — "+ex.Message;}
                int n=Interlocked.Increment(ref done);
                if(progress!=null && (n%9==0 || n==Files.Length))progress(n,Path.GetFileName(file));
            });
            result.Hashed=hashed;result.Count=done;
            result.Errors.AddRange(errors.Where(x=>x!=null));
            token.ThrowIfCancellationRequested();
            if(result.Valid) {
                foreach(string s in stamps)if(s!=null)next.AppendLine(s);
                Save(state,next.ToString());
            }
        }catch(OperationCanceledException){throw;}
         catch(Exception e){result.Errors.Add(e.GetBaseException().Message);}
        if(!result.Valid) {
            try{Save(Report,(result.Root??input)+Environment.NewLine+String.Join(Environment.NewLine,result.Errors));}catch(IOException){}catch(UnauthorizedAccessException){}
        }
        return result;
    }
    static string Q(string path){return "\""+path+"\"";}
    internal static ProcessStartInfo StartInfo(Inspection result,bool remaster) {
        if(!result.Valid)throw new InvalidOperationException(Words.Get(TextId.SelectPC));
        if(remaster && !HasRemaster)throw new InvalidOperationException(Words.Get(TextId.OnlyOriginal));
        string missing=MissingRuntime;
        if(missing!=null)throw new FileNotFoundException(Packaged?
            Words.Get(TextId.Missing)+" "+missing+". "+Words.Get(TextId.PortableHint):Words.Get(TextId.Build));
        string args="--game "+Q(Path.Combine(result.Root,"Data","packs","pc"))+" --renderer vulkan "+
                    (remaster?"--remaster-ui --balanced-picture":"--retail-ui --picture 0");
        Directory.CreateDirectory(Mods);
        args+=" --language "+Words.Code+" --dev-menu --mods-dir "+Q(Mods);
        if(File.Exists(PerformanceOptIn))args+=" --record-performance";
        var start=new ProcessStartInfo(Viewer,args){WorkingDirectory=Bin,UseShellExecute=false,CreateNoWindow=true};
        foreach(string k in start.EnvironmentVariables.Keys.Cast<string>().ToArray())
            if(k.StartsWith("OPENUSM_",StringComparison.OrdinalIgnoreCase))start.EnvironmentVariables.Remove(k);
        start.EnvironmentVariables["USMPROJECT_GPU"]=GpuChoice();
        return start;
    }
    internal static void Launch(Inspection result,bool remaster,bool safeGraphics) {
        var info=StartInfo(result,remaster);
        if(safeGraphics)info.EnvironmentVariables["USMPROJECT_SAFE_GRAPHICS"]="1";
        Running=Process.Start(info);
        if(Running==null)throw new InvalidOperationException(Words.Get(TextId.LaunchError));
    }
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    [STAThread] public static int Main(string[] args) {
        SetProcessDPIAware();
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        try {
            if(args.Length>0 && args[0]=="--apply-update")return UpdateInstaller.Run(args);
            Words.Load();
            if(args.Length>0 && args[0]=="--update-probe"){
                if((args.Length!=3 && args.Length!=4) || args[1]!=UpdatePackage.Version ||
                    args[2]!=UpdatePackage.Edition || Files.Length==0 || !UpdatePackage.IsPortable(Home))return 8;
                if(args.Length==4 && args[3]!=UpdatePackage.CatalogHash(UpdatePackage.Files))return 8;
                using(var window=new MenuWindow(null))if(window.IsDisposed || !window.HasArtwork)return 9;
#if MOVIE_MIGRATION
                // The v1 installer still owns the lock and can roll back on failure.
                if(args.Length==3)MovieMigration.Install();
#endif
                return Built?0:8;
            }
            if(args.Length>0 && (args[0]=="--validate" || args[0]=="--test" || args[0]=="--snapshot")) {
                if(args.Length>=4){
                    int language=Array.IndexOf(Words.Codes,args[3]);
                    if(language<0)return 3;
                    Words.Current=language;
                }
                var check=Check(args.Length>1?args[1]:Find(),args[0]=="--validate",null,CancellationToken.None);
                if(args[0]=="--test" && check.Valid){
                    foreach(bool rem in HasRemaster?new[]{false,true}:new[]{false}){
                        var info=StartInfo(check,rem);
                        if(!info.Arguments.Contains("--language "+Words.Code+" "))return 6;
                        if(!info.Arguments.Contains(rem?"--remaster-ui --balanced-picture":"--retail-ui --picture 0"))return 5;
                    }
                    using(var art=Background(check.Root))if(art==null)return 7;
                }
                if(args[0]=="--snapshot")using(var win=new MenuWindow(null)){win.Snapshot(args[2],check,args.Length>4 && args[4]=="languages");}
                if(args.Length>2 && args[0]!="--snapshot")Save(Path.GetFullPath(args[2]),"Files "+check.Count+" / "+Files.Length+"\r\nSHA-256 "+check.Hashed+"\r\n"+String.Join("\r\n",check.Errors));
                return check.Valid?0:2;
            }
            // Steam and Playnite track this process until RecordExit returns.
            // Keep the older --play-* switches available for existing shortcuts.
            string mode=args.Length==0?"":args[0].ToLowerInvariant();
            bool direct=mode=="--original" || mode=="--remaster";
            bool? play=null;
            if(direct || mode=="--play-original" || mode=="--play-remaster"){
                if(args.Skip(1).Any(a=>String.Equals(a,"--remaster",StringComparison.OrdinalIgnoreCase) ||
                    String.Equals(a,"--original",StringComparison.OrdinalIgnoreCase)))return 3;
                play=mode=="--remaster" || mode=="--play-remaster";
                if(play.Value && !HasRemaster){
                    Save(Path.Combine(Cache,"diagnostic.txt"),Words.Get(TextId.OnlyOriginal));
                    return 5;
                }
                var input=Find();
                if(direct && Built && !String.IsNullOrWhiteSpace(input)){
                    bool safe=(Control.ModifierKeys & Keys.Shift)!=0;
                    var copy=Check(input,false,null,CancellationToken.None);
                    if(copy.Valid){
#if MOVIE_MIGRATION
                        MovieMigration.Finish();
#endif
                        Launch(copy,play.Value,safe);
                        RecordExit();
                        return 0;
                    }
                }
                // A new install, missing runtime or invalid copy needs the
                // regular folder picker and the launcher's repair controls.
            }
            bool restarted=args.Length>0 && (args[0]=="--updated" || args[0]=="--rollback");
            Application.Run(new MenuWindow(args.Length==0 || play.HasValue || restarted?Find():args[0],play));
            RecordExit();
            return 0;
        } catch(Exception ex){
            if(args.Length>0 && args[0].StartsWith("--")){
                try{Save(Path.Combine(Cache,"diagnostic.txt"),ex.ToString());}catch(IOException){}
                return 4;
            }
            MessageBox.Show(ex.GetBaseException().Message,"USMProject",MessageBoxButtons.OK,MessageBoxIcon.Error);return 1;
        }
    }
}
}
