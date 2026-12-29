// Compiled only by test_migration.ps1, together with the unmodified v1.0.5
// installer, package reader and file list, using a throwaway test public key.
using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;

// This namespace must match the archived installer sources.
namespace OpenUSM {
internal static class Game {
    internal static readonly string Home=AppDomain.CurrentDomain.BaseDirectory;
#if ORIGINAL
    internal static readonly bool HasRemaster=false;
#else
    internal static readonly bool HasRemaster=true;
#endif
    internal static void Save(string path,string text){ File.WriteAllText(path,text); }
}

// v1 starts two processes. Run its real --update-probe against the exact
// installed launcher. Replace only the interactive --updated window with a
// direct call to that launcher's cleanup and the corresponding ready signal.
internal sealed class Process : System.Diagnostics.Process {
    internal static bool Probed,Finished;
    internal new static Process Start(ProcessStartInfo info){
        if(info.FileName!=MigrationTests.Launcher)throw new InvalidOperationException("Unexpected child.");
        var child=new Process();
        if(info.Arguments.StartsWith("--update-probe ",StringComparison.Ordinal)){
            info.WindowStyle=ProcessWindowStyle.Hidden;
            child.StartInfo=info;
            if(!((System.Diagnostics.Process)child).Start())throw new IOException("Probe could not start.");
            Probed=true;
            return child;
        }
        var args=info.Arguments.Split(' ');
        Guid id;
        if(!Probed || args.Length!=2 || args[0]!="--updated" || !Guid.TryParseExact(args[1],"N",out id))
            throw new InvalidOperationException("Unexpected installer arguments.");
        var launcher=Assembly.Load(File.ReadAllBytes(info.FileName));
        const BindingFlags flags=BindingFlags.NonPublic|BindingFlags.Static;
        var home=launcher.GetType("USMProject.Game",true).GetField("Home",flags).GetValue(null);
        if(!Game.Home.Equals(home))throw new InvalidOperationException("Wrong migration root.");
        var finish=launcher.GetType("USMProject.MovieMigration",true).GetMethod("Finish",flags);
        finish.Invoke(null,null);
        finish.Invoke(null,null); // a second startup must be harmless
        Finished=true;
        Game.Save(Path.Combine(Game.Home,".launcher","updates",id.ToString("N")+".ready"),MigrationTests.Version);
        return child;
    }
}

internal static class MigrationTests {
    const string Helper="build/windows/movie_bridge32.exe";
    const string Viewer="build/windows/asset_viewer_win32.exe";
    static readonly string[] Movies={"avformat-62.dll","avcodec-62.dll","avutil-60.dll","swscale-9.dll",
        "swresample-6.dll","licenses/FFmpeg-LGPL.txt","licenses/FFmpeg-GPL.txt"};
    internal static string Launcher,Version;
    static string PathOf(string file){return Path.Combine(Game.Home,file);}
    static void Seed(string file,string text){
        var path=PathOf(file);
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        File.WriteAllText(path,text);
    }
    static void Check(bool ok,string name){
        if(!ok)throw new InvalidDataException("Migration failed: "+name);
    }
    static byte[] Bytes(ZipArchive archive,string file){
        var entry=archive.GetEntry(file);
        Check(entry!=null && entry.Length>0 && entry.Length<=256*1024*1024,file);
        using(var stream=entry.Open())
        using(var content=new MemoryStream()){
            stream.CopyTo(content);
            return content.ToArray();
        }
    }
    static void Run(string[] args){
        Check(args.Length==5 && (args[0]=="USMProject.exe" || args[0]=="OpenUSM.exe"),"test arguments");
        var folder=new DirectoryInfo(Game.Home);
        Check(folder.Parent.Name.StartsWith("USMProject-migration-",StringComparison.Ordinal) &&
              folder.Name==Path.GetFileNameWithoutExtension(args[0])+" "+args[1],"isolated test directory");
        Launcher=PathOf(args[0]);
        Version=args[3];
        bool conflict=args[1]=="conflict",rollback=args[1]=="rollback" || conflict;
        var personal=new[]{"Mods.cmd","game_folder.txt",".launcher/appearance.txt",
            "modtool/Perfiles/player.txt","openusm/mods/player.txt","USMProject/mods/player.txt","build/windows/other.dat"};
        foreach(var file in personal)Seed(file,"keep "+file);
        Seed(".launcher/automatic-updates.txt","off");
        Seed("USMProject.edition",UpdatePackage.Edition);
        Seed(args[0],"previous launcher");
        Seed(Viewer,"previous viewer");
        if(args[1]=="present")Seed(Helper,"inert old fixture");
        const string other="build/windows/swscale-9.dll";
        if(conflict)Seed(other,"unrelated local file");
        Environment.SetEnvironmentVariable("LOCALAPPDATA",PathOf("test-profile"));
        string cache=PathOf(".launcher/updates");
        var release=UpdateInstaller.ReadManifest(Path.Combine(cache,"release.update"));
        Check(UpdatePackage.Version=="1.0.5" && UpdatePackage.Files.Length==21,"original updater");
        release.RequireSelection(Version,args[4]);
        using(var stream=File.OpenRead(Path.Combine(cache,"release.zip"))){
            release.Verify(stream);
            using(var zip=new ZipArchive(stream,ZipArchiveMode.Read)){
                var marker=Bytes(zip,Helper);
                Check(marker.Length<1024 && marker.All(b=>b==10 || b==13 || (b>=32 && b<=126)),
                      "the v1-only entry must be inert text");
            }
        }
        var install=typeof(UpdateInstaller).GetMethod("Install",BindingFlags.NonPublic|BindingFlags.Static);
        bool rejected=false;
        try {
            using(UpdateInstaller.Lock(Game.Home))install.Invoke(null,new object[]{Game.Home,release,args[0]});
        } catch(TargetInvocationException err){
            if(!rollback || !(err.InnerException is IOException) ||
               err.InnerException.Message!="Update self-test failed.")throw;
            rejected=true;
        }
        Check(Process.Probed && Process.Finished!=rollback && rejected==rollback,"probe and restart");
        foreach(var file in personal)Check(File.ReadAllText(PathOf(file))=="keep "+file,file);
        Check(File.ReadAllText(PathOf(".launcher/automatic-updates.txt"))=="off","updates preference");
        Check(!File.Exists(PathOf(Helper)),"retired marker");
        Check(!Directory.GetDirectories(cache).Any(),"transaction directories");
        if(rollback){
            Check(File.ReadAllText(Launcher)=="previous launcher" &&
                  File.ReadAllText(PathOf(Viewer))=="previous viewer","previous installation");
            foreach(var movie in Movies){
                string file="build/windows/"+movie;
                if(conflict && file==other)Check(File.ReadAllText(PathOf(file))=="unrelated local file",movie);
                else Check(!File.Exists(PathOf(file)),movie);
            }
            return;
        }
        using(var zip=new ZipArchive(File.OpenRead(args[2]),ZipArchiveMode.Read)){
            Check(zip.GetEntry(Helper)==null,"helper in portable ZIP");
            foreach(var movie in Movies){
                var file="build/windows/"+movie;
                Check(File.ReadAllBytes(PathOf(file)).SequenceEqual(Bytes(zip,file)),file);
            }
            Check(File.ReadAllBytes(PathOf(Viewer)).SequenceEqual(Bytes(zip,Viewer)),Viewer);
        }
    }
    public static int Main(string[] args){
        try {
            Run(args);
            Console.WriteLine("PASS  v1.0.5 -> {0}  {1}  {2}  {3}",Version,UpdatePackage.Edition,args[0],args[1]);
            return 0;
        }catch(Exception err){Console.Error.WriteLine(err);return 1;}
    }
}
}
