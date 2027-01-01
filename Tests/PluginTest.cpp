// Checks the plug-in without a DAW: names, timing, tempo following, export, editor.
//   PluginTest <work folder> [screenshot.png] [folder with real samples]
#include "PluginEditor.h"
#include <cstdio>
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << std::endl; if (! ok) ++failures; }

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

// ---- synthetic sounds ----
static juce::AudioBuffer<float> hitSound (double sr, double seconds, double decay, float freq, bool noise)
{
    juce::AudioBuffer<float> b (1, (int) (sr * seconds));
    juce::Random r (5);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        b.setSample (0, i, (float) (std::exp (-t / decay) * 0.8 * (noise ? r.nextFloat() * 2.0f - 1.0f : std::cos (6.28318 * freq * t))));
    }
    return b;
}

static juce::AudioBuffer<float> loopSound (double sr, double bpm, int steps, const juce::Array<int>& at)
{
    juce::AudioBuffer<float> b (1, (int) std::round (steps * 15.0 / bpm * sr));
    b.clear();
    const auto h = hitSound (sr, 0.12, 0.02, 900.0f, true);
    for (int s : at)
    {
        const int pos = (int) std::round (s * 15.0 / bpm * sr);
        b.addFrom (0, pos, h, 0, 0, juce::jmin (h.getNumSamples(), b.getNumSamples() - pos));
    }
    return b;
}

static juce::File put (const juce::File& root, const juce::String& rel, const juce::AudioBuffer<float>& b, double sr)
{
    const auto f = root.getChildFile (rel);
    juce::AudioBuffer<float> st (2, b.getNumSamples());
    for (int c = 0; c < 2; ++c) st.copyFrom (c, 0, b, 0, 0, b.getNumSamples());
    writeWav (f, st, sr);
    return f;
}

static juce::Array<int> onsets (const juce::AudioBuffer<float>& b, double sr, float threshold = 0.12f)
{
    juce::Array<int> out;
    int quietUntil = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (i >= quietUntil && std::abs (b.getSample (0, i)) > threshold)
        {
            out.add (i);
            quietUntil = i + (int) (sr * 0.05);
        }
    return out;
}

struct Head : public juce::AudioPlayHead
{
    double ppq = 0, bpm = 120; bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        return p;
    }
};

// Plays through processBlock like a DAW, with uneven block sizes.
static juce::AudioBuffer<float> play (SpliceDrumPadProcessor& p, double sr, double bpm, double startPpq, double seconds, const juce::MidiMessageSequence* midi = nullptr)
{
    Head head; head.bpm = bpm; head.playing = true;
    p.setPlayHead (&head);
    p.prepareToPlay (sr, 1024);
    juce::AudioBuffer<float> out (2, (int) (seconds * sr));
    out.clear();
    juce::Random r (3);
    for (int i = 0; i < out.getNumSamples();)
    {
        const int n = juce::jmin (r.nextInt ({ 33, 1024 }), out.getNumSamples() - i);
        head.ppq = startPpq + i * bpm / 60.0 / sr;
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, i, n);
        juce::MidiBuffer m;
        if (midi != nullptr)
            for (auto* e : *midi)
            {
                const auto at = (int) std::floor (e->message.getTimeStamp() / 960.0 * 60.0 / bpm * sr + 0.5) - i;
                if (at >= 0 && at < n) m.addEvent (e->message, at);
            }
        p.processBlock (part, m);
        i += n;
    }
    p.setPlayHead (nullptr);
    return out;
}

static float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    float d = 0;
    for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i) d = juce::jmax (d, std::abs (a.getSample (0, i) - b.getSample (0, i)));
    return d;
}

static void testNames()
{
    struct N { const char* path; double secs; Kind kind; bool loop; };
    // file names as Splice delivers them
    const N list[] = {
        { "Chip Drums 2/Hihats/BULLYFINGER_hihat_oneshot_chiptune_video_game_23.wav", 0.2, Kind::hat, false },
        { "Chip Drums 2/Kicks/BULLYFINGER_kick_oneshot_chiptune_video_game_47.wav", 0.7, Kind::kick, false },
        { "Chip Drums 2/Snares/BULLYFINGER_noise_snare_oneshot_chiptune_video_game_21.wav", 0.3, Kind::snare, false },
        { "Cookin Kicks/Cookin_Kicks/DBM_CK_KICK_25.wav", 0.2, Kind::kick, false },
        { "Brooklyn Breaks/Loops/Grooves/SO_BR_120_drum_loop_perc_birch.wav", 16.0, Kind::topLoop, true },
        { "Chiptune/SM_White_Label_-_Chiptune_-_Wav/drum_loops/ct_drm128_noisey_top.wav", 7.5, Kind::topLoop, true },
        { "Chiptune/SM_White_Label_-_Chiptune_-_Wav/drum_loops/ct_drm128_teezy_ful.wav", 7.5, Kind::drumLoop, true },
        { "D&amp;B DNA/Prime_Loops_-_D_B_DNA/Drum_Loops/Bpm170_Gentle_Rides.wav", 2.8, Kind::topLoop, true },
        { "D&amp;B DNA/Prime_Loops_-_D_B_DNA/Drum_Loops/Bpm172_Holde_Drums.wav", 2.8, Kind::drumLoop, true },
        { "Deep Percussion/Loops/Perc_Loops/SS_DE_180_perc_loop_green_fatick.wav", 10.7, Kind::topLoop, true },
        { "DnB Drums/DnB_Drums_-_Zenhiser/_DNBDRUMS_-_Loops_-_Drum_Beats/007_c__Drum_Beat_170bpm_-_DNBDRUMS_Zenhiser.wav", 11.3, Kind::drumLoop, true },
        { "Drunken Kong/Drum_Hits/Kicks/16_AT_Drunken_Kong_-_Kick_G.wav", 1.0, Kind::kick, false },
        { "Epic Trance Drops/Epic_Trance_Drops_-_Zenhiser/ETD_-_Drum_Sounds_-_04_Snares/030_Snare_-_ETD_Zenhiser.wav", 0.3, Kind::snare, false },
        { "High & Tight/High___Tight__fixed_/Loops/DSC__110_drum_break_pulse_lofi.wav", 2.2, Kind::drumLoop, true },
        { "Ice Cream - Hyperpop/Function_Loops_-_Ice_Cream_-_Hyperpop/FL_HP_Drum_Loops/FL_HP_Jungle_Drum_Loop_Full_Fast_180.wav", 10.7, Kind::drumLoop, true },
        { "Indie Space Station/DrumPerc_One_Shots/Percussion/ORBIT_Perc_Triangle_Clean.wav", 4.8, Kind::perc, false },
        { "KJ Sawka The Basement Recordings Vol. 1/kj_sawka_br_vol_1_170_bpm_beat_folder/KJS_170bpm_Straight_Dnb_Beats/KJS_BR1_170bpm_2Bar_Straight_Dnb_1.wav", 2.8, Kind::drumLoop, true },
        { "Live Hip-Hop Drums/LiveHip-HopDrums_TL/Fills/85_NatalFill_TL_08.wav", 2.8, Kind::fill, true },
        { "Mat Zo's Mad Zoo Drums Vol. 1/MAT_ZO_sample_pack/MAT_ZO_drum_loops/MAT_ZO_drum_loop_80_172.wav", 5.6, Kind::drumLoop, true },
        { "Night Stream - Lofi Hip Hop/Function_Loops_-_Night_Stream_Lofi_Hiphop/FL_LOFI_Drum_One_Shots/FL_LOFI_Kit09_Kick_One_Shot.wav", 0.7, Kind::kick, false },
        { "Future House Music 2/Bass_Oneshots_G/Bass_09.wav", 1.9, Kind::other, false },
        { "EXPLORE - Surfing Pack 3/MUSIC_LOOPS/EXPLORE_CHORDS_2.wav", 26.0, Kind::other, true },
        { "Psystyle - Psytrance Vs. Rawstyle/Loops/Bass_Fills/PM_PS_150_Bass_Fill_Loop_Eater_F.wav", 0.8, Kind::other, false },
        { "Future Space/Effects/Sweeps/ORBIT_Sweep_Down_Glitter.wav", 12.0, Kind::fx, false },
        { "Nu-Skool Breaks/Demo_Kits/Kit_4_Enough__Dm_139BPM_/Kit_4_NSB_Rides_Loop_Dm_139.wav", 3.45, Kind::topLoop, true },
        { "Office Building/PaperRip_AP1.1262.wav", 1.4, Kind::other, false },
        { "Coastal Vibes Reggaeton with El Dusty/One_Shots/Fills/SO_CV_drum_fill_timbale_roll_filter_dub_echo.wav", 5.4, Kind::fill, false },
    };
    int bad = 0;
    for (auto& n : list)
    {
        const auto c = classify (n.path, n.secs);
        if (c.kind != n.kind || c.loop != n.loop) { ++bad; std::cout << "         " << n.path << " -> " << kindName (c.kind) << (c.loop ? " (loop)" : "") << std::endl; }
    }
    check (bad == 0, "kinds from " + juce::String ((int) std::size (list)) + " real file names (" + juce::String (bad) + " wrong)");
    check (tempoFromName ("MAT_ZO_drum_loop_80_172.wav") == 172 && tempoFromName ("ct_drm128_teezy_ful.wav") == 128 && tempoFromName ("007_c__Drum_Beat_170bpm_-_X.wav") == 170
           && tempoFromName ("Bpm129_Mixer_03.wav") == 129 && tempoFromName ("85_NatalFill_TL_08.wav") == 85 && tempoFromName ("BULLYFINGER_kick_47.wav") == 0, "tempo from file names");
    check (guessLoopSteps ("x_172.wav", 5.581) == 64 && guessLoopSteps ("x_172.wav", 2.791) == 32 && guessLoopSteps ("beat.wav", 1.846) == 16, "length of loops");
}

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);                  // nothing is lost if it crashes
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File work = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "test-work");
    work.deleteRecursively();
    const auto root = work.getChildFile ("packs");
    const double sr = 48000.0;
    {
        // What a DAW does: no library is handed over, and the memory is not clean (v1.0.0 crashed here).
        auto* room = ::operator new (sizeof (SpliceDrumPadProcessor), std::align_val_t (alignof (SpliceDrumPadProcessor)));
        std::memset (room, 0xcd, sizeof (SpliceDrumPadProcessor));
        auto* p = new (room) SpliceDrumPadProcessor();
        p->prepareToPlay (sr, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed.reset();
        p->~SpliceDrumPadProcessor();
        ::operator delete (room, std::align_val_t (alignof (SpliceDrumPadProcessor)));
        check (true, "starts the way a DAW starts it");
    }
    testNames();

    const auto kick  = put (root, "A/Kicks/a_kick_1.wav", hitSound (44100, 0.4, 0.08, 60, false), 44100);
    put (root, "A/Kicks/a_kick_2.wav", hitSound (44100, 0.4, 0.08, 80, false), 44100);
    const auto snare = put (root, "A/Snares/a_snare_wet.wav", hitSound (44100, 1.2, 0.25, 0, true), 44100);
    put (root, "A/Snares/a_snare_dry.wav", hitSound (48000, 0.2, 0.02, 0, true), 48000);
    put (root, "A/Snares/a_snare_mid.wav", hitSound (48000, 0.5, 0.07, 0, true), 48000);
    put (root, "A/Hats/a_hat_1.wav", hitSound (48000, 0.1, 0.01, 0, true), 48000);
    const juce::Array<int> loopHits { 0, 3, 4, 8, 10, 12, 15, 16, 20, 26, 28 };
    const auto loop = put (root, "B/drum_loops/b_drum_loop_full_150.wav", loopSound (44100, 150, 32, loopHits), 44100);
    root.getChildFile ("B/drum_loops/b_drum_loop_full_150.wav.asd").replaceWithText ("x");

    // ---- scan ----
    Library lib (work.getChildFile ("test.settings"));
    lib.setFolder (root);
    for (int i = 0; i < 200 && (lib.isScanning() || lib.items().empty()); ++i) pump (20);
    pump (100);
    check (lib.items().size() == 7, "scan finds the 7 sounds and skips .asd files (" + juce::String ((int) lib.items().size()) + ")");
    auto info = [&] (const juce::File& f) { auto* s = lib.find (f.getFullPathName()); jassert (s != nullptr); return *s; };
    check (! info (snare).isDry() && info (root.getChildFile ("A/Snares/a_snare_dry.wav")).isDry(), "dry and wet snares are told apart");
    lib.toggleFavourite (kick.getFullPathName());
    check (info (kick).favourite && Library (work.getChildFile ("test.settings")).isFavourite (kick.getFullPathName()) == false, "favourite is set");

    {
        // ---- fill: place, layers, cuts ----
        const auto phrase = put (root, "B/fills/b_drum_fill_176.wav", loopSound (44100, 176, 16, { 0, 2, 5, 8, 11, 12, 14 }), 44100);
        lib.rescan();
        for (int i = 0; i < 200 && (lib.isScanning() || lib.find (phrase.getFullPathName()) == nullptr); ++i) pump (20);
        const double bpm = 176.0, st = 15.0 / bpm * sr;
        const int f0 = firstLayer;
        auto at = [&] (const juce::AudioBuffer<float>& b, std::vector<double> want, const juce::String& what)
        {
            const auto on = onsets (b, sr);
            bool ok = on.size() == (int) want.size();
            for (int i = 0; ok && i < on.size(); ++i) ok = std::abs (on[i] - want[(size_t) i] * st) < sr * 0.0035;
            juce::String got; for (auto x : on) got << juce::String (x / st, 2) << " ";
            check (ok, what + (ok ? juce::String() : ": " + got));
        };
        SpliceDrumPadProcessor p (&lib);
        p.setTempo (bpm);
        p.setLaneSample (0, info (kick));
        p.edit ([] (Project& q) { for (auto& l : q.lanes) if (! l.loop) l.length = secondsToLength (0.04); for (int s = 0; s < 32; s += 4) q.pattern().steps[0][(size_t) s] = { 127, 1 }; q.fill().every = 2; });
        p.setLaneSample (f0, info (phrase));
        const auto& f = p.project().fill();
        check (p.project().sounds[1] && f.length == 16 && f.layers[0].cuts[16].part == 0 && f.layers[0].cuts[31].part == 15 && p.project().at (f0).loop, "the first fill sample sets the length");
        p.prepareToPlay (sr, 512);
        at (play (p, sr, bpm, 0.0, 34 * st / sr), { 0, 4, 8, 12, 16, 18, 21, 24, 27, 28, 30, 32 }, "the fill takes the last bar of two, the drums come back on the bar line");
        p.edit ([] (Project& q) { q.fill().stopDrums = false; });
        at (play (p, sr, bpm, 4.0, 16 * st / sr), { 0, 2, 4, 5, 8, 11, 12, 14 }, "drums underneath");
        p.edit ([] (Project& q) { q.fill().stopDrums = true; q.fill().length = 8; });
        at (play (p, sr, bpm, 4.0, 17 * st / sr), { 0, 4, 8, 11, 12, 14, 16 }, "a shorter fill keeps the end of the sample on the bar line");
        p.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; for (auto& x : c) x = {}; c[24] = { 100, 1, 8, false }; c[26] = { 100, 1, 8, false }; c[28] = { 100, 2, 0, false }; c[30] = { 100, 4, 0, false }; });
        {
            const auto b = play (p, sr, bpm, 6.0, 8 * st / sr);
            const auto on = onsets (b, sr);
            // (four in one 16th are closer together than onsets() can tell apart)
            check (on.size() >= 4 && std::abs (on[0]) < 200 && std::abs (on[1] - 2 * st) < 200 && std::abs (on[2] - 4 * st) < 200, "parts can be repeated and moved");
        }
        p.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; for (auto& x : c) x = {}; c[28] = { 127, 1, 8, false }; });
        const auto forward = play (p, sr, bpm, 7.0, st / sr);
        p.edit ([] (Project& q) { q.fill().layers[0].cuts[28].back = true; });
        auto backward = play (p, sr, bpm, 7.0, st / sr);
        {
            const int n = backward.getNumSamples();
            auto half = [n] (const juce::AudioBuffer<float>& b, bool second) { return b.getRMSLevel (0, second ? n / 2 : 0, n / 2); };
            check (half (forward, false) > 3 * half (forward, true) && half (backward, true) > 3 * half (backward, false), "a part backwards");
        }
        // layers
        p.edit ([] (Project& q) { q.fill().layers[0].cuts = plainCuts (true, 16, 8); });
        p.setLaneSample (f0 + 1, info (snare));
        check (! p.project().at (f0 + 1).loop && f.layers[1].cuts[24].vel > 0 && f.layers[1].cuts[25].vel == 0, "a one-shot plays once, at the start of the fill");
        juce::AudioBuffer<float> all, a, b;
        renderFill (*p.getSnapshot(), bpm, sr, -1, all); renderFill (*p.getSnapshot(), bpm, sr, 0, a); renderFill (*p.getSnapshot(), bpm, sr, 1, b);
        for (int c = 0; c < 2; ++c) a.addFrom (c, 0, b, c, 0, b.getNumSamples());
        check (b.getMagnitude (0, b.getNumSamples()) > 0.1f && difference (all, a) < 0.001f, "layers add up");
        p.edit ([] (Project& q) { q.at (firstLayer).mute = true; });
        renderFill (*p.getSnapshot(), bpm, sr, 0, a);
        check (a.getMagnitude (0, a.getNumSamples()) == 0.0f, "a layer can be muted");
        p.edit ([] (Project& q) { q.at (firstLayer).mute = false; });
        // the same as single items, mixed the way a DAW would
        bool fromPacks = true;
        auto mixItems = [&] (bool ofFill, int length, double tempo = 176.0)
        {
            const double bpm = tempo, st = 15.0 / tempo * sr;
            juce::AudioBuffer<float> mix (2, juce::roundToInt (length * st));
            mix.clear();
            for (auto& t : p.exportItems (ofFill)) for (auto& it : t.items)
            {
                const auto smp = loadSample (lib.formats, it.file);
                fromPacks = fromPacks && it.file.isAChildOf (root);
                const double dur = smp->audio.getNumSamples() / smp->rate;
                juce::AudioBuffer<float> src;               // the file as the DAW plays it: changed speed, or stretched
                if (it.loop) src = stretchLoop (*smp, juce::roundToInt (dur / it.rate * bpm / 15.0), bpm, sr, it.pitch, false)->audio;
                else
                {
                    const double inc = it.rate * smp->rate / sr;
                    src.setSize (2, (int) ((smp->audio.getNumSamples() - 1) / inc));
                    for (int c = 0; c < 2; ++c) for (int k = 0; k < src.getNumSamples(); ++k)
                    {
                        const double x = k * inc; const int at = (int) x; const float fr = (float) (x - at);
                        src.setSample (c, k, smp->audio.getSample (c, at) * (1 - fr) + smp->audio.getSample (c, juce::jmin (at + 1, smp->audio.getNumSamples() - 1)) * fr);
                    }
                }
                const int from = juce::roundToInt (it.qn * 4 * st), n = juce::roundToInt (it.seconds * sr), off = juce::roundToInt (it.offset / it.rate * sr);
                for (int k = 0; k < n && from + k < mix.getNumSamples(); ++k)
                {
                    const int at = it.reversed ? off + n - 1 - k : off + k;
                    float down = it.fadeOut > 0 ? (float) juce::jlimit (0.0, 1.0, (it.seconds - k / sr) / it.fadeOut) : 1.0f;
                    down *= down * (3.0f - 2.0f * down);
                    if (it.loop || at < src.getNumSamples())
                        for (int c = 0; c < 2; ++c)
                            mix.addSample (c, from + k, src.getSample (c, at % src.getNumSamples()) * it.gain * t.gain * juce::jmin (1.0f, c == 0 ? 1.0f - t.pan : 1.0f + t.pan)
                                                          * (it.fadeIn ? juce::jmin (1.0f, (float) k / (0.0015f * (float) sr)) : 1.0f) * down);
                }
            }
            return mix;
        };
        auto sameSound = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y, int hop = 480)
        {
            float worst = 0;
            for (int i = 0; i + hop <= juce::jmin (x.getNumSamples(), y.getNumSamples()); i += hop) worst = juce::jmax (worst, std::abs (x.getRMSLevel (0, i, hop) - y.getRMSLevel (0, i, hop)));
            return worst;
        };
        p.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; c = plainCuts (true, 16, 8); c[26] = c[25]; c[28].roll = 4; c[29].back = true; c[31].part = 2; c[30].vel = 60; });
        renderFill (*p.getSnapshot(), bpm, sr, -1, all);
        // (each layer alone: the test sounds are the same noise, together one sample more or less changes the level)
        float diff = 0;
        for (int l : { 1, 0 })
        {
            p.edit ([l] (Project& q) { q.at (firstLayer + l).mute = true; q.at (firstLayer + 1 - l).mute = false; });
            renderFill (*p.getSnapshot(), bpm, sr, -1, all);
            diff = juce::jmax (diff, sameSound (mixItems (true, 8), all));
        }
        p.edit ([] (Project& q) { q.at (firstLayer).mute = q.at (firstLayer + 1).mute = false; });
        check (diff < 0.05f, "fill as items sounds the same (level differs by at most " + juce::String (diff, 3) + ")");
        {
            const auto t = p.exportItems (true);
            check (t.size() == 2 && t[1].items.size() == 1 && t[0].items.size() == 10, "a track per layer, an item per cut (" + juce::String ((int) t[0].items.size()) + ")");
        }
        p.setLaneSample (6, info (loop));
        p.setLaneSample (1, info (snare));
        p.edit ([] (Project& q)
        {
            q.lanes[1].length = secondsToLength (0.2); q.lanes[1].pan = 0.3f; q.lanes[1].volume = -3.0f; q.lanes[1].pitch = 2.0f; q.swing = 0.5f;
            for (int i : { 4, 5, 12, 20, 28 }) q.pattern().steps[1][(size_t) i] = { 100, (juce::uint8) (i == 12 ? 3 : 1) };
            q.pattern().steps[6][9] = {}; q.pattern().steps[6][20].vel = 60;
        });
        auto eachLane = [&] (double tempo)
        {
            float worst = 0;
            for (int only : { 0, 1, 6 })
            {
                p.edit ([only] (Project& q) { for (int i : { 0, 1, 6 }) q.lanes[(size_t) i].mute = i != only; });
                renderPattern (*p.getSnapshot(), tempo, sr, -1, all);
                worst = juce::jmax (worst, sameSound (mixItems (false, 32, tempo), all));
            }
            p.edit ([] (Project& q) { for (int i : { 0, 1, 6 }) q.lanes[(size_t) i].mute = false; });
            return worst;
        };
        diff = eachLane (bpm);
        {
            const auto t = p.exportItems (false);
            check (t.size() == 3 && t[0].items.size() == 8 && t[1].items.size() == 7 && t[2].items.size() == 4, "a track per lane, an item per hit, loops only cut where steps are missing or differ");
        }
        check (diff < 0.04f, "pattern as items sounds the same (level differs by at most " + juce::String (diff, 3) + ")");
        // backwards, from the middle, louder
        p.edit ([] (Project& q)
        {
            q.lanes[1].reverse = true; q.lanes[1].length = secondsToLength (0.1); q.lanes[1].start = 0.1f; q.lanes[1].pan = -0.5f; q.master = -2.0f;
            q.lanes[6].reverse = true; q.lanes[6].start = 0.25f; q.lanes[6].volume = 2.0f;
        });
        p.setTempo (150.0);                                     // the tempo of the loop: a loop that is turned round before it is stretched differs a little
        diff = eachLane (150.0);
        p.setTempo (bpm);
        check (diff < 0.05f, "the same with reversed sounds (level differs by at most " + juce::String (diff, 3) + ")");
        check (fromPacks, "the items play the sample files themselves");
        {
            // the pattern as MIDI, read back from the track of the DAW: the same items
            juce::MidiFile mf; juce::FileInputStream in (p.exportMidi());
            std::vector<DawNote> notes;
            if (mf.readFrom (in))
                for (int t = 0; t < mf.getNumTracks(); ++t)
                    for (auto* e : *mf.getTrack (t)) if (e->message.isNoteOn())
                        notes.push_back ({ e->message.getTimeStamp() / mf.getTimeFormat() + 64.0, (e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp() : 100.0) / mf.getTimeFormat(), e->message.getChannel(), e->message.getNoteNumber(), e->message.getVelocity() });
            std::stable_sort (notes.begin(), notes.end(), [] (auto& a, auto& b) { return a.ppq < b.ppq; });
            p.edit ([] (Project& q) { q.sounds[1] = false; });
            const auto a = p.exportItems (0), b = p.exportItems (notes);
            bool same = ! a.empty() && a.size() == b.size(); size_t n = 0; double worst = 0;
            for (size_t k = 0; same && k < a.size(); ++k)
            {
                same = a[k].name == b[k].name && a[k].gain == b[k].gain && a[k].items.size() == b[k].items.size();
                for (size_t i = 0; same && i < a[k].items.size(); ++i, ++n)
                {
                    const auto& x = a[k].items[i]; const auto& y = b[k].items[i];
                    worst = juce::jmax (worst, std::abs (x.qn + 64.0 - y.qn), std::abs (x.seconds - y.seconds), std::abs (x.offset - y.offset));
                    same = x.file == y.file && x.rate == y.rate && std::abs (x.gain - y.gain) < 0.001f && x.loop == y.loop && x.reversed == y.reversed;
                }
            }
            check (same && worst < 0.002, "MIDI on the track as items: the same as the pattern, " + juce::String ((int) n) + " items (off by " + juce::String (worst, 5) + ")");
            check (p.exportItems (std::vector<DawNote> { { 0, 1, 1, 20, 100 } }).empty(), "a note without a sound: nothing");
            p.edit ([] (Project& q) { q.sounds[1] = true; });
        }
        p.edit ([] (Project& q) { q.master = 0; for (int i : { 1, 6 }) { auto& l = q.lanes[(size_t) i]; l.reverse = false; l.start = 0; l.volume = 0; l.pan = 0; } });
        p.edit ([] (Project& q) { q.swing = 0; q.lanes[1].path.clear(); q.lanes[6].path.clear(); q.fill().layers[0].cuts = plainCuts (true, 16, 8); });
        // the pattern as MIDI in the track
        p.edit ([] (Project& q) { q.followHost = false; q.at (firstLayer + 1).mute = true; });
        juce::MidiMessageSequence midi;
        for (int s = 0; s <= 32; s += 4) midi.addEvent (juce::MidiMessage::noteOn (1, 36, 1.0f), s * 240 - (s == 32 ? 1 : 0));
        at (play (p, sr, bpm, 0.0, 34 * st / sr, &midi), { 0, 4, 8, 12, 16, 20, 24, 27, 28, 30, 32 }, "the fill also replaces drums that come in as MIDI");
        p.edit ([] (Project& q) { q.sounds[1] = false; });
        at (play (p, sr, bpm, 0.0, 34 * st / sr, &midi), { 0, 4, 8, 12, 16, 20, 24, 28, 32 }, "switched off, everything is as before");
        p.edit ([] (Project& q) { q.sounds[1] = true; q.fill().length = 16; q.fill().layers[0].cuts = plainCuts (true, 8, 16); });
        at (play (p, sr, bpm, 4.0, 15.8 * st / sr, nullptr), { 8, 10, 13 }, "a phrase shorter than the fill ends on the bar line");
        p.edit ([] (Project& q) { q.followHost = true; });
        at (play (p, sr, bpm, 4.0, 15.8 * st / sr, nullptr), { 0, 4, 8, 10, 13 }, "the drums go on until it starts");
        p.edit ([] (Project& q) { q.sounds[1] = false; });
        {
            // a one-shot fill with a long tail and no tempo in its name
            const auto shot = put (root, "B/fills/b_fill_oneshot.wav", [&] { juce::AudioBuffer<float> x (1, 23 * 60 * 44100 / (176 * 4)); x.clear(); const auto y = loopSound (44100, 176, 8, { 0, 2, 4, 6 }); x.copyFrom (0, 0, y, 0, 0, y.getNumSamples()); return x; }(), 44100);
            lib.rescan();
            for (int i = 0; i < 200 && (lib.isScanning() || lib.find (shot.getFullPathName()) == nullptr); ++i) pump (20);
            SpliceDrumPadProcessor q2 (&lib);
            q2.setTempo (bpm);
            q2.setLaneSample (f0, info (shot));
            renderFill (*q2.getSnapshot(), bpm, sr, -1, all);
            check (q2.project().fill().length == 8, "its tail does not count: " + juce::String (q2.project().fill().length) + " cells");
            at (all, { 0, 2, 4, 6 }, "it keeps its speed and ends on the bar line");
        }
        {
            // ---- only where there are MIDI notes ----
            SpliceDrumPadProcessor g (&lib);
            g.setTempo (bpm);
            g.setLaneSample (0, info (kick));
            g.setLaneSample (f0, info (phrase));
            const double S = 240.0;                             // ticks per 16th
            auto notes = [&] (std::vector<std::array<double, 3>> list) { juce::MidiMessageSequence m; for (auto& x : list) { m.addEvent (juce::MidiMessage::noteOn (1, (int) x[2], 1.0f), x[0] * S); m.addEvent (juce::MidiMessage::noteOff (1, (int) x[2]), x[1] * S); } m.sort(); return m; };
            g.edit ([] (Project& q) { auto& x = q.fill(); q.byMidi = true; x.every = 4; x.length = 16; x.layers[0].cuts = plainCuts (true, 16, 16); q.followHost = false; for (auto& l : q.lanes) if (! l.loop) l.length = secondsToLength (0.04); });
            const std::vector<double> bar { 0, 2, 5, 8, 11, 12, 14 };          // of the phrase
            auto in = [&] (double from, double to, double shift) { std::vector<double> v; for (double b = shift; b < to; b += 16) for (auto x : bar) if (x + b >= from && x + b < to) v.push_back (x + b); return v; };
            auto run = [&] (const juce::MidiMessageSequence& m, double cells) { return play (g, sr, bpm, 0.0, cells * st / sr, &m); };
            {
                // ---- the swing is for the fill too ----
                g.edit ([] (Project& q) { q.swing = 1.0f; });
                const std::vector<double> late { 0, 2, 5 + 1.0 / 3, 8, 11 + 1.0 / 3, 12, 14 };
                at (run (notes ({ { 0, 16, 60 } }), 20), late, "swing of the fill: every second step later");
                juce::AudioBuffer<float> file;
                check (renderFill (*g.getSnapshot(), bpm, sr, -1, file), "its WAV");
                at (file, late, "the same in the WAV");
                const auto items = g.exportItems (1);
                check (items.size() == 1 && items[0].items.size() == 16 && std::abs (items[0].items[5].qn - (5 + 1.0 / 3) * 0.25) < 1.0e-6, "and as items");
                g.edit ([] (Project& q) { q.swing = 0.1f; });
                at (run (notes ({ { 0, 16, 60 } }), 20), { 0, 2, 5 + 0.1 / 3, 8, 11 + 0.1 / 3, 12, 14 }, "a little of it");
                g.edit ([] (Project& q) { q.swing = 0.0f; });
            }
            {
                // ---- fade of the cuts ----
                const auto keep = g.project();
                const auto listen = [&] { juce::AudioBuffer<float> b; renderFill (*g.getSnapshot(), bpm, sr, -1, b); return b; };
                const auto level = [&] (const juce::AudioBuffer<float>& b, double from) { return b.getRMSLevel (0, (int) (from * st), (int) (0.04 * st)); };
                // (against the same without it: that leaves the curve)
                const auto curve = [&] (double cut, double length, double amount, const juce::String& what)
                {
                    g.edit ([] (Project& q) { q.fill().fade = 0.0001f; });
                    const auto dry = listen();
                    g.edit ([&] (Project& q) { q.fill().fade = (float) amount; });
                    const auto wet = listen();
                    bool good = true; juce::String all;
                    for (double x : { 0.1, 0.3, 0.5, 0.7, 0.9 })
                    {
                        const double a = level (dry, cut + x * length), left = 1.0 - x - 0.02 / length, want = left < amount ? fadeCurve (left / amount) : 1.0, is = level (wet, cut + x * length) / juce::jmax (1.0e-9, a);
                        good = good && a > 1.0e-5 && std::abs (is - want) < 0.05; all << juce::String (is, 2) << "/" << juce::String (want, 2) << " ";
                    }
                    check (good, what + ": " + all);
                };
                curve (8, 1, 1.0, "fade 100 %: from the start of the cut");
                curve (8, 1, 0.5, "fade 50 %: the second half");
                g.edit ([] (Project& q) { q.fill().layers[0].cuts[24].roll = 2; });
                curve (8.5, 0.5, 1.0, "every repeat fades");
                g.edit ([] (Project& q) { changeGrid (q.fill(), 2); });
                curve (8, 1, 1.0, "with 8ths too");
                g.edit ([&] (Project& q) { q = keep; q.fill().fade = 1.0f; });
                {
                    const auto items = g.exportItems (1);
                    bool good = items.size() == 1 && items[0].items.size() == 16;
                    if (good) for (auto& i : items[0].items) good = good && i.fast && std::abs (i.fadeOut - i.seconds) < 1.0e-6;
                    check (good, "as items: each with its fade");
                }
                check (Project::fromTree (g.project().toTree()).fill().fade == 1.0f && Project::fromTree (g.project().toTree()).fills[1].fade == 0.0f, "saved with its fill");
                g.setLaneSample (f0, info (kick));
                g.edit ([] (Project& q) { q.fill().layers[0].cuts = {}; q.fill().layers[0].cuts[16] = q.fill().layers[0].cuts[17] = { 127, 1, 0, false }; q.fill().layers[0].sound.length = 1.0f; });
                curve (0, 1, 1.0, "a hit: up to the next one");
                {
                    const auto items = g.exportItems (1);
                    check (items.size() == 1 && items[0].items.size() == 2 && items[0].items[0].fast && std::abs (items[0].items[0].fadeOut - 15.0 / bpm) < 1.0e-6 && items[0].items[1].seconds > 15.0 / bpm, "and as items, the last one as long as it is");
                }
                g.edit ([&] (Project& q) { q = keep; });
            }
            {
                // ---- steps of an 8th ----
                const auto keep = g.project();
                const auto cuts = [&] { return g.project().fill().layers[0].cuts; };
                const auto listen = [&] { juce::AudioBuffer<float> b; renderFill (*g.getSnapshot(), bpm, sr, -1, b); return b; };
                const auto same = [&] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y) { float d = 0; for (int i = 0; i + 480 <= x.getNumSamples(); i += 480) d = juce::jmax (d, std::abs (x.getRMSLevel (0, i, 480) - y.getRMSLevel (0, i, 480))); return d; };
                const auto grid = [&] (int n) { g.edit ([n] (Project& q) { changeGrid (q.fill(), n); }); };
                g.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; c[21] = c[20]; c[24].back = c[25].back = true; std::swap (c[24].part, c[25].part); c[27] = c[26]; c[26].roll = c[27].roll = 2; c[28].vel = c[29].vel = 60; c[30] = c[31] = {}; });
                const auto was = cuts();
                const auto s16 = listen();
                grid (2);
                const auto s8 = listen();
                bool odd = false; for (size_t i = 1; i < 32; i += 2) odd = odd || cuts()[i].vel > 0;
                check (! odd && cuts()[20].roll == 2 && cuts()[26].roll == 4 && cuts()[24].back && cuts()[24].part == 8, "8ths: half the steps");
                check (s16.getMagnitude (0, s16.getNumSamples()) > 0.1f && same (s16, s8) < 0.02f, "8ths: the same sound where it was one of 8ths: " + juce::String (same (s16, s8), 4));
                const auto saved = Project::fromTree (g.project().toTree()).fill();
                check (saved.grid == 2 && saved.layers[0].cuts == cuts() && g.project().fills[1].grid == 1, "8ths: saved, for this fill only");
                g.edit ([] (Project& q) { q.fill().layers[0].fine.clear(); });
                grid (1);
                check (cuts() == was && same (s16, listen()) < 0.02f, "and back");
                g.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; c = {}; c[17] = { 100, 1, 1, false }; c[20] = { 100, 1, 4, false }; c[21] = { 90, 1, 9, false }; });
                const auto fine = cuts();
                grid (2); check (cuts()[16].part == 1 && cuts()[20].part == 4 && cuts()[21].vel == 0, "8ths: what does not fit goes to the nearest");
                grid (1); check (cuts() == fine, "and comes back if nothing was changed");
                grid (2); g.edit ([] (Project& q) { q.fill().layers[0].cuts[24] = { 100, 1, 8, false }; });
                grid (1); check (cuts()[25].part == 9 && cuts()[21].part == 5, "after a change the 8ths are split");
                grid (2);
                g.edit ([] (Project& q) { q.fill().layers[0].cuts = plainCuts (true, 16, 16, 2); });
                at (run (notes ({ { 0, 16, 60 } }), 20), bar, "8ths: a whole phrase as recorded");
                g.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; c = {}; c[18] = { 100, 1, 14, false }; c[20] = { 100, 2, 0, false }; q.swing = 1.0f; });
                at (run (notes ({ { 0, 16, 60 } }), 20), { 2 + 2.0 / 3, 4, 5 }, "8ths: swing moves every second 8th");
                g.edit ([] (Project& q) { q.fill().layers[0].cuts = plainCuts (true, 16, 16, 2); q.fill().layers[0].cuts[26] = {}; });      // (that one ends too close to the next for this test)
                at (run (notes ({ { 0, 16, 60 } }), 20), { 0, 2 + 2.0 / 3, 5, 8, 12, 14 + 2.0 / 3 }, "8ths: swing in a whole phrase");
                g.edit ([] (Project& q) { auto& c = q.fill().layers[0].cuts; c = {}; c[18] = { 100, 1, 14, false }; c[20] = { 100, 2, 0, false }; });
                g.edit ([] (Project& q) { q.swing = 0.0f; });
                { const auto items = g.exportItems (1); check (items.size() == 1 && items[0].items.size() == 3 && std::abs (items[0].items[0].seconds - 30.0 / bpm) < 1.0e-6, "8ths: items of an 8th"); }
                for (auto how : { SpliceDrumPadProcessor::Chop::random, SpliceDrumPadProcessor::Chop::stutter, SpliceDrumPadProcessor::Chop::plain })
                {
                    bool good = true;
                    for (int i = 0; i < 20; ++i)
                    {
                        g.chop (0, how);
                        const auto before = cuts();
                        if (g.shuffle (0)) good = good && cuts() != before && g.resetOrder (0) && cuts() == before;
                        int n = 0; for (size_t c = 0; c < 32; ++c) { good = good && (c % 2 == 0 || cuts()[c].vel == 0); n += cuts()[c].vel > 0; }
                        good = good && n > 0;
                    }
                    check (good, "8ths: cuts, shuffle and reset stay on them");
                }
                g.edit ([&] (Project& q) { q = keep; });
            }
            check (run (notes ({}), 64).getMagnitude (0, (int) (64 * st)) == 0.0f, "MIDI only: no notes, no fill");
            at (run (notes ({ { 16, 32, 60 } }), 48), in (16, 32, 0), "MIDI only: the fill sounds where the note is, with a note of a drum too");
            {
                const auto b = run (notes ({ { 16, 32, 36 } }), 48);
                check (b.getMagnitude (0, (int) (15.9 * st)) == 0.0f && b.getMagnitude ((int) (32.2 * st), (int) (15 * st)) == 0.0f, "MIDI only: silent before and after the note");
            }
            at (run (notes ({ { 8, 13, 40 } }), 32), { 8, 10 }, "MIDI only: from its first step at once, also in the middle of a bar");
            at (run (notes ({ { 0, 40, 40 } }), 48), in (0, 40, 0), "MIDI only: a long note, the fill goes round");
            at (run (notes ({ { 3.3, 9.5, 40 } }), 32), { 3.3, 5.3, 8.3 }, "MIDI only: off the grid");
            at (run (notes ({ { 16, 19, 40 }, { 19, 25, 40 } }), 40), { 16, 18, 19, 21, 24 }, "MIDI only: every note starts it again");
            at (run (notes ({ { 0, 12, 40 }, { 6, 8, 43 } }), 40), { 0, 2, 5, 6, 8, 11 }, "MIDI only: also over one that is still held, until the last one ends");
            at (run (notes ({ { 0, 12, 40 }, { 0.05, 6, 43 } }), 40), { 0, 2, 5, 8, 11 }, "MIDI only: a chord is one start");
            g.edit ([] (Project& q) { q.fill().length = 8; });
            at (run (notes ({ { 16, 24, 40 } }), 40), { 16, 19, 20, 22 }, "MIDI only: a short fill alone starts with the note too");
            // with the pattern
            g.edit ([] (Project& q) { auto& x = q.fill(); x.every = 2; x.length = 16; x.layers[0].cuts = plainCuts (true, 16, 16); q.pattern().steps[0] = {}; for (int s2 : { 0, 4, 10, 16, 20, 26 }) q.pattern().steps[0][(size_t) s2] = { 127, 1 }; });
            at (run (notes ({ { 6, 42, 40 } }), 50), { 6, 8, 11, 14, 17, 18, 20, 22, 26, 32, 38, 40 }, "MIDI only: with drums the fill begins with the note too, then the drums, and again after its bars");
            g.edit ([] (Project& q) { q.fill().length = 8; });
            at (run (notes ({ { 6, 42, 40 } }), 50), { 6, 9, 10, 12, 16, 22, 26, 32, 38, 41 }, "MIDI only: a short one from its first cell on");
            {
                const auto items = g.exportItems (std::vector<DawNote> { { 1.5, 9.0, 1, 40, 100 } });
                std::vector<double> got; for (auto& t : items) for (auto& x : t.items) got.push_back (x.qn);
                check (got == std::vector<double> { 1.5, 2.5, 4.0, 5.5, 6.5, 8.0 }, "MIDI to tracks: no drums where the fill plays, at the end of the note");
            }
            {
                // ---- where the DAW tells how long the notes are, the fill ends with the note ----
                const auto told = [&] (std::vector<std::array<double, 3>> list, double from = 0.0)
                {
                    std::vector<DawNote> known;
                    for (auto& x : list) known.push_back ({ x[0] / 4, (x[1] - x[0]) / 4, 1, (int) x[2], 100 });
                    g.setDawNotes (known);
                    if (from > 0.0) return play (g, sr, bpm, from / 4, 60 * st / sr, nullptr);
                    return run (notes (list), 60);
                };
                const auto keep = g.project();
                // (the phrase in the last 8 steps: 0 3 4 6)
                at (told ({ { 6, 42, 40 } }), { 6, 10, 16, 22, 26, 32, 34, 37, 38, 40 }, "fill by note: at the end of the note, the drums up to there");
                at (told ({ { 6, 42, 40 } }, 33.0), { 1, 4, 5, 7 }, "playback from just before it");
                g.edit ([] (Project& q) { q.sounds[0] = false; });
                at (told ({ { 6, 42, 40 } }), { 34, 37, 38, 40 }, "alone: once");
                at (told ({ { 5.3, 30.6, 40 } }), { 22.6, 25.6, 26.6, 28.6 }, "off the grid: its end is the end of the note");
                at (told ({ { 10, 15, 40 } }), { 10, 11, 13 }, "a short note: the last part of it");
                at (told ({ { 0, 16, 40 }, { 16, 30, 43 } }), { 8, 11, 12, 14, 22, 25, 26, 28 }, "every note has its own");
                check (told ({ { 6, 42, 40 } }).getMagnitude ((int) (42 * st + 0.006 * sr), (int) (10 * st)) == 0.0f, "nothing after the note");
                g.edit ([] (Project& q) { q.swing = 1.0f; });
                at (told ({ { 6, 42, 40 } }), { 34, 37 + 1.0 / 3, 38, 40 }, "with swing");
                g.edit ([&] (Project& q) { q = keep; q.sounds[0] = false; });
                g.setLaneSample (f0, info (kick));
                g.edit ([] (Project& q) { auto& x = q.fill().layers[0]; x.sound.length = 1.0f; x.cuts = plainCuts (false, 16, 8); });
                {
                    const auto whole = told ({ { 6, 42, 40 } }), part = told ({ { 33.5 + 1, 42, 40 } });
                    const auto a = whole.getRMSLevel (0, (int) (34.7 * st), (int) (0.2 * st)), b = part.getRMSLevel (0, (int) (34.7 * st), (int) (0.2 * st));
                    check (a > 1.0e-4f && std::abs (a - b) < a * 0.02f, "an uncut hit longer than the note: from its middle " + juce::String (a, 4) + " " + juce::String (b, 4));
                }
                g.setDawNotes ({});
                g.edit ([&] (Project& q) { q = keep; });
            }
            g.edit ([] (Project& q) { q.fill().length = 16; q.sounds[1] = false; });
            at (run (notes ({ { 6, 18, 40 } }), 44), { 6, 10, 16 }, "MIDI only: the pattern begins with the note, although Play with DAW is off");
            {
                const auto b = run (notes ({ { 6, 16.2, 40 } }), 44);
                check (b.getMagnitude ((int) (16 * st), (int) (0.19 * st)) > 0.05f && b.getMagnitude ((int) (16.2 * st + 0.006 * sr), (int) (20 * st)) == 0.0f, "MIDI only: cut off where the note ends " + juce::String (b.getMagnitude ((int) (16 * st), (int) (0.19 * st))) + " " + juce::String (b.getMagnitude ((int) (16.2 * st + 0.006 * sr), (int) (20 * st))));
            }
            {
                // the pattern in the notes as single hits, for the tracks of REAPER
                const auto items = g.exportItems (std::vector<DawNote> { { 1.5, 3.0, 1, 40, 100 }, { 20.0, 1.05, 1, 60, 100 } });
                std::vector<double> got; for (auto& t : items) for (auto& x : t.items) got.push_back (x.qn);
                check (items.size() == 1 && got == std::vector<double> { 1.5, 2.5, 4.0, 20.0, 21.0 } && items[0].items.back().seconds < 0.051 * 60 / bpm, "MIDI to tracks: the pattern from the start of each note to its end");
            }
            g.edit ([] (Project& q) { q.followHost = true; q.pattern().steps[0] = {}; for (int s2 = 0; s2 < 32; s2 += 4) q.pattern().steps[0][(size_t) s2] = { 127, 1 }; q.sounds[1] = true; });
            {
                // playback from the middle of a note, which REAPER tells again then: still in time with its start
                g.edit ([] (Project& q) { q.sounds[1] = false; });
                g.setDawNotes ({ { 1.5, 8.0, 1, 40, 100 } });
                at (play (g, sr, bpm, 2.25, 26 * st / sr, nullptr), { 1, 5, 9, 13, 17, 21, 25 }, "MIDI only: from the middle of a note");
                const auto again = notes ({ { 0, 29, 40 } });
                const auto b = play (g, sr, bpm, 2.25, 40 * st / sr, &again);
                at (b, { 1, 5, 9, 13, 17, 21, 25 }, "MIDI only: the same if the DAW sends it again");
                g.setDawNotes ({});
                g.edit ([] (Project& q) { q.sounds[1] = true; });
            }
            const auto xml = g.project().toTree();
            check (Project::fromTree (xml).byMidi, "MIDI only is saved");
            {
                auto old = xml.createCopy(); old.removeProperty ("onlyOnMidi", nullptr);
                const bool off = Project::fromTree (old).byMidi;
                old.getChildWithName ("Fill").setProperty ("byMidi", true, nullptr);
                check (! off && Project::fromTree (old).byMidi, "older projects: the switch of the fill is now for all");
            }
            g.edit ([] (Project& q) { q.byMidi = false; q.fill().every = 2; });
            const auto none = notes ({});
            at (run (none, 34), { 0, 4, 8, 12, 16, 18, 21, 24, 27, 28, 30, 32 }, "switched off: every few bars again");

            // ---- cymbals and risers ----
            const auto crash = put (root, "C/cymbals/c_crash_1.wav", hitSound (44100, 0.6, 0.02, 0, true), 44100);
            const auto riser = put (root, "C/fx/c_riser_1.wav", [&] { auto x = loopSound (44100, 176, 12, { 0, 8, 10 }); x.setSample (0, x.getNumSamples() - 1, 0.1f); return x; }(), 44100);     // clicks 12, 4 and 2 before its end
            lib.rescan();
            for (int i = 0; i < 200 && (lib.isScanning() || lib.find (riser.getFullPathName()) == nullptr); ++i) pump (20);
            const int cy = cornerSlot (0, 0), ri = cornerSlot (1, 0);
            const auto steps = [&] (int slot, std::vector<std::pair<int, int>> list) { g.edit ([&] (Project& q) { auto& x = q.corners[(size_t) cornerOf (slot)].rows[(size_t) rowOf (slot)].steps; x = {}; for (auto& y : list) x[(size_t) y.first] = (juce::uint8) y.second; }); };
            g.edit ([] (Project& q) { auto& x = q.fill(); x.layers[0].cuts = {}; x.layers[0].cuts[24] = { 100, 1, 0, false }; q.followHost = false; for (auto& k : q.corners) k.every = 2; });
            g.setLaneSample (cy, info (crash));
            check (g.project().sounds[2] && g.project().corners[0].rows[0].steps[0] == 100 && ! g.project().at (cy).loop, "a crash goes on the bar line");
            at (run (none, 70), { 0, 24, 32, 56, 64 }, "it comes every two bars");
            g.edit ([] (Project& q) { q.corners[0].withFill = true; q.corners[0].every = 16; });
            at (run (none, 70), { 24, 32, 56, 64 }, "right after the fill: not at the start of the song");
            at (play (g, sr, bpm, 8.0, 3 * st / sr), { 0 }, "also when playback starts there");
            steps (cy, { { 0, 100 }, { 7, 60 }, { 12, 127 } });
            at (run (none, 60), { 24, 32, 39, 44, 56 }, "on other steps");
            steps (cy, { { 0, 100 } });
            g.setLaneSample (ri, info (riser));
            g.edit ([] (Project& q) { q.corners[1].withFill = true; });
            check (std::abs (riseOf (*g.getSnapshot(), ri).seconds - 12 * 15.0 / 176) < 0.001, "length of the riser");
            at (run (none, 40), { 20, 24, 28, 30, 32 }, "it begins so that it ends on the bar line");
            at (play (g, sr, bpm, 26 * 0.25, 8 * st / sr), { 2, 4, 6 }, "playback from the middle of it");
            check (g.project().corners[1].rows[0].steps[15] == 100, "a new one ends on the bar line");
            steps (ri, { { 11, 100 } });
            at (run (none, 44), { 16, 24, 26, 32 }, "it can end before the bar line");
            steps (ri, { { 15, 100 } });
            g.edit ([ri] (Project& q) { q.at (ri).length = secondsToLength (5 * 15.0 / 176); });
            at (run (none, 40), { 24, 28, 30, 32 }, "a shorter riser keeps its end");
            g.edit ([ri] (Project& q) { q.at (ri).length = 1.0f; q.at (ri).mute = true; });
            at (run (none, 40), { 24, 32 }, "mute");
            g.edit ([ri] (Project& q) { q.at (ri).mute = false; q.sounds[1] = false; });
            at (run (none, 40), { 20, 28, 30, 32 }, "with the fill switched off they go on");
            g.edit ([] (Project& q) { q.sounds[1] = true; q.fill().every = 1; });
            at (run (none, 40), { 4, 8, 12, 14, 16, 20, 24, 28, 30, 32, 36 }, "a fill in every bar");
            g.edit ([] (Project& q) { q.sounds[3] = false; q.fill().every = 2; });
            at (run (none, 40), { 24, 32 }, "risers off");
            g.edit ([] (Project& q) { q.sounds[3] = true; });
            // by note
            g.edit ([] (Project& q) { q.byMidi = true; });
            at (run (none, 40), {}, "MIDI only: no note, no crash");
            at (run (notes ({ { 5, 39, 40 } }), 60), { 5, 9, 13, 17, 19, 21, 25, 29, 33, 37 }, "MIDI only: all four count from the start of the note");
            g.edit ([] (Project& q) { q.corners[0].withFill = false; q.corners[0].every = 1; q.sounds[0] = q.sounds[1] = false; });
            at (run (notes ({ { 5, 23, 40 } }), 60), { 5, 9, 17, 19, 21 }, "MIDI only: cymbals every bar from the note on");
            {
                // ---- where the DAW tells how long the notes are, the riser ends with the note ----
                g.edit ([] (Project& q) { q.sounds[2] = false; });
                const auto told = [&] (std::vector<std::array<double, 3>> list, double from = 0.0)
                {
                    std::vector<DawNote> known;
                    for (auto& x : list) known.push_back ({ x[0] / 4, (x[1] - x[0]) / 4, 1, (int) x[2], 100 });
                    g.setDawNotes (known);
                    if (from > 0.0) return play (g, sr, bpm, from / 4, 60 * st / sr, nullptr);
                    return run (notes (list), 60);
                };
                steps (ri, { { 15, 100 } });
                at (told ({ { 5, 28, 40 } }), { 16, 24, 26 }, "riser by note: its end is the end of the note");
                at (told ({ { 5.3, 40.6, 40 } }), { 28.6, 36.6, 38.6 }, "off the grid, a long note: once, at its end");
                at (told ({ { 5, 14, 40 } }), { 10, 12 }, "longer than the note: from its middle");
                at (told ({ { 0, 16, 40 }, { 16, 30, 43 } }), { 4, 12, 14, 18, 26, 28 }, "every note has its own");
                at (told ({ { 0, 40, 40 }, { 18, 34, 43 } }), { 6, 14, 16, 28, 36, 38 }, "a new note over one that is held: that is an end too");
                at (told ({ { 0, 20, 40 }, { 0, 16, 43 } }), { 8, 16, 18 }, "a chord: its longest note");
                steps (ri, { { 11, 100 } });
                at (told ({ { 5, 28, 40 } }), { 12, 20, 22 }, "a step further left ends a beat earlier");
                steps (ri, { { 15, 100 } });
                at (told ({ { 5, 40, 40 } }, 30.0), { 6, 8 }, "playback from the middle of it");
                {
                    const auto b = told ({ { 5, 28, 40 } });
                    check (b.getMagnitude ((int) (28 * st + 0.006 * sr), (int) (10 * st)) == 0.0f, "nothing after the note");
                }
                {
                    const auto was = g.project();
                    g.edit ([] (Project& q) { q.sounds[2] = true; q.sounds[3] = false; q.corners[0].withFill = true; });
                    at (told ({ { 0, 16, 40 }, { 16, 30, 43 }, { 40, 50, 43 } }), { 16 }, "cymbals right after the fill: where the next note follows at once");
                    g.edit ([&] (Project& q) { q = was; });
                }
                g.setDawNotes ({});
                at (run (notes ({ { 5, 23, 40 } }), 60), { 9, 17, 19 }, "from a keyboard: every few bars, as before");
                g.edit ([] (Project& q) { q.sounds[2] = true; });
            }
            g.edit ([] (Project& q) { q.corners[0].withFill = true; q.sounds[0] = q.sounds[1] = true; q.pattern().steps[0] = {}; });
            steps (ri, { { 15, 100 } });
            g.edit ([] (Project& q) { q.byMidi = false; q.corners[0].withFill = q.corners[1].withFill = false; q.corners[0].every = 2; });
            // what is heard is up to the four buttons, whatever the screen shows, also when the DAW renders
            const std::vector<double> all2 { 0, 20, 24, 28, 30, 32 };
            at (run (none, 40), all2, "all four on");
            for (auto& x : std::vector<std::pair<int, std::vector<double>>> { { 1, { 24 } }, { 2, { 0, 32 } }, { 3, { 20, 28, 30 } } })
            {
                g.soundsOnly (x.first);
                at (run (none, 40), x.second, "sound " + juce::String (x.first) + " alone");
                g.setNonRealtime (true);
                at (run (none, 40), x.second, "the DAW renders the same");
                g.setNonRealtime (false);
                g.soundsOnly (x.first);
                check (g.project().sounds == std::array<bool, 4> { { true, true, true, true } }, "once more: all of them again");
            }
            g.setSounds (3, false);
            at (run (none, 40), { 0, 24, 32 }, "without the risers");
            check (! Project::fromTree (g.project().toTree()).sounds[3] && Project::fromTree (g.project().toTree()).sounds[2], "the buttons are saved");
            g.setSounds (3, true);
            {
                // older projects: a switch in each fill, one for the cymbals, one for the risers
                auto t = g.project().toTree();
                for (auto* n2 : { "drums", "fill", "cymbals", "risers" }) t.removeProperty (juce::String ("hear_") + n2, nullptr);
                int f3 = 0;
                for (auto c2 : t) if (c2.hasType ("Fill")) c2.setProperty ("on", f3++ == 0, nullptr); else if (c2.hasType ("Cymbals")) c2.setProperty ("on", false, nullptr); else if (c2.hasType ("Risers")) c2.setProperty ("on", true, nullptr);
                check (Project::fromTree (t).sounds == std::array<bool, 4> { { true, true, false, true } }, "from v1.9.0: what was off stays off");
                for (auto c2 : t) if (c2.hasType ("Fill")) c2.setProperty ("on", false, nullptr); else if (c2.hasType ("Cymbals")) c2.removeAllChildren (nullptr);
                check (Project::fromTree (t).sounds == std::array<bool, 4> { { true, false, true, true } }, "one without any sound is on");
            }
            {
                // v1.9.0 and v1.10.0: the steps of a riser came after the bar line
                auto t = g.project().toTree();
                auto k2 = t.getChildWithName ("Risers"); k2.removeProperty ("upToLine", nullptr); k2.getChild (0).setProperty ("steps", "00004600", nullptr);
                const auto old = Project::fromTree (t).corners[1].rows[0].steps;
                check (old[15] == 0x46 && std::count (old.begin(), old.end(), 0) == 15, "older projects: a riser after the bar line now ends on it");
                check (Project::fromTree (g.project().toTree()).corners[1].rows[0].steps == g.project().corners[1].rows[0].steps, "new ones stay where they are");
            }
            // files
            juce::AudioBuffer<float> whole;
            steps (cy, { { 0, 100 }, { 8, 100 } });
            check (renderCorner (*g.getSnapshot(), bpm, sr, 0, -1, whole), "WAV of the cymbals");
            at (whole, { 0, 8 }, "from the bar line");
            check (whole.getNumSamples() > (int) (0.55 * sr + 8 * st), "until the crash has died away");
            check (renderCorner (*g.getSnapshot(), bpm, sr, 1, 0, whole) && whole.getNumSamples() == juce::roundToInt (16 * st), "WAV of the risers: whole bars up to the bar line");
            at (whole, { 4, 12, 14 }, "with the riser at its end");
            {
                const auto items = g.exportItems (2), up = g.exportItems (3);
                bool good = items.size() == 1 && items[0].name == "Cymbal 1" && items[0].items.size() == 2 && up.size() == 1 && up[0].name == "Riser 1" && up[0].items.size() == 1;
                good = good && std::abs (items[0].items[0].qn) < 1.0e-6 && std::abs (items[0].items[1].qn - 2.0) < 1.0e-6 && std::abs (up[0].items[0].qn + 3.0) < 0.001 && std::abs (up[0].items[0].qn + up[0].items[0].seconds * bpm / 60) < 1.0e-6;
                check (good && g.exportItems (1).size() == 1, "as items: cymbals from the drop on, risers up to it, fills without either");
            }
            // kept
            g.edit ([] (Project& q) { q.corners[1].withFill = true; q.corners[0].every = 8; });
            const auto kept = Project::fromTree (g.project().toTree());
            check (kept.sounds[2] && kept.corners[0].every == 8 && kept.corners[0].numRows() == 1 && kept.corners[0].rows[0].steps == g.project().corners[0].rows[0].steps && kept.corners[1].withFill && kept.corners[1].rows[0].sound.path == riser.getFullPathName(), "saved with the project");
            {
                // a project made by v1.8.0, with cymbals inside the fills
                auto t = g.project().toTree();
                for (int i = t.getNumChildren(); --i >= 0;) if (t.getChild (i).hasType ("Cymbals") || t.getChild (i).hasType ("Risers")) t.removeChild (i, nullptr);
                const auto old = [] (const juce::File& f2, bool lead) { juce::ValueTree y ("End"); y.setProperty ("path", f2.getFullPathName(), nullptr); y.setProperty ("kind", lead ? "FX" : "Cymbal", nullptr); y.setProperty ("lead", lead, nullptr); y.setProperty ("beat1", 100, nullptr); y.setProperty ("beat3", 60, nullptr); return y; };
                const int fills0 = t.indexOf (t.getChildWithName ("Fill"));
                for (auto* n2 : { "drums", "fill", "cymbals", "risers" }) t.removeProperty (juce::String ("hear_") + n2, nullptr);
                t.getChild (fills0).setProperty ("on", true, nullptr); t.getChild (fills0).appendChild (old (crash, false), nullptr); t.getChild (fills0).appendChild (old (riser, true), nullptr);
                t.getChild (fills0 + 1).appendChild (old (snare, false), nullptr);
                const auto moved = Project::fromTree (t);
                const auto& a2 = moved.corners[0]; const auto& b2 = moved.corners[1];
                check (moved.sounds[2] && a2.withFill && a2.numRows() == 2 && a2.rows[0].sound.path == crash.getFullPathName() && a2.rows[0].steps[0] == 100 && a2.rows[0].steps[8] == 60 && ! a2.rows[0].sound.mute && a2.rows[1].sound.mute
                       && moved.sounds[3] && b2.withFill && b2.numRows() == 1 && b2.rows[0].sound.path == riser.getFullPathName() && b2.rows[0].steps[15] == 100, "from v1.8.0: they move to the new pages");
                check (moved.fill().numLayers() == g.project().fill().numLayers() && moved.fill().layers[0].cuts == g.project().fill().layers[0].cuts, "the fill itself stays");
            }
            // alone, over and over
            const auto alone = [&] (int page, double cells2)
            {
                juce::AudioBuffer<float> part (2, 512), heard (2, (int) (cells2 * st)); heard.clear();
                g.soundsOnly (page); g.setFreeRun (true, page);
                for (int i = 0; i + 512 <= heard.getNumSamples(); i += 512) { juce::MidiBuffer m; g.processBlock (part, m); for (int c = 0; c < 2; ++c) heard.copyFrom (c, i, part, c, 0, 512); }
                g.setFreeRun (false); g.soundsOnly (page);
                juce::MidiBuffer m; g.processBlock (part, m); g.processBlock (part, m);
                return heard;
            };
            at (alone (2, 45), { 0, 8, 32, 40 }, "Play on the Cymbals page");
            at (alone (3, 60), { 4, 12, 14, 36, 44, 46 }, "Play on the Risers page");
            at (alone (1, 28), { 8, 24 }, "Play on the Fill page: neither");
            // rows, random ones, clear
            check (g.duplicateRow (0, 0) == 1 && g.project().corners[0].rows[1].steps == g.project().corners[0].rows[0].steps && g.removeRow (0, 0) == 0 && g.project().corners[0].numRows() == 1, "rows can be copied and removed");
            g.undo(); g.undo();
            check (g.addRandom (3, false, false) == -2 && g.project().corners[1].numRows() == 1, "no other riser to pick: nothing is added");
            g.edit ([ri] (Project& q) { q.at (ri).path.clear(); });
            check (g.addRandom (3, false, true) == ri && g.project().at (ri).path == riser.getFullPathName(), "a random riser goes into the first row if that is empty");
            g.undo(); check (g.project().at (ri).path.isEmpty(), "one undo step"); g.undo();
            const int none2 = g.addRandom (2, true, false), added = g.addRandom (1, false, false);
            check (none2 == -2 && added == firstLayer + g.project().fill().numLayers() - 1 && g.project().at (added).kind == Kind::fill, "a random fill in a new layer");
            g.undo();
            g.edit ([] (Project& q) { q.pattern().steps[0][3] = { 100, 1 }; });
            for (int page = 0; page < 4; ++page)
            {
                const auto before = g.project();
                const int slot = page == 0 ? 0 : page == 1 ? firstLayer : page == 2 ? cy : ri;
                const auto placed = [&] { const auto& q = g.project(); return page == 0 ? q.pattern().steps[0][3].vel > 0 : page == 1 ? q.fill().firstPlaying (true) < fillCells : q.corners[(size_t) page - 2].rows[0].steps[page == 2 ? 0 : 15] > 0; };
                const bool first = g.clear (page, false) && ! placed() && g.project().at (slot).path == before.at (slot).path && ! g.clear (page, false);
                g.undo();
                const bool second = placed() && g.clear (page, true) && g.project().at (slot).path.isEmpty() && ! g.clear (page, true);
                bool others = true;
                for (int o : { 0, firstLayer, cy, ri }) if (o != slot) others = others && g.project().at (o).path == before.at (o).path;
                g.undo();
                check (first && second && others && g.project().at (slot).path == before.at (slot).path, "Clear steps, Clear all: page " + juce::String (page));
            }
            check (isRiser ("KSHMR_Uplifter_02.wav") && isRiser ("fx_reverse_crash.wav") && isRiser ("Sweep_Up_1.wav") && ! isRiser ("crash_01.wav") && ! isRiser ("sweep_down.wav") && ! isRiser ("Impact_boom.wav"), "risers by name");
        }
        // ready-made cuts
        for (int len : { 4, 8, 16, 32 })
        {
            p.edit ([len] (Project& q) { q.fill().length = len; });
            bool ok = true;
            for (int l : { 0, 1 }) for (auto how : { SpliceDrumPadProcessor::Chop::random, SpliceDrumPadProcessor::Chop::stutter, SpliceDrumPadProcessor::Chop::random })
            {
                const auto before = f.layers[(size_t) l].cuts;
                p.chop (l, how);
                int used = 0;
                for (int c = f.firstCell(); c < fillCells; ++c) { const auto& x = f.layers[(size_t) l].cuts[(size_t) c]; used += x.vel > 0 ? 1 : 0; ok = ok && x.part >= 0 && x.part < 16; }
                ok = ok && used > 0 && (how == SpliceDrumPadProcessor::Chop::stutter || ! (f.layers[(size_t) l].cuts == before));     // (stutter is always the same: random may have hit on it)
            }
            check (ok, "random cuts and stutter, " + juce::String (len) + " cells");
        }
        {
            juce::MemoryBlock mb; p.getStateInformation (mb);
            SpliceDrumPadProcessor many (&lib); many.setStateInformation (mb.getData(), (int) mb.getSize());
            many.edit ([] (Project& q) { q.fill().length = 4; });
            int bad = 0;
            for (int i = 0; i < 400; ++i)
            {
                const auto& now = many.project().fill().layers[(size_t) (i % 2)].cuts;
                const auto before = now;
                many.chop (i % 2, SpliceDrumPadProcessor::Chop::random);
                bool any = false; for (int c = fillCells - 4; c < fillCells; ++c) any = any || now[(size_t) c].vel > 0;
                bad += any && ! (now == before) ? 0 : 1;
            }
            check (bad == 0, "every press of Random cuts gives something new that can be heard (" + juce::String (bad) + " of 400 did not)");
        }
        const auto cuts = f.layers[0].cuts;
        p.setLaneSample (f0, info (loop));
        check (f.layers[0].cuts == cuts, "cuts made by hand stay with another sound");
        juce::MemoryBlock mb; p.getStateInformation (mb);
        SpliceDrumPadProcessor q (&lib); q.setStateInformation (mb.getData(), (int) mb.getSize());
        check (q.project().toTree().isEquivalentTo (p.project().toTree()) && q.project().fill().layers[0].cuts == cuts && ! q.project().sounds[1], "fills are saved with the project");
        while (p.canUndo()) p.undo();
        check (p.project().fill().empty(), "undo");
    }

    {
        // ---- timing of one-shots, DAW starts in the middle, odd block sizes ----
        SpliceDrumPadProcessor p (&lib);
        p.setLaneSample (0, info (kick));
        p.edit ([] (Project& q) { for (int s : { 0, 6, 10, 19, 24 }) q.pattern().steps[0][(size_t) s] = { 127, 1 }; q.lanes[0].length = secondsToLength (0.04); });
        const double bpm = 176.0;
        auto out = play (p, sr, bpm, 8.0, 32 * 15.0 / bpm * 2);
        auto on = onsets (out, sr);
        int worst = 0; int i = 0;
        for (int cycle = 0; cycle < 2; ++cycle)
            for (int s : { 0, 6, 10, 19, 24 })
            {
                const double want = (cycle * 32 + s) * 15.0 / bpm * sr;
                if (i < on.size()) worst = juce::jmax (worst, (int) std::abs (on[i] - want));
                ++i;
            }
        check (on.size() == 10 && worst <= 2, "hits land on the grid (" + juce::String (on.size()) + " of 10, off by at most " + juce::String (worst) + " samples)");

        p.edit ([] (Project& q) { q.pattern().steps[0].fill ({}); q.pattern().steps[0][4] = { 127, 4 }; q.pattern().steps[0][9] = { 127, 1 }; q.swing = 1.0f; q.lanes[0].length = secondsToLength (0.02); });
        out = play (p, sr, 60.0, 0.0, 4.0);
        on = onsets (out, sr);
        check (on.size() == 5 && std::abs (on[1] - on[0] - 3000) <= 2 && std::abs (on[4] - (9 + 1.0 / 3.0) * 12000) <= 2, "rolls and swing");
        check (out.getMagnitude (0, (int) (9.34 * 12000) + (int) (0.021 * sr), 5000) == 0.0f, "a shortened sound really ends");

        p.edit ([] (Project& q) { q.followHost = false; });
        check (play (p, sr, 120, 0, 1.0).getMagnitude (0, (int) sr) == 0.0f, "\"Play with DAW\" off: silent");
    }

    // ---- loops follow the tempo ----
    for (double bpm : { 176.0, 120.0, 150.0 })
    {
        SpliceDrumPadProcessor p (&lib);
        p.setTempo (bpm);
        p.setLaneSample (6, info (loop));
        const auto out = play (p, sr, bpm, 0.0, 32 * 15.0 / bpm);
        const auto on = onsets (out, sr, 0.1f);
        double worst = 0; int found = 0;
        for (int s : loopHits)
        {
            const double want = s * 15.0 / bpm;
            double best = 1;
            for (int o : on) best = juce::jmin (best, std::abs (o / sr - want));
            if (best < 0.006) { ++found; worst = juce::jmax (worst, best); }
        }
        check (found == loopHits.size() && on.size() == loopHits.size(), "150 bpm loop at " + juce::String (bpm) + ": " + juce::String (found) + " of " + juce::String (loopHits.size())
               + " hits in place, " + juce::String (on.size() - found) + " extra, off by at most " + juce::String (worst * 1000, 1) + " ms");
    }

    {
        // ---- a tone in a loop keeps its pitch and has no holes ----
        juce::AudioBuffer<float> tone (1, (int) (44100 * 1.6));
        for (int i = 0; i < tone.getNumSamples(); ++i) tone.setSample (0, i, 0.5f * (float) std::sin (6.283185 * 440 * i / 44100.0));
        Sample s; s.rate = 44100; s.audio.setSize (2, tone.getNumSamples());
        for (int c = 0; c < 2; ++c) s.audio.copyFrom (c, 0, tone, 0, 0, tone.getNumSamples());
        const auto l = stretchLoop (s, 16, 110, 48000, 0, false);
        int crossings = 0; const int a = 4800, b = l->audio.getNumSamples() - 4800;
        for (int i = a; i < b; ++i) crossings += l->audio.getSample (0, i - 1) < 0 && l->audio.getSample (0, i) >= 0;
        const double f = crossings * 48000.0 / (b - a);
        float low = 1; for (int i = a; i + 480 < b; i += 480) low = juce::jmin (low, l->audio.getMagnitude (0, i, 480));
        check (std::abs (f - 440) < 4 && low > 0.4f, "stretching keeps the pitch: " + juce::String (f, 1) + " Hz, quietest " + juce::String (low, 2));
    }

    {
        // ---- exported MIDI played back = the pattern itself; WAV = the pattern itself ----
        SpliceDrumPadProcessor p (&lib);
        const double bpm = 176.0;
        p.setTempo (bpm);
        p.prepareToPlay (sr, 1024);
        p.setLaneSample (0, info (kick));
        p.setLaneSample (1, info (snare));
        p.setLaneSample (6, info (loop));
        p.edit ([] (Project& q)
        {
            for (int s : { 0, 10, 14, 18, 24 }) q.pattern().steps[0][(size_t) s] = { 120, 1 };
            for (int s : { 4, 12, 20, 28 }) q.pattern().steps[1][(size_t) s] = { 100, 1 };
            for (int s : { 6, 7, 8, 9, 22 }) q.pattern().steps[6][(size_t) s] = {};
            q.swing = 0.3f;
        });
        const double secs = 32 * 15.0 / bpm;
        const auto direct = play (p, sr, bpm, 0, secs);
        const auto mid = work.getChildFile ("t.mid");
        check (writeMidi (mid, *p.getSnapshot()), "MIDI file written");
        juce::MidiFile mf; juce::FileInputStream is (mid); mf.readFrom (is);
        const auto* track = mf.getTrack (0);
        check (std::abs (track->getEndTime() - 32 * 240) < 1.5, "MIDI item is exactly 2 bars");
        auto notesOf = [] (const juce::MidiMessageSequence& t, bool loops, int& channels)
        {
            juce::Range<int> r; channels = 0; bool any = false;
            for (auto* e : t) if (e->message.isNoteOn() && (e->message.getNoteNumber() >= firstLoopNote) == loops)
            {
                const int n = e->message.getNoteNumber();
                r = any ? r.getUnionWith (n) : juce::Range<int> (n, n); any = true;
                channels |= 1 << e->message.getChannel();
            }
            return r;
        };
        int drumChannels = 0, loopChannels = 0;
        const auto drums = notesOf (*track, false, drumChannels), high = notesOf (*track, true, loopChannels);
        check (drums == juce::Range<int> (36, 37) && high == juce::Range<int> (60, 91) && drumChannels == 2 && loopChannels == 2, "MIDI: drums on notes 36-37, the loop above them on 60-91, all on channel 1");
        p.edit ([] (Project& q) { q.followHost = false; });
        {
            // the same item as v1.2.1 made it
            juce::MidiMessageSequence old;
            for (auto* e : *track)
            {
                auto m = e->message;
                if (m.isNoteOnOrOff() && m.getNoteNumber() >= firstLoopNote) { m.setNoteNumber (m.getNoteNumber() - firstLoopNote + 36); m.setChannel (11); }
                old.addEvent (m);
            }
            check (difference (play (p, sr, bpm, 0, secs, &old), play (p, sr, bpm, 0, secs, track)) < 1.0e-6f, "MIDI items of older versions sound the same");
            // a keyboard on another channel
            juce::MidiMessageSequence ch9;
            for (auto* e : *track) { auto m = e->message; if (m.isNoteOnOrOff()) m.setChannel (9); ch9.addEvent (m); }
            check (difference (play (p, sr, bpm, 0, secs, &ch9), play (p, sr, bpm, 0, secs, track)) < 1.0e-6f, "any other channel plays the same");
        }
        {
            // several loops next to each other, played back over MIDI
            SpliceDrumPadProcessor q (&lib);
            q.setTempo (bpm); q.prepareToPlay (sr, 1024);
            for (int l : { 5, 6, 7 }) q.setLaneSample (l, info (loop));
            q.edit ([] (Project& x) { x.pattern().bars = 4; x.lanes[5].pan = -1; x.lanes[6].pan = 1; for (int l : { 5, 6, 7 }) x.pattern().steps[(size_t) l].fill ({}); for (int s : { 0, 6, 40 }) x.pattern().steps[5][(size_t) s] = { 100, 1 }; for (int s : { 10, 63 }) x.pattern().steps[6][(size_t) s] = { 100, 1 }; x.pattern().steps[7][16] = { 100, 1 }; });
            const auto s = q.getSnapshot();
            check (s->loopSpot (5).note == 60 && s->loopSpot (6).note == 92 && s->loopSpot (6).channel == 1 && s->loopSpot (7).note == 60 && s->loopSpot (7).channel == 2, "a second loop goes above the first, a third one no longer fits and takes channel 2");
            const double four = 64 * 15.0 / bpm;
            const auto want = play (q, sr, bpm, 0, four);
            const auto m3 = work.getChildFile ("t3.mid");
            writeMidi (m3, *s);
            juce::MidiFile f3; juce::FileInputStream i3 (m3); f3.readFrom (i3);
            q.edit ([] (Project& x) { x.followHost = false; });
            const auto got = play (q, sr, bpm, 0, four, f3.getTrack (0));
            float off = 0;
            for (int c = 0; c < 2; ++c) for (int i = 0; i + 480 < want.getNumSamples(); i += 480) off = juce::jmax (off, std::abs (want.getRMSLevel (c, i, 480) - got.getRMSLevel (c, i, 480)));
            check (off < 0.05f && got.getMagnitude (0, got.getNumSamples()) > 0.1f, "three loops over MIDI sound like the pattern (level differs by at most " + juce::String (off, 3) + ")");
        }
        const auto viaMidi = play (p, sr, bpm, 0, secs, track);
        // rounding to MIDI ticks moves a hit by a few samples, so compare the energy per 10 ms
        float worst = 0;
        for (int i = 0; i + 480 < direct.getNumSamples(); i += 480) worst = juce::jmax (worst, std::abs (direct.getRMSLevel (0, i, 480) - viaMidi.getRMSLevel (0, i, 480)));
        check (worst < 0.05f && viaMidi.getMagnitude (0, viaMidi.getNumSamples()) > 0.3f, "exported MIDI sounds like the pattern (level differs by at most " + juce::String (worst, 3) + ")");
        juce::AudioBuffer<float> wav;
        renderPattern (*p.getSnapshot(), bpm, sr, -1, wav);
        auto body = wav; body.setSize (2, wav.getNumSamples() - 240, true);     // without the fade at the very end
        check (difference (direct, body) < 0.001f, "exported WAV is the pattern (biggest difference " + juce::String (difference (direct, body), 5) + ")");
        check (std::abs (wav.getNumSamples() - secs * sr) <= 1 , "WAV is exactly 2 bars");
        juce::AudioBuffer<float> sum (2, wav.getNumSamples()), one; sum.clear();
        for (int l = 0; l < 8; ++l) if (renderPattern (*p.getSnapshot(), bpm, sr, l, one)) for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, one, c, 0, one.getNumSamples());
        check (difference (sum, wav) < 0.001f, "the separate files add up to the whole");

        // ---- random, lock, undo ----
        const auto before = p.project().lanes;
        p.edit ([] (Project& q) { q.lanes[0].lock = true; });
        const int changed = p.randomise (-1, false, false);
        check (changed >= 1 && p.project().lanes[0].path == before[0].path && p.project().lanes[1].path != before[1].path && p.project().pattern().steps[1][4].vel == 100, "random changes sounds, keeps locked lanes and the pattern");
        p.undo();
        check (p.project().lanes[1].path == before[1].path, "undo");
        p.redo();
        check (p.project().lanes[1].path != before[1].path, "redo");
        p.undo();
        p.randomise (1, false, true);
        check (p.project().lanes[1].path.contains ("snare_dry"), "random with \"Dry only\" picks the dry snare");

        // ---- project file ----
        juce::MemoryBlock m;
        p.getStateInformation (m);
        SpliceDrumPadProcessor q (&lib);
        q.setStateInformation (m.getData(), (int) m.getSize());
        check (q.project().toTree().isEquivalentTo (p.project().toTree()), "saving and loading keeps everything");
        p.edit ([] (Project& x) { x.followHost = true; }); q.edit ([] (Project& x) { x.followHost = true; });
        check (difference (play (p, sr, bpm, 0, secs), play (q, sr, bpm, 0, secs)) < 1.0e-5f, "a loaded project sounds the same");

        // ---- tempo change while playing; stop ends everything ----
        play (q, sr, 140, 0, 0.5);
        pump (400);
        check (std::abs (q.getSnapshot()->loops[6]->bpm - 140) < 0.01, "loops follow a new tempo");
        q.prepareToPlay (sr, 512);
        q.setFreeRun (true);
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer none;
        float loud = 0; for (int i = 0; i < 40; ++i) { q.processBlock (b, none); loud = juce::jmax (loud, b.getMagnitude (0, 512)); }
        q.stopAll();
        for (int i = 0; i < 4; ++i) q.processBlock (b, none);
        check (loud > 0.05f && b.getMagnitude (0, 512) == 0.0f, "own Play button plays, Stop is silent at once");
        q.setLaneSample (2, SampleInfo { root.getChildFile ("gone.wav"), "", "", Kind::hat, false });
        check (q.isMissing (2), "a missing file is reported");
        juce::Random r (1);
        for (int i = 0; i < 300; ++i)                           // random edits while playing: must not crash or blow up
        {
            q.edit ([&] (Project& x)
            {
                auto& l = x.lanes[(size_t) r.nextInt (8)];
                switch (r.nextInt (7))
                {
                    case 0: l.pitch = r.nextFloat() * 48 - 24; break;
                    case 1: l.length = r.nextFloat(); break;
                    case 2: l.start = r.nextFloat() * 0.95f; break;
                    case 3: l.reverse = ! l.reverse; break;
                    case 4: x.pattern().bars = 1 << r.nextInt (3); break;
                    case 5: l.loop = ! l.loop; break;
                    default: x.pattern().steps[(size_t) r.nextInt (8)][(size_t) r.nextInt (64)] = { (juce::uint8) r.nextInt (128), (juce::uint8) (1 + r.nextInt (8)) };
                }
            });
            q.setFreeRun (r.nextInt (10) != 0);
            for (int k = 0; k < 3; ++k) { q.processBlock (b, none); loud = b.getMagnitude (0, 512); if (! (loud < 20.0f)) { check (false, "output exploded"); return 1; } }
        }
        check (true, "300 random edits while playing");
    }

    // ---- a folder as big as a real one, opened, searched and rescanned while it is still being read ----
    {
        const auto big = work.getChildFile ("big");
        juce::Random r (7);
        const auto hit = hitSound (44100, 0.05, 0.01, 0, true);
        const char* names[] = { "BULLYFINGER_snare_oneshot_%", "%_AT_Kick_G", "00%_c__Drum_Beat_170bpm", "MAT_ZO_drum_loop_%_172", "DBM_CK_KICK_%", "FL HP  Hat %%", "Bpm%_Mixer_0%", "SPLC-0%_FX", "%.0% perc (%)", "\xe3\x83\x89\xe3\x83\xa9\xe3\x83\xa0_%" };
        for (int i = 0; i < 2300; ++i)
        {
            juce::String n;
            for (auto c : juce::String (juce::CharPointer_UTF8 (names[r.nextInt (10)]))) n << (c == '%' ? juce::String (r.nextInt (r.nextBool() ? 12 : 2000)) : juce::String::charToString (c));
            put (big, "Pack " + juce::String (i % 90) + "/x/" + n + (r.nextBool() ? " a" : "") + ".wav", hit, 44100);
        }
        big.getChildFile ("Pack 1/empty.wav").create();
        big.getChildFile ("Pack 1/broken.wav").replaceWithText ("RIFF....WAVEfmt garbage");
        put (big, "Pack 1/no_samples.wav", juce::AudioBuffer<float> (1, 0), 44100);
        {
            const auto cut = put (big, "Pack 1/cut_off_75_drum_loop.wav", hitSound (44100, 3.0, 0.5, 0, true), 44100);   // header promises more than there is
            juce::MemoryBlock all; cut.loadFileAsData (all);
            cut.replaceWithData (all.getData(), all.getSize() / 3);
        }
        put (big, "Pack 1/one_sample.wav", hitSound (44100, 0.00003, 1, 0, true), 44100);
        Library lots (work.getChildFile ("big.settings"));
        SpliceDrumPadProcessor p (&lots);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto* e = dynamic_cast<SpliceDrumPadEditor*> (ed.get());
        lots.setFolder (big);
        for (int i = 0; i < 1500 && (lots.isScanning() || lots.items().empty()); ++i)
        {
            pump (10);
            e->browser.showKind (i % 14 - 1);
            ed->createComponentSnapshot (ed->getLocalBounds());
            if (i == 5) lots.rescan();
        }
        pump (100);
        bool sorted = true;
        for (size_t i = 1; i < lots.items().size(); ++i) sorted = sorted && ! lots.items()[i].file.getFileName().isEmpty();
        check (lots.items().size() > 2000 && sorted, "a folder with " + juce::String ((int) lots.items().size()) + " sounds opens");
        if (auto* cut = lots.find (big.getChildFile ("Pack 1/cut_off_75_drum_loop.wav").getFullPathName())) { const auto c = *cut; p.setLaneSample (0, c); }
        for (int i = 0; i < 20; ++i) p.randomise (-1, false, false);
        lots.rescan(); ed.reset(); pump (50);                   // closing the window during a scan
    }

    // ---- editor ----
    if (argc > 2)
    {
        std::unique_ptr<Library> realLib;
        Library* use = &lib;
        if (argc > 3)
        {
            realLib = std::make_unique<Library> (work.getChildFile ("real.settings"));
            realLib->setFolder (juce::File (argv[3]));
            for (int i = 0; i < 500 && (realLib->isScanning() || realLib->items().empty()); ++i) pump (20);
            pump (100);
            use = realLib.get();
        }
        SpliceDrumPadProcessor p (use);
        p.setTempo (176);
        p.randomise (-1, false, false);
        p.edit ([] (Project& q)
        {
            auto& s = q.pattern().steps;
            for (int i : { 0, 10, 14, 18, 24 }) s[0][(size_t) i] = { 120, 1 };
            for (int i : { 4, 12, 20, 28 }) s[1][(size_t) i] = { 110, 1 };
            for (int i = 0; i < 32; i += 2) s[2][(size_t) i] = { (juce::uint8) (i % 4 == 0 ? 100 : 60), 1 };
            s[2][31] = { 80, 3 };
            for (int i : { 6, 22 }) s[3][(size_t) i] = { 90, 1 };
            for (int i = 0; i < 32; ++i) if (i % 16 < 12) s[6][(size_t) i] = { 100, 1 };
            q.lanes[0].lock = true;
            q.lanes[1].length = secondsToLength (0.09);
        });
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto* e = dynamic_cast<SpliceDrumPadEditor*> (ed.get());
        ed->setVisible (true);
        e->selectLane (1);
        pump (300);
        auto shoot = [&] (const juce::String& name)
        {
            const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            const juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (name);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
        };
        shoot (argv[2]);
        // click a step and a sound the way a mouse does
        auto click = [] (juce::Component& c, juce::Point<float> at, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
        {
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent ev (juce::Desktop::getInstance().getMainMouseSource(), at, mods, 1.0f, 0, 0, 0, 0, &c, &c, now, at, now, 1, false);
            c.mouseDown (ev); c.mouseUp (ev);
        };
        click (e->grid, e->grid.cell (4, 7).getCentre());
        check (p.project().pattern().steps[4][7].vel == 100 && e->selected == 4, "click switches a step on");
        click (e->grid, e->grid.cell (4, 7).getCentre());
        check (p.project().pattern().steps[4][7].vel == 0, "second click switches it off");
        click (e->grid, e->grid.icon (1, SpliceDrumPadEditor::Grid::mute).getCentre().toFloat());
        check (p.project().lanes[1].mute, "M mutes");
        {
            const auto path = p.project().lanes[1].path;
            const bool was = p.library.isFavourite (path);
            const auto star = e->grid.icon (1, SpliceDrumPadEditor::Grid::star).getCentre().toFloat();
            click (e->grid, star);
            const bool on = p.library.isFavourite (path);
            check (on != was && p.library.find (path)->favourite == on, "the star of a lane is the one in the list");
            pump (50);
            shoot (juce::String (argv[2]).replace (".png", "-star.png"));
            click (e->grid, star);
            check (p.library.isFavourite (path) == was, "second click takes it back");
        }
        p.undo();
        e->selectLane (1);
        e->browser.search.clear(); e->browser.showKind ((int) Kind::snare);
        const auto was = p.project().lanes[1].path;
        e->browser.step (e->browser.list.getSelectedRow() > 0 ? -1 : 1);
        check (p.project().lanes[1].path != was, "stepping through the list changes the sound");
        // ---- the Fill page ----
        {
            const auto lanePath = p.project().lanes[1].path;
            e->fillTab.onClick();
            check (e->inFill() && isLayer (e->selected) && ! e->grid.isVisible(), "Fill page opens");
            auto pick = [&] (int layer, const juce::String& name)
            {
                click (e->fill, e->fill.row (layer).withWidth (60).getCentre().toFloat());
                for (auto& s2 : p.library.items()) if (s2.file.getFileName().containsIgnoreCase (name)) { const auto copy = s2; e->useSample (copy, e->selected); return; }
            };
            check (e->fill.rows() == 1 && e->fill.hasAddRow(), "a new fill has one layer");
            pick (0, "fill"); e->fill.addLayer();
            check (e->fill.rows() == 2 && e->selected == firstLayer + 1, "+ Layer adds one and selects it");
            pick (1, "snare"); e->fill.addLayer(); pick (2, "loop");
            check (! p.project().fill().layers[0].sound.path.isEmpty() && ! p.project().fill().layers[1].sound.path.isEmpty() && p.project().lanes[1].path == lanePath, "sounds go to the layers, not to the lanes");
            p.chop (0, SpliceDrumPadProcessor::Chop::random);
            p.chop (2, SpliceDrumPadProcessor::Chop::stutter);
            click (e->fill, e->fill.cell (0, 28).getCentre());
            check (e->fill.current == 28 && e->selected == firstLayer, "a cell can be selected");
            click (e->detail, { (float) e->detail.wave.getX() + e->detail.wave.getWidth() * 0.01f + 4.0f, (float) e->detail.wave.getCentreY() });
            check (p.project().fill().layers[0].cuts[28].part == 0, "a click on the waveform chooses the part");
            p.edit ([] (Project& q) { q.fill().layers[0].cuts[29].roll = 3; q.fill().layers[0].cuts[30].back = true; });
            pump (100);
            shoot (juce::String (argv[2]).replace (".png", "-fill.png"));
            e->keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
            check (p.project().fill().layers[0].cuts[28].vel == 0, "Delete silences the cell");
            {
                // dragging cuts to the side
                auto drag = [&] (std::initializer_list<int> way, juce::ModifierKeys mods)
                {
                    const auto now = juce::Time::getCurrentTime();
                    auto at = [&] (int c, bool moved) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), e->fill.cell (0, c).getCentre(), mods, 1.0f, 0, 0, 0, 0, &e->fill, &e->fill, now, e->fill.cell (0, *way.begin()).getCentre(), now, 1, moved); };
                    e->fill.mouseDown (at (*way.begin(), false));
                    for (int c : way) e->fill.mouseDrag (at (c, true));
                    e->fill.mouseUp (at (*(way.end() - 1), true));
                };
                const auto left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
                const auto& now = p.project().fill().layers[0].cuts;
                const auto was = now;
                const int first = p.project().fill().firstCell();
                drag ({ 29, 30, 31, 28 }, left);
                auto want = was; want[28] = was[29]; want[29] = {};
                check (now == want && e->fill.current == 28 && was[29].roll == 3, "a cut is dragged to another cell, those it passed over are back");
                p.undo();
                check (now == was, "one undo step");
                drag ({ 29, 26 }, left.withFlags (juce::ModifierKeys::altModifier));
                want = was; want[26] = was[29];
                check (now == want, "Alt: a copy");
                p.undo();
                // several at once
                const auto alt = left.withFlags (juce::ModifierKeys::altModifier), ctrl = left.withFlags (juce::ModifierKeys::ctrlModifier), right = juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), shift = left.withFlags (juce::ModifierKeys::shiftModifier);
                auto cellAt = [&] (int l, int c) { return e->fill.cell (l, c).getCentre(); };
                auto wheel = [&] (int c) { const auto t = juce::Time::getCurrentTime(); juce::MouseWheelDetails d {}; d.deltaY = 0.5f; e->fill.mouseWheelMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), cellAt (0, c), {}, 0.0f, 0, 0, 0, 0, &e->fill, &e->fill, t, cellAt (0, c), t, 0, false), d); };
                p.edit ([first] (Project& q) { auto& c = q.fill().layers[0].cuts; for (int i = first; i < fillCells; ++i) c[(size_t) i] = i >= 26 && i < 31 ? Cut { 100, 1, (juce::int16) i, false } : Cut {}; q.fill().layers[2].cuts[27] = { 90, 1, 3, false }; q.fill().layers[2].cuts[26] = {}; });
                const auto five = now, other = p.project().fill().layers[2].cuts;
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 28), alt);
                check (e->fill.targets()[0] == (1u << 26 | 1u << 28), "Alt + click adds a cell");
                click (e->fill, cellAt (0, 26), alt);
                check (e->fill.targets()[0] == 1u << 28 && now == five, "and takes it away again");
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 29), shift);
                check (e->fill.targets()[0] == 0xfu << 26, "Shift + click selects all up to there");
                drag ({ 27, 25, 24 }, left);
                bool ok = now[30] == five[30] && now[27].vel == 0 && now[28].vel == 0 && now[29].vel == 0;
                for (int c = 23; c < 27; ++c) ok = ok && now[(size_t) c] == five[(size_t) c + 3];
                check (ok && e->fill.targets()[0] == 0xfu << 23, "they move together and stay selected");
                drag ({ 24, 31 }, left);
                ok = true; for (int c = 28; c < 32; ++c) ok = ok && now[(size_t) c] == five[(size_t) c - 2];
                check (ok, "none is pushed over the bar line");
                shoot (juce::String (argv[2]).replace (".png", "-picked.png"));
                wheel (29);
                check (now[28].vel == 106 && now[31].vel == 106, "mouse wheel: strength of all");
                p.undo(); p.undo(); p.undo();
                check (now == five, "every drag is one undo step");
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (2, 28), shift);
                check (e->fill.targets()[0] == 7u << 26 && (e->fill.targets()[2] & 1u << 27) != 0, "Shift + click over several layers");
                e->keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
                check (now[26].vel == 0 && now[28].vel == 0 && now[29].vel > 0 && p.project().fill().layers[2].cuts[27].vel == 0, "Delete silences all of them");
                p.undo();
                check (now == five && p.project().fill().layers[2].cuts == other, "one undo step as well");
                {
                    // up and down: strength
                    const auto t = juce::Time::getCurrentTime();
                    auto pull = [&] (int c, std::initializer_list<juce::Point<float>> way)
                    {
                        const auto from = cellAt (0, c);
                        auto ev = [&] (juce::Point<float> d) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), from + d, left, 1.0f, 0, 0, 0, 0, &e->fill, &e->fill, t, from, t, 1, true); };
                        e->fill.mouseDown (ev ({})); for (auto d : way) e->fill.mouseDrag (ev (d)); e->fill.mouseUp (ev (*(way.end() - 1)));
                    };
                    click (e->fill, cellAt (0, 26));
                    pull (26, { { 1, 3 } });
                    check (now == five, "a click that trembles changes nothing");
                    pull (26, { { 1, 6 }, { 60, 40 } });
                    want = five; want[26].vel = 60;
                    check (now == want, "down: quieter, and it does not move sideways any more");
                    p.undo();
                    check (now == five, "one undo step");
                    pull (26, { { 0, -10 }, { 0, -300 } }); want[26].vel = 127;
                    check (now == want, "up: louder, up to the top");
                    p.undo();
                    pull (26, { { 0, 500 } }); check (now[26].vel == 1, "down to nearly nothing, but it stays a cut"); p.undo();
                    click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 28), shift);
                    pull (27, { { 0, 30 } });
                    want = five; for (size_t c = 26; c < 29; ++c) want[c].vel = 70;
                    check (now == want && e->fill.targets()[0] == 7u << 26, "all selected ones together");
                    p.undo();
                    pull (29, { { 8, 2 }, { e->fill.cell (0, 0).getWidth() * 2, 60 } });
                    want = five; want[31] = five[29]; want[29] = {};
                    check (now == want, "sideways first: it moves and keeps its strength");
                    p.undo();
                    check (now == five, "and back");
                }
                // Ctrl: selects like Alt, and drags a copy
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 28), ctrl);
                check (e->fill.targets()[0] == (1u << 26 | 1u << 28) && now == five, "Ctrl + click adds a cell and silences nothing");
                drag ({ 28, 30, 25 }, ctrl);
                want = five; want[25] = five[28]; want[23] = five[26];
                check (now == want, "Ctrl + drag copies all selected ones, those passed over come back");
                p.undo(); check (now == five, "one undo step");
                click (e->fill, cellAt (0, 26));
                drag ({ 29, 24 }, ctrl);
                want = five; want[24] = five[29];
                check (now == want, "one that is not selected is copied alone");
                p.undo();
                {
                    const auto t = juce::Time::getCurrentTime();
                    auto ev = [&] (juce::Point<float> to) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), to, ctrl, 1.0f, 0, 0, 0, 0, &e->fill, &e->fill, t, cellAt (0, 30), t, 1, true); };
                    const int steps = p.phraseSteps (firstLayer + 2);
                    e->fill.mouseDown (ev (cellAt (0, 30))); e->fill.mouseDrag (ev (cellAt (2, 27))); e->fill.mouseDrag (ev (cellAt (2, 30))); e->fill.mouseUp (ev (cellAt (2, 30)));
                    auto there = other; there[30] = five[30]; there[30].part = (juce::int16) (five[30].part % steps);
                    check (now == five && p.project().fill().layers[2].cuts == there && e->selected == firstLayer + 2, "Ctrl + drag straight down: a copy on another layer, no strength");
                    p.undo(); check (now == five && p.project().fill().layers[2].cuts == other, "one undo step");
                    drag ({ 24, 28 }, ctrl); check (now == five, "Ctrl + drag from an empty cell: nothing");
                }
                // the right button: an eraser
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 28), alt);
                click (e->fill, cellAt (0, 28), right);
                want = five; want[28] = {};
                check (now == want && e->fill.targets()[0] == 1u << 26, "right-click silences one cell, the rest stays selected");
                p.undo();
                check (now == five, "one undo step");
                drag ({ 25, 29 }, right);
                want = five; for (size_t c = 26; c < 30; ++c) want[c] = {};
                check (now == want && p.project().fill().layers[2].cuts == other, "right-drag silences all cells between two mouse events, also from an empty one");
                p.undo();
                check (now == five, "one undo step for the whole drag");
                {
                    const auto t = juce::Time::getCurrentTime();
                    auto ev = [&] (int l, int c) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), cellAt (l, c), right, 1.0f, 0, 0, 0, 0, &e->fill, &e->fill, t, cellAt (0, 27), t, 1, true); };
                    e->fill.mouseDown (ev (0, 27)); e->fill.mouseDrag (ev (2, 27)); e->fill.mouseDrag (ev (2, 27).withNewPosition (juce::Point<float> (-50.0f, 5000.0f))); e->fill.mouseUp (ev (2, 27));
                    check (now[27].vel == 0 && now[26] == five[26] && now[28] == five[28] && p.project().fill().layers[2].cuts[27].vel == 0, "over several layers, and out of the window");
                    p.undo();
                    check (now == five && p.project().fill().layers[2].cuts == other, "one undo step for that too");
                }
                click (e->fill, cellAt (0, 26)); click (e->fill, cellAt (0, 29), shift); click (e->fill, cellAt (0, 27));
                check (e->fill.targets()[0] == 1u << 27, "a plain click selects one again");
                p.undo();
                drag ({ 29, 30, 29 }, left);
                check (now == was, "back where it was: nothing changed");
            }
            e->drumsTab.onClick();
            check (! e->inFill() && e->selected == 1, "back to the drums");
            p.edit ([] (Project& q) { q.fills = {}; });
        }
        // ---- presets, the way the buttons use them ----
        p.presets.folder = work.getChildFile ("presets");
        p.presets.folder.deleteRecursively();
        auto same = [] (Project a, Project b) { a.bpm = b.bpm; a.followHost = b.followHost; return a.toTree().isEquivalentTo (b.toTree()); };
        auto sameSteps = [] (const Project& a, const Project& b) { for (size_t i = 0; i < (size_t) numPatterns; ++i) if (a.patterns[i].bars != b.patterns[i].bars || a.patterns[i].steps != b.patterns[i].steps) return false; return a.swing == b.swing && a.current == b.current; };
        auto sameSounds = [] (Project a, Project b) { b.patterns = a.patterns; b.swing = a.swing; b.current = a.current; b.bpm = a.bpm; b.followHost = a.followHost;
                                                      for (auto* q : { &a, &b }) for (auto& l : q->lanes) { if (l.path.isEmpty()) l = {}; l.mute = l.solo = l.lock = false; }
                                                      return a.toTree().isEquivalentTo (b.toTree()); };
        p.edit ([] (Project& q) { q.patterns[1].steps[0][3] = { 90, 2 }; q.lanes[1].length = 0.4f; q.lanes[2].pitch = -3.0f; q.swing = 0.3f; });
        const auto first = p.project();
        e->presetsTab.onClick();
        const auto utf8 = juce::String::fromUTF8 ("\xe3\x82\xb5\xe3\x83\x93: 1/2");     // Japanese, and characters a file name cannot have
        e->presets.name.setText (utf8);
        e->presets.saveButton.onClick();
        check (e->presets.rows.size() == 1 && e->presets.list.getSelectedRow() == 0 && e->presets.rows[0].name.startsWith (utf8.substring (0, 2)), "preset saved: " + e->presets.rows[0].info);
        p.edit ([] (Project& q) { q = Project::createDefault(); q.followHost = false; q.pattern().steps[2][1] = { 70, 1 }; });
        const auto second = p.project();
        e->presets.save();
        check (e->presets.rows.size() == 1, "without sounds there is nothing to save");
        for (int i = 0; i < 3; ++i) p.presets.add ({}, p.project());
        e->presets.refresh();
        check (e->presets.rows.size() == 4 && p.presets.folder.getChildFile ("Preset 3.sdpreset").existsAsFile(), "without a name they are numbered, none is overwritten");
        const auto at = [&] (const juce::File& f) { for (int i = 0; i < (int) e->presets.rows.size(); ++i) if (e->presets.rows[(size_t) i].file == f) return i; return -1; };
        const auto japanese = p.presets.folder.findChildFiles (juce::File::findFiles, false, utf8.substring (0, 2) + "*")[0];
        p.setTempo (140.0);
        e->presets.load (at (japanese));
        check (sameSounds (p.project(), first) && sameSteps (p.project(), second) && ! p.project().followHost && p.currentBpm() == 140.0, "preset brings back sounds and settings, the pattern stays");
        check (! japanese.loadFileAsString().contains ("<Pattern"), "no pattern in the file");
        {
            // a preset with other kinds in another order, over a pattern
            auto lane = [&] (Kind k, const juce::File& f, bool isLoop = false) { Lane l; l.kind = k; l.path = f.getFullPathName(); l.loop = isLoop; return l; };
            Project now, kit;
            now.lanes = { lane (Kind::kick, kick), lane (Kind::clap, snare), lane (Kind::hat, kick), lane (Kind::fx, kick) };
            now.patterns[0].steps[0][0] = now.patterns[2].steps[1][4] = { 100, 1 };
            kit.lanes = { lane (Kind::hat, snare), lane (Kind::topLoop, loop, true), lane (Kind::tom, snare), lane (Kind::kick, snare) };
            kit.patterns[0].steps[0].fill ({ 100, 1 });
            auto got = now;
            const int left = p.presets.apply (got, kit);
            check (left == 0 && sameSteps (got, now) && got.lanes.size() == 5 && got.lanes[0].kind == Kind::kick && got.lanes[0].path == snare.getFullPathName()
                   && got.lanes[1].kind == Kind::clap && got.lanes[1].path == snare.getFullPathName() && got.lanes[2].kind == Kind::hat && got.lanes[2].path == snare.getFullPathName()
                   && got.lanes[3].kind == Kind::topLoop && got.lanes[4].kind == Kind::tom, "sounds go to the lane of their kind, a lane with steps is never lost");
            while (got.lanes.size() < (size_t) maxLanes) { got.patterns[0].steps[got.lanes.size()][0] = { 100, 1 }; got.lanes.push_back (lane (Kind::perc, kick)); }
            Project more; more.lanes = { lane (Kind::fill, snare), lane (Kind::other, snare), lane (Kind::fx, snare), lane (Kind::fx, kick) };
            check (p.presets.apply (got, more) == 1 && got.lanes.size() == (size_t) maxLanes, "sounds without room are counted");
            {
                // mute, solo and lock: not saved, and ignored in older files that have them
                auto muted = first;
                muted.lanes[0].mute = muted.lanes[1].solo = muted.lanes[2].lock = true;
                const auto fresh = p.presets.add ("Muted", muted);
                const auto text = fresh.loadFileAsString();
                check (! text.contains ("mute") && ! text.contains ("solo") && ! text.contains ("lock"), "mute, solo and lock are not in the file");
                const auto older = p.presets.folder.getChildFile ("older.sdpreset");
                muted.toTree().createXml()->writeTo (older);
                const auto was = p.project();
                p.edit ([] (Project& q) { for (auto& l : q.lanes) l.mute = l.solo = l.lock = false; q.lanes[1].mute = q.lanes[2].solo = q.lanes[0].lock = true; });
                for (auto& f : { fresh, older })
                {
                    p.loadPreset (p.presets, f);
                    const auto& l = p.project().lanes;
                    check (! l[0].mute && l[1].mute && ! l[1].solo && l[2].solo && ! l[2].lock && l[0].lock && l[1].path == first.lanes[1].path, "loading " + f.getFileName() + " leaves them as they are");
                }
                Project empty; empty.lanes.clear();
                p.presets.apply (empty, muted);
                check (! empty.lanes.empty() && std::none_of (empty.lanes.begin(), empty.lanes.end(), [] (const Lane& l) { return l.mute || l.solo || l.lock; }), "new lanes are not muted");
                while (p.canUndo() && ! same (p.project(), was)) p.undo();
                fresh.deleteFile(); older.deleteFile();
            }
            // a preset as v1.2.2 wrote it
            const auto f = p.presets.folder.getChildFile ("old.sdpreset");
            first.toTree().createXml()->writeTo (f);
            const auto was = p.project();
            check (p.loadPreset (p.presets, f) == 0 && sameSteps (p.project(), was) && sameSounds (p.project(), first), "an older preset leaves the pattern alone as well");
            p.undo();
            f.deleteFile();
        }
        check (p.numMissing() == 0 && p.getSnapshot()->samples[1] != nullptr, "its sounds are there");
        shoot (juce::String (argv[2]).replace (".png", "-presets.png"));
        p.undo();
        check (same (p.project(), second), "undo after loading a preset");
        e->presets.startRename (at (japanese));
        e->presets.renamer.setText ("Preset 2");
        e->presets.renamer.onReturnKey();
        check (e->presets.rows.size() == 4 && ! japanese.exists() && p.presets.folder.getChildFile ("Preset 4.sdpreset").existsAsFile(), "renaming to a name in use keeps both");
        {
            SpliceDrumPadProcessor other (&p.library);
            check (other.loadPreset (p.presets, p.presets.folder.getChildFile ("Preset 4.sdpreset")) == 0 && sameSounds (other.project(), first), "another instance loads it");
            auto gone = first; gone.lanes[1].path = work.getChildFile ("gone.wav").getFullPathName();
            const auto f = p.presets.add ("Gone", gone);
            check (other.loadPreset (p.presets, f) == 0 && other.numMissing() == 1, "a preset with a deleted sound still loads");
            const auto before = other.project();
            f.replaceWithText ("<SpliceDrumPad>broken");
            check (other.loadPreset (p.presets, f) == -1 && same (other.project(), before), "a broken preset changes nothing");
        }
        e->presets.refresh();
        e->presets.search.setText ("preset 3", false); e->presets.show();
        check (e->presets.rows.size() == 1, "search");
        e->presets.search.clear(); e->presets.show();
        click (e->grid, e->grid.cell (4, 7).getCentre());
        check (e->presets.isVisible(), "entering steps keeps the preset page");
        click (e->grid, { 60.0f, (float) e->grid.row (1).getCentreY() });
        check (e->browser.isVisible() && ! e->presets.isVisible(), "clicking a lane's name shows the sounds");
        e->presets.load (at (p.presets.folder.getChildFile ("Preset 4.sdpreset")));
        {
            // ---- pattern presets ----
            p.patternPresets.folder = work.getChildFile ("pattern presets");
            p.patternPresets.folder.deleteRecursively();
            p.edit ([] (Project& q)
            {
                q.current = 1; q.swing = 0.4f; q.patterns[1] = {}; q.patterns[1].bars = 4;
                q.patterns[1].steps[0][0] = { 120, 1 }; q.patterns[1].steps[2][5] = { 60, 3 }; q.patterns[1].steps[6][63] = { 90, 1 }; q.patterns[1].steps[1][20] = { 100, 1 };
            });
            const auto a = p.project();
            e->patternsTab.onClick();
            e->patternPresets.name.setText ("Fill");
            e->patternPresets.save();
            const auto file = p.patternPresets.folder.getChildFile ("Fill.sdpattern");
            check (e->patternPresets.rows.size() == 1 && file.existsAsFile() && ! file.loadFileAsString().contains (".wav"), "pattern preset saved without sounds: " + e->patternPresets.rows[0].info);
            p.edit ([] (Project& q)
            {
                q.current = 3; q.swing = 0; q.patterns[3] = {}; q.patterns[3].bars = 1; q.patterns[3].steps[4][0] = { 100, 1 };
                std::swap (q.lanes[0], q.lanes[2]);             // other places, one kind missing
                q.lanes[1].kind = Kind::tom;
            });
            const auto b = p.project();
            e->patternPresets.load (0);
            const auto& c = p.project();
            const auto& s = c.pattern().steps;
            check (c.current == 3 && c.pattern().bars == 4 && c.swing == 0.4f && s[2][0].vel == 120 && s[0][5] == Step { 60, 3 } && s[6][63].vel == 90 && s[4][0].vel == 0, "pattern preset goes to the lanes of its kinds");
            const auto snareLane = std::find_if (c.lanes.begin(), c.lanes.end(), [] (const Lane& l) { return l.kind == Kind::snare; });
            check (snareLane != c.lanes.end() && snareLane->path.isEmpty() && s[(size_t) (snareLane - c.lanes.begin())][20].vel == 100, "a kind without a lane gets an empty one");
            bool others = c.patterns[1].steps == a.patterns[1].steps, sounds = c.master == b.master;
            for (size_t i = 0; i < b.lanes.size(); ++i) if (b.lanes[i].path.isNotEmpty()) sounds = sounds && c.lanes[i].path == b.lanes[i].path && c.lanes[i].length == b.lanes[i].length;
            check (others && sounds, "the sounds and the other patterns stay");
            for (int i = 0; i < 2; ++i) { p.edit ([i] (Project& q) { q.pattern().bars = i + 1; }); e->patternPresets.save(); }
            pump (50);
            check (e->patternPresets.name.isEmpty(), "the name field is empty after saving");
            shoot (juce::String (argv[2]).replace (".png", "-patterns.png"));
            p.edit ([] (Project& q) { q.pattern() = {}; });
            e->patternPresets.save();
            check (e->patternPresets.rows.size() == 3, "an empty pattern is not saved");
            while (p.canUndo() && ! same (p.project(), b)) p.undo();
            check (same (p.project(), b), "undo after loading a pattern");
            e->showPage (SpliceDrumPadEditor::Page::sounds);
        }
        {
            // ---- shuffle ----
            e->showPage (SpliceDrumPadEditor::Page::sounds);
            e->fillTab.onClick();
            p.edit ([] (Project& q) { q.fills = {}; q.currentFill = 0; });
            const SampleInfo *phrase = nullptr, *hit = nullptr;
            for (auto& x : p.library.items()) { if (x.file.getFileName().contains ("fill_176")) phrase = &x; if (x.kind == Kind::snare && ! x.loop) hit = &x; }
            const auto ph = *phrase, sn = *hit;
            p.setLaneSample (firstLayer, ph); p.setLaneSample (firstLayer + 1, sn);
            const auto sorted = [] (const Layer& l) { std::vector<int> v; for (auto& c : l.cuts) v.push_back (c.vel * 100000 + c.part * 100 + c.roll * 10 + c.back); std::sort (v.begin(), v.end()); return v; };
            for (int length : { 4, 8, 16, 32 })
            {
                p.edit ([length] (Project& q) { auto& fl = q.fill(); fl.length = length; fl.every = 4; fl.layers[0].cuts = plainCuts (true, 16, length); fl.layers[1].cuts = plainCuts (false, 1, length); });
                bool same = true, moved = true, stays = true;
                for (int n = 0; n < 40; ++n)
                {
                    const auto b = p.project().fill();
                    click (e->fill, e->fill.icon (n % 2, SpliceDrumPadEditor::FillView::shuffle).getCentre().toFloat());
                    const auto& a = p.project().fill();
                    const size_t l = (size_t) (n % 2), o = 1 - l;
                    same = same && sorted (a.layers[l]) == sorted (b.layers[l]) && a.layers[l].sound.path == b.layers[l].sound.path;
                    moved = moved && a.layers[l].cuts != b.layers[l].cuts;
                    stays = stays && a.layers[o].cuts == b.layers[o].cuts;
                    for (int c = 0; c < a.firstCell(); ++c) stays = stays && a.layers[l].cuts[(size_t) c] == b.layers[l].cuts[(size_t) c];
                }
                check (same && moved && stays, "shuffle: same steps, new order, only this layer, " + juce::String (length) + " steps");
            }
            const auto b4 = p.project().fill().layers[0].cuts;
            click (e->fill, e->fill.icon (0, SpliceDrumPadEditor::FillView::shuffle).getCentre().toFloat());
            p.undo();
            check (p.project().fill().layers[0].cuts == b4, "shuffle is one undo step");
            p.edit ([] (Project& q) { for (auto& c : q.fill().layers[1].cuts) c = { 100, 1, 0, false }; });
            {
                using V = SpliceDrumPadEditor::FillView;
                const auto press = [&] (int l, V::Zone z) { click (e->fill, e->fill.icon (l, z).getCentre().toFloat()); };
                const auto layerNow = [&] (int l) { return p.project().fill().layers[(size_t) l]; };
                p.edit ([] (Project& q) { auto& fl = q.fill(); fl.length = 16; for (auto& l : fl.layers) l.unshuffled.clear(); fl.layers[0].cuts = plainCuts (true, 16, 16); fl.layers[0].cuts[20] = { 90, 2, 1, true }; fl.layers[1].cuts = {}; fl.layers[1].cuts[18] = { 80, 1, 0, false }; fl.layers[1].cuts[29] = { 70, 3, 0, false }; });
                const auto a = layerNow (0).cuts, b = layerNow (1).cuts;
                check (! e->fill.canReset (1), "reset is dim for hits that are not shuffled");
                for (int n = 0; n < 5; ++n) { press (0, V::shuffle); press (1, V::shuffle); }
                const auto saved = Project::fromTree (p.project().toTree()).fill();
                const auto other = layerNow (1).cuts;
                press (0, V::reset);
                check (layerNow (0).cuts == a && layerNow (1).cuts == other, "reset: the order before five shuffles, only this layer");
                p.undo();
                check (layerNow (0).cuts != a && e->fill.canReset (0), "reset is one undo step");
                press (0, V::reset); press (1, V::reset);
                check (layerNow (1).cuts == b, "reset: hits too");
                press (1, V::reset);
                check (layerNow (1).cuts == b, "reset again leaves hits alone");
                press (0, V::reset);
                check (layerNow (0).cuts == plainCuts (true, p.phraseSteps (firstLayer), 16), "reset again: a phrase as recorded");
                p.edit ([&] (Project& q) { q.fill() = saved; });
                press (0, V::reset); press (1, V::reset);
                check (layerNow (0).cuts == a && layerNow (1).cuts == b, "reset works after the project is opened again");
                press (0, V::shuffle); p.chop (0, SpliceDrumPadProcessor::Chop::random);
                const auto c = layerNow (0).cuts;
                press (0, V::shuffle); press (0, V::reset);
                check (layerNow (0).cuts == c, "reset after random cuts: back to those cuts");
                p.edit ([] (Project& q) { q.fill().layers[1].cuts = plainCuts (false, 1, 16); });
                press (1, V::shuffle);
                p.edit ([] (Project& q) { q.fill().layers[1].cuts = plainCuts (false, 1, 16); });
                press (1, V::reset);
                check (layerNow (1).unshuffled.empty(), "reset also when it was shuffled back into its order");
                do press (1, V::shuffle); while (layerNow (1).cuts[31].vel == 0 && layerNow (1).cuts[30].vel == 0);
                p.edit ([] (Project& q) { q.fill().length = 4; });
                press (1, V::reset);
                check (layerNow (1).cuts == plainCuts (false, 1, 4), "reset after a shorter length is not silent");
                p.edit ([] (Project& q) { q.fill().length = 16; for (auto& x : q.fill().layers[1].cuts) x = { 100, 1, 0, false }; });
            }
            {
                // ---- steps of an 8th, by mouse ----
                const auto keep = p.project();
                p.edit ([] (Project& q) { auto& fl = q.fill(); fl.length = 16; fl.layers[0].cuts = plainCuts (true, 16, 16); fl.layers[1].cuts = {}; });
                const float w = e->fill.cell (0, 16).getWidth();
                e->fill.grids[1]->onClick(); pump (50);
                const auto now = [&] (int l, int c) { return p.project().fill().layers[(size_t) l].cuts[(size_t) c]; };
                check (p.project().fill().grid == 2 && e->fill.grids[1]->getToggleState() && std::abs (e->fill.cell (0, 16).getWidth() - 2 * w) < 0.01f && e->fill.find (e->fill.cell (0, 30).getCentre().toInt()).cell == 30 && e->fill.find (e->fill.cell (0, 18).getBottomRight().toInt() - juce::Point<int> (3, 3)).cell == 18, "1/8: eight wide steps");
                click (e->fill, e->fill.cell (1, 22).getCentre());
                check (now (1, 22).vel > 0 && now (1, 23).vel == 0 && now (1, 21).vel == 0, "a click fills one");
                shoot (juce::String (argv[2]).replace (".png", "-eighths.png"));
                e->fade.slider.setValue (0.8, juce::sendNotificationSync); pump (50);
                check (e->fade.isVisible() && std::abs (p.project().fill().fade - 0.8f) < 0.001f, "the knob for the fade");
                shoot (juce::String (argv[2]).replace (".png", "-fade.png"));
                p.undo();
                e->fill.grids[0]->onClick(); pump (50);
                check (p.project().fill().grid == 1 && now (0, 17).vel > 0 && now (1, 22).vel > 0, "1/16 again");
                p.undo(); check (p.project().fill().grid == 2, "one undo step");
                p.edit ([&] (Project& q) { q = keep; });
            }
            {
                const auto keep = p.project();
                p.edit ([] (Project& q) { auto& fl = q.fill(); fl.length = 16; for (auto& l : fl.layers) l.unshuffled.clear(); fl.layers[1].cuts = {}; fl.layers[1].cuts[18] = { 80, 1, 0, false }; fl.layers[1].cuts[29] = { 70, 3, 0, false }; });
                p.setLaneSample (firstLayer + 2, sn);
                p.chop (0, SpliceDrumPadProcessor::Chop::random);
                const auto b = p.project().fill().layers[1].cuts;
                p.shuffle (0); p.shuffle (1);
                const auto before = p.project().fill();
                e->randomSounds();
                const auto after = p.project().fill();
                check (after.layers[1].sound.path != before.layers[1].sound.path && after.layers[2].sound.path != before.layers[2].sound.path && after.layers[3].sound.path.isEmpty(), "Random sounds in a fill: every layer with a sound gets another one");
                check (after.layers[0].cuts == plainCuts (true, p.phraseSteps (firstLayer), after.length) && after.layers[1].cuts == b && ! e->fill.canReset (0) && ! e->fill.canReset (1), "and their order is reset");
                check (after.length == before.length && after.every == before.every, "length stays");
                p.undo();
                const auto u = p.project().fill();
                bool back = true;
                for (int l = 0; l < maxLayers; ++l) back = back && u.layers[(size_t) l].cuts == before.layers[(size_t) l].cuts && u.layers[(size_t) l].sound.path == before.layers[(size_t) l].sound.path;
                check (back, "one undo brings back sounds and order");
                p.edit ([&] (Project& q) { q = keep; });
            }
            const auto c4 = p.project().fill().layers[1].cuts;
            click (e->fill, e->fill.icon (1, SpliceDrumPadEditor::FillView::shuffle).getCentre().toFloat());
            check (p.project().fill().layers[1].cuts == c4, "nothing to shuffle when all steps are the same");
            p.stopAll();
            p.edit ([] (Project& q) { q.fills = {}; });
            {
                // ---- the window opens the way it was closed (one window at a time, as in a DAW, so in a plug-in of its own) ----
                using E = SpliceDrumPadEditor;
                Library lib2 (work.getChildFile ("view.settings"));
                SpliceDrumPadProcessor q (&lib2), r (&lib2);
                const auto open = [] (SpliceDrumPadProcessor& x) { return std::unique_ptr<juce::AudioProcessorEditor> (x.createEditorIfNeeded()); };
                const auto as = [] (std::unique_ptr<juce::AudioProcessorEditor>& w) { return dynamic_cast<E*> (w.get()); };
                auto w = open (q);
                check (! as (w)->inFill() && as (w)->browser.isVisible(), "a new one opens with the drums");
                as (w)->fillTab.onClick(); q.addLayer(); q.addLayer(); as (w)->selectLane (firstLayer + 2); as (w)->patternsTab.onClick();
                w.reset(); w = open (q);
                check (as (w)->inFill() && as (w)->fillPresets.isVisible() && as (w)->selected == firstLayer + 2 && as (w)->fillTab.getToggleState() && as (w)->patternsTab.getToggleState(), "closed on the Fill page, it opens there again");
                juce::MemoryBlock m; q.getStateInformation (m);
                r.setStateInformation (m.getData(), (int) m.getSize());
                auto w2 = open (r);
                check (as (w2)->inFill() && as (w2)->fillPresets.isVisible(), "also after the project is opened again");
                as (w2)->drumsTab.onClick(); r.setStateInformation (m.getData(), (int) m.getSize());
                w2.reset(); w2 = open (r);
                check (! as (w2)->inFill(), "a window that is open is not switched from outside");
                as (w)->soundsTab.onClick(); as (w)->drumsTab.onClick(); as (w)->selectLane (1);
                w.reset(); w = open (q);
                check (! as (w)->inFill() && as (w)->browser.isVisible() && as (w)->selected == 1, "closed on the drums, it opens there");
                w.reset(); w2.reset();
            }
            {
                // ---- the buttons beside the tabs say what is heard, not the page ----
                using E = SpliceDrumPadEditor;
                const auto loud = [] (const juce::AudioBuffer<float>& b) { return b.getMagnitude (0, b.getNumSamples()); };
                Library lib3 (work.getChildFile ("only.settings"));
                SpliceDrumPadProcessor q (&lib3); q.setTempo (120);
                SampleInfo k; k.file = kick; k.kind = Kind::kick; k.seconds = 0.4;
                q.setLaneSample (0, k);
                q.edit ([] (Project& x) { x.pattern().steps[0].fill ({}); for (int i = 0; i < 32; i += 4) x.pattern().steps[0][(size_t) i] = { 127, 1 }; x.followHost = true; x.fill().every = 2; });
                juce::MidiMessageSequence notes; notes.addEvent (juce::MidiMessage::noteOn (1, 36, 1.0f), 960);
                std::unique_ptr<juce::AudioProcessorEditor> w (q.createEditorIfNeeded());
                auto* v = dynamic_cast<E*> (w.get());
                const auto normal = play (q, sr, 120, 0, 4);
                check (loud (normal) > 0.1f, "drums play on their page");
                v->showFill (true);
                check (difference (normal, play (q, sr, 120, 0, 4)) < 1.0e-5f, "the Fill page changes nothing in it");
                v->soundButtons[0].clicked ({}); pump (30);
                check (! q.project().sounds[0] && ! v->soundButtons[0].getToggleState() && v->soundButtons[1].getToggleState(), "the speaker of the drums, on the Fill page");
                {
                    const auto img = v->createComponentSnapshot (v->getLocalBounds(), true, 2.0f);
                    const auto f = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2]).replace (".png", "-speakers.png"));
                    f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os);
                }
                check (loud (play (q, sr, 120, 0, 4, &notes)) == 0.0f, "drums off: neither the pattern nor MIDI");
                SampleInfo sn3; sn3.file = snare; sn3.kind = Kind::snare; sn3.seconds = 0.2;
                q.setLaneSample (firstLayer, sn3);
                q.edit ([] (Project& x) { auto& f = x.fill(); f.stopDrums = false; f.length = 8; f.layers[0].sound.loop = false; f.layers[0].sound.length = secondsToLength (0.05); f.layers[0].cuts = {}; f.layers[0].cuts[24] = { 127, 1, 0, false }; });
                const auto fillOnly = play (q, sr, 120, 0, 4);
                check (fillOnly.getMagnitude (0, (int) (2.9 * sr)) == 0.0f && fillOnly.getMagnitude ((int) (2.99 * sr), (int) (0.1 * sr)) > 0.05f, "the fill plays, in its place");
                // the Play button: the fill at once, then every bar
                q.setFreeRun (true, 1);
                juce::AudioBuffer<float> run (2, (int) (5 * sr)); juce::MidiBuffer none3;
                for (int i = 0; i < run.getNumSamples(); i += 480) { juce::AudioBuffer<float> part (run.getArrayOfWritePointers(), 2, i, 480); q.processBlock (part, none3); }
                bool exact = true;
                for (int n = 0; n < 3; ++n) exact = exact && run.getMagnitude ((int) (n * 2 * sr), (int) (0.05 * sr)) > 0.05f && run.getMagnitude ((int) ((n * 2 + 0.3) * sr), (int) (juce::jmin (1.69, 4.69 - n * 2) * sr)) == 0.0f;
                check (exact, "Play, only the fill is on: at once and then every bar");
                q.stopAll(); play (q, sr, 120, 0, 0.1);
                {
                    // switched off while it still sounds: gone within a few ms
                    q.edit ([] (Project& x) { x.fill().layers[0].sound.length = 1.0f; });
                    juce::AudioBuffer<float> part (2, 480); juce::MidiBuffer m;
                    q.setFreeRun (true, 1);
                    for (int i = 0; i < 4; ++i) { m.clear(); q.processBlock (part, m); }
                    const float ringing = loud (part);
                    q.setSounds (1, false);
                    for (int i = 0; i < 3; ++i) { m.clear(); q.processBlock (part, m); }
                    check (ringing > 0.01f && loud (part) == 0.0f, "a speaker switched off cuts what still sounds");
                    q.setSounds (1, true); q.stopAll(); play (q, sr, 120, 0, 0.1);
                    q.edit ([] (Project& x) { x.fill().layers[0].sound.length = secondsToLength (0.05); });
                }
                w.reset();
                check (play (q, sr, 120, 0, 2).getMagnitude (0, (int) (2 * sr)) == 0.0f, "with the window closed it stays like that");
                w.reset (q.createEditorIfNeeded()); v = dynamic_cast<E*> (w.get());
                check (v->inFill() && ! v->soundButtons[0].getToggleState(), "and in a new window");
                v->soundButtons[1].clicked (juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
                v->soundButtons[1].clicked (juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
                check (q.project().sounds == std::array<bool, 4> { { true, true, true, true } } && loud (play (q, sr, 120, 0, 2)) > 0.1f, "right-click: all of them again");
                {
                    // with the drums: a bar of them, then the fill
                    q.edit ([] (Project& x) { x.fill().every = 4; x.fill().stopDrums = true; x.fill().layers[0].cuts[24] = { 127, 1, 0, false }; });
                    q.setFreeRun (true, 1);
                    int first = -1; juce::MidiBuffer none4; juce::AudioBuffer<float> part (2, 480);
                    for (int n = 0; n < (int) (5 * sr) / 480 && first < 0; ++n) { q.processBlock (part, none4); if (q.playingCell() >= 24) first = n * 480; }
                    check (std::abs (first / sr - 3.0) < 0.03, "Play on the Fill page with the drums: the fill comes after a bar");
                    q.stopAll(); play (q, sr, 120, 0, 0.1);
                }
                v->showFill (false);
                check (loud (play (q, sr, 120, 0, 2)) > 0.1f, "on the page of the drums too");
                // Clear fill
                v->showFill (true);
                q.edit ([] (Project& x) { x.fills[1] = x.fills[0]; });
                const auto b = q.project();
                v->clearAll.onClick();
                check (q.project().fill().empty() && q.project().fill().layers[0].cuts[24].vel == 0 && ! q.project().fills[1].empty() && q.project().lanes[0].path == b.lanes[0].path && q.project().pattern().steps == b.pattern().steps, "Clear fill: only this fill");
                q.undo();
                check (q.project().fill().layers[0].sound.path == b.fill().layers[0].sound.path && q.project().fill().layers[0].cuts == b.fill().layers[0].cuts, "undo brings it back");
            }
            {
                // ---- the check box ----
                p.edit ([] (Project& q) { q.fills = {}; });
                e->showFill (true);
                ed->setSize (1040, 620);
                const auto place = e->byMidi.getBounds();
                e->byMidi.setToggleState (true, juce::dontSendNotification); e->byMidi.onClick(); pump (50);
                check (p.project().byMidi && e->fill.every[0]->isEnabled(), "Only on MIDI: one switch for all");
                shoot (juce::String (argv[2]).replace (".png", "-bymidi.png"));
                bool there = true;
                for (int t : { 0, 1, 2, 3 }) { e->showTab (t); there = there && e->byMidi.isVisible() && e->byMidi.getToggleState() && e->byMidi.getBounds() == place; }
                check (there, "on every page, at the same place");
                {
                    e->showTab (1);
                    const auto was = p.project().swing;
                    e->swing.slider.setValue (0.6, juce::sendNotificationSync);
                    check (e->swing.isVisible() && std::abs (p.project().swing - 0.6f) < 0.001f, "Swing: the one knob on the page of the fill too");
                    shoot (juce::String (argv[2]).replace (".png", "-bymidi.png"));
                    e->showTab (0);
                    check (e->swing.isVisible() && std::abs (e->swing.slider.getValue() - 0.6) < 0.001, "the drums show the same");
                    p.undo(); check (p.project().swing == was, "one undo step");
                    e->showTab (2); check (! e->swing.isVisible(), "cymbals have none");
                }
                e->showTab (0); shoot (juce::String (argv[2]).replace (".png", "-bymidi0.png"));
                e->byMidi.setToggleState (false, juce::dontSendNotification); e->byMidi.onClick(); pump (50);
                check (! p.project().byMidi, "and back");
                {
                    // the steps of the drums, by mouse
                    const auto keep = p.project();
                    auto& v = e->grid;
                    const auto now = juce::Time::getCurrentTime();
                    p.edit ([] (Project& q) { for (int l : { 0, 1, 2 }) q.pattern().steps[(size_t) l] = {}; for (int i : { 2, 3, 4 }) q.pattern().steps[1][(size_t) i] = { 100, 3 }; });
                    auto ev = [&] (juce::Point<float> to, juce::Point<float> from, bool moved) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), to, juce::ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, &v, &v, now, from, now, 1, moved); };
                    auto drag = [&] (juce::Point<float> a, juce::Point<float> b) { v.mouseDown (ev (a, a, false)); for (int i = 1; a != b && i <= 4; ++i) v.mouseDrag (ev (a + (b - a) * (i / 4.0f), a, true)); v.mouseUp (ev (b, a, a != b)); };
                    const auto x = [&] (int c) { return v.cell (1, c).getCentre(); };
                    const auto st = [&] (int l, int c) { return p.project().pattern().steps[(size_t) l][(size_t) c]; };
                    drag (x (3), x (3).translated (2, 40)); check (st (1, 3).vel == 60 && st (1, 3).roll == 3 && st (0, 3).vel == 0 && st (2, 3).vel == 0, "drums, drag down: softer, the lanes around stay");
                    p.undo(); check (st (1, 3).vel == 100, "one undo step");
                    drag (x (3), x (3).translated (0, -20)); check (st (1, 3).vel == 120, "drag up: stronger");
                    drag (x (3), x (3).translated (0, 300)); check (st (1, 3).vel == 1, "never off that way");
                    drag (x (3), x (3)); check (st (1, 3).vel == 0 && st (1, 2).vel == 100, "click: off");
                    drag (x (3), x (3)); check (st (1, 3).vel == 100, "click: on");
                    drag (x (2), x (4)); check (st (1, 2).vel == 0 && st (1, 3).vel == 0 && st (1, 4).vel == 0, "drag to the side from a hit: off");
                    drag (x (6), x (8).translated (0, 40)); check (st (1, 6).vel == 100 && st (1, 7).vel == 100 && st (1, 8).vel == 100 && st (2, 8).vel == 0, "from an empty step: on");
                    p.edit ([&] (Project& q) { q = keep; });
                }
                e->showFill (true);
                ed->setSize (1220, 720);
                p.edit ([] (Project& q) { q.fills = {}; });
            }
            {
                // ---- layers: add, copy, remove ----
                using V = SpliceDrumPadEditor::FillView;
                p.edit ([] (Project& q) { q.fills = {}; q.currentFill = 0; });
                e->showFill (true);
                const auto fillNow = [&] { return p.project().fill(); };
                p.setLaneSample (firstLayer, ph);
                p.chop (0, SpliceDrumPadProcessor::Chop::random);
                p.edit ([] (Project& q) { auto& s = q.fill().layers[0].sound; s.pan = 0.5f; s.volume = -3.0f; });
                e->fill.addLayer(); p.setLaneSample (firstLayer + 1, sn);
                const auto a = fillNow();
                e->selectLane (firstLayer); e->fill.copyRow.onClick();
                auto b = fillNow();
                check (b.numLayers() == 3 && e->selected == firstLayer + 1 && b.layers[1].cuts == a.layers[0].cuts && b.layers[1].sound.path == a.layers[0].sound.path && b.layers[1].sound.pan == 0.5f && b.layers[2].sound.path == a.layers[1].sound.path && b.layers[2].cuts == a.layers[1].cuts, "Copy layer: the same again right below, the others move down");
                pump (50);
                juce::AudioBuffer<float> one, two;
                renderFill (*p.getSnapshot(), 140, sr, 0, one); renderFill (*p.getSnapshot(), 140, sr, 1, two);
                check (one.getMagnitude (0, one.getNumSamples()) > 0.01f && difference (one, two) < 1.0e-6f, "and it sounds the same");
                p.undo();
                check (fillNow().numLayers() == 2 && fillNow().layers[1].sound.path == a.layers[1].sound.path, "one undo step");
                e->selectLane (firstLayer); e->fill.removeRow.onClick();
                b = fillNow();
                check (b.numLayers() == 1 && b.layers[0].sound.path == a.layers[1].sound.path && b.layers[1].sound.path.isEmpty() && e->selected == firstLayer, "Remove: the ones below move up");
                p.undo();
                while (e->fill.hasAddRow() && e->fill.rows() < maxLayers) e->fill.addLayer();
                pump (50);
                check (fillNow().numLayers() == maxLayers && ! e->fill.hasAddRow() && ! e->fill.copyRow.isEnabled() && p.addLayer() == -1 && p.duplicateLayer (0) == -1, "full at " + juce::String (maxLayers));
                p.setLaneSample (firstLayer + maxLayers - 1, sn); pump (50);
                ed->setSize (1040, 620); pump (50);
                bool fits = e->fill.row (maxLayers - 1).getBottom() <= e->fill.copyRow.getY();
                for (int l = 0; l < maxLayers; ++l) { const auto s2 = e->fill.find (e->fill.icon (l, V::mute).getCentre()); fits = fits && s2.layer == l && s2.zone == V::mute; }
                check (fits, "all of them fit in the smallest window");
                shoot (juce::String (argv[2]).replace (".png", "-layers8.png"));
                ed->setSize (1220, 720); pump (50);
                shoot (juce::String (argv[2]).replace (".png", "-layers8big.png"));
                renderFill (*p.getSnapshot(), 140, sr, maxLayers - 1, one);
                check (one.getMagnitude (0, one.getNumSamples()) > 0.01f, "the last one sounds");
                const auto again = Project::fromTree (p.project().toTree()).fill();
                check (again.numLayers() == maxLayers && again.layers[7].sound.path == sn.file.getFullPathName(), "saved with the project");
                e->selectLane (firstLayer + maxLayers - 1);
                while (e->fill.rows() > 1) e->fill.removeRow.onClick();
                check (e->selected == firstLayer && fillNow().layers[0].cuts == a.layers[0].cuts, "back to one");
                e->fill.removeRow.onClick();
                check (fillNow().empty() && fillNow().numLayers() == 1 && fillNow().layers[0].cuts == Layer().cuts, "the last one is emptied");
                p.undo();
                check (p.copyLayerTo (0, 2) == 0 && p.project().fills[2].layers[0].cuts == a.layers[0].cuts && p.project().fills[2].length == a.length && p.project().currentFill == 0, "copied to another fill");
                p.undo();
                // projects from before: four layers in the file, the empty ones at the end do not show
                auto t = p.project().toTree();
                auto old = t.getChildWithName ("Fill"); old.removeProperty ("shown", nullptr);
                while (old.getNumChildren() < 4) old.appendChild (Project().toTree().getChildWithName ("Fill").getChild (0).createCopy(), nullptr);
                check (Project::fromTree (t).fill().numLayers() == 1, "older project: only the layers in use");
                old.getChild (2).setProperty ("path", sn.file.getFullPathName(), nullptr);
                check (Project::fromTree (t).fill().numLayers() == 3 && Project::fromTree (t).fill().layers[2].sound.path.isNotEmpty(), "older project: a gap stays");
                p.edit ([] (Project& q) { q.fills = {}; });
            }
            {
                // ---- the pages for cymbals and risers ----
                p.edit ([] (Project& q) { q.fills = {}; q.currentFill = 0; q.corners = Project().corners; });
                const auto now = juce::Time::getCurrentTime();
                const auto clearAt = e->clearAll.getBounds();
                for (int page : { 2, 3 })
                {
                    auto& v = page == 2 ? e->cymbals : e->risers;
                    using V = SpliceDrumPadEditor::CornerView;
                    (page == 2 ? e->cymbalsTab : e->risersTab).onClick(); pump (50);
                    check (v.isVisible() && ! e->grid.isVisible() && ! e->fill.isVisible() && e->selected == cornerSlot (page - 2, 0) && v.rows() == 1 && e->clearAll.isVisible() && e->clearSteps.isVisible() && e->clearAll.getBounds() == clearAt && ! e->patternsTab.isVisible(), "page " + juce::String (page) + " opens, Clear is where it was");
                    check (e->browser.kind == (int) (page == 2 ? Kind::cymbal : Kind::fx) && e->browser.risers.isVisible() == (page == 3), "the list shows what belongs there");
                    auto ev = [&] (juce::Point<float> to, juce::Point<float> from, bool moved, int mods) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), to, mods, 1.0f, 0, 0, 0, 0, &v, &v, now, from, now, 1, moved); };
                    auto drag = [&] (juce::Point<float> a, juce::Point<float> b, int mods = juce::ModifierKeys::leftButtonModifier) { v.mouseDown (ev (a, a, false, mods)); if (a != b) v.mouseDrag (ev (b, a, true, mods)); v.mouseUp (ev (b, a, a != b, mods)); };
                    const auto x = [&] (int c) { return v.cell (0, c).getCentre(); };
                    const auto now2 = [&] (int c) { return (int) v.data().rows[0].steps[(size_t) c]; };
                    e->useSample (sn, e->selected); pump (50);
                    check (v.data().rows[0].sound.path == sn.file.getFullPathName() && p.project().sounds[(size_t) 2 + (size_t) v.corner] && ! e->detail.asLoop.isVisible(), "a sound goes in");
                    drag (x (4), x (4)); check (now2 (4) == 100 && now2 (page == 2 ? 0 : 15) == 100, "click: on");
                    drag (x (4), x (4).translated (0, 30)); check (now2 (4) == 70, "drag down: softer");
                    drag (x (4), x (6)); check (now2 (4) == 0 && now2 (6) == 70, "drag to the side: moves");
                    p.undo(); check (now2 (4) == 70, "one undo step");
                    drag (x (4), x (4)); check (now2 (4) == 0, "click again: off");
                    if (page == 3) { drag (x (15), x (13)); check (now2 (15) == 0 && now2 (13) == 100, "a riser moves to before the bar line"); drag (x (13), x (15)); }
                    drag (x (8), x (11)); check (now2 (8) == 100 && now2 (9) == 100 && now2 (11) == 100, "paint");
                    drag (x (12), x (9), juce::ModifierKeys::rightButtonModifier); check (now2 (8) == 100 && now2 (9) == 0 && now2 (11) == 0, "right-drag: off");
                    const int ctrlDrag = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier;
                    drag (x (8), x (11), ctrlDrag); check (now2 (8) == 100 && now2 (11) == 100 && now2 (9) == 0, "Ctrl + drag: a copy");
                    p.undo(); check (now2 (8) == 100 && now2 (11) == 0, "one undo step");
                    drag (x (8), x (8), ctrlDrag); check (now2 (8) == 100, "Ctrl + click: nothing");
                    drag (v.row (1).getCentre().toFloat(), v.row (1).getCentre().toFloat()); pump (50);
                    check (v.rows() == 2 && e->selected == v.slot (1), "Add layer");
                    juce::Component from;
                    v.itemDropped ({ "sample:" + ph.file.getFullPathName(), &from, v.row (2).getCentre() });
                    check (v.rows() == 3 && e->selected == v.slot (2) && p.project().at (v.slot (2)).path == ph.file.getFullPathName(), "a sound dropped on Add layer");
                    pump (50);
                    drag (x (8), v.cell (2, 6).getCentre(), ctrlDrag);
                    check (now2 (8) == 100 && v.data().rows[2].steps[6] == 100 && e->selected == v.slot (2), "Ctrl + drag: a copy on another layer");
                    p.undo(); pump (50);
                    shoot (juce::String (argv[2]).replace (".png", page == 2 ? "-cymbals.png" : "-risers.png"));
                    while (v.hasAddRow()) v.addRow();
                    ed->setSize (1040, 620); pump (50);
                    check (v.row (maxRows - 1).getBottom() <= v.copyRow.getY() && v.find (v.icon (maxRows - 1, V::mute).getCentre()).zone == V::mute, "all fit in the smallest window");
                    shoot (juce::String (argv[2]).replace (".png", page == 2 ? "-cymbals8.png" : "-risers8.png"));
                    ed->setSize (1220, 720); pump (50);
                    e->clearSteps.onClick(); check (now2 (0) == 0 && now2 (15) == 0 && ! v.data().empty(), "Clear steps");
                    e->clearAll.onClick(); check (v.data().empty() && v.rows() == 1 && e->selected == v.slot (0), "Clear all");
                }
                e->fillTab.onClick(); pump (50);
                e->fill.addRandom();
                check (e->fill.rows() == 1 && p.project().at (firstLayer).path.isNotEmpty(), "the dice of Add layer: the empty first layer is used");
                e->fill.addRandom();
                check (e->fill.rows() == 2 && p.project().at (firstLayer + 1).kind == Kind::fill && p.project().at (firstLayer + 1).path.isNotEmpty() && e->selected == firstLayer + 1, "the dice of Add layer brings a random fill");
                pump (50);
                shoot (juce::String (argv[2]).replace (".png", "-addlayer.png"));
                check (e->fill.find (e->fill.icon (2, SpliceDrumPadEditor::FillView::addDice).getCentre()).zone == SpliceDrumPadEditor::FillView::addDice && e->fill.find (e->fill.row (2).getCentre()).zone == SpliceDrumPadEditor::FillView::add, "it is found under the mouse");
                e->showTab (0);
                p.edit ([] (Project& q) { q.fills = {}; q.corners = Project().corners; });
            }
            // ---- fill presets ----
            p.fillPresets.folder = work.getChildFile ("fill presets");
            p.fillPresets.folder.deleteRecursively();
            e->showPage (SpliceDrumPadEditor::Page::sounds);
            e->fillTab.onClick();
            e->patternsTab.onClick();
            check (e->fillPresets.isVisible() && ! e->patternPresets.isVisible() && e->patternsTab.getButtonText() == "Fill presets", "the third tab shows the presets of fills");
            e->fillPresets.save();
            check (e->fillPresets.rows.empty(), "an empty fill is not saved");
            p.edit ([] (Project& q) { q.fills = {}; q.currentFill = 1; });
            p.setLaneSample (firstLayer, ph); p.setLaneSample (firstLayer + 2, sn);
            p.chop (0, SpliceDrumPadProcessor::Chop::random);
            p.edit ([] (Project& q) { auto& fl = q.fill(); fl.every = 8; fl.length = 8; fl.stopDrums = false; fl.layers[2].sound.pan = 0.25f; fl.layers[2].sound.mute = true; fl.layers[2].cuts[30] = { 77, 3, 0, true }; });
            const auto saved = p.project().fill();
            e->fillPresets.name.setText ("Mine"); e->fillPresets.save();
            const auto text = p.fillPresets.folder.getChildFile ("Mine.sdfill").loadFileAsString();
            check (e->fillPresets.rows.size() == 1 && text.contains ("fill_176") && ! text.contains ("<Lane") && ! text.contains ("every") && ! text.contains ("mute"), "fill preset saved: " + e->fillPresets.rows[0].info);
            p.edit ([] (Project& q) { q.fills[1].layers[1].sound.path = "x"; q.currentFill = 2; q.fills[2].every = 2; });
            const auto b = p.project();
            e->fillPresets.load (0);
            const auto& c = p.project();
            const auto& g = c.fill();
            bool good = c.currentFill == 2 && c.sounds[1] && g.every == 2 && g.length == 8 && ! g.stopDrums && g.layers[2].sound.pan == 0.25f && ! g.layers[2].sound.mute && g.layers[1].sound.path.isEmpty();
            for (int l = 0; l < maxLayers; ++l) good = good && g.layers[(size_t) l].cuts == saved.layers[(size_t) l].cuts && g.layers[(size_t) l].sound.path == saved.layers[(size_t) l].sound.path;
            check (good, "it goes into the fill you see, where it plays stays");
            check (c.lanes.size() == b.lanes.size() && c.lanes[0].path == b.lanes[0].path && c.pattern().steps == b.pattern().steps && c.fills[1].layers[1].sound.path == "x" && c.master == b.master, "drums and the other fills stay");
            check (p.isFreeRunning(), "and is heard at once");
            pump (100);
            shoot (juce::String (argv[2]).replace (".png", "-fillpresets.png"));
            p.stopAll();
            p.undo();
            check (p.project().fill().empty(), "undo after loading a fill");
            p.fillPresets.folder.getChildFile ("Bad.sdfill").replaceWithText ("<SpliceDrumPad/>");
            e->fillPresets.refresh();
            for (int i = 0; i < 2; ++i) if (e->fillPresets.rows[(size_t) i].name == "Bad") e->fillPresets.load (i);
            check (p.project().fill().empty(), "a broken one changes nothing");
            e->drumsTab.onClick();
            check (! e->fillPresets.isVisible() && ! e->patternPresets.isVisible() && e->presetsTab.isVisible() && e->patternsTab.getButtonText() == "Pattern presets", "back to the drums: the list that was open there");
            e->presetsTab.onClick(); e->fillTab.onClick();
            check (e->fillPresets.isVisible() && ! e->presets.isVisible() && ! e->presetsTab.isVisible(), "no presets of drums on the Fill page");
            e->drumsTab.onClick();
            check (e->presets.isVisible(), "each page keeps its own list");
            e->showPage (SpliceDrumPadEditor::Page::sounds);
            p.edit ([] (Project& q) { q.fills = {}; q.currentFill = 0; });
        }
        ed->setSize (1040, 600); e->selectLane (6);
        p.edit ([] (Project& q) { q.pattern().bars = 4; while (q.lanes.size() < 12) q.lanes.push_back ({}); });
        pump (100);
        if (auto* e = dynamic_cast<SpliceDrumPadEditor*> (ed.get())) { e->showTab (0); e->midiToTracks.setVisible (true); e->existing.setVisible (true); }      // as in REAPER
        shoot (juce::String (argv[2]).replace (".png", "-small.png"));
        ed.reset();
        if (realLib != nullptr)
        {
            p.edit ([] (Project& q) { q.pattern().bars = 2; });
            for (auto& s : realLib->items()) std::cout << "         " << s.file.getFileName() << "  " << kindName (s.kind) << (s.loop ? " loop " + juce::String (guessLoopSteps (s.file.getFileName(), s.seconds)) : juce::String()) << "  tail " << s.tail << std::endl;
            for (auto& s : realLib->items()) if (s.loop)
            {
                Project one; one.lanes.push_back ({}); one.pattern().steps[0].fill ({ 127, 1 });
                SpliceDrumPadProcessor r (realLib.get());
                r.setTempo (176);
                r.setLaneSample (0, s);
                juce::AudioBuffer<float> b;
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                renderPattern (*r.getSnapshot(), 176, 44100, 0, b);
                juce::ignoreUnused (t0);
                writeWav (work.getChildFile ("176 " + s.file.getFileName()), b, 44100);
            }
        }
    }
    std::cout << (failures == 0 ? "All passed" : juce::String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
