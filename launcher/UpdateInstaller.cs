using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;

namespace OpenUSM {
// Run a copy of the current launcher after its parent exits. Paths are derived
// from the helper's location, never passed in by the network or command line.
internal static class UpdateInstaller {
    const string Helper="USMProject.Update.exe";
    internal sealed class BusyException:IOException {}
    static string Cache(string root){return Path.Combine(root,".launcher","updates");}
    internal static void SafeDirectory(string path){
        var directory=new DirectoryInfo(path);
        for(var p=directory;p!=null;p=p.Parent)
            if(p.Exists && (p.Attributes&FileAttributes.ReparsePoint)!=0)
                throw new IOException("Linked update folders are not supported.");
        directory.Create();
    }
    static void CheckFile(string path){
        if(File.Exists(path) && (File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)
            throw new IOException("Linked update files are not supported.");
    }
    internal static FileStream Lock(string root){
        string dir=Cache(root);
        SafeDirectory(dir);
        foreach(var name in new[]{"operation.lock","release.zip","release.update","failed.txt",Helper})
            CheckFile(Path.Combine(dir,name));
        try{return File.Open(Path.Combine(dir,"operation.lock"),FileMode.OpenOrCreate,FileAccess.Write,FileShare.None);}
        catch(IOException){throw new BusyException();}
    }
    internal static UpdatePackage ReadManifest(string file){
        if(new FileInfo(file).Length>UpdatePackage.MaxManifest)throw new InvalidDataException();
        return new UpdatePackage(File.ReadAllBytes(file));
    }
    static void CheckInstallation(string root){
        var marker=Path.Combine(root,"USMProject.edition");
        if((File.Exists(marker) && !UpdatePackage.IsPortable(root)) ||
           File.Exists(Path.Combine(root,"build","windows","OpenUSM.Game.exe")) ||
           !File.Exists(Path.Combine(root,"OpenUSM.exe")))
            throw new InvalidDataException("Incompatible installation.");
        int current;
        using(var process=Process.GetCurrentProcess())current=process.Id;
        foreach(var name in UpdatePackage.Files.Where(f=>f.EndsWith(".exe"))){
            var path=Path.GetFullPath(Path.Combine(root,name));
            foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(name))){
                using(p)try{
                    if(p.Id!=current &&
                        string.Equals(p.MainModule.FileName,path,StringComparison.OrdinalIgnoreCase))throw new BusyException();
                }catch(InvalidOperationException){}catch(System.ComponentModel.Win32Exception){throw new BusyException();}
            }
        }
    }
    static Process Start(string file,string arguments){
        return Process.Start(new ProcessStartInfo(file,arguments){
            WorkingDirectory=Path.GetDirectoryName(file),UseShellExecute=false,CreateNoWindow=true
        });
    }
    internal static void Launch(bool restart){
        string root=Game.Home,dir=Cache(root);
        using(Lock(root)){
            CheckInstallation(root);
            var package=ReadManifest(Path.Combine(dir,"release.update"));
            if(!package.Newer)throw new InvalidDataException();
            string exe=Assembly.GetExecutingAssembly().Location;
            if(!string.Equals(exe,Path.Combine(root,"OpenUSM.exe"),StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Unexpected launcher path.");
            var helper=Path.Combine(dir,Helper);
            File.Delete(helper);
            File.Copy(exe,helper);
            using(var parent=Process.GetCurrentProcess())
            using(var child=Start(helper,"--apply-update "+parent.Id+(restart?" 1":" 0")))
                if(child==null)throw new IOException("Cannot start the updater.");
        }
    }
    internal static void AcknowledgeStartup(){
        var args=Environment.GetCommandLineArgs();
        Guid id;
        if(args.Length!=3 || args[1]!="--updated" || !Guid.TryParseExact(args[2],"N",out id))return;
        Game.Save(Path.Combine(Cache(Game.Home),id.ToString("N")+".ready"),UpdatePackage.Version);
    }
    static void TestLaunch(string root,UpdatePackage release,bool restart){
        string exe=Path.Combine(root,"OpenUSM.exe");
        using(var probe=Start(exe,"--update-probe "+release.Target+" "+UpdatePackage.Edition)){
            if(!probe.WaitForExit(30000)){
                probe.Kill();probe.WaitForExit();
                throw new IOException("Update self-test timed out.");
            }
            if(probe.ExitCode!=0)throw new IOException("Update self-test failed.");
        }
        if(!restart)return;
        string id=Guid.NewGuid().ToString("N"),ack=Path.Combine(Cache(root),id+".ready");
        using(var child=Start(exe,"--updated "+id)){
            for(int i=0;i<300;++i){
                if(File.Exists(ack)){
                    try{File.Delete(ack);}catch(IOException){}
                    return;
                }
                if(child.WaitForExit(100))break;
            }
            if(!child.HasExited){child.Kill();child.WaitForExit();}
            throw new IOException("The new launcher did not start.");
        }
    }
    static void Install(string root,UpdatePackage release,bool restart){
        string cache=Cache(root),workspace=Path.Combine(cache,Guid.NewGuid().ToString("N"));
        string stage=Path.Combine(workspace,"new"),backup=Path.Combine(workspace,"previous");
        var changed=new List<string>();
        bool retain=false;
        try{
            SafeDirectory(stage);
            SafeDirectory(backup);
            using(var zip=File.OpenRead(Path.Combine(cache,"release.zip")))release.Extract(zip,stage);
            CheckInstallation(root);
            // Probe every destination before changing any file. Keep the old launcher until last.
            foreach(var file in UpdatePackage.Files){
                var path=Path.Combine(root,file);
                if(file=="Mods.cmd" && File.Exists(path))continue;
                SafeDirectory(Path.GetDirectoryName(path));
                CheckFile(path);
                if(File.Exists(path)){
                    if((File.GetAttributes(path)&FileAttributes.ReadOnly)!=0)throw new UnauthorizedAccessException(file);
                    using(File.Open(path,FileMode.Open,FileAccess.ReadWrite,FileShare.None)){}
                }
            }
            foreach(var file in UpdatePackage.Files){
                string from=Path.Combine(stage,file),to=Path.Combine(root,file),old=Path.Combine(backup,file);
                if(file=="Mods.cmd" && File.Exists(to))continue; // Preserve a locally edited shortcut.
                if(File.Exists(to)){
                    Directory.CreateDirectory(Path.GetDirectoryName(old));
                    File.Replace(from,to,old);
                }else File.Move(from,to);
                changed.Add(file);
            }
            TestLaunch(root,release,restart);
        }catch{
            changed.Reverse();
            foreach(var file in changed){
                string old=Path.Combine(backup,file),to=Path.Combine(root,file);
                try{
                    if(File.Exists(old))File.Replace(old,to,null);
                    else File.Delete(to);
                }catch(Exception){retain=true;}
            }
            if(retain)throw new IOException("Rollback needs attention. Backups retained in "+backup);
            throw;
        }finally{
            // Only remove the new, private transaction directory. Keep any unrestored backups.
            if(!retain)try{Directory.Delete(workspace,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
    internal static int Run(string[] args){
        var dir=new DirectoryInfo(Game.Home);
        int pid;
        if(dir.Name!="updates" || dir.Parent==null || dir.Parent.Name!=".launcher" || dir.Parent.Parent==null ||
           Path.GetFileName(Assembly.GetExecutingAssembly().Location)!=Helper ||
           args.Length!=3 || !int.TryParse(args[1],out pid) || pid<=0 || (args[2]!="1" && args[2]!="0"))return 2;
        string root=dir.Parent.Parent.FullName;
        bool restart=args[2]=="1";
        string hash="";
        try{
            try{using(var parent=Process.GetProcessById(pid))if(!parent.WaitForExit(30000))return 3;}
            catch(ArgumentException){} // Already closed.
            using(Lock(root)){
                if(!File.ReadAllBytes(Assembly.GetExecutingAssembly().Location).SequenceEqual(
                    File.ReadAllBytes(Path.Combine(root,"OpenUSM.exe"))))return 5;
                var manifest=Path.Combine(dir.FullName,"release.update");
                var release=ReadManifest(manifest);
                hash=release.Hash;
                if(!release.Newer)return 4;
                Install(root,release,restart);
                try{
                    File.Delete(manifest);
                    File.Delete(Path.Combine(dir.FullName,"release.zip"));
                    File.Delete(Path.Combine(dir.FullName,"failed.txt"));
                    Game.Save(Path.Combine(dir.FullName,"installed.txt"),release.Target);
                }catch(IOException){}catch(UnauthorizedAccessException){}
            }
            return 0;
        }catch(Exception ex){
            try{
                SafeDirectory(dir.FullName);
                if(!(ex is BusyException))Game.Save(Path.Combine(dir.FullName,"failed.txt"),hash+"\n"+ex.Message);
            }catch(Exception){}
            if(restart)try{using(Start(Path.Combine(root,"OpenUSM.exe"),"--rollback")){} }catch(Exception){}
            return 1;
        }
    }
}
}
