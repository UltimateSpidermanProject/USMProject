// NATIVE. What the window remembers. It is not part of a mod, of a profile or of mods.json: the game never reads it.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Obj = System.Collections.Generic.Dictionary<string, object>;

namespace UsmModTool
{
    internal sealed class Settings
    {
        readonly string file;
        readonly Dictionary<string, string> values = new Dictionary<string, string>();
        internal Settings(string path)
        {
            file = path;
            try
            {
                if (File.Exists(file)) foreach (var x in Json.Parse(Safe.Read(file))) if (x.Value is string s) values[x.Key] = s;
            }
            catch (Exception e) when (e is IOException || e is InvalidDataException || e is UnauthorizedAccessException) { }
        }
        internal string this[string key]
        {
            get => values.TryGetValue(key, out var v) ? v : "";
            set
            {
                if (this[key] == value) return;
                values[key] = value;
                try
                {
                    Safe.Ensure(Path.GetDirectoryName(file));
                    var part = file + "." + Safe.Stamp() + ".tmp";
                    Safe.New(part, Json.Utf8.GetBytes(Json.Pretty(values.ToDictionary(x => x.Key, x => (object)x.Value))));
                    if (File.Exists(file)) File.Replace(part, file, null); else File.Move(part, file);
                }
                // The program works the same without remembering a preference.
                catch (Exception e) when (e is IOException || e is InvalidDataException || e is UnauthorizedAccessException) { }
            }
        }
    }
}
