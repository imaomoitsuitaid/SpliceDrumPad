#include "PluginProcessor.h"
#include "PluginEditor.h"

static Library& pick (Library* given, std::unique_ptr<juce::SharedResourcePointer<Library>>& shared)
{
    if (given != nullptr) return *given;
    shared = std::make_unique<juce::SharedResourcePointer<Library>>();
    return shared->get();
}

SpliceDrumPadProcessor::SpliceDrumPadProcessor (Library* l)
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      library (pick (l, shared)), proj (Project::createDefault())
{
    if (l == nullptr) HotReloadCore::beforeSwitch = [] { juce::SharedResourcePointer<Library>()->saveNow(); };
    commands.reserve (32);
    running.reserve (32);
    rebuild();                                                  // no timer yet: hosts also create instances only to look at them
}

SpliceDrumPadProcessor::~SpliceDrumPadProcessor() { stopTimer(); }

// ---- editing ----------------------------------------------------------------
void SpliceDrumPadProcessor::edit (const std::function<void (Project&)>& change, const juce::String& group)
{
    {
        const juce::ScopedLock sl (modelLock);
        if (group.isEmpty() || group != lastGroup)
        {
            undoStack.push_back (proj);
            if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
        }
        redoStack.clear();
        lastGroup = group;
        change (proj);
        rebuild();
    }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
}

static void swapStep (std::vector<Project>& from, std::vector<Project>& to, Project& now)
{
    if (from.empty()) return;
    to.push_back (now);
    const double bpm = now.bpm;
    now = from.back();
    now.bpm = bpm;
    from.pop_back();
}

void SpliceDrumPadProcessor::undo()
{
    { const juce::ScopedLock sl (modelLock); swapStep (undoStack, redoStack, proj); lastGroup.clear(); rebuild(); }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
}

void SpliceDrumPadProcessor::redo()
{
    { const juce::ScopedLock sl (modelLock); swapStep (redoStack, undoStack, proj); lastGroup.clear(); rebuild(); }
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
}

static void putSample (Project& p, int lane, const SampleInfo& s)
{
    auto& l = p.lanes[(size_t) lane];
    const bool newLoop = s.loop && (! l.loop || l.path.isEmpty());
    l.path = s.file.getFullPathName();
    l.loop = s.loop;
    l.loopSteps = 0;
    l.start = 0.0f;
    l.reverse = false;
    auto& steps = p.pattern().steps[(size_t) lane];
    if (newLoop && std::none_of (steps.begin(), steps.end(), [] (const Step& x) { return x.vel > 0; }))
        steps.fill ({ 100, 1 });                                // a loop should be heard at once: all steps on
}

void SpliceDrumPadProcessor::setLaneSample (int lane, const SampleInfo& s)
{
    edit ([&] (Project& p)
    {
        putSample (p, lane, s);
        p.lanes[(size_t) lane].kind = s.kind;
    });
}

int SpliceDrumPadProcessor::randomise (int lane, bool favouritesOnly, bool dryOnly)
{
    int changed = 0;
    std::vector<std::pair<int, const SampleInfo*>> picks;
    for (int i = 0; i < (int) proj.lanes.size(); ++i)
    {
        const auto& l = proj.lanes[(size_t) i];
        if ((lane >= 0 && i != lane) || l.lock) continue;
        std::vector<const SampleInfo*> pool;
        for (auto& s : library.items())
            if (s.kind == l.kind && s.loop == l.loop && s.file.getFullPathName() != l.path
                && (! favouritesOnly || s.favourite) && (! dryOnly || s.loop || s.isDry())) pool.push_back (&s);
        if (! pool.empty()) { picks.push_back ({ i, pool[(size_t) random.nextInt ((int) pool.size())] }); ++changed; }
    }
    if (changed > 0)
        edit ([&] (Project& p) { for (auto& x : picks) putSample (p, x.first, *x.second); });
    return changed;
}

bool SpliceDrumPadProcessor::loadPreset (const juce::File& f)
{
    Project q;
    if (! Presets::read (f, q)) return false;
    edit ([&] (Project& p)
    {
        q.bpm = p.bpm;
        q.followHost = p.followHost;
        p = q;
    });
    return true;
}

int SpliceDrumPadProcessor::numMissing() const
{
    int n = 0;
    for (int i = 0; i < (int) proj.lanes.size(); ++i) n += isMissing (i) ? 1 : 0;
    return n;
}

bool SpliceDrumPadProcessor::isMissing (int lane) const
{
    return current != nullptr && proj.lanes[(size_t) lane].path.isNotEmpty() && current->samples[(size_t) lane] == nullptr;
}

void SpliceDrumPadProcessor::rebuild()
{
    auto s = std::make_shared<Snapshot>();
    s->project = proj;
    std::vector<CachedSample> used;
    const double bpm = lastBpm;
    for (size_t i = 0; i < proj.lanes.size(); ++i)
    {
        const auto& l = proj.lanes[i];
        auto& key = loopCache[i];
        if (l.path.isEmpty()) { key = {}; continue; }
        SamplePtr smp;
        for (auto* list : { &used, &samples })
            for (auto& c : *list) if (smp == nullptr && c.path == l.path) smp = c.sample;
        if (smp == nullptr)
        {
            smp = loadSample (library.formats, juce::File (l.path));
            if (smp != nullptr) keepAlive (smp);
        }
        if (smp == nullptr) { key = {}; continue; }
        used.push_back ({ l.path, smp });
        s->samples[i] = smp;
        if (! l.loop) { key = {}; continue; }
        const int steps = l.loopSteps > 0 ? l.loopSteps
                                          : guessLoopSteps (juce::File (l.path).getFileName(), smp->audio.getNumSamples() / smp->rate);
        if (key.loop == nullptr || key.sample != smp || key.steps != steps || std::abs (key.bpm - bpm) > 0.005 || key.rate != sr || key.pitch != l.pitch || key.reverse != l.reverse)
        {
            key = { smp, steps, bpm, sr, l.pitch, l.reverse, nullptr };
            // A named tempo with a tail after the last beat: only the beats are the loop.
            auto part = std::make_shared<Sample> (*smp);
            if (const double named = tempoFromName (juce::File (l.path).getFileName()); named > 0.0 && l.loopSteps == 0)
            {
                const int n = juce::roundToInt (steps * 15.0 / named * smp->rate);
                if (n > 1000 && n < part->audio.getNumSamples()) part->audio.setSize (2, n, true);
            }
            key.loop = stretchLoop (*part, steps, bpm, sr, l.pitch, l.reverse);
            keepAlive (key.loop);
        }
        s->loops[i] = key.loop;
    }
    samples = std::move (used);
    SnapshotPtr next = s;
    keepAlive (next);
    const juce::SpinLock::ScopedLockType sl (snapshotLock);
    current.swap (next);
}

void SpliceDrumPadProcessor::timerCallback()
{
    // the loops follow the tempo once it has settled
    const double bpm = lastBpm;
    if (std::abs (bpm - proj.bpm) > 0.005 && bpm == seenBpm)
    {
        const juce::ScopedLock sl (modelLock);
        proj.bpm = bpm;
        rebuild();
        sendChangeMessage();
    }
    seenBpm = bpm;
    const juce::ScopedLock sl (modelLock);
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(), [] (auto& p) { return p.use_count() == 1; }), graveyard.end());
}

// ---- playing ----------------------------------------------------------------
void SpliceDrumPadProcessor::previewFile (const juce::File& f)
{
    auto s = loadSample (library.formats, f);
    if (s == nullptr) return;
    { const juce::ScopedLock sl (modelLock); keepAlive (s); }
    const juce::SpinLock::ScopedLockType sl (commandLock);
    if (commands.size() < 32) commands.push_back ({ Command::file, s, 0 });
}

void SpliceDrumPadProcessor::previewLane (int lane)
{
    const juce::SpinLock::ScopedLockType sl (commandLock);
    if (commands.size() < 32) commands.push_back ({ Command::lane, nullptr, lane });
}

void SpliceDrumPadProcessor::stopAll()
{
    freeRun = false;
    const juce::SpinLock::ScopedLockType sl (commandLock);
    if (commands.size() < 32) commands.push_back ({ Command::stop, nullptr, 0 });
}

void SpliceDrumPadProcessor::prepareToPlay (double rate, int)
{
    engine.prepare (rate);
    freePpq = 0.0;
    if (! isTimerRunning()) startTimerHz (10);
    if (rate != sr)
    {
        const juce::ScopedLock sl (modelLock);
        sr = rate;
        rebuild();
    }
}

void SpliceDrumPadProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int n = buffer.getNumSamples();
    if (n == 0) return;

    SnapshotPtr s;
    { const juce::SpinLock::ScopedLockType sl (snapshotLock); s = current; }        // held only for a pointer copy
    if (s == nullptr) return;

    double bpm = lastBpm, ppq = 0.0;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm(); b && *b > 1.0 && *b < 2000.0) bpm = *b;
            if (auto q = pos->getPpqPosition(); q && std::abs (*q) < 1.0e9) ppq = *q;
            playing = pos->getIsPlaying();
        }
    hostPlaying = playing;
    lastBpm = bpm;

    {
        const juce::SpinLock::ScopedTryLockType sl (commandLock);
        if (sl.isLocked()) { running.swap (commands); commands.clear(); }
    }
    for (auto& c : running)
    {
        if (c.what == Command::file) engine.preview (c.sample);
        else if (c.what == Command::lane) engine.previewLane (*s, c.index);
        else if (c.what == Command::stop) engine.fadeAll();
    }
    running.clear();

    Engine::Transport t { playing && s->project.followHost, ppq, bpm };
    const bool free = freeRun && ! playing;
    if (free)
    {
        if (! wasFree) freePpq = 0.0;
        t = { true, freePpq, bpm };
        freePpq += n * bpm / 60.0 / sr;
    }
    wasFree = free;
    engine.process (buffer, n, *s, t, &midi);
    midi.clear();
    buffer.applyGain (juce::Decibels::decibelsToGain (s->project.master, -60.0f));

    if (t.playing)
    {
        const int steps = s->project.pattern().numSteps();
        const auto k = (juce::int64) std::floor (t.ppq * 4.0);
        shownStep = (int) (((k % steps) + steps) % steps);
    }
    else shownStep = -1;
}

// ---- state ------------------------------------------------------------------
void SpliceDrumPadProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree t;
    { const juce::ScopedLock sl (modelLock); t = proj.toTree(); }
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void SpliceDrumPadProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        const juce::ScopedLock sl (modelLock);
        proj = Project::fromTree (juce::ValueTree::fromXml (*xml));
        undoStack.clear();
        redoStack.clear();
        lastGroup.clear();
        lastBpm = proj.bpm;                                     // loops are ready at the right tempo before the first block
        rebuild();
    }
    sendChangeMessage();
}

// ---- export -----------------------------------------------------------------
juce::File SpliceDrumPadProcessor::exportFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Splice Drum Pad");
}

juce::String SpliceDrumPadProcessor::exportName (const juce::String& what) const
{
    return "Pattern " + juce::String::charToString ((juce::juce_wchar) ('A' + proj.current)) + " "
         + juce::String (juce::roundToInt ((double) lastBpm)) + "bpm " + juce::Time::getCurrentTime().formatted ("%y%m%d-%H%M%S") + (what.isEmpty() ? "" : " " + what);
}

juce::File SpliceDrumPadProcessor::exportMidi()
{
    const auto f = exportFolder().getChildFile (exportName ({}) + ".mid");
    return writeMidi (f, *current) ? f : juce::File();
}

juce::File SpliceDrumPadProcessor::exportWav()
{
    juce::AudioBuffer<float> b;
    if (! renderPattern (*current, lastBpm, sr, -1, b)) return {};
    const auto f = exportFolder().getChildFile (exportName ({}) + ".wav");
    return writeWav (f, b, sr) ? f : juce::File();
}

juce::StringArray SpliceDrumPadProcessor::exportStems()
{
    juce::StringArray out;
    for (int i = 0; i < (int) proj.lanes.size(); ++i)
    {
        juce::AudioBuffer<float> b;
        if (! renderPattern (*current, lastBpm, sr, i, b)) continue;
        const auto f = exportFolder().getChildFile (exportName (juce::String (i + 1).paddedLeft ('0', 2) + " " + kindName (proj.lanes[(size_t) i].kind)) + ".wav");
        if (writeWav (f, b, sr)) out.add (f.getFullPathName());
    }
    return out;
}

juce::AudioProcessorEditor* SpliceDrumPadProcessor::createEditor() { return new SpliceDrumPadEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpliceDrumPadProcessor(); }
