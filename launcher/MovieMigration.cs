// Compiled only into the signed v1 transition build. The normal portable
// package and subsequent updates ship these files directly in the ZIP.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;

namespace USMProject {
internal static class MovieMigration {
    static readonly string[] Additions={
        "build/windows/avformat-62.dll","build/windows/avcodec-62.dll",
        "build/windows/avutil-60.dll","build/windows/swresample-6.dll",
        "build/windows/swscale-9.dll","build/windows/licenses/FFmpeg-LGPL.txt",
        "build/windows/licenses/FFmpeg-GPL.txt"
    };
    static Stream Resource(string name){
        var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("migration/"+name);
        if(stream==null || stream.Length==0)throw new InvalidDataException("Missing migration resource "+name);
        return stream;
    }
    static bool Matches(string file,string name){
        if((File.GetAttributes(file)&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0)return false;
        using(var stored=File.OpenRead(file))
        using(var expected=Resource(name))
        using(var sha=SHA256.Create())
            return stored.Length==expected.Length && sha.ComputeHash(stored).SequenceEqual(sha.ComputeHash(expected));
    }
    static void RemoveExact(string file,string resource){
        try{
            if(File.Exists(file) && Matches(file,resource))File.Delete(file);
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }

    // This runs in --update-probe, after the existing installer has checked
    // its signed archive and installed the new launcher. The old installer
    // rolls its own 21 destinations back if this probe returns an error.
    internal static void Install(){
        var created=new List<string>();
        var missing=new List<string>();
        foreach(string name in Additions){
            var file=Path.Combine(Game.Home,name);
            UpdateInstaller.SafeDirectory(Path.GetDirectoryName(file));
            if(Directory.Exists(file) || (File.Exists(file) && !Matches(file,name)))
                throw new IOException("A different file already occupies "+name);
            if(!File.Exists(file))missing.Add(name);
        }
        try{
            foreach(string name in missing){
                var file=Path.Combine(Game.Home,name);
                // Keep staging paths shorter than the final filenames even
                // in deeply nested Windows download directories.
                var pending=Path.Combine(Path.GetDirectoryName(file),Path.GetRandomFileName());
                using(var input=Resource(name)){
                    var output=new FileStream(pending,FileMode.CreateNew,FileAccess.Write,FileShare.None);
                    try{
                        using(output)input.CopyTo(output);
                        if(!Matches(pending,name))throw new InvalidDataException("Failed to install "+name);
                        File.Move(pending,file);
                        created.Add(name);
                    }finally{if(File.Exists(pending))File.Delete(pending);}
                }
            }
            if(!Game.Built)throw new InvalidDataException("Incomplete x64 runtime.");
        }catch{
            foreach(string name in created)RemoveExact(Path.Combine(Game.Home,name),name);
            throw;
        }
    }

    // Only the literal text notice can be retired, after startup succeeds.
    // A quarantined, missing or different file is never restored or executed.
    internal static void Finish(){
        if(!Game.Packaged || !Game.Built)return;
        try{
            UpdateInstaller.SafeDirectory(Game.Bin);
            RemoveExact(Path.Combine(Game.Bin,"movie_bridge32.exe"),"movie-retired.txt");
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
}
}
