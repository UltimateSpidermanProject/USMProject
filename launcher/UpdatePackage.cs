using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;

namespace OpenUSM {
// A release is one signed version of the launcher, engine, manager and notices.
// Neither the set of destinations nor the server is chosen by network data.
internal sealed class UpdatePackage {
    internal const int MaxManifest=2048;
    const int MaxDownload=256*1024*1024, MaxExpanded=512*1024*1024;
    internal static readonly string Edition=Game.HasRemaster?"standard":"original";
    internal static readonly string Asset=Game.HasRemaster?"USMProject-Windows":"USMProject-Original";
    internal static readonly string Version=Resource("version.txt").Trim();
    internal static readonly string[] Files=Resource("update-files.txt").Split(
        new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries);
    // The v1 wire paths are fixed. Only translate entries from our embedded list,
    // never a name provided by an archive or the network.
    internal static string PortableName(string file){return file.Replace("OpenUSM","USMProject");}
    internal static string[] InstallationFiles(string root,bool portable){
        if(!portable)return Files;
        return Files.Select(file=>{
            var name=PortableName(file);
            // Early portable builds already renamed the launcher, but their
            // shortcuts still refer to the previous mod manager name.
            if(file!=name && !File.Exists(Path.Combine(root,name)) && File.Exists(Path.Combine(root,file)))
                return file;
            return name;
        }).ToArray();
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
        if(parts.Length!=6 || parts[0]!="USMProject-1" || parts[1]!=Edition)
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
    internal void Extract(Stream zip,string stage){
        Verify(zip);
        var expected=new HashSet<string>(Files,StringComparer.Ordinal);
        long remaining=MaxExpanded;
        using(var archive=new ZipArchive(zip,ZipArchiveMode.Read,true)){
            foreach(var entry in archive.Entries){
                if(!expected.Remove(entry.FullName) || entry.Length<=0 || entry.Length>remaining)
                    throw new InvalidDataException("Unexpected update entry.");
                remaining-=entry.Length;
                string target=Path.Combine(stage,entry.FullName);
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                using(var input=entry.Open())
                using(var output=new FileStream(target,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                    Copy(input,output,entry.Length,null);
                    if(output.Length!=entry.Length)throw new InvalidDataException("Truncated update entry.");
                }
            }
        }
        if(expected.Count!=0 || !IsPortable(stage))throw new InvalidDataException("Incomplete or mismatched edition.");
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
