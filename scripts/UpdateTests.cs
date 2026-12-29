// Compiled only by test_updates.ps1 against the launcher's actual package reader.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

namespace USMProject {
internal static class Game {
    internal static readonly string Home=AppDomain.CurrentDomain.BaseDirectory;
    internal static void Save(string path,string text){File.WriteAllText(path,text);}
#if ORIGINAL
    internal static readonly bool HasRemaster=false;
#else
    internal static readonly bool HasRemaster=true;
#endif
}

public sealed class UpdateTests {
    const string Marker="USMProject.edition", Next="1.10.0";
    readonly RSACryptoServiceProvider key;
    readonly string root,edition,other;
    int passed;

    UpdateTests(RSACryptoServiceProvider signer,string scratch,string expected){
        key=signer;
        edition=expected;
        other=expected=="standard"?"original":"standard";
        root=Path.Combine(scratch,edition);
    }
    public static void Run(RSACryptoServiceProvider signer,string scratch,string expected){
        var suite=new UpdateTests(signer,scratch,expected);
        suite.Test();
        Console.WriteLine("PASS  {0}  {1} package checks",expected,suite.passed);
    }
    public static void CheckSignedRelease(string scratch){
        string path=Path.Combine(scratch,UpdatePackage.Asset);
        var package=new UpdatePackage(File.ReadAllBytes(path+".update"));
        if(package.Target!=Next)throw new InvalidDataException("Unexpected signed test release.");
        using(var zip=File.OpenRead(path+".zip"))
            package.Extract(zip,Path.Combine(scratch,UpdatePackage.Edition,"signed"));
    }
    void Check(bool ok,string name){
        if(!ok)throw new InvalidOperationException(edition+" failed: "+name);
        passed++;
    }
    void Reject(string name,Action action){
        try{action();}
        catch(InvalidDataException){passed++;return;}
        throw new InvalidOperationException(edition+" accepted: "+name);
    }
    static string Payload(string path,string marker){
        return path==Marker?marker:"Test content for "+path;
    }
    byte[] Archive(IEnumerable<string> paths,string marker=null,string empty=null,int attributes=0){
        using(var bytes=new MemoryStream()){
            using(var zip=new ZipArchive(bytes,ZipArchiveMode.Create,true)){
                foreach(string path in paths){
                    var data=Encoding.UTF8.GetBytes(Payload(path,marker??edition));
                    var entry=zip.CreateEntry(path);
                    if(attributes!=0)entry.ExternalAttributes=attributes;
                    using(var output=entry.Open()){
                        if(path!=empty)output.Write(data,0,data.Length);
                    }
                }
            }
            return bytes.ToArray();
        }
    }
    UpdatePackage Package(byte[] data,string target=Next,string forEdition=null,bool badSignature=false,
                          string hash=null,int? length=null,string format="USMProject-2"){
        if(hash==null)using(var sha=SHA256.Create()){
            hash=BitConverter.ToString(sha.ComputeHash(data)).Replace("-","").ToLowerInvariant();
        }
        string size=(length??data.Length).ToString(CultureInfo.InvariantCulture);
        string header=String.Join("\n",format,forEdition??edition,target,size,hash,"");
        byte[] signature=key.SignData(Encoding.ASCII.GetBytes(header),"SHA256");
        if(badSignature)signature[0]^=1;
        return new UpdatePackage(Encoding.ASCII.GetBytes(header+Convert.ToBase64String(signature)));
    }
    void Extract(UpdatePackage package,byte[] data,string folder){
        using(var zip=new MemoryStream(data,false))package.Extract(zip,Path.Combine(root,folder));
    }
    void RejectArchive(string name,byte[] data){
        // Each malformed ZIP has its own valid signature, length and checksum.
        var package=Package(data);
        Reject(name,()=>Extract(package,data,name));
    }
    void Transaction(string[] paths,bool legacy){
        string home=Path.Combine(root,legacy?"legacy":"current");
        string cache=Path.Combine(home,".launcher","updates");
        Directory.CreateDirectory(cache);
        string launcher=legacy?UpdatePackage.LegacyLauncher:UpdatePackage.Launcher;
        Func<string,string> local=path=>Path.Combine(home,legacy?
            path.Replace("USMProject.exe","OpenUSM.exe").Replace("USMProjectMods.exe","OpenUSMMods.exe")
                .Replace("USMProject.txt","OpenUSM.txt"):path);
        var personal=new[]{"game_folder.txt","openusm/mods/custom/a.dll","USMProject/mods/custom/a.dll","modtool/Perfiles/me.txt",
                           ".launcher/appearance.txt","build/windows/local.dll","Mods.cmd"};
        foreach(var name in paths.Concat(personal)){
            Directory.CreateDirectory(Path.GetDirectoryName(local(name)));
            File.WriteAllText(local(name),name==Marker?edition:"old "+name);
        }
        const string retired="build/windows/avcodec-62.dll",absent="build/windows/swscale-9.dll";
        const string added="build/windows/avcodec-63.dll",extra="modtool/bin/licenses/extra.txt";
        File.Delete(local(absent));
        var future=paths.Except(new[]{retired,absent}).Concat(new[]{added,extra}).Reverse().ToArray();
        var zip=Archive(future);
        var release=Package(zip);
        File.WriteAllBytes(Path.Combine(cache,"release.zip"),zip);
        Func<bool> personalOk=()=>personal.All(name=>File.ReadAllText(local(name))=="old "+name);
        Func<bool> oldOk=()=>paths.Where(name=>name!=absent).All(name=>
            File.ReadAllText(local(name))==(name==Marker?edition:"old "+name)) && !File.Exists(local(absent));
        File.WriteAllText(local(added),"private");
        bool refused=false;
        try{UpdateInstaller.Install(home,release,launcher,h=>{throw new Exception("probe on collision");});}
        catch(IOException){refused=true;}
        Check(refused && oldOk() && personalOk() && File.ReadAllText(local(added))=="private","foreign file collision");
        File.Delete(local(added));
        refused=false;
        using(File.Open(local(retired),FileMode.Open,FileAccess.Read,FileShare.None)){
            try{UpdateInstaller.Install(home,release,launcher,h=>{throw new Exception("probe on locked file");});}
            catch(IOException){refused=true;}
        }
        Check(refused && oldOk() && personalOk() && !File.Exists(local(added)),"locked retirement leaves install intact");
        const string viewer="build/windows/asset_viewer_win32.exe";
        // Simulate a file handle owned by an unrelated process. There is no
        // running game for the process-name check to find in this fixture.
        using(File.Open(local(viewer),FileMode.Open,FileAccess.Read,FileShare.Read)){
            bool busy=false;
            try{UpdateInstaller.CheckBinaries(home,launcher);}
            catch(UpdateInstaller.BusyException e){busy=e.FileName=="asset_viewer_win32.exe";}
            Check(busy,"launcher identifies the locked game before closing");
            busy=false;
            try{UpdateInstaller.Install(home,release,launcher,h=>{throw new Exception("probe while game locked");});}
            catch(UpdateInstaller.BusyException e){busy=e.FileName=="asset_viewer_win32.exe";}
            Check(busy,"installer reports a late sharing violation as busy");
        }
        Check(oldOk() && personalOk() && File.ReadAllBytes(Path.Combine(cache,"release.zip")).SequenceEqual(zip),
              "busy game leaves the install and verified download intact");
        UpdateInstaller.CheckBinaries(home,launcher);
        string target=UpdatePackage.CatalogHash(future);
        Check(target==UpdatePackage.CatalogHash(future.Reverse()) &&
              target!=UpdatePackage.CatalogHash(paths),"stable, exact catalog hash");
        Action<string> inspect=hash=>{
            Check(hash==target && !File.Exists(local(retired)) && !File.Exists(local(absent)) &&
                  future.Where(p=>p!="Mods.cmd").All(p=>File.ReadAllText(local(p))==Payload(p,edition)),
                  "add, replace and retire before probe");
            Check(personalOk(),"preserve player files");
            if(legacy)Check(!File.Exists(Path.Combine(home,UpdatePackage.Launcher)) &&
                            !File.Exists(Path.Combine(home,"modtool/bin/USMProjectMods.exe")),"preserve old shortcuts");
        };
        bool probed=false;
        Reject("failed catalog probe",()=>UpdateInstaller.Install(home,release,launcher,h=>{
            inspect(h);probed=true;
            if(h!=UpdatePackage.CatalogHash(paths))throw new InvalidDataException("catalog mismatch");
        }));
        Check(probed && oldOk() && personalOk() && !File.Exists(local(added)) && !File.Exists(local(extra)),
              "restored retired and replaced files, rolled back additions");
        UpdateInstaller.Install(home,release,launcher,inspect);
        Check(!File.Exists(local(retired)) && File.Exists(local(added)) && personalOk() &&
              Directory.GetDirectories(cache).Length==0,"committed after probe");
    }
    void Test(){
        string[] paths=UpdatePackage.Files;
        Check(UpdatePackage.Asset==(edition=="standard"?"USMProject-Windows-Portable":"USMProject-Original-Portable"),
              "edition-specific portable asset");
        Check(paths.Last()=="USMProject.exe" && paths.Contains("modtool/bin/USMProjectMods.exe") &&
              paths.Contains("modtool/bin/licenses/USMProject.txt") && paths.Contains("build/windows/licenses/USMProject.txt") &&
              paths.Distinct(StringComparer.OrdinalIgnoreCase).Count()==paths.Length &&
              !paths.Any(path=>path.Contains("OpenUSM")),"portable names unique and launcher last");
        const string bridge="build/windows/movie_bridge32.exe";
        var movies=new[]{"avformat-62.dll","avcodec-62.dll","avutil-60.dll","swscale-9.dll","swresample-6.dll"}
            .Select(name=>"build/windows/"+name).ToArray();
        Check(movies.All(paths.Contains) && paths.Contains("build/windows/licenses/FFmpeg-LGPL.txt") &&
              paths.Contains("build/windows/licenses/FFmpeg-GPL.txt") && !paths.Contains(bridge) &&
              !paths.Any(p=>p.EndsWith("binkw32.dll",StringComparison.OrdinalIgnoreCase)),"native movie payload");
        Check(UpdatePackage.Edition==edition && UpdatePackage.Version=="1.9.7","test configuration");
        Check(paths.Contains(Marker) &&
              paths.All(p=>!Path.IsPathRooted(p) && !p.Contains("\\") && !p.Split('/').Contains("..")),
              "relative package paths");
        var data=Archive(paths);
        File.WriteAllBytes(Path.Combine(Path.GetDirectoryName(root),UpdatePackage.Asset+".zip"),data);
        var valid=Package(data);
        Check(valid.Newer && valid.Target==Next,"newer version across minor digit boundary");
        var same=Package(data,"1.9.7");
        var older=Package(data,"1.9.6");
        Check(!same.Newer && same.MatchesInstalled,"same version");
        Check(!older.Newer && !older.MatchesInstalled,"local build ahead of release");
        Check(!valid.MatchesInstalled,"pending update is not installed");
        valid.RequireSelection(Next,valid.Hash);
        Reject("unselected version",()=>valid.RequireSelection("1.10.1",valid.Hash));
        Reject("replaced download",()=>Package(Archive(paths,other)).RequireSelection(Next,valid.Hash));
        Reject("reinstall current",()=>same.RequireSelection(same.Target,same.Hash));
        Reject("downgrade",()=>older.RequireSelection(older.Target,older.Hash));
        Extract(valid,data,"ok");
        string stage=Path.Combine(root,"ok");
        Check(UpdatePackage.IsPortable(stage) && Directory.GetFiles(stage,"*",SearchOption.AllDirectories).Length==paths.Length
              && paths.All(path=>File.ReadAllText(Path.Combine(stage,path))==Payload(path,edition)),"extracted contents");
        Check(UpdatePackage.MissingLibrary(stage)==null,"complete runtime");
        foreach(string library in movies){
            string path=Path.Combine(stage,library);
            File.Move(path,path+".missing");
            Check(UpdatePackage.MissingLibrary(stage)==library,"missing runtime library "+library);
            File.Move(path+".missing",path);
        }

        Reject("v1 manifest",()=>Package(data,format:"USMProject-1"));
        Reject("signature",()=>Package(data,badSignature:true));
        Reject("edition",()=>Package(data,forEdition:other));
        Reject("version",()=>Package(data,"1.10"));
        Reject("zero length",()=>Package(data,length:0));
        Reject("oversize download",()=>Package(data,length:Int32.MaxValue));
        Reject("oversize manifest",()=>new UpdatePackage(new byte[UpdatePackage.MaxManifest+1]));
        var wrongHash=Package(data,hash:new string('0',64));
        var wrongLength=Package(data,length:data.Length+1);
        Reject("checksum",()=>Extract(wrongHash,data,"checksum"));
        Reject("size",()=>Extract(wrongLength,data,"size"));
        Check(!Directory.Exists(Path.Combine(root,"checksum")) && !Directory.Exists(Path.Combine(root,"size")),
              "verification before extraction");

        RejectArchive("extra",Archive(paths.Concat(new[]{"unexpected.txt"})));
        RejectArchive("retired-helper",Archive(paths.Concat(new[]{bridge})));
        RejectArchive("missing",Archive(paths.Where(p=>p!="USMProject.exe")));
        RejectArchive("missing-engine",Archive(paths.Where(p=>p!="build/windows/asset_viewer_win32.exe")));
        RejectArchive("alias",Archive(paths.Concat(new[]{"build/windows/AVCODEC-62.dll"})));
        RejectArchive("symlink",Archive(paths,attributes:unchecked((int)0xa1ff0000)));
        RejectArchive("reparse",Archive(paths,attributes:0x400));
        RejectArchive("too-many",Archive(paths.Concat(Enumerable.Range(1,257).Select(i=>"build/windows/test"+i+".dll"))));
        int iPath=0;
        foreach(string path in new[]{"build/windows/NUL.dll","build/windows/com1.v2.dll","build/windows/a:d.dll",
                "build/windows/../outside.dll","build/windows/a\\b.dll","build/windows/a.dll.",
                "build/windows/A~1.dll","build/windows/OpenUSM.Game.exe","build/windows/binkw32.dll",
                "build/windows/"+new string('a',121)+".dll","build/windows/a.cmd","modtool/Perfiles/mine.exe",
                ".launcher/updates/release.zip","USMProject/mods/mod.dll","game_folder.txt","C:/test.dll"})
            RejectArchive("invalid-path-"+iPath++,Archive(paths.Concat(new[]{path})));
        RejectArchive("duplicate",Archive(paths.Concat(new[]{Marker})));
        RejectArchive("empty",Archive(paths,empty:"USMProject.exe"));
        RejectArchive("wrong-marker",Archive(paths,marker:other));
        RejectArchive("traversal",Archive(new[]{"../outside.txt"}.Concat(paths)));
        Check(!File.Exists(Path.Combine(root,"outside.txt")),"stage containment");
        Transaction(paths,false);
        Transaction(paths,true);
    }
}
}
