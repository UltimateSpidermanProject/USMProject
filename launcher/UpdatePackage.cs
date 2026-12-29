using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace USMProject {
// A release is one signed version of the launcher, engine, manager and notices.
// The ZIP digest authenticates the target catalog. Only the current launcher's
// embedded catalog can establish ownership of an existing file.
internal sealed class UpdatePackage {
    internal const int MaxManifest=2048;
    const int MaxDownload=256*1024*1024, MaxExpanded=512*1024*1024;
    internal static readonly string Edition=Game.HasRemaster?"standard":"original";
    internal static readonly string Asset=Game.HasRemaster?"USMProject-Windows-Portable":"USMProject-Original-Portable";
    internal static readonly string Version=Resource("version.txt").Trim();
    internal static readonly string[] Files=Resource("update-files.txt").Split(
        new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
    internal const string Launcher="USMProject.exe",LegacyLauncher="OpenUSM.exe";
    internal static string CatalogHash(IEnumerable<string> paths){
        var text=string.Join("\n",paths.OrderBy(p=>p,StringComparer.Ordinal));
        using(var sha=SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(Encoding.UTF8.GetBytes(text))).Replace("-","").ToLowerInvariant();
    }
    // The old launcher's shortcuts still use these exact names. Never derive
    // aliases for new files from a name supplied by the ZIP.
    internal static string InstalledName(string root,string canonical){
        switch(canonical){
            case Launcher: case "modtool/bin/USMProjectMods.exe":
            case "build/windows/licenses/USMProject.txt": case "modtool/bin/licenses/USMProject.txt":
                string legacy=canonical.Replace("USMProject","OpenUSM");
                if(!File.Exists(Path.Combine(root,canonical)) && File.Exists(Path.Combine(root,legacy)))
                    return legacy;
                break;
        }
        return canonical;
    }
    static readonly string[] RuntimeLibraries=Files.Where(p=>p.StartsWith("build/windows/",StringComparison.Ordinal)
        && p.EndsWith(".dll",StringComparison.Ordinal)).ToArray();
    internal static string MissingLibrary(string root){
        return RuntimeLibraries.FirstOrDefault(p=>!File.Exists(Path.Combine(root,p)));
    }
    internal readonly string Target,Hash;
    internal readonly int Length;
    internal bool Newer { get {return new Version(Target)>new Version(Version);} }
    internal bool MatchesInstalled { get {return Target==Version;} }

    static string Resource(string name){
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
        using(var reader=new StreamReader(stream,Encoding.UTF8))return reader.ReadToEnd();
    }
    internal static bool IsPortable(string root){
        string marker=Path.Combine(root,"USMProject.edition");
        return File.Exists(marker) && File.ReadAllText(marker).Trim()==Edition;
    }
    internal UpdatePackage(byte[] manifest){
        if(manifest.Length>MaxManifest || manifest.Any(b=>b>127))throw new InvalidDataException("Invalid update manifest.");
        string[] parts=Encoding.ASCII.GetString(manifest).Split('\n');
        if(parts.Length!=6 || parts[0]!="USMProject-2" || parts[1]!=Edition)
            throw new InvalidDataException("Wrong update format or edition.");
        var signed=Encoding.ASCII.GetBytes(string.Join("\n",parts,0,5)+"\n");
        using(var rsa=new RSACryptoServiceProvider(new CspParameters(24){Flags=CspProviderFlags.CreateEphemeralKey})){
            rsa.PersistKeyInCsp=false;
            rsa.FromXmlString(Resource("updates.xml"));
            if(!rsa.VerifyData(signed,"SHA256",Convert.FromBase64String(parts[5])))
                throw new InvalidDataException("Invalid update signature.");
        }
        System.Version version;
        Target=parts[2];
        Hash=parts[4];
        if(!System.Version.TryParse(Target,out version) || version.Build<0 || version.ToString(3)!=Target ||
           !int.TryParse(parts[3],NumberStyles.None,CultureInfo.InvariantCulture,out Length) ||
           Length<=0 || Length>MaxDownload || Hash.Length!=64 || !Hash.All(Uri.IsHexDigit))
            throw new InvalidDataException("Invalid release metadata.");
    }
    internal void Verify(Stream zip){
        zip.Position=0;
        if(zip.Length!=Length)throw new InvalidDataException("Incomplete update.");
        using(var sha=SHA256.Create()){
            if(BitConverter.ToString(sha.ComputeHash(zip)).Replace("-","").ToLowerInvariant()!=Hash)
                throw new InvalidDataException("Update checksum mismatch.");
        }
        zip.Position=0;
    }
    internal void RequireSelection(string selectedVersion,string selectedHash){
        if(!Newer || Target!=selectedVersion || Hash!=selectedHash)
            throw new InvalidDataException("The pending update changed. Check for updates again.");
    }
    // A flat ASCII filename within one of four known directories. No drive
    // paths, traversal, streams, 8.3 aliases, device names or trailing dots.
    static readonly Regex Filename=new Regex(@"\A[A-Za-z0-9_][A-Za-z0-9_-]*(?:\.[A-Za-z0-9_-]+)*\z");
    static readonly Regex Device=new Regex(@"\A(?:AUX|CON|NUL|PRN|COM[0-9]|LPT[0-9])\.",
        RegexOptions.IgnoreCase|RegexOptions.CultureInvariant);
    static bool Allowed(string path){
        if(path==Launcher || path=="USMProject.edition" || path=="Mods.cmd" || path=="modtool/bin/LICENSE")
            return true;
        if(path.Length>120)return false;
        int slash=path.LastIndexOf('/');
        string name=path.Substring(slash+1);
        if(!Filename.IsMatch(name) || Device.IsMatch(name) ||
            name.StartsWith("OpenUSM",StringComparison.OrdinalIgnoreCase) ||
            name.Equals("movie_bridge32.exe",StringComparison.OrdinalIgnoreCase) ||
            name.Equals("binkw32.dll",StringComparison.OrdinalIgnoreCase))return false;
        switch(path.Substring(0,slash+1)){
            case "build/windows/": case "modtool/bin/":
                return name.EndsWith(".dll",StringComparison.Ordinal) || name.EndsWith(".exe",StringComparison.Ordinal);
            case "build/windows/licenses/": case "modtool/bin/licenses/":
                return name.EndsWith(".txt",StringComparison.Ordinal) || name.EndsWith(".md",StringComparison.Ordinal);
            default:return false;
        }
    }
    internal string[] Extract(Stream zip,string stage){
        Verify(zip);
        var paths=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        long remaining=MaxExpanded;
        using(var archive=new ZipArchive(zip,ZipArchiveMode.Read,true)){
            if(archive.Entries.Count>256)throw new InvalidDataException("Too many update entries.");
            foreach(var entry in archive.Entries){
                int type=(entry.ExternalAttributes>>16)&0xf000;
                if((type!=0 && type!=0x8000) ||
                   (entry.ExternalAttributes&(int)(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0 ||
                   !Allowed(entry.FullName) || !paths.Add(entry.FullName) ||
                   entry.Length<=0 || entry.Length>remaining)
                    throw new InvalidDataException("Unexpected update entry.");
                remaining-=entry.Length;
            }
            foreach(var required in new[]{Launcher,"USMProject.edition","Mods.cmd",
                    "build/windows/asset_viewer_win32.exe","modtool/bin/USMProjectMods.exe"})
                if(!paths.Contains(required,StringComparer.Ordinal))
                    throw new InvalidDataException("Incomplete update.");
            foreach(var entry in archive.Entries){
                string target=Path.Combine(stage,entry.FullName);
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                using(var input=entry.Open())
                using(var output=new FileStream(target,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                    Copy(input,output,entry.Length,null);
                    if(output.Length!=entry.Length)throw new InvalidDataException("Truncated update entry.");
                }
            }
        }
        if(!IsPortable(stage))throw new InvalidDataException("Mismatched edition.");
        return paths.Where(p=>p!=Launcher).Concat(new[]{Launcher}).ToArray();
    }
    internal static void Copy(Stream input,Stream output,long limit,Action<int> progress){
        var bytes=new byte[81920];long total=0;int last=-1;
        while(true){
            int n=input.Read(bytes,0,bytes.Length);
            if(n==0)break;
            total+=n;
            if(total>limit)throw new InvalidDataException("Release exceeds the allowed size.");
            output.Write(bytes,0,n);
            int percent=(int)(100*total/limit);
            if(progress!=null && last!=percent)progress(last=percent);
        }
    }
}
}
