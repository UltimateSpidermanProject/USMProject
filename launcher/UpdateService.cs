using System;
using System.IO;
using System.Net;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace USMProject {
internal enum UpdatePhase { Idle, Checking, Downloading, Ready, Current, Ahead, Offline, Failed, Busy, Disabled }

internal sealed class UpdateService:IDisposable {
    const string Releases="https://github.com/UltimateSpidermanProject/USMProject/releases/";
    static readonly string Setting=Path.Combine(Game.Cache,"automatic-updates.txt");
    static readonly string Cache=Path.Combine(Game.Cache,"updates");
    internal string Version {get{return UpdatePackage.Version;}}
    internal string AvailableVersion {get;private set;}
    internal DateTime? CheckedAt {get;private set;}
    internal bool Automatic {get;private set;}
    internal UpdatePhase Phase {get;private set;}
    internal string BusyFile {get;private set;}
    internal RepairResult BuildStatus {get;private set;}
    internal int Percent {get;private set;}
    internal event Action Changed;
    bool disposed;
    CancellationTokenSource pending;
    UpdatePackage ready;

    internal UpdateService(){
        try{
            // A source checkout may contain locally built binaries. Require opt-in there.
            Automatic=File.Exists(Setting)?File.ReadAllText(Setting).Trim()=="on":UpdatePackage.IsPortable(Game.Home);
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
    void Show(UpdatePhase phase){
        Phase=phase;
        if(!disposed && Changed!=null)Changed();
    }
    internal static RepairResult RepairBuild(){
        var args=Environment.GetCommandLineArgs();
        if((args.Length>1 && args[1]=="--rollback") || !BuildRepair.IsSource(Game.Home))
            return RepairResult.Unchanged;
        try{
            using(WaitForInstaller(CancellationToken.None))return BuildRepair.Run(Game.Home);
        }catch(IOException){return RepairResult.Retry;}
         catch(UnauthorizedAccessException){return RepairResult.Retry;}
    }
    internal async void Start(){
        // Shown has already acknowledged a successful restart. Wait for the
        // previous installer to release its lock without blocking the window.
        // Source repairs are available on offline starts too.
        var args=Environment.GetCommandLineArgs();
        if(args.Length==3 && args[1]=="--rollback" && (args[2]=="busy" || args[2]=="viewer-busy")){
            if(args[2]=="viewer-busy")BusyFile="asset_viewer_win32.exe";
            Show(UpdatePhase.Busy);
            return;
        }
        if(BuildRepair.IsSource(Game.Home)){
            BuildStatus=await Task.Run(()=>RepairBuild());
            if(disposed)return;
            if(pending!=null || Phase!=UpdatePhase.Idle){
                if(Changed!=null)Changed();
                return;
            }
        }
        if(Automatic)CheckNow(true);else Show(UpdatePhase.Disabled);
    }
    internal void SetAutomatic(bool enabled){
        if(disposed || Automatic==enabled)return;
        try{
            UpdateInstaller.SafeDirectory(Game.Cache);
            Game.Save(Setting,enabled?"on":"off");
            Automatic=enabled;
            if(Phase==UpdatePhase.Ready || (!enabled && (Phase==UpdatePhase.Current || Phase==UpdatePhase.Ahead))){
                Show(Phase);return;
            }
            if(!enabled){
                if(pending!=null)pending.Cancel();
                pending=null;
                AvailableVersion=null;
                Show(UpdatePhase.Disabled);
            }else if(pending==null)CheckNow();
            else Show(Phase);
        }catch(Exception){Show(UpdatePhase.Failed);}
    }
    internal async void CheckNow(bool automatic=false){
        if(disposed || pending!=null || Phase==UpdatePhase.Ready)return;
        var source=pending=new CancellationTokenSource();
        Percent=0;AvailableVersion=null;CheckedAt=null;BusyFile=null;
        Show(UpdatePhase.Checking);
        IProgress<Tuple<string,int>> progress=new Progress<Tuple<string,int>>(p=>{
            if(disposed || pending!=source)return;
            AvailableVersion=p.Item1;Percent=p.Item2;
            Show(UpdatePhase.Downloading);
        });
        UpdatePhase phase;
        try {
            var release=await Task.Run(()=>Check((v,n)=>progress.Report(Tuple.Create(v,n)),source.Token,automatic));
            if(pending!=source || disposed)return;
            AvailableVersion=release.Target;
            Percent=100;
            // A downloaded package may come from the local cache. Only a live
            // comparison with the signed release can confirm the installed version.
            if(release.Newer){ready=release;phase=UpdatePhase.Ready;}
            else{
                CheckedAt=DateTime.Now;
                phase=release.MatchesInstalled?UpdatePhase.Current:UpdatePhase.Ahead;
            }
        }catch(WebException e){
            if(e.Response!=null)e.Response.Dispose();
            phase=UpdatePhase.Offline;
        }
         catch(UpdateInstaller.BusyException){phase=UpdatePhase.Busy;}
         catch(OperationCanceledException){phase=UpdatePhase.Disabled;}
         catch(Exception){phase=UpdatePhase.Failed;}
        finally{source.Dispose();}
        if(disposed || pending!=source)return;
        pending=null;
        Show(phase);
    }
    static FileStream WaitForInstaller(CancellationToken token){
        // The previous launcher holds the update lock until our Shown event.
        var args=Environment.GetCommandLineArgs();
        int retries=args.Length==3 && args[1]=="--updated"?50:0;
        while(true){
            token.ThrowIfCancellationRequested();
            try{return UpdateInstaller.Lock(Game.Home);}
            catch(UpdateInstaller.BusyException){
                if(retries--==0)throw;
                token.WaitHandle.WaitOne(100);
            }
        }
    }
    static UpdatePackage Check(Action<string,int> progress,CancellationToken token,bool automatic){
        using(WaitForInstaller(token)){
            string metadata=Path.Combine(Cache,"release.update"),zip=Path.Combine(Cache,"release.zip");
            string failed=Path.Combine(Cache,"failed.txt");
            string partial=Path.Combine(Cache,"download.tmp");
            // A completed download from a previous play session also works offline.
            if(!File.Exists(failed) && File.Exists(metadata) && File.Exists(zip)){
                try{
                    var cached=UpdateInstaller.ReadManifest(metadata);
                    if(cached.Newer){
                        using(var stream=File.OpenRead(zip))cached.Verify(stream);
                        return cached;
                    }
                }catch(InvalidDataException){}catch(FormatException){}catch(System.Security.Cryptography.CryptographicException){}
                File.Delete(metadata);File.Delete(zip);
            }
            token.ThrowIfCancellationRequested();
            byte[] raw;
            using(var buffer=new MemoryStream()){
                Download("latest/download/"+UpdatePackage.Asset+".update",buffer,UpdatePackage.MaxManifest,null,token);
                raw=buffer.ToArray();
            }
            var release=new UpdatePackage(raw);
            if(!release.Newer){
                File.Delete(metadata);File.Delete(zip);File.Delete(failed);
                return release;
            }
            // Do not enter a rollback loop. Automatic checks still discover a fixed release.
            if(automatic && File.Exists(failed) && File.ReadAllText(failed).StartsWith(release.Hash+"\n",StringComparison.Ordinal))
                throw new InvalidDataException("The previous installation failed.");
            progress(release.Target,0);
            try{
                File.Delete(partial);
                using(var output=new FileStream(partial,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None)){
                    Download("download/v"+release.Target+"/"+UpdatePackage.Asset+".zip",output,
                        release.Length,n=>progress(release.Target,n),token);
                    token.ThrowIfCancellationRequested();
                    release.Verify(output);
                }
                File.Delete(zip);
                File.Move(partial,zip);
                Game.Save(metadata,Encoding.ASCII.GetString(raw));
                File.Delete(failed);
                return release;
            }finally{File.Delete(partial);}
        }
    }
    static void Download(string relative,Stream output,int limit,Action<int> progress,CancellationToken token){
        ServicePointManager.SecurityProtocol|=SecurityProtocolType.Tls12;
        var uri=new Uri(Releases+relative);
        for(int redirects=0;redirects<6;redirects++){
            token.ThrowIfCancellationRequested();
            if(uri.Scheme!=Uri.UriSchemeHttps || !uri.IsDefaultPort || uri.UserInfo!="" ||
               (uri.Host!="github.com" && uri.Host!="release-assets.githubusercontent.com" &&
                uri.Host!="objects.githubusercontent.com" && uri.Host!="github-releases.githubusercontent.com"))
                throw new InvalidDataException("Invalid release host.");
            var request=(HttpWebRequest)WebRequest.Create(uri);
            request.AllowAutoRedirect=false;
            request.Timeout=15000;request.ReadWriteTimeout=30000;
            request.UserAgent="USMProject/"+UpdatePackage.Version;
            using(token.Register(request.Abort))
            using(var response=(HttpWebResponse)request.GetResponse()){
                int status=(int)response.StatusCode;
                if(status==301 || status==302 || status==303 || status==307 || status==308){
                    uri=new Uri(uri,response.Headers["Location"]);
                    continue;
                }
                if(status!=200 || response.ContentLength>limit)throw new InvalidDataException("Unexpected release response.");
                using(var input=response.GetResponseStream())UpdatePackage.Copy(input,output,limit,progress);
                return;
            }
        }
        throw new InvalidDataException("Too many redirects.");
    }
    // Only the player's "Restart and update" action can start installation.
    internal bool Apply(){
        if(disposed || Phase!=UpdatePhase.Ready || ready==null)return false;
        try{UpdateInstaller.Launch(ready);return true;}
        catch(UpdateInstaller.BusyException ex){BusyFile=ex.FileName;Show(UpdatePhase.Busy);}
        catch(Exception){Show(UpdatePhase.Failed);}
        return false;
    }
    internal static void AcknowledgeStartup(){UpdateInstaller.AcknowledgeStartup();}
    public void Dispose(){
        disposed=true;
        if(pending!=null)pending.Cancel();
        pending=null;
    }
}
}
