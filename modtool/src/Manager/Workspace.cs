// NATIVE. All writes use the tool folders, USMProject's mod library or its isolated profile.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using Obj = System.Collections.Generic.Dictionary<string, object>;

namespace UsmModTool
{
    internal sealed class Workspace
    {
        internal string Game;
        internal readonly Settings Settings;
        internal readonly string Mods, StateFile, Backups, Output, Launcher, Profiles;
        internal readonly Dictionary<string,Package> Samples;
        internal readonly Library Library = new Library();
        internal readonly bool Sandbox;
        // The original branch builds the Original edition alone.
        internal readonly bool HasRemaster;
        readonly bool portable;
        Obj state;
        readonly HashSet<string> gameplayPreviews=new HashSet<string>(StringComparer.Ordinal);
        string previous;

        // The game: OPENUSM_GAME, the folder saved by SETUP, pc\ or a folder inside pc\.
        static string FindGame(string repo)
        {
            string saved=Path.Combine(repo,"game_folder.txt"),pc=Path.Combine(repo,"pc");
            var places=new List<string>{Environment.GetEnvironmentVariable("OPENUSM_GAME"),File.Exists(saved)?File.ReadAllText(saved).Trim():"",pc};
            if (Directory.Exists(pc)) places.AddRange(Directory.GetDirectories(pc));
            return places.FirstOrDefault(p => !string.IsNullOrEmpty(p) && File.Exists(Path.Combine(p,@"Data\packs\amalga_PC.PAK")))
                ?? Path.Combine(pc,"Ultimate Spider-Man");
        }
        internal Workspace(string repo,string testFolder=null,string modsFolder=null)
        {
            Sandbox = testFolder != null;
            var marker = Path.Combine(repo,"USMProject.edition");
            var edition = File.Exists(marker) ? Safe.Read(marker).TrimStart('\uFEFF').Trim() : "";
            // Earlier dual-edition portable installs kept game_folder.txt and
            // the launcher but shipped neither an edition file nor Play.cmd.
            if (!File.Exists(marker) && !File.Exists(Path.Combine(repo,"Play.cmd")) &&
                File.Exists(Path.Combine(repo,"USMProject.exe")) && File.Exists(Path.Combine(repo,"game_folder.txt")))
                edition = "standard";
            portable = edition=="standard" || edition=="original";
            HasRemaster = portable ? edition=="standard" : Sandbox || File.Exists(Path.Combine(repo,@"USMProject\tools\remaster_viewer.inl"));
            var tool = testFolder ?? Path.Combine(repo,"modtool");
            Game = FindGame(repo);
            Mods = modsFolder==null ? USMProject.ProjectPaths.Mods(testFolder ?? repo) : Path.GetFullPath(modsFolder);
            var local = testFolder != null ? Path.Combine(testFolder,"local") :
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            StateFile = Path.Combine(USMProject.ProjectPaths.Profile(local),"mods.json");
            Backups=Path.Combine(tool,"Respaldos");
            Output=Path.Combine(tool,"Exportaciones");
            Profiles=Path.Combine(tool,"Perfiles");
            Launcher=Path.Combine(repo,portable ? "USMProject.exe" : "Play.cmd");
            if (portable && !File.Exists(Launcher))
            {
                // A manager copied into a pre-rename portable install can still start it.
                var legacy=Path.Combine(repo,"OpenUSM.exe");
                if (File.Exists(legacy)) Launcher=legacy;
            }
            Settings=new Settings(Path.Combine(Path.GetDirectoryName(StateFile),"modtool.json"));
            if(Settings["edition"]=="original" || !HasRemaster) Library.Edition="original";
            if(Settings["game"]!="" && Directory.Exists(Settings["game"])) Game=Settings["game"];
            using (var s=Assembly.GetExecutingAssembly().GetManifestResourceStream("USMProject.Examples.zip"))
                Samples=Package.Archive(s,true).Values.ToDictionary(m=>m.Info.Id);
            foreach (var package in Samples.Values) package.Info.Example=true;
            using (var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("USMProject.GameplayPreviews.txt"))
            using (var reader=new StreamReader(stream))
                while (!reader.EndOfStream) gameplayPreviews.Add(reader.ReadLine());
            Reload();
        }
        internal ProcessStartInfo PlayCommand()
        {
            var args=Library.Edition;
            if (portable) args=HasRemaster && args=="remaster" ? "--play-remaster" : "--play-original";
            return new ProcessStartInfo(Launcher,args) {
                WorkingDirectory=Path.GetDirectoryName(Launcher), UseShellExecute=!portable
            };
        }
        internal string Export(string name, byte[] bytes)
        {
            var path=Safe.Below(NewOutput("visor"),name);
            Safe.New(path,bytes);
            return path;
        }
        internal string NewOutput(string label)
        {
            var path=Safe.Below(Output,Safe.Stamp()+"-"+label);
            Json.Check(!Directory.Exists(path),L.T("The destination already exists."));
            Safe.Ensure(path); return path;
        }
        internal void Reload()
        {
            Safe.Direct(Mods); Safe.Direct(StateFile);
            var text=File.Exists(StateFile)?Safe.Read(StateFile):null;
            var prefs=text==null?new Obj():Json.Parse(text);
            var requested=Json.List(prefs,"enabled",512);
            var order=Json.List(prefs,"order",512).ToList();
            var worn=Json.List(prefs,"worn",512);
            var mods=new List<Mod>();
            int count=0;
            if (Directory.Exists(Mods))
            foreach (var path in Directory.EnumerateDirectories(Mods))
            {
                var name=Path.GetFileName(path);
                if (name.StartsWith("_",StringComparison.Ordinal) || name.StartsWith(".",StringComparison.Ordinal)) continue;
                Json.Check(mods.Count<512,L.T("The library is full (512 mods or 4096 changes)."));
                var m=new Mod { Name=name,PathName=path };
                try
                {
                    Safe.Relative(name); Safe.Direct(path);
                    m.Raw=Safe.Read(Path.Combine(path,"mod.json"));
                    m=Mod.Parse(m.Raw); m.PathName=path;
                    if (gameplayPreviews.Contains(m.Id)) continue;
                    m.Enabled=requested.Contains(m.Id); m.Worn=worn.Contains(m.Id);
                    count+=m.Changes.Count;
                    Json.Check(count<=4096,L.T("The library is full (512 mods or 4096 changes)."));
                    Package.ValidateDisk(m);
                }
                catch (Exception ex) {m.Fixed.Add(ex.Message);}
                mods.Add(m);
            }
            previous=text; state=prefs;
            Library.All=mods.OrderBy(m=>order.Contains(m.Id)?order.IndexOf(m.Id):int.MaxValue)
                .ThenBy(m=>m.PathName,StringComparer.Ordinal).ToList();
            Library.Resolve();
        }
        /// <summary>False when the game or another window wrote mods.json after it was read here.</summary>
        internal bool Fresh => (File.Exists(StateFile)?Safe.Read(StateFile):null)==previous;
        internal void Store()
        {
            Library.Resolve();
            var bad=Library.All.FirstOrDefault(m=>m.Enabled && !m.Valid);
            if (bad!=null) throw new InvalidDataException(bad.Title+": "+bad.Errors.First());
            var next=new Obj(state);
            next["order"]=Library.All.Select(m=>m.Id).Where(Json.Id).Distinct().ToArray();
            next["enabled"]=Library.All.Where(m=>m.Enabled).Select(m=>m.Id).Distinct().ToArray();
            // A save from the manager never equips a skin, resets editing, or changes game variables.
            if (!next.ContainsKey("worn")) next["worn"]=Array.Empty<string>();
            if (!next.ContainsKey("editing")) next["editing"]=false;
            var body=Json.Print(next)+"\n";
            if (body!=previous) Safe.Atomic(StateFile,body,previous,Backups);
            state=Json.Parse(body);previous=body;
        }
        internal void Edit(Mod old,string raw,bool save)
        {
            var m=Mod.Parse(raw);
            Json.Check(!old.Example && old.Raw!=null, L.T("This manifest cannot be edited."));
            Json.Check(old.Id=="" || old.Id==m.Id,L.T("Keep the ID. To make a variant, create another mod."));
            Json.Check(!Library.All.Any(x=>x!=old && x.Id==m.Id),L.F("The ID “{0}” is already installed.", m.Id));
            m.PathName=old.PathName;
            Package.ValidateDisk(m);
            if (save)
            {
                Safe.Atomic(Path.Combine(m.PathName,"mod.json"),raw,old.Raw,Backups);
                Reload();
            }
        }
        internal Mod Install(Package package)
        {
            package.Ready();
            var m=package.Info;
            Json.Check(!gameplayPreviews.Contains(m.Id),L.T("This gameplay example is reserved for development."));
            Json.Check(!Library.All.Any(x=>x.Id==m.Id),L.F("The ID “{0}” is already installed.", m.Id));
            Json.Check(Library.All.Count<512 && Library.All.Sum(x=>x.Changes.Count)+m.Changes.Count<=4096,L.T("The library is full (512 mods or 4096 changes)."));
            // A removed mod can still be marked active in an old profile.
            if (Json.List(state,"enabled",512).Contains(m.Id)) Store();
            Safe.Ensure(Mods);
            var destination=Safe.Below(Mods,"mod_"+m.Id);
            Json.Check(!Directory.Exists(destination) && !File.Exists(destination),L.T("The destination already exists."));
            var stage=Safe.Below(Mods,"_import_"+Safe.Stamp());
            Json.Check(!Directory.Exists(stage),L.T("The destination already exists."));
            Safe.Ensure(stage);
            foreach (var item in package.Files) Safe.New(Safe.Below(stage,item.Key),item.Value);
            Safe.Direct(stage); Safe.Direct(destination);
            Directory.Move(stage,destination);
            Reload();
            return Library.All.Single(x=>x.Id==m.Id);
        }
        /// <summary>The folders that can go back to the library, the newest first.</summary>
        internal List<(string path,string name)> RetiredMods()
        {
            var found=new List<(string,string)>();
            if(!Directory.Exists(Retired)) return found;
            foreach(var path in Directory.EnumerateDirectories(Retired).OrderByDescending(p=>p,StringComparer.Ordinal))
            {
                string name=Path.GetFileName(path);
                try
                {
                    var mod=Mod.Parse(Safe.Read(Path.Combine(path,"mod.json")));
                    if (gameplayPreviews.Contains(mod.Id)) continue;
                    name=mod.Title;
                }
                catch(Exception e) when(e is IOException || e is InvalidDataException || e is UnauthorizedAccessException) {}
                found.Add((path,name));
            }
            return found;
        }
        internal string Retired => Path.Combine(Backups,"Retirados");
        // Preserve the entire directory, including personal working files not listed in mod.json.
        // Never recurse, overwrite or delete a previous mod. Every return requires a fresh validation.
        internal string Retire(Mod item)
        {
            Json.Check(Library.All.Contains(item) && !item.Example && !item.Enabled,
                L.T("Turn the mod off and save before removing it."));
            Safe.Direct(item.PathName);
            Json.Check(Path.GetDirectoryName(item.PathName)==Mods,L.T("That folder is not in the library."));
            if(item.Raw!=null)
                Json.Check(Safe.Read(Safe.Below(item.PathName,"mod.json"))==item.Raw,L.T("The file changed outside this program. Reload before saving."));
            Safe.Ensure(Retired);
            var dest=Safe.Below(Retired,Safe.Stamp()+"-"+Path.GetFileName(item.PathName));
            Safe.Direct(dest);
            Directory.Move(item.PathName,dest);
            Reload();return dest;
        }
        internal Mod Return(string folder)
        {
            string path=Path.GetFullPath(folder).TrimEnd('\\');
            Json.Check(string.Equals(Path.GetDirectoryName(path),Retired,StringComparison.OrdinalIgnoreCase),
                L.T("Choose one of the removed mods."));
            Safe.Direct(path);
            var data=Package.Folder(path);
            var m=data.Info;
            Json.Check(!gameplayPreviews.Contains(m.Id),L.T("This gameplay example is reserved for development."));
            Json.Check(!Library.All.Any(x=>x.Id==m.Id),L.F("The ID “{0}” is already installed.", m.Id));
            Json.Check(Library.All.Count<512 && Library.All.Sum(x=>x.Changes.Count)+m.Changes.Count<=4096,L.T("The library is full (512 mods or 4096 changes)."));
            if (Json.List(state,"enabled",512).Contains(m.Id)) Store();
            Safe.Ensure(Mods);
            string dest=Safe.Below(Mods,"mod_"+m.Id);
            Safe.Direct(dest);
            Json.Check(!File.Exists(dest) && !Directory.Exists(dest),L.T("The destination already exists."));
            Directory.Move(path,dest);
            Reload();return Library.All.Single(x=>x.Id==m.Id);
        }
        internal string Zip(Mod item,bool backup,bool share=false)
        {
            var root=backup?Backups:Output;
            Safe.Ensure(root);
            var path=Safe.Below(root,Safe.Stamp()+"-"+item.Id+(share?Package.Extension:".zip"));
            var pkg=item.Example?Samples[item.Id]:Package.Folder(item.PathName);
            pkg.WriteZip(path);
            return path;
        }
        internal string BackupAll()
        {
            var dir=Safe.Below(Backups,Safe.Stamp()+"-biblioteca");
            Safe.Ensure(dir);
            if (File.Exists(StateFile)) Safe.New(Path.Combine(dir,"mods.json"),Safe.Load(StateFile,262144));
            int i=0;
            foreach (var item in Library.All)
            {
                var package=Package.Folder(item.PathName);
                package.WriteZip(Safe.Below(dir,(++i).ToString("D3")+"-"+item.Id+".zip"));
            }
            return dir;
        }
    }

    internal sealed class Library
    {
        public List<Mod> All = new List<Mod>();
        public string Edition="remaster";
        /// <summary>Two active mods that change the same resource. The winner is the last one of the order.</summary>
        internal sealed class Clash { public Mod Winner,Loser; public string Kind,Target,Pack; }
        public readonly List<Clash> Clashes = new List<Clash>();
        public void Move(Mod m,int step)
        {
            var i=All.IndexOf(m);
            if (i<0 || step==0 || i+step<0 || i+step>=All.Count) return;
            All.RemoveAt(i); All.Insert(i+step,m);
            Resolve();
        }
        public void Resolve()
        {
            var ids=new Dictionary<string,Mod>();
            var edges=new Dictionary<Mod,List<Mod>>();
            foreach (var m in All)
            {
                m.Errors.Clear(); m.Errors.AddRange(m.Fixed); m.Conflicts.Clear(); m.Notes.Clear();
                edges[m]=new List<Mod>();
                if (!Json.Id(m.Id)) continue;
                if (ids.TryGetValue(m.Id,out var hit))
                {
                    hit.Problem(L.F("Repeated ID: {0}", m.Id)); m.Problem(L.F("Repeated ID: {0}", m.Id));
                }
                else ids[m.Id]=m;
                if (m.Editions.Length!=0 && !m.Editions.Contains(Edition)) m.Problem(L.F("It does not support the {0} edition.", Edition=="original"?"Original":"Remaster"));
                if (m.Changes.Count==0) m.Notes.Add(L.T("It does not declare any change yet."));
                if (m.Variant) m.Notes.Add(L.T("When it is on, it appears in Suits. Choose it inside the game."));
            }
            foreach (var m in All.Where(m=>m.Enabled))
            {
                foreach (var id in m.Incompatible)
                    if (ids.TryGetValue(id,out var other) && other.Enabled)
                    {m.Problem(L.F("Incompatible with {0}", id)); other.Problem(L.F("Incompatible with {0}", m.Id));}
                foreach (var id in m.Requires.Concat(m.After))
                {
                    if (ids.TryGetValue(id,out var dep) && dep.Enabled) edges[m].Add(dep);
                    else if (m.Requires.Contains(id)) m.Problem(dep==null?L.F("It needs {0}, which is not installed.", id):L.F("It needs {0}, which is off.", id));
                }
            }
            var done=new HashSet<Mod>();
            var stack=new List<Mod>();
            var sorted=new List<Mod>();
            void Visit(Mod m)
            {
                if (done.Contains(m)) return;
                if (stack.Contains(m))
                {
                    foreach (var loop in stack.Skip(stack.IndexOf(m))) loop.Problem(L.F("Load order loop with {0}", m.Id));
                    return;
                }
                stack.Add(m);
                foreach (var dep in edges[m]) Visit(dep);
                if (m.Enabled)
                    foreach (var id in m.Requires)
                        if (ids.TryGetValue(id,out var dep) && !dep.Valid) m.Problem(L.F("It needs {0}, which has errors.", id));
                stack.RemoveAt(stack.Count-1); done.Add(m); sorted.Add(m);
            }
            foreach (var m in All) Visit(m);
            All=sorted;
            Clashes.Clear();
            var history=new List<(Mod owner,Change row)>();
            foreach (var m in All.Where(x=>x.Valid))
            {
                foreach (var c in m.Changes)
                {
                    foreach (var old in history)
                    {
                        if (!old.row.Overlaps(c)) continue;
                        if (old.owner==m) {if (m.Notes.Count<128) m.Notes.Add(L.F("The same target is changed twice: {0}", c.Target)); continue;}
                        if (!m.Applied || !old.owner.Applied || (m.Conflicts.Count>=128 && old.owner.Conflicts.Count>=128)) continue;
                        var target=c.Kind=="pack"?old.row:c;
                        var pack=c.Pack==""?old.row.Pack:c.Pack;
                        string text=target.Kind+" · "+target.Target+(pack==""?"":" ["+pack+"]")+"\n"+
                            L.F("{0} wins over {1}",m.Title,old.owner.Title);
                        if (Clashes.Count<2048) Clashes.Add(new Clash {Winner=m,Loser=old.owner,Kind=target.Kind,Target=target.Target,Pack=pack});
                        if (old.owner.Conflicts.Count<128) old.owner.Conflicts.Add(text);
                        if (m.Conflicts.Count<128) m.Conflicts.Add(text);
                    }
                    history.Add((m,c));
                }
            }
        }
    }
}
