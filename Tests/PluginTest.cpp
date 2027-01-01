// The plug-in with the real engine and a pretended REAPER track: PluginTest <screenshot.png>
#include "PluginEditor.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << std::endl; failures += ok ? 0 : 1; }
static juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

struct Head : juce::AudioPlayHead
{
    juce::int64 at = 0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setIsPlaying (true); i.setTimeInSamples (at); return i; }
};

static TrackReading melody (const juce::String& take, double at, const std::vector<std::pair<double, int>>& notes, TrackReading r = {})
{
    for (auto& [q, p] : notes) { r.takes[take].push_back ({ q * 960, p }); r.notes.push_back ({ at + q * 0.5, at + q * 0.5 + 0.5, p, 100, take, q * 960 }); }
    return r;
}
static juce::String words (const std::vector<SungNote>& n) { juce::String s; for (auto& x : n) s << (x.lyric.isEmpty() ? juce::String ("_") : x.lyric); return s; }
static void write (LyricBook& b, const std::vector<SungNote>& n, const char* text) { const auto l = Lyrics::split (U (text)); for (size_t i = 0; i < n.size(); ++i) b.set (n[i], l[(int) i]); }

static void lyrics()
{
    check (Lyrics::split (U ("きゃっとー ファ、hello world ら・ん")).joinIntoString ("|") == U ("きゃ|っ|と|ー|ファ|hello|world|ら||ん"), "the lyric is cut into sounds");
    check (Lyrics::join (Lyrics::split (U ("らhello world・ん・・"))) == U ("らhello world・ん"), "and put together again");
    check (Lyrics::forVoice (U ("キャ")) == U ("きゃ") && Lyrics::forVoice (U ("ー")) == "+" && Lyrics::forVoice ({}) == U ("ら"), "what the voice gets");
    using V = std::vector<std::pair<double, int>>;
    const V four { { 0, 60 }, { 1, 62 }, { 2, 64 }, { 3, 65 } };
    auto fresh = [&] (LyricBook& b) { write (b, b.place (melody ("A", 0, four)), "あいうえ"); };
    { LyricBook b; fresh (b); check (words (b.place (melody ("A", 7.3, four))) == U ("あいうえ"), "moved item"); }
    { LyricBook b; fresh (b); check (words (b.place (melody ("A", 0, { { 0, 72 }, { 1, 74 }, { 2, 76 }, { 3, 77 } }))) == U ("あいうえ"), "transposed"); }
    { LyricBook b; fresh (b); check (words (b.place (melody ("A", 0, { { 1, 60 }, { 2, 62 }, { 3, 64 }, { 4, 65 } }))) == U ("あいうえ"), "all notes one beat later"); }
    { LyricBook b; fresh (b); check (words (b.place (melody ("A", 0, { { 0, 60 }, { .5, 61 }, { 1, 62 }, { 2, 64 }, { 3, 65 } }))) == U ("あ_いうえ"), "a note in between"); }
    { LyricBook b; fresh (b); b.place (melody ("A", 0, { { 0, 60 }, { 2, 64 }, { 3, 65 } })); check (words (b.place (melody ("A", 0, four))) == U ("あいうえ"), "a note deleted, and back with undo"); }
    { LyricBook b; fresh (b); check (words (b.place (melody ("A", 0, { { 0, 60 }, { 1, 62 }, { 2.5, 67 }, { 3, 65 } }))) == U ("あいうえ"), "one note moved"); }
    { LyricBook b; fresh (b); auto two = melody ("B", 4, four, melody ("A", 0, four)); check (words (b.place (two)) == U ("あいうえあいうえ"), "a copied item brings its lyric"); 
      LyricBook c; c.load (b.save()); check (words (c.place (two)) == U ("あいうえあいうえ"), "saved and loaded"); }
    { LyricBook b; fresh (b); check (words (b.place (melody ("G", 0, { { 0, 60 }, { 1, 62 }, { 2, 64 }, { 3, 65 }, { 4, 67 } }))) == U ("あいうえ_"), "glued items"); }
    { LyricBook b; auto n = b.place (melody ("A", 0, { { 0, 60 }, { 0, 67 }, { .5, 64 } })); check (n.size() == 3 && n[0].hidden && ! n[1].hidden && std::abs (n[1].end - .25) < 1e-9, "a chord: the highest note sings, and ends where the next one starts"); }
}

static double hertz (const float* x, double rate)
{
    auto r = [&] (int l) { double s = 0; for (int i = 0; i < 3000; ++i) s += x[i] * x[i + l]; return s; };
    double top = 0;
    for (int l = 60; l < 500; ++l) top = juce::jmax (top, r (l));
    for (int l = 61; l < 499; ++l) if (r (l) > 0.85 * top && r (l) >= r (l - 1) && r (l) >= r (l + 1)) return rate / l;
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    lyrics();
    auto p = std::make_unique<UtauTrack>();
    Head head;
    p->setPlayHead (&head);
    p->setPlayConfigDetails (0, 2, 48000, 480);
    p->prepareToPlay (48000, 480);
    for (int i = 0; i < 200 && p->singer.state().engine != Singer::State::ready; ++i) pump (50);
    const auto s = p->singer.state();
    check (s.engine == Singer::State::ready && s.voices.size() == 2, "the engine runs and knows the voices: " + juce::String (s.voices.size()));
    if (s.voices.empty()) return 1;
    p->choose ({ s.voices[0].id, {}, {} });
    p->reaper.setTestReading (melody ("B", 6, { { 0, 67 }, { 1, 64 } }, melody ("A", 1, { { 0, 60 }, { 1, 64 }, { 2, 67 }, { 3, 60 } })));
    std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditor());
    auto& ed = dynamic_cast<UtauTrackEditor&> (*e);
    pump (400);
    check (ed.lines.size() == 2, "two lines");
    ed.lines[0]->field.setText (U ("からきー"), true);
    ed.writeLines (1, { U ("漢ら") });
    auto done = [&] { for (int i = 0; i < 400; ++i) { pump (25); if (! p->singer.busy()) break; } pump (100); };
    pump (300); done();
    check (words (p->notes()) == U ("からきー漢ら") && ! p->singer.busy(), "written: " + words (p->notes()));
    check (ed.isBad (4) && ! ed.isBad (0) && ! ed.isBad (5), "a sound the voice does not have is marked");
    if (argc > 1)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
        f.deleteFile();
        if (auto out = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds()), *out);
    }
    auto render = [&] (UtauTrack& t)
    {
        std::vector<float> all;
        juce::AudioBuffer<float> b (2, 480);
        juce::MidiBuffer m;
        for (head.at = 0; head.at < 48000 * 8; head.at += 480) { t.processBlock (b, m); all.insert (all.end(), b.getReadPointer (0), b.getReadPointer (0) + 480); }
        return all;
    };
    const auto x = render (*p);
    int i = 0;
    for (const int pitch : { 60, 64, 67, 60 })
    {
        const double want = 440 * std::pow (2.0, (pitch - 69) / 12.0), is = hertz (x.data() + (int) ((1.2 + 0.5 * i++) * 48000), 48000);
        check (std::abs (is / want - 1) < 0.03, "note " + juce::String (i) + ": " + juce::String (is, 1) + " Hz, wanted " + juce::String (want, 1));
    }
    float quiet = 0, loud = 0;
    for (size_t k = 48000 * 4; k < 48000 * 5; ++k) quiet = juce::jmax (quiet, std::abs (x[k]));
    for (size_t k = 48000 * 66 / 10; k < 48000 * 68 / 10; ++k) loud = juce::jmax (loud, std::abs (x[k]));
    check (quiet < 0.001f && loud > 0.02f, "silent between the items, heard in the second one");

    p->undo(); p->undo(); pump (300); done();
    check (words (p->notes()) == "______", "undo: " + words (p->notes()));
    p->redo(); p->redo(); pump (50);
    check (words (p->notes()) == U ("からきー漢ら"), "redo");
    juce::MemoryBlock state;
    p->getStateInformation (state);
    auto q = std::make_unique<UtauTrack>();
    q->reaper.setTestReading (p->reaper.read());
    q->setPlayHead (&head);
    q->setPlayConfigDetails (0, 2, 48000, 480);
    q->setStateInformation (state.getData(), (int) state.getSize());
    q->setNonRealtime (true);
    q->prepareToPlay (48000, 480);
    std::vector<float> y;                                   // a render right after loading, on another thread like in a DAW
    std::thread t ([&] { y = render (*q); });
    const auto until = juce::Time::getMillisecondCounter() + 40000;
    while (y.empty() && juce::Time::getMillisecondCounter() < until) pump (20);
    t.join();
    double diff = 0, sum = 0;
    for (size_t k = 0; k < x.size(); ++k) { diff += std::abs (x[k] - y[k]); sum += std::abs (x[k]); }
    check (words (q->notes()) == U ("からきー漢ら") && sum > 0 && diff < 0.02 * sum, "loaded again and rendered at once: the same song, difference " + juce::String (diff / sum, 4));
    e.reset(); p.reset(); q.reset();
    std::cout << (failures == 0 ? "ALL PASSED" : "FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
