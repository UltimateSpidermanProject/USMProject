// TexMod imports stay in the normal New mod editor until the user creates them.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

namespace UsmModTool.Gui
{
    internal sealed partial class Shell
    {
        // Queue paths, not unpacked files. Only one bundle is in memory for review.
        readonly Queue<string> texFiles = new Queue<string>();
        CancellationTokenSource texJob;
        TexModIndex texIndex;
        string texRoot;

        internal bool TexModBusy => texJob != null;
        internal int TexModWaiting => Math.Max(0, texFiles.Count - (TexModBusy ? 1 : 0));
        internal string TexModProgress { get; private set; }
        internal bool DraftStarted => !Draft.Blank || Draft.Wear != 0 || Draft.Edition != 0 || Draft.Type != "texture";

        void TexProgress(string value)
        {
            TexModProgress = value;
            if (!IsDisposed && Current is CreatePage page) page.RefreshProgress();
        }

        internal void CancelTexMods()
        {
            texFiles.Clear();
            var job = texJob;
            texJob = null;
            job?.Cancel();
            if (!IsDisposed && Current is CreatePage page) page.Renew();
        }

        void TexModGameChanged()
        {
            texIndex = null;
            texRoot = null;
            // Leave the path at the head of the queue for the new installation.
            var job = texJob;
            texJob = null;
            job?.Cancel();
            if (job != null) NextTexMod();
        }

        internal void QueueTexMods(IEnumerable<string> paths)
        {
            foreach (var path in paths)
                if (!texFiles.Contains(path, StringComparer.OrdinalIgnoreCase)) texFiles.Enqueue(path);
            if (texFiles.Count == 0) return;
            Go(Place.Create);
            if (DraftStarted) Say(L.T("Finish or clear the current draft to review the next TexMod file."));
            else NextTexMod();
        }

        async Task<TexModIndex> ReadTextureIndex(CancellationTokenSource job)
        {
            var root = Ws.Game;
            if (!string.Equals(texRoot, root, StringComparison.OrdinalIgnoreCase)) texIndex = null;
            if (texIndex != null) return texIndex;
            var token = job.Token;
            if (string.IsNullOrWhiteSpace(root) || !Directory.Exists(Path.Combine(root, @"Data\packs\pc")))
            {
                Say(L.T("Choose a game folder for automatic matching or enter the texture targets below."));
                return null;
            }
            IProgress<(int done, int total)> progress = new Progress<(int done, int total)>(p =>
            {
                if (texJob == job && !IsDisposed)
                    TexProgress(L.F("Indexing game textures… {0} / {1}", p.done, p.total));
            });
            try
            {
                var index = await Task.Run(() => TexModIndex.Scan(root, (n, total) =>
                {
                    if (!token.IsCancellationRequested && (n <= 1 || n == total || n % Math.Max(1, total / 100) == 0))
                        progress.Report((n, total));
                }, token), token);
                token.ThrowIfCancellationRequested();
                texRoot = root;
                return texIndex = index;
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException || e is InvalidDataException || e is Core.ToolException)
            {
                token.ThrowIfCancellationRequested();
                Log(e.Message);
                Say(L.T("Texture indexing failed. You can still assign targets manually."));
                return null;
            }
        }

        internal async void NextTexMod()
        {
            if (TexModBusy || DraftStarted || texFiles.Count == 0 || IsDisposed) return;
            var original = Draft;
            using (var job = new CancellationTokenSource())
            {
                texJob = job;
                var token = job.Token;
                try
                {
                    while (texFiles.Count != 0 && Draft == original && !DraftStarted)
                    {
                        var path = texFiles.Peek();
                        TexModProgress = L.F("Reading {0}…", Path.GetFileName(path));
                        if (Current is CreatePage page) page.Renew();
                        try
                        {
                            var bundle = await Task.Run(() => TexMod.Load(path, token), token);
                            token.ThrowIfCancellationRequested();
                            var index = await ReadTextureIndex(job);
                            token.ThrowIfCancellationRequested();
                            var ready = await Task.Run(() => TexMod.Prepare(bundle, index), token);
                            token.ThrowIfCancellationRequested();
                            // Other pages can add a file while the index is being built.
                            if (Draft != original || DraftStarted) break;
                            if (Where != Place.Create) Say(TexMod.Summary(ready, Data, out _), L.T("New mod"), () => Go(Place.Create));
                            texFiles.Dequeue();
                            Draft = ready;
                            break;
                        }
                        catch (Exception e) when (!token.IsCancellationRequested && !(e is OutOfMemoryException))
                        {
                            texFiles.Dequeue();
                            Fail(new InvalidDataException(Path.GetFileName(path) + " — " + e.Message, e));
                        }
                    }
                }
                catch (Exception e) when (token.IsCancellationRequested && !(e is OutOfMemoryException)) { }
                finally
                {
                    if (texJob == job)
                    {
                        texJob = null;
                        if (!IsDisposed && Current is CreatePage page) page.Renew();
                    }
                }
            }
        }
    }
}
