// NATIVE. Only explicit assets are copied. Mod files are never invoked.
using Microsoft.Win32.SafeHandles;
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;

namespace UsmModTool
{
    internal static class Safe
    {
        internal const int MiB = 1024 * 1024;
        internal const int Budget = 384 * MiB;
        static readonly Regex Reserved = new Regex(@"^(con|prn|aux|nul|conin\$|conout\$|clock\$|com[0-9¹²³]|lpt[0-9¹²³])$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        internal static string Relative(string name)
        {
            Json.Check(name.Length != 0 && Json.Utf8.GetByteCount(name) <= 512 && !Path.IsPathRooted(name), L.T("The path is absolute or empty."));
            var cleaned = name.Replace('\\','/');
            foreach (var part in cleaned.Split('/'))
                Json.Check(part.Length > 0 && part.Length <= 240 && !part.EndsWith(" ",StringComparison.Ordinal) &&
                    !part.EndsWith(".",StringComparison.Ordinal) && part.IndexOfAny(Path.GetInvalidFileNameChars()) < 0 &&
                    !Reserved.IsMatch(part.Split('.')[0].TrimEnd()), L.F("Invalid or reserved path “{0}”.", name));
            return cleaned;
        }
        internal static string Below(string root, string rel)
        {
            var prefix = Path.GetFullPath(root).TrimEnd('\\') + "\\";
            var value = Path.GetFullPath(Path.Combine(root, Relative(rel)));
            Json.Check(value.StartsWith(prefix,StringComparison.OrdinalIgnoreCase), L.T("The file leaves its folder."));
            return value;
        }
        internal static void Direct(string path)
        {
            var dir = Path.GetFullPath(path);
            Json.Check(!dir.StartsWith(@"\\", StringComparison.Ordinal), L.T("Use a local drive."));
            while (dir != null)
            {
                try { Json.Check((File.GetAttributes(dir) & FileAttributes.ReparsePoint) == 0, L.F("Links are not allowed: {0}", dir)); }
                catch (FileNotFoundException) { }
                catch (DirectoryNotFoundException) { }
                dir = Path.GetDirectoryName(dir);
            }
        }
        internal static void Ensure(string path)
        {
            Direct(path);
            Directory.CreateDirectory(path);
            Direct(path);
        }
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle handle, [Out] uint[] info);
        internal static FileStream Open(string path, long limit)
        {
            Direct(path);
            var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            try
            {
                var info = new uint[13];
                Json.Check(GetFileInformationByHandle(f.SafeFileHandle, info) && info[10] == 1, L.F("Links are not allowed: {0}", path));
                Json.Check(f.Length > 0 && f.Length <= limit, L.F("{0} is empty or too big.", Path.GetFileName(path)));
                return f;
            }
            catch { f.Dispose(); throw; }
        }
        internal static byte[] Bytes(Stream stream, long length)
        {
            Json.Check(length > 0 && length <= Budget, L.F("{0} is empty or too big.", "ZIP"));
            var body = new byte[checked((int)length)];
            int at = 0;
            while (at < body.Length)
            {
                int n = stream.Read(body,at,body.Length-at);
                if (n == 0) throw new InvalidDataException(L.T("A file of the package is incomplete."));
                at += n;
            }
            Json.Check(stream.ReadByte() < 0, L.T("A file of the package is bigger than it says."));
            return body;
        }
        internal static byte[] Load(string file, long max)
        {
            using (var f = Open(file,max)) return Bytes(f, f.Length);
        }
        internal static string Read(string file) => Json.Utf8.GetString(Load(file,262144));
        internal static void New(string path, byte[] data)
        {
            Ensure(Path.GetDirectoryName(path));
            using (var f = new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            {
                f.Write(data,0,data.Length);
                f.Flush(true);
            }
        }
        internal static void Atomic(string target, string text, string previous, string backups)
        {
            Ensure(Path.GetDirectoryName(target));
            Ensure(backups);
            var bytes = Json.Utf8.GetBytes(text);
            Json.Check(bytes.Length <= 262144, L.T("The JSON is over 256 KiB."));
            string token = Stamp();
            var part = Path.Combine(Path.GetDirectoryName(target),"_edicion_" + token + ".tmp");
            New(part,bytes);
            try
            {
                if (previous == null) File.Move(part,target);
                else
                {
                    Json.Check(Read(target) == previous, L.T("The file changed outside this program. Reload before saving."));
                    File.Replace(part,target,Path.Combine(backups, token + "-" + Path.GetFileName(target)));
                }
            }
            finally { if (File.Exists(part)) File.Delete(part); }
        }
        internal static string Stamp() => DateTime.Now.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N").Substring(0,8);
    }

    internal sealed class Package
    {
        public readonly Dictionary<string,byte[]> Files = new Dictionary<string,byte[]>(StringComparer.OrdinalIgnoreCase);
        public Mod Info;
        internal const string Extension = ".usmmod";
        const string PackageHeader = "usm-package.json";
        const string PackageFormat = "usmproject.mod";
        const int PackageVersion = 1;
        long total;
        internal static bool IsPackage(string path) => path.EndsWith(Extension,StringComparison.OrdinalIgnoreCase);
        internal static bool IsArchive(string path) => IsPackage(path) || path.EndsWith(".zip",StringComparison.OrdinalIgnoreCase);
        internal void Add(string name, byte[] data)
        {
            name = Safe.Relative(name);
            Json.Check(data.Length > 0 && Files.Count < 1024 && (total += data.Length) <= Safe.Budget, L.T("A mod can have 1024 files and 384 MiB at most."));
            Json.Check(!Files.ContainsKey(name), L.F("Repeated file “{0}”.", name));
            Files.Add(name, data);
        }
        internal static void Validate(Mod m, Func<string,long,long> check)
        {
            long bytes=0;
            var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            void Verify(string f,long max)
            {
                long n=check(f,max);
                Json.Check(n > 0 && n <= max, L.F("The file “{0}” is missing or too big.", f));
                if (paths.Add(f)) bytes+=n;
                Json.Check(bytes<=Safe.Budget,L.T("A mod can have 1024 files and 384 MiB at most."));
            }
            foreach (var c in m.Changes)
            {
                Verify(c.File,c.Limit);
                if (c.Atlas) Verify(Path.ChangeExtension(c.File,".txt"),262144);
            }
        }
        internal static void ValidateDisk(Mod m)
        {
            Validate(m,(p,max) => { using (var file = Safe.Open(Safe.Below(m.PathName,p),max)) return file.Length; });
        }
        internal Package Ready()
        {
            Json.Check(Files.TryGetValue("mod.json",out var data),L.T("mod.json is missing."));
            bool example=Info!=null && Info.Example;
            Info = Mod.Parse(Json.Utf8.GetString(data));
            Info.Example=example;
            var allow = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "preview.png","mod.json" };
            Validate(Info,(p,max) => { allow.Add(p); return Files.TryGetValue(p,out var b) ? b.Length : 0; });
            foreach (var item in Files)
                Json.Check(allow.Contains(item.Key) || (item.Value.Length <= Safe.MiB && Regex.IsMatch(item.Key,@"\.(txt|md)\z",RegexOptions.IgnoreCase)),
                    L.F("The file “{0}” is not declared in mod.json.", item.Key));
            if (Files.TryGetValue("preview.png", out var preview)) Json.Check(preview.Length <= 4 * Safe.MiB,L.T("The preview is over 4 MiB."));
            return this;
        }
        internal static Package Folder(string path)
        {
            Safe.Direct(path);
            if (string.Equals(Path.GetFileName(path),"mod.json",StringComparison.OrdinalIgnoreCase) && File.Exists(path))
                path=Path.GetDirectoryName(path);
            var package = new Package();
            var data=Safe.Load(Path.Combine(path,"mod.json"),262144);
            package.Add("mod.json",data);
            var m=Mod.Parse(Json.Utf8.GetString(data));
            Validate(m,(p,max) => {
                if (!package.Files.ContainsKey(p)) package.Add(p,Safe.Load(Safe.Below(path,p),Math.Min(max,Safe.Budget-package.total)));
                return package.Files[p].Length;
            });
            foreach (var file in new[]{"preview.png","LEEME.txt","README.md","README.txt","LICENSE.txt"})
                if (!package.Files.ContainsKey(file) && File.Exists(Path.Combine(path,file)))
                    package.Add(file,Safe.Load(Path.Combine(path,file),file=="preview.png"?4*Safe.MiB:Safe.MiB));
            return package.Ready();
        }
        // One package per external archive. The embedded archive has one root per example.
        internal static Dictionary<string,Package> Archive(Stream stream,bool examples=false,bool requireHeader=false)
        {
            var mods = new Dictionary<string,Package>(StringComparer.OrdinalIgnoreCase);
            using (var zip=new ZipArchive(stream,ZipArchiveMode.Read,true))
            {
                Json.Check(zip.Entries.Count > 0 && zip.Entries.Count <= 1025,L.T("The ZIP is empty or has too many files."));
                var entries = new Dictionary<string,ZipArchiveEntry>(StringComparer.OrdinalIgnoreCase);
                long total=0;
                foreach (var entry in zip.Entries)
                {
                    var n=entry.FullName.Replace('\\','/');
                    bool dir=n.EndsWith("/",StringComparison.Ordinal);
                    n=Safe.Relative(dir?n.Substring(0,n.Length-1):n);
                    int kind=(entry.ExternalAttributes>>16)&0xf000;
                    Json.Check((entry.ExternalAttributes & (int)FileAttributes.ReparsePoint)==0 && (kind==0 || kind==(dir?0x4000:0x8000)), L.T("The ZIP has links or invalid entries."));
                    if (dir) { Json.Check(entry.Length==0,L.T("The ZIP has links or invalid entries.")); continue; }
                    if (!n.Equals(PackageHeader,StringComparison.OrdinalIgnoreCase)) total+=entry.Length;
                    Json.Check(entry.Length>0 && entry.Length<=256L*Safe.MiB && total<=Safe.Budget,L.T("The ZIP is too big or has empty files."));
                    Json.Check(!entries.ContainsKey(n),L.F("Repeated file “{0}”.", n));
                    entries.Add(n,entry);
                }
                bool native=entries.TryGetValue(PackageHeader,out var header);
                Json.Check(!requireHeader || native,L.T("This .usmmod is missing its USMProject package header."));
                Json.Check(zip.Entries.Count<=1024+(native?1:0),L.T("The ZIP is empty or has too many files."));
                if (native)
                {
                    Json.Check(!examples && header.Length<=4096 && entries.ContainsKey("mod.json"),L.T("Invalid USMProject package header."));
                    using (var src=header.Open())
                    {
                        var metadata=Json.Parse(Json.Utf8.GetString(Safe.Bytes(src,header.Length)));
                        Json.Check(metadata.Count==2 && metadata.TryGetValue("format",out var format) && Equals(format,PackageFormat) &&
                                   metadata.TryGetValue("version",out var version) && Equals(version,PackageVersion),
                                   L.T("Unknown USMProject package format or version."));
                    }
                    entries.Remove(PackageHeader);
                }
                string[] manifests=entries.Keys.Where(p=>Path.GetFileName(p).Equals("mod.json",StringComparison.OrdinalIgnoreCase)).ToArray();
                Json.Check(examples ? manifests.Length>0 : manifests.Length==1, L.T("The ZIP has to have exactly one mod.json."));
                foreach (var manifest in manifests)
                {
                    var prefix=manifest.Substring(0,manifest.Length-8);
                    Json.Check(prefix.Count(c=>c=='/')<=1,L.T("mod.json has to be at the top of the ZIP or inside one folder."));
                    mods.Add(prefix,new Package());
                }
                foreach (var pair in entries)
                {
                    var prefix=mods.Keys.FirstOrDefault(p=>pair.Key.StartsWith(p,StringComparison.OrdinalIgnoreCase));
                    Json.Check(prefix!=null,L.T("The ZIP has files outside the folder of the mod."));
                    string rel=pair.Key.Substring(prefix.Length);
                    if (rel.Equals("mod.json",StringComparison.OrdinalIgnoreCase))
                        Json.Check(pair.Value.Length<=262144,L.T("The JSON is over 256 KiB."));
                    using (var src=pair.Value.Open()) mods[prefix].Add(rel,Safe.Bytes(src,pair.Value.Length));
                }
                foreach (var m in mods.Values) m.Ready();
                return mods;
            }
        }
        internal static Package Import(string path)
        {
            if (!IsArchive(path)) return Folder(path);
            using (var f=Safe.Open(path,Safe.Budget)) return Archive(f,requireHeader:IsPackage(path)).Values.Single();
        }
        internal void WriteZip(string file)
        {
            Ready();
            Json.Check(!IsPackage(file) || !Files.ContainsKey(PackageHeader),L.T("Invalid USMProject package header."));
            string pending=file+"."+Guid.NewGuid().ToString("N")+".part";
            try
            {
                using (var f=new FileStream(pending,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                using (var zip=new ZipArchive(f,ZipArchiveMode.Create))
                {
                    void Write(string name,byte[] data)
                    {
                        using (var dst=zip.CreateEntry(name,CompressionLevel.Optimal).Open())
                            dst.Write(data,0,data.Length);
                    }
                    if (IsPackage(file))
                        Write(PackageHeader,Json.Utf8.GetBytes("{\"format\":\""+PackageFormat+"\",\"version\":"+PackageVersion+"}"));
                    foreach (var item in Files) Write(item.Key,item.Value);
                }
                File.Move(pending,file);
            }
            finally { if (File.Exists(pending)) File.Delete(pending); }
        }
    }
}
