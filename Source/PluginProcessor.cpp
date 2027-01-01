#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, float from, float to, float step, float standard)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id, 1), name, juce::NormalisableRange<float> (from, to, step), standard)); };
    add ("volume", "Volume", -24, 12, 0.1f, 0);
    add ("vibrato", "Vibrato", 0, 100, 1, 0);
    add ("gender", "Gender", -100, 100, 1, 0);
    add ("breath", "Breath", 0, 100, 1, 0);
    add ("glide", "Glide", 10, 300, 5, 80);
    return l;
}

// The voice chosen last, for the next track
static juce::File lastVoiceFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("UtauTrack").getChildFile ("last-voice.txt");
}

UtauTrack::UtauTrack()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "Parameters", layout())
{
    volume = params.getRawParameterValue ("volume");
    chosen.voice = lastVoiceFile().loadFileAsString().trim();
    singer.addChangeListener (this);
    startTimer (60);
}

UtauTrack::~UtauTrack() { stopTimer(); singer.removeChangeListener (this); }

// ----------------------------------------------------------------------------
void UtauTrack::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (now >= nextRead)
    {
        nextRead = now + 200;
        readTrack (false);
    }
    if (everRead && ! (settings() == sent) && ! pending) songChanged();
    if (pending && now >= sendAt)
    {
        pending = false;
        sent = settings();
        singer.sing (sent, song, playhead.load());
    }
}

void UtauTrack::readTrack (bool always)
{
    static constexpr int everySoOften = 15;                 // some changes do not count as a change of the project (during a drag)
    if (! reaper.changed() && ! always && everRead && ++turn % everySoOften != 0) return;
    const auto reading = reaper.read();
    std::vector<SungNote> next;
    {
        const juce::ScopedLock l (bookLock);
        next = book.place (reading);
    }
    const bool same = next.size() == song.size() && std::equal (next.begin(), next.end(), song.begin(), [] (const SungNote& a, const SungNote& b)
        { return a.start == b.start && a.end == b.end && a.pitch == b.pitch && a.velocity == b.velocity && a.lyric == b.lyric && a.hidden == b.hidden && a.take == b.take && a.ppq == b.ppq; });
    if (same && everRead) return;
    everRead = true;
    song = std::move (next);
    songChanged();
    sendChangeMessage();
}

void UtauTrack::songChanged()
{
    singer.unsentChanges (true);
    pending = true;
    sendAt = juce::Time::getMillisecondCounter() + 150;     // typing goes on
}

SongSettings UtauTrack::settings() const
{
    SongSettings s;
    s.voice = chosen.voice;
    s.phonemizer = chosen.phonemizer;
    s.color = chosen.color;
    s.bpm = song.empty() ? 120.0 : reaper.tempoAt (song.front().start);
    s.vibrato = params.getRawParameterValue ("vibrato")->load();
    s.gender = params.getRawParameterValue ("gender")->load();
    s.breath = params.getRawParameterValue ("breath")->load();
    s.glide = params.getRawParameterValue ("glide")->load();
    return s;
}

void UtauTrack::choose (const Choice& c)
{
    { const juce::ScopedLock l (bookLock); chosen = c; }
    lastVoiceFile().getParentDirectory().createDirectory();
    lastVoiceFile().replaceWithText (c.voice);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
}

void UtauTrack::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (chosen.voice.isEmpty())                             // the very first time: any voice sings better than none
        if (const auto s = singer.state(); ! s.voices.empty())
        {
            const juce::ScopedLock l (bookLock);
            chosen.voice = s.voices.front().id;
        }
    sendChangeMessage();
}

std::vector<int> UtauTrack::sungIndex() const
{
    std::vector<int> out;
    int n = 0;
    for (auto& s : song) out.push_back (s.hidden ? -1 : n++);
    return out;
}

void UtauTrack::setLyrics (const std::vector<int>& numbers, const juce::StringArray& lyrics)
{
    bool any = false;
    {
        const juce::ScopedLock l (bookLock);
        for (size_t i = 0; i < numbers.size(); ++i)
        {
            auto& n = song[(size_t) numbers[i]];
            const auto lyric = lyrics[(int) i];
            if (n.lyric == lyric) continue;
            any = true;
            book.set (n, lyric);
            for (auto& o : song) if (o.take == n.take && std::abs (o.ppq - n.ppq) < 0.01 && o.pitch == n.pitch) o.lyric = lyric;   // a loop: every round
        }
    }
    if (! any) return;
    songChanged();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
}

void UtauTrack::beginEdit()
{
    const juce::ScopedLock l (bookLock);
    undoSteps.push_back (book.save());
    if (undoSteps.size() > 200) undoSteps.erase (undoSteps.begin());
    redoSteps.clear();
}

void UtauTrack::restore (const juce::ValueTree& t)
{
    { const juce::ScopedLock l (bookLock); book.load (t); }
    readTrack (true);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void UtauTrack::undo()
{
    if (undoSteps.empty()) return;
    { const juce::ScopedLock l (bookLock); redoSteps.push_back (book.save()); }
    const auto t = undoSteps.back();
    undoSteps.pop_back();
    restore (t);
}

void UtauTrack::redo()
{
    if (redoSteps.empty()) return;
    { const juce::ScopedLock l (bookLock); undoSteps.push_back (book.save()); }
    const auto t = redoSteps.back();
    redoSteps.pop_back();
    restore (t);
}

// ----------------------------------------------------------------------------
void UtauTrack::prepareToPlay (double rate, int) { singer.sampleRateChanged (rate); }

bool UtauTrack::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void UtauTrack::processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    bool runs = false;
    double at = 0;
    if (auto* p = getPlayHead())
        if (const auto info = p->getPosition())
        {
            runs = info->getIsPlaying();
            if (const auto s = info->getTimeInSamples()) at = (double) *s / getSampleRate();
            else if (const auto t = info->getTimeInSeconds()) at = *t;
        }
    playhead = at;
    playing = runs;
    singer.play (out, at, runs, isNonRealtime());
    out.applyGain (juce::Decibels::decibelsToGain (volume->load()));
}

void UtauTrack::getStateInformation (juce::MemoryBlock& out)
{
    juce::ValueTree all ("UtauTrack");
    all.setProperty ("version", 1, nullptr);
    {
        const juce::ScopedLock l (bookLock);
        all.setProperty ("voice", chosen.voice, nullptr);
        all.setProperty ("phonemizer", chosen.phonemizer, nullptr);
        all.setProperty ("color", chosen.color, nullptr);
        all.appendChild (book.save(), nullptr);
    }
    all.appendChild (params.copyState(), nullptr);
    if (auto xml = all.createXml()) copyXmlToBinary (*xml, out);
}

void UtauTrack::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    const auto all = juce::ValueTree::fromXml (*xml);
    if (! all.hasType ("UtauTrack")) return;
    if (const auto p = all.getChildWithName (params.state.getType()); p.isValid()) params.replaceState (p.createCopy());
    {
        const juce::ScopedLock l (bookLock);
        chosen = { all["voice"].toString(), all["phonemizer"].toString(), all["color"].toString() };
        book.load (all.getChildWithName ("Lyrics"));
    }
    singer.unsentChanges (true);
    juce::MessageManager::callAsync ([safe = juce::WeakReference<UtauTrack> (this)]
    {
        if (safe != nullptr) { safe->readTrack (true); safe->songChanged(); safe->sendChangeMessage(); }
    });
}

juce::AudioProcessorEditor* UtauTrack::createEditor() { return new UtauTrackEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UtauTrack(); }
