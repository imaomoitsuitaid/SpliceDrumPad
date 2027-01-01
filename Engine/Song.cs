using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using OpenUtau.Api;
using OpenUtau.Core;
using OpenUtau.Core.Format;
using OpenUtau.Core.Ustx;

namespace UtauTrack {
    /// <summary>What the plug-in wants sung, as it sends it.</summary>
    sealed class Song {
        public int seq { get; set; }
        public string singer { get; set; } = "";
        public string phonemizer { get; set; } = "";        // empty: chosen by the voice
        public string color { get; set; } = "";             // voice colour
        public double bpm { get; set; } = 120;
        public double playhead { get; set; }                // seconds; what comes next is sung first
        public double vibrato { get; set; }                 // 0..100
        public double gender { get; set; }                  // -100..100
        public double breath { get; set; }                  // 0..100
        public double glide { get; set; } = 80;             // ms from one pitch to the next
        public bool force { get; set; }                     // send everything again
        public Note[] notes { get; set; } = Array.Empty<Note>();

        public sealed class Note {
            public double s { get; set; }                   // start, end: seconds in the project
            public double e { get; set; }
            public int p { get; set; }                      // MIDI pitch
            public int v { get; set; } = 100;               // velocity
            public string l { get; set; } = "";             // lyric
        }

        /// <summary>Room before the song, so that a consonant before the first note has a place.</summary>
        public const double LeadSeconds = 4;

        public static Song Parse(JsonElement json) => json.Deserialize<Song>()!;

        /// <summary>The OpenUtau project: one track, one part. Times are seconds in the DAW, so a changing tempo there is right by itself.</summary>
        public UProject Build(USinger voice, out UVoicePart part, out UNote[] order) {
            var project = Ustx.Create();
            project.tempos = new List<UTempo> { new UTempo(0, Math.Clamp(bpm, 20, 600)) };
            var track = new UTrack(project) { TrackNo = 0 };
            project.tracks = new List<UTrack> { track };
            track.Singer = voice;
            track.Phonemizer = Voices.Phonemizer(voice, phonemizer);
            // OpenUtau's own choice of renderer, by the kind of voice
            track.RendererSettings = new URenderSettings();

            double ticks = project.tempos[0].bpm / 60 * 480;
            int Tick(double seconds) => (int)Math.Round((seconds + LeadSeconds) * ticks);
            part = new UVoicePart { trackNo = 0, position = 0 };
            order = new UNote[notes.Length];
            for (int i = 0; i < notes.Length; i++) {
                var n = notes[i];
                int start = Tick(n.s);
                var note = project.CreateNote(n.p, start, Math.Max(15, Tick(n.e) - start));
                note.lyric = n.l;
                foreach (var point in note.pitch.data) {
                    point.X = (float)(point == note.pitch.data[0] ? -glide / 2 : glide / 2);
                }
                double ms = (n.e - n.s) * 1000;
                if (vibrato > 0 && ms >= 300) {
                    note.vibrato.length = (float)Math.Clamp(100 - 20000 / ms, 30, 75);      // the first 200 ms at least stay straight
                    note.vibrato.depth = (float)(vibrato * 0.8);
                    note.vibrato.@in = 25;
                    note.vibrato.@out = 10;
                }
                order[i] = note;
                part.notes.Add(note);
            }
            part.duration = (notes.Length == 0 ? 0 : order.Max(n => n.End)) + 480 * 4;
            project.parts = new List<UPart> { part };
            project.Validate(new ValidateOptions { SkipPhonemizer = true, SkipPhoneme = true });     // the voice colours become known here

            for (int i = 0; i < order.Length; i++) {
                Set(project, track, order[i], Ustx.VOL, notes[i].v);
                Set(project, track, order[i], Ustx.GEN, gender);
                Set(project, track, order[i], Ustx.BRE, breath);
                if (color.Length > 0) Set(project, track, order[i], Ustx.CLR, Array.IndexOf(Voices.Colors(voice), color));
            }
            if (gender != 0) Curve(project, part, Ustx.GENC, (int)gender);
            if (breath != 0) Curve(project, part, Ustx.BREC, (int)breath);
            return project;
        }

        static void Set(UProject project, UTrack track, UNote note, string name, double value) {
            if (!track.TryGetExpDescriptor(project, name, out var d) || value < d.min || value > d.max || value == d.CustomDefaultValue) return;
            // for every sound the note may turn into; how many is not known before the phonemizer has run
            for (int i = 0; i < 8; i++) note.phonemeExpressions.Add(new UExpression(d) { index = i, value = (float)value });
        }

        static void Curve(UProject project, UVoicePart part, string name, int value) {
            if (!project.expressions.TryGetValue(name, out var d)) return;
            var curve = new UCurve(d);
            curve.xs.AddRange(new[] { 0, part.duration });
            curve.ys.AddRange(new[] { value, value });
            part.curves.Add(curve);
        }
    }

    static class Voices {
        /// <summary>The full type names for "automatic", best first. Presamp reads VCV, CVVC and plain CV voices alike.</summary>
        static readonly string[] classic = { "OpenUtau.Plugin.Builtin.JapanesePresampPhonemizer", "OpenUtau.Core.DefaultPhonemizer" };

        public static Phonemizer Phonemizer(USinger voice, string wanted) {
            var names = new List<string?> { wanted, voice.DefaultPhonemizer };
            names.AddRange(voice.SingerType switch {
                USingerType.DiffSinger => new[] { "OpenUtau.Core.DiffSinger.DiffSingerJapanesePhonemizer", "OpenUtau.Core.DiffSinger.DiffSingerPhonemizer" },
                USingerType.Voicevox => new[] { "OpenUtau.Core.Voicevox.SimpleVoicevoxPhonemizer" },
                USingerType.Enunu => new[] { "OpenUtau.Core.Enunu.EnunuPhonemizer" },
                _ => classic,
            });
            foreach (var name in names) {
                if (!string.IsNullOrEmpty(name) && PhonemizerFactory.Get(name) is PhonemizerFactory f) return f.Create();
            }
            return PhonemizerFactory.Get(typeof(DefaultPhonemizer)).Create();
        }

        /// <summary>A pitch that prefix.map leaves out would be silent: it takes the samples of its nearest neighbour.</summary>
        public static void FillGaps(USinger voice) {
            if (voice.SingerType != USingerType.Classic || voice.Subbanks == null) return;
            foreach (var color in voice.Subbanks.GroupBy(s => s.Color ?? "")) {
                var there = color.SelectMany(s => s.toneSet.Select(tone => (tone, bank: s))).ToArray();
                if (there.Length == 0) continue;
                for (int tone = 24; tone <= 107; tone++) {
                    if (there.Any(t => t.tone == tone)) continue;
                    there.OrderBy(t => Math.Abs(t.tone - tone)).ThenByDescending(t => t.tone).First().bank.toneSet.Add(tone);
                }
            }
        }

        public static string[] Colors(USinger voice) => voice.Subbanks == null ? Array.Empty<string>()
            : voice.Subbanks.Select(s => s.Color ?? "").Distinct().OrderBy(c => c, StringComparer.Ordinal).ToArray();
    }
}
