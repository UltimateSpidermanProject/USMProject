// NATIVE. The texts of the program are written in English in the code; Gui/LangTable.cs has the other languages, one row per text.
using System;
using System.Collections.Generic;
using System.Linq;

namespace UsmModTool
{
    internal static partial class L
    {
        internal static readonly string[] Codes = { "en", "es", "de", "fr", "it" };
        internal static readonly string[] Names = { "English", "Español", "Deutsch", "Français", "Italiano" };
        static readonly Dictionary<string, string[]> rows, samples;
        // In a constructor: the order of static fields between two files of one class is not defined.
        static L() { rows = Table.ToDictionary(r => r[0]); samples = new Dictionary<string,string[]>(StringComparer.OrdinalIgnoreCase);
            foreach (var row in Samples) { samples[row[0]]=row; samples[row[1]]=row; } }
        /// <summary>Texts the code asked for that have no row. The self-test fails when there is one.</summary>
        internal static readonly HashSet<string> Missing = new HashSet<string>();
        static int at;
        internal static string Code { get => Codes[at]; set => at = Math.Max(0, Array.IndexOf(Codes, value)); }

        internal static string T(string english)
        {
            if (rows.TryGetValue(english, out var r)) return r[at];
            lock (Missing) Missing.Add(english);
            return english;
        }
        internal static string F(string english, params object[] values) => string.Format(T(english), values);
        /// <summary>The names and descriptions of the bundled examples, from the current manifests or earlier Spanish names.</summary>
        internal static string Sample(string spanish) => samples.TryGetValue(spanish, out var r) ? r[at] : spanish;

        /// <summary>Rows with a column missing or with different {0} in some language.</summary>
        internal static IEnumerable<string> Broken()
        {
            string Marks(string s) => string.Concat(Enumerable.Range(0, 6).Select(i => s.Contains("{" + i + "}") ? "1" : "0"));
            return Table.Concat(Samples).Where(r => r.Length != Codes.Length || r.Any(string.IsNullOrWhiteSpace) || r.Any(x => Marks(x) != Marks(r[0]))).Select(r => r[0]);
        }
    }
}
