using System.IO;

namespace USMProject {
// Resolve existing installations without merging or moving player data.
internal static class ProjectPaths {
    static string Select(string current, string previous) {
        return !Directory.Exists(current) && Directory.Exists(previous) ? previous : current;
    }
    internal static string Profile(string root) {
        return Select(Path.Combine(root,"USMProject"),Path.Combine(root,"OpenUSM"));
    }
    internal static string Mods(string root) {
        return Select(Path.Combine(root,"USMProject","mods"),Path.Combine(root,"openusm","mods"));
    }
}
}
