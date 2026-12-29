using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;

namespace USMProject {
// Run a copy of the current launcher after its parent exits. Paths are derived
// from the helper's location, never passed in by the network or command line.
internal static class UpdateInstaller {
    const string Helper="USMProject.Update.exe";
    const string Launcher=UpdatePackage.Launcher,Legacy=UpdatePackage.LegacyLauncher;
    internal sealed class BusyException:IOException {
        internal readonly string FileName;
        internal BusyException(string path=null){FileName=Path.GetFileName(path);}
    }
    static bool SharingViolation(IOException error){
        return error.HResult==unchecked((int)0x80070020) || error.HResult==unchecked((int)0x80070021);
    }
    // A different process can hold a file even when no game process is visible.
    // The UI never waits. Only the installer gets a short, shared retry budget.
    static void CheckAvailable(string path,ref int retries){
        while(true){
            try{
                using(File.Open(path,FileMode.Open,FileAccess.ReadWrite,FileShare.None)){}
                return;
            }catch(IOException ex){
                if(!SharingViolation(ex))throw;
                if(retries==0)throw new BusyException(path);
                --retries;
                Thread.Sleep(150);
            }
        }
    }
    internal static void CheckBinaries(string root,string launcher){
        int retries=0;
        foreach(string file in UpdatePackage.Files){
            if(file==Launcher || !(file.EndsWith(".exe",StringComparison.OrdinalIgnoreCase) ||
                                   file.EndsWith(".dll",StringComparison.OrdinalIgnoreCase)))continue;
            string path=Path.Combine(root,Installed(root,file,launcher));
            if(!CheckFile(path))continue;
            SafeDirectory(Path.GetDirectoryName(path));
            CheckAvailable(path,ref retries);
        }
    }
    static string Cache(string root){return Path.Combine(root,".launcher","updates");}
    internal static void SafeDirectory(string path){
        var directory=new DirectoryInfo(path);
        for(var p=directory;p!=null;p=p.Parent)
            if(p.Exists && (p.Attributes&FileAttributes.ReparsePoint)!=0)
                throw new IOException("Linked update folders are not supported.");
        directory.Create();
    }
    static bool CheckFile(string path){
        FileAttributes attributes;
        try{attributes=File.GetAttributes(path);}
        catch(FileNotFoundException){return false;}
        catch(DirectoryNotFoundException){return false;}
        if((attributes&(FileAttributes.ReparsePoint|FileAttributes.Directory))!=0)
            throw new IOException("Linked update files and directories are not supported.");
        return true;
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
    static string Installed(string root,string file,string launcher){
        return file==Launcher?launcher:UpdatePackage.InstalledName(root,file);
    }
    static void CheckInstallation(string root,string launcher,IEnumerable<string> names){
        var marker=Path.Combine(root,"USMProject.edition");
        if((File.Exists(marker) && !UpdatePackage.IsPortable(root)) ||
           File.Exists(Path.Combine(root,"build","windows","OpenUSM.Game.exe")) ||
           (launcher!=Launcher && launcher!=Legacy) || !File.Exists(Path.Combine(root,launcher)))
            throw new InvalidDataException("Incompatible installation.");
        int current;
        using(var process=Process.GetCurrentProcess())current=process.Id;
        foreach(var name in names.Where(f=>f.EndsWith(".exe",StringComparison.OrdinalIgnoreCase))){
            var path=Path.GetFullPath(Path.Combine(root,name));
            foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(name))){
                using(p)try{
                    if(p.Id!=current &&
                        string.Equals(p.MainModule.FileName,path,StringComparison.OrdinalIgnoreCase))throw new BusyException(path);
                }catch(InvalidOperationException){}catch(System.ComponentModel.Win32Exception){throw new BusyException();}
            }
        }
    }
    static Process Start(string file,string arguments){
        return Process.Start(new ProcessStartInfo(file,arguments){
            WorkingDirectory=Path.GetDirectoryName(file),UseShellExecute=false,CreateNoWindow=true
        });
    }
    internal static void Launch(UpdatePackage selected){
        string root=Game.Home,dir=Cache(root);
        using(Lock(root)){
            string exe=Assembly.GetExecutingAssembly().Location;
            string launcher=string.Equals(exe,Path.Combine(root,Legacy),StringComparison.OrdinalIgnoreCase)?Legacy:Launcher;
            if(!string.Equals(exe,Path.Combine(root,launcher),StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Unexpected launcher path.");
            CheckInstallation(root,launcher,UpdatePackage.Files.Select(f=>Installed(root,f,launcher)));
            CheckBinaries(root,launcher);
            var package=ReadManifest(Path.Combine(dir,"release.update"));
            // Check the actual bytes again before creating or starting the helper.
            package.RequireSelection(selected.Target,selected.Hash);
            using(var zip=File.OpenRead(Path.Combine(dir,"release.zip")))package.Verify(zip);
            var helper=Path.Combine(dir,Helper);
            File.Delete(helper);
            File.Copy(exe,helper);
            // Keep the verified helper open read-only until Windows loads it.
            using(var locked=File.OpenRead(helper)){
                if(!File.ReadAllBytes(exe).SequenceEqual(File.ReadAllBytes(helper)))
                    throw new InvalidDataException("Updater copy mismatch.");
                using(var parent=Process.GetCurrentProcess())
                using(var child=Start(helper,"--apply-update "+parent.Id+" "+selected.Target+" "+selected.Hash+
                    (launcher==Legacy?" legacy":"")))
                    if(child==null)throw new IOException("Cannot start the updater.");
            }
        }
    }
    internal static void AcknowledgeStartup(){
        var args=Environment.GetCommandLineArgs();
        Guid id;
        if(args.Length!=3 || args[1]!="--updated" || !Guid.TryParseExact(args[2],"N",out id))return;
        Game.Save(Path.Combine(Cache(Game.Home),id.ToString("N")+".ready"),UpdatePackage.Version);
    }
    static void TestLaunch(string root,string launcher,UpdatePackage release,string catalogHash){
        string exe=Path.Combine(root,launcher);
        using(var probe=Start(exe,"--update-probe "+release.Target+" "+UpdatePackage.Edition+" "+catalogHash)){
            if(!probe.WaitForExit(30000)){
                probe.Kill();probe.WaitForExit();
                throw new IOException("Update self-test timed out.");
            }
            if(probe.ExitCode!=0)throw new IOException("Update self-test failed.");
        }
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
    sealed class Change {
        internal string Source,Destination,Backup;
        internal bool Existed;
        internal void Apply(){
            if(Existed){
                Directory.CreateDirectory(Path.GetDirectoryName(Backup));
                if(Source==null)File.Move(Destination,Backup);
                else File.Replace(Source,Destination,Backup);
            }else File.Move(Source,Destination);
        }
        internal void Undo(){
            if(!Existed)File.Delete(Destination);
            else if(Source==null || !CheckFile(Destination))File.Move(Backup,Destination);
            else File.Replace(Backup,Destination,null);
        }
    }
    // The caller owns the installation lock. The probe validates the signed
    // ZIP catalog against the new launcher's embedded list before committing.
    internal static void Install(string root,UpdatePackage release,string launcher,Action<string> probe){
        string cache=Cache(root),workspace=Path.Combine(cache,Guid.NewGuid().ToString("N"));
        string stage=Path.Combine(workspace,"new"),backup=Path.Combine(workspace,"previous");
        var changed=new List<Change>();
        bool retain=false;
        try{
            SafeDirectory(stage);
            SafeDirectory(backup);
            string[] incoming;
            using(var zip=File.OpenRead(Path.Combine(cache,"release.zip")))incoming=release.Extract(zip,stage);
            var owned=new HashSet<string>(UpdatePackage.Files,StringComparer.Ordinal);
            var target=new HashSet<string>(incoming,StringComparer.Ordinal);
            var retired=owned.Where(p=>p!="Mods.cmd" && !target.Contains(p));
            var plan=new List<Change>();
            var destinations=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            // Preflight all destinations before modifying anything. A newly
            // managed path must not replace a player's existing file. Retire
            // only paths from this launcher, never by scanning directories.
            int retries=10;
            foreach(var file in retired.Concat(incoming)){
                var local=Installed(root,file,launcher);
                if(!destinations.Add(local))throw new InvalidDataException("Conflicting update paths.");
                var path=Path.Combine(root,local);
                SafeDirectory(Path.GetDirectoryName(path));
                bool exists=CheckFile(path),remove=!target.Contains(file);
                if((file=="Mods.cmd" && exists) || (remove && !exists))continue;
                if(exists){
                    if(!owned.Contains(file))throw new IOException("An unmanaged file already exists: "+local);
                    if((File.GetAttributes(path)&FileAttributes.ReadOnly)!=0)throw new UnauthorizedAccessException(file);
                    CheckAvailable(path,ref retries);
                }
                plan.Add(new Change{Source=remove?null:Path.Combine(stage,file),Destination=path,
                    Backup=Path.Combine(backup,local),Existed=exists});
            }
            CheckInstallation(root,launcher,destinations);
            foreach(var change in plan){
                try{change.Apply();}
                catch(IOException ex){
                    if(!SharingViolation(ex))throw;
                    throw new BusyException(change.Destination);
                }
                changed.Add(change);
            }
            probe(UpdatePackage.CatalogHash(incoming));
        }catch{
            changed.Reverse();
            foreach(var change in changed)
                try{change.Undo();}catch(Exception){retain=true;}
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
           (args.Length!=4 && !(args.Length==5 && args[4]=="legacy")) ||
           !int.TryParse(args[1],out pid) || pid<=0)return 2;
        string root=dir.Parent.Parent.FullName;
        string launcher=args.Length==5?Legacy:Launcher;
        string hash="";
        try{
            try{using(var parent=Process.GetProcessById(pid))if(!parent.WaitForExit(30000))return 3;}
            catch(ArgumentException){} // Already closed.
            using(Lock(root)){
                if(!File.ReadAllBytes(Assembly.GetExecutingAssembly().Location).SequenceEqual(
                    File.ReadAllBytes(Path.Combine(root,launcher))))return 5;
                var manifest=Path.Combine(dir.FullName,"release.update");
                var release=ReadManifest(manifest);
                hash=release.Hash;
                // The download may have changed while this process waited for its parent.
                release.RequireSelection(args[2],args[3]);
                Install(root,release,launcher,catalog=>TestLaunch(root,launcher,release,catalog));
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
            // A sharing violation is retryable. Keep the verified download
            // and reopen with an actionable status instead of a failure marker.
            var busy=ex as BusyException;
            string restart="--rollback";
            if(busy!=null)restart+=busy.FileName=="asset_viewer_win32.exe"?" viewer-busy":" busy";
            try{using(Start(Path.Combine(root,launcher),restart)){} }catch(Exception){}
            return 1;
        }
    }
}
}
