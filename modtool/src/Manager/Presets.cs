// NATIVE. A portable load order contains IDs only. Saving a preset never
// replaces mods.json, changes the equipped outfit, or copies game data. The screen is in Gui/ProfilesPage.cs.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Obj = System.Collections.Generic.Dictionary<string,object>;

namespace UsmModTool
{
    internal sealed class ModPreset
    {
        public readonly string Title, Edition;
        public readonly string[] Order, Enabled;
        internal readonly string PathName, Original;

        public ModPreset(string text,string source=null)
        {
            var json=Json.Parse(text);
            var key=json.ContainsKey("usmproject_profile") ? "usmproject_profile" : "openusm_profile";
            Json.Keys(json,key+" name edition order enabled");
            Json.Check(json.TryGetValue(key,out var format) && Equals(format,1)
                && json.ContainsKey("enabled") && json.ContainsKey("order"),L.T("This is not a mod profile of this program."));
            Title=Json.Field(json,"name").Trim();
            Json.Check(Title.Length>0 && Title.Length<=48 && !Title.Any(char.IsControl),L.T("Use a name of 1 to 48 characters."));
            Edition=Json.Field(json,"edition");
            Json.Check(Edition=="remaster" || Edition=="original",L.T("Unknown edition."));
            Order=Json.List(json,"order",512);
            Enabled=Json.List(json,"enabled",512);
            Json.Check(Enabled.All(Order.Contains),L.T("The profile turns on a mod that is not in its order."));
            PathName=source;
            Original=text;
        }

        public override string ToString() => Title;
        public static ModPreset Capture(Library library,string title)
        {
            library.Resolve();
            var bad=library.All.FirstOrDefault(m=>m.Enabled && !m.Valid);
            Json.Check(bad==null,L.T("Fix the errors of the mods that are on before saving the profile."));
            var data=new Obj {
                ["usmproject_profile"]=1, ["name"]=title.Trim(), ["edition"]=library.Edition,
                ["order"]=library.All.Select(m=>m.Id).Where(Json.Id).Distinct().ToArray(),
                ["enabled"]=library.All.Where(m=>m.Enabled).Select(m=>m.Id).ToArray()
            };
            return new ModPreset(Json.Pretty(data)+"\n");
        }

        public IEnumerable<string> Missing(Library library) =>
            Enabled.Where(id=>!library.All.Any(m=>m.Id==id));

        // Reordering and enabling are staged in the library screen. If dependency or
        // edition validation fails, restore all mutable state including errors.
        public void Apply(Library library)
        {
            var missing=Missing(library).ToArray();
            Json.Check(missing.Length==0,L.F("These mods of the profile are not installed: {0}", string.Join(", ",missing)));
            var original=library.All;
            var active=original.Where(m=>m.Enabled).ToList();
            var edition=library.Edition;
            try
            {
                var index=Order.Select((id,i)=>new {id,i}).ToDictionary(x=>x.id,x=>x.i);
                library.All=original.OrderBy(m=>index.TryGetValue(m.Id,out var i)?i:int.MaxValue).ToList();
                foreach (var mod in library.All) mod.Enabled=Enabled.Contains(mod.Id);
                library.Edition=Edition;
                library.Resolve();
                var bad=library.All.FirstOrDefault(m=>m.Enabled && !m.Valid);
                if(bad!=null) throw new InvalidDataException(bad.Title+": "+bad.Errors.First());
            }
            catch
            {
                library.Edition=edition;
                library.All=original;
                foreach(var m in original) m.Enabled=active.Contains(m);
                library.Resolve();
                throw;
            }
        }

        public static List<ModPreset> List(Workspace ws,out int invalid)
        {
            var items=new List<ModPreset>();
            invalid=0;
            Safe.Direct(ws.Profiles);
            if(!Directory.Exists(ws.Profiles)) return items;
            foreach(var path in Directory.EnumerateFiles(ws.Profiles,"*.json"))
            {
                try {items.Add(new ModPreset(Safe.Read(path),path));}
                catch(Exception error) when(error is IOException || error is InvalidDataException ||
                    error is UnauthorizedAccessException || error is ArgumentException) {++invalid;}
            }
            return items.OrderBy(p=>p.Title,StringComparer.OrdinalIgnoreCase).ToList();
        }

        public ModPreset Save(Workspace ws)
        {
            Json.Check(!List(ws,out _).Any(p=>string.Equals(p.Title,Title,StringComparison.OrdinalIgnoreCase)),
                L.T("There is already a profile with that name. Choose another one or archive the old one."));
            var file=Safe.Below(ws.Profiles,Safe.Stamp()+".json");
            Safe.New(file,Json.Utf8.GetBytes(Original));
            return new ModPreset(Original,file);
        }
        public void Archive(Workspace ws)
        {
            Json.Check(PathName!=null && Path.GetDirectoryName(PathName)==ws.Profiles && Safe.Read(PathName)==Original,
                L.T("The file changed outside this program. Reload before saving."));
            var archive=Safe.Below(ws.Backups,"Perfiles");
            Safe.Ensure(archive);
            File.Move(PathName,Safe.Below(archive,Safe.Stamp()+".json"));
        }
    }
}
