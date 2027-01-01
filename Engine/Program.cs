using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using OpenUtau.Api;
using OpenUtau.Classic;
using OpenUtau.Core;
using OpenUtau.Core.Render;
using OpenUtau.Core.Ustx;
using Serilog;

namespace UtauTrack {
    /// <summary>
    /// Sings for one plug-in: UtauTrackEngine &lt;port&gt; &lt;token&gt;. Ends when the plug-in closes the connection.
    /// </summary>
    static class Program {
        static Link link = null!;
        static MainThread main = null!;
        static readonly AutoResetEvent newSong = new AutoResetEvent(false);
        static readonly object gate = new object();
        static Song? next;
        static CancellationTokenSource current = new CancellationTokenSource();
        static readonly HashSet<ulong> sent = new HashSet<ulong>();             // what the plug-in has; it forgets nothing by itself

        static int Main(string[] args) {
            Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);      // Shift-JIS voices
            AppDomain.CurrentDomain.UnhandledException += (_, e) => Log.Fatal(e.ExceptionObject as Exception, "Crashed");
            TakeOverPreferences();
            Log.Logger = new LoggerConfiguration().MinimumLevel.Information()
                .WriteTo.Sink(new FileLog(Path.Combine(PathManager.Inst.LogsPath, $"engine-{Environment.ProcessId}.txt")))
                .CreateLogger();
            link = new Link(int.Parse(args[0]), args[1]);

            main = new MainThread();
            ToolsManager.Inst.Initialize();
            DocManager.Inst.Initialize(Thread.CurrentThread, main);
            DocManager.Inst.PostOnUIThread = main.Post;
            SingerManager.Inst.Initialize();
            SendVoices();
            ThreadPool.QueueUserWorkItem(_ => CleanCache());

            new Thread(Listen) { IsBackground = true, Name = "listen" }.Start();
            new Thread(Sing) { IsBackground = true, Name = "sing" }.Start();
            main.Run();
            return 0;
        }

        /// <summary>The user's OpenUtau settings (where voices are, renderer), as a copy. Their file is never written.</summary>
        static void TakeOverPreferences() {
            var mine = PathManager.Inst.PrefsFilePath;
            try {
                var theirs = Path.Combine(PathManager.Inst.UserPath, "prefs.json");
                var installed = Path.Combine(Path.GetDirectoryName(mine)!, "prefs.json");
                if (!File.Exists(theirs)) return;
                var temporary = mine + "." + Environment.ProcessId;
                File.Copy(theirs, temporary, true);
                File.Move(temporary, installed, true);
            } catch (Exception e) when (e is IOException or UnauthorizedAccessException) {
                // another engine is reading it right now: then it is there
            }
        }

        /// <summary>Sung phrases that were not needed for a month.</summary>
        static void CleanCache() {
            foreach (var file in Directory.EnumerateFiles(PathManager.Inst.CachePath)) {
                try {
                    if (File.GetLastAccessTime(file) < DateTime.Now.AddDays(-30) && File.GetLastWriteTime(file) < DateTime.Now.AddDays(-30)) File.Delete(file);
                } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }
        }

        static void SendVoices() {
            string? Picture(USinger s) => string.IsNullOrEmpty(s.Avatar) || !File.Exists(s.Avatar) ? null : s.Avatar;
            link.Send(new {
                type = "voices",
                voices = SingerManager.Inst.Singers.Values.Where(s => s.Found)
                    .Select(s => new { id = s.Id, name = s.LocalizedName ?? s.Name ?? s.Id, kind = s.SingerType.ToString(), picture = Picture(s), colors = Voices.Colors(s) })
                    .OrderBy(s => s.name, StringComparer.CurrentCulture).ToArray(),
                phonemizers = PhonemizerFactory.GetAll()
                    .Select(f => new { id = f.type.FullName, name = f.name, tag = f.tag, language = f.language ?? "" }).ToArray(),
                folder = PathManager.Inst.SingersPath,
            });
        }

        static void Listen() {
            while (link.Receive() is JsonDocument message) {
                using (message) {
                    switch (message.RootElement.GetProperty("type").GetString()) {
                        case "song":
                            lock (gate) {
                                next = Song.Parse(message.RootElement);
                                current.Cancel();
                            }
                            newSong.Set();
                            break;
                        case "rescan":
                            main.Post(() => { SingerManager.Inst.SearchAllSingers(); SendVoices(); });
                            break;
                    }
                }
            }
            Environment.Exit(0);
        }

        static void Sing() {
            while (true) {
                newSong.WaitOne();
                Song song;
                CancellationTokenSource stop;
                lock (gate) {
                    if (next == null) continue;
                    song = next;
                    next = null;
                    current = stop = new CancellationTokenSource();
                }
                try {
                    Sing(song, stop);
                } catch (Exception) when (stop.IsCancellationRequested) {
                    // a newer song is waiting
                } catch (Exception e) {
                    Log.Error(e, "Could not sing");
                    link.Send(new { type = "error", song.seq, message = Innermost(e).Message });
                }
            }
        }

        static Exception Innermost(Exception e) => e.InnerException == null ? e : Innermost(e.InnerException);

        static void Sing(Song song, CancellationTokenSource stop) {
            if (song.force) sent.Clear();
            var voice = SingerManager.Inst.GetSinger(song.singer);
            if (voice == null || song.notes.Length == 0) {
                sent.Clear();
                link.Send(new { type = "plan", song.seq, phrases = Array.Empty<object>(), bad = Array.Empty<int>(), missing = song.singer.Length > 0 && voice == null });
                return;
            }
            voice.EnsureLoaded();
            if (!voice.Loaded) throw new Exception("この音源は読み込めませんでした");
            if (voice.SingerType == USingerType.Classic && voice.Otos.Count == 0) throw new Exception("この音源のフォルダーには、歌える音がありません");
            Voices.FillGaps(voice);

            UProject project = null!;
            UVoicePart part = null!;
            UNote[] order = null!;
            OnMain(() => {
                project = song.Build(voice, out part, out order);
                DocManager.Inst.ExecuteCmd(new LoadProjectNotification(project));
                project.ValidateFull();
            });
            while (!part.PhonemesUpToDate) {
                if (stop.Token.WaitHandle.WaitOne(3)) return;
            }
            OnMain(() => { });      // the phrases are asked for in the step that brings the phonemes
            if (!part.WaitPhraseSource(TimeSpan.FromSeconds(60))) throw new TimeoutException("phrases");
            if (stop.IsCancellationRequested) return;
            var phrases = part.GetRenderRequest().phrases;

            var bad = new HashSet<int>();
            var numbers = new Dictionary<UNote, int>();
            for (int i = 0; i < order.Length; i++) numbers[order[i]] = i;
            foreach (var p in part.phonemes) {
                if (p.Error && p.Parent != null && numbers.TryGetValue(p.Parent, out int i)) bad.Add(i);
            }

            var plan = phrases.Select(p => {
                var l = p.renderer.Layout(p);
                return (phrase: p, start: (l.positionMs - l.leadingMs) / 1000 - Song.LeadSeconds, length: l.estimatedLengthMs / 1000);
            }).ToArray();
            link.Send(new {
                type = "plan", song.seq, bad = bad.OrderBy(i => i).ToArray(), missing = false,
                phonemizer = project.tracks[0].Phonemizer.Name, renderer = project.tracks[0].RendererSettings.renderer,
                phrases = plan.Select(p => new { hash = p.phrase.hash.ToString("x16"), p.start, p.length }).ToArray(),
            });

            sent.IntersectWith(plan.Select(p => p.phrase.hash));        // the plug-in keeps only what is in the plan

            // what is about to be heard first
            var todo = plan.Where(p => !sent.Contains(p.phrase.hash))
                .OrderBy(p => p.start + p.length < song.playhead ? 1 : 0).ThenBy(p => p.start).ToArray();
            var progress = new Progress(1);
            foreach (var p in todo) {
                if (stop.IsCancellationRequested) return;
                if (sent.Contains(p.phrase.hash)) continue;
                var result = p.phrase.renderer.Render(p.phrase, progress, 0, stop, true).GetAwaiter().GetResult();
                if (stop.IsCancellationRequested) return;
                link.SendAudio(p.phrase.hash, result?.samples ?? Array.Empty<float>());
                sent.Add(p.phrase.hash);
            }
            link.Send(new { type = "done", song.seq });
        }

        static void OnMain(Action action) {
            using var done = new ManualResetEventSlim();
            Exception? error = null;
            main.Post(() => {
                try {
                    action();
                } catch (Exception e) {
                    error = e;
                } finally {
                    done.Set();
                }
            });
            done.Wait();
            if (error != null) throw new Exception(error.Message, error);
        }
    }

    sealed class FileLog : Serilog.Core.ILogEventSink {
        readonly StreamWriter file;
        public FileLog(string path) {
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            foreach (var old in Directory.GetFiles(Path.GetDirectoryName(path)!, "engine-*.txt")) {
                try { if (File.GetLastWriteTime(old) < DateTime.Now.AddDays(-3)) File.Delete(old); } catch (IOException) { }
            }
            file = new StreamWriter(path) { AutoFlush = true };
        }
        public void Emit(Serilog.Events.LogEvent e) {
            lock (file) {
                file.WriteLine($"{e.Timestamp:HH:mm:ss.fff} {e.Level} {e.RenderMessage()}");
                if (e.Exception != null) file.WriteLine(e.Exception);
            }
        }
    }
}
