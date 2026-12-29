using System;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;

namespace USMProject {
internal enum RepairResult { Unchanged, Repaired, Preserved, Retry }

// The updater authenticates the whole launcher. Both replacement files are
// embedded in it and have fixed destinations relative to the launcher itself.
internal static class BuildRepair {
    internal static bool IsSource(string root){
        // Updated source downloads also get a USMProject.edition marker.
        // Git worktrees (including linked worktrees) are maintained through Git.
        string git=Path.Combine(root,".git");
        return !Directory.Exists(git) && !File.Exists(git) &&
            File.Exists(Path.Combine(root,"USMProject","CMakeLists.txt")) &&
            // Older engines require a different build and movie runtime.
            File.Exists(Path.Combine(root,"USMProject","tools","movie_win32.h")) &&
            File.Exists(Path.Combine(root,"launcher","build.ps1")) &&
            File.Exists(Path.Combine(root,"scripts","game.ps1"));
    }
    static string Fingerprint(Stream stream){
        // Git archives and Windows checkouts can differ only in line endings.
        using(var reader=new StreamReader(stream,Encoding.UTF8,false,4096,true))
        using(var sha=SHA256.Create()){
            var bytes=Encoding.UTF8.GetBytes(reader.ReadToEnd().Replace("\r\n","\n"));
            return BitConverter.ToString(sha.ComputeHash(bytes)).Replace("-","").ToLowerInvariant();
        }
    }
    static bool Known(string file,string hash){
        if(file=="BUILD.bat")return hash=="72abe8efd1a210c5c36c87bad063efd0dbba876e489833e9d6893b2a132b0113" ||
                                    hash=="bfb1ecd3a6c06e74b157cc676cfad057f5e55098947484de1b98c226ca5f3815";
        switch(hash){
            case "42eca163b03405487a0c221e4d26d4cfb4fc55b071c42d630322b43a81aaf00d": // v1.0.0
            case "95bb50da01c044df76583e362ec60dfe02e200b082cc4a61645e65eb995d0ed2": // v1.0.1-2
            case "4c5d279a0bedc000a3126639307b2699cddc5f6daccea2d0fb1aa3ba09e82218": // v1.0.3-4
            case "dd641f6fdab89f33315f4ff123cccafcf2d4d460e5f6b1a6ed50f18e12fd444f": // 73d1231
            case "ac44796f14346d2047d92b31b45316fdafefa28b6b356461a81bc6a774f0366a": // manual patch
            case "365c65370f7c3c8acdecacb3fb98827c48b279763fc516fe64383a6ee65ff44a": // v1.0.5
                return true;
            default:return false;
        }
    }
    static RepairResult Restore(string path){
        string name=Path.GetFileName(path);
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            using(var resource=Assembly.GetExecutingAssembly().GetManifestResourceStream(name)){
                if(resource==null || resource.Length==0)return RepairResult.Retry;
                FileAttributes attributes;
                bool missing=false;
                try{attributes=File.GetAttributes(path);}
                catch(FileNotFoundException){missing=true;attributes=0;}
                if((attributes&(FileAttributes.ReparsePoint|FileAttributes.Directory))!=0)
                    return RepairResult.Preserved;
                // Block writes while checking an existing file. Move cannot
                // overwrite a new file that appeared while restoring a missing one.
                using(var old=missing?null:File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read|FileShare.Delete)){
                    if(old!=null){
                        if(old.Length>128*1024)return RepairResult.Preserved;
                        string hash=Fingerprint(old);
                        if(hash==Fingerprint(resource))return RepairResult.Unchanged;
                        if(!Known(name,hash))return RepairResult.Preserved;
                        if((attributes&FileAttributes.ReadOnly)!=0)return RepairResult.Retry;
                        resource.Position=0;
                    }
                    using(var output=File.Open(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                        resource.CopyTo(output);
                    if(missing)File.Move(temp,path);
                    else File.Replace(temp,path,null);
                }
                return RepairResult.Repaired;
            }
        }finally{
            if(File.Exists(temp))File.Delete(temp);
        }
    }
    internal static RepairResult Run(string root){
        if(!IsSource(root))return RepairResult.Unchanged;
        try{
            string scripts=Path.Combine(root,"scripts");
            for(var dir=new DirectoryInfo(scripts);dir!=null;dir=dir.Parent)
                if((dir.Attributes&FileAttributes.ReparsePoint)!=0)return RepairResult.Preserved;
            var script=Restore(Path.Combine(scripts,"build_windows.ps1"));
            var batch=Restore(Path.Combine(root,"BUILD.bat"));
            return (RepairResult)Math.Max((int)script,(int)batch);
        }catch(IOException){return RepairResult.Retry;}
         catch(UnauthorizedAccessException){return RepairResult.Retry;}
    }
}
}
