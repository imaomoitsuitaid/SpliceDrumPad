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

static void putSample (Project& p, int slot, const SampleInfo& s)
{
    auto& l = p.at (slot);
    const bool newLoop = s.loop && (! l.loop || l.path.isEmpty());
    l.path = s.file.getFullPathName();
    l.loop = s.loop;
    l.loopSteps = 0;
    l.start = 0.0f;
    l.reverse = false;
    if (slot >= firstLayer) return;
    auto& steps = p.pattern().steps[(size_t) slot];
    if (newLoop && std::none_of (steps.begin(), steps.end(), [] (const Step& x) { return x.vel > 0; }))
        steps.fill ({ 100, 1 });                                // a loop should be heard at once: all steps on
}

// Fills are phrases, also those that Splice calls one-shots: they have to follow the tempo to end on the bar line and to be cut.
static bool cutByTempo (const SampleInfo& s) { return s.loop || (s.kind == Kind::fill && s.seconds > 0.45); }

// Without a tempo in the name: as many 16ths as it lasts now, so it keeps its speed
static int stepsAtTempo (const SampleInfo& s, double bpm)
{
    return tempoFromName (s.file.getFileName()) > 0.0 ? 0 : juce::jlimit (1, 1024, juce::roundToInt (s.seconds * bpm / 15.0));
}

void SpliceDrumPadProcessor::setLaneSample (int slot, const SampleInfo& s, bool ownUndoStep)
{
    if (isCorner (slot))
    {
        edit ([&] (Project& p)
        {
            putSample (p, slot, s);
            p.at (slot).kind = s.kind;
            p.at (slot).loop = false;
        }, ownUndoStep ? "" : "layer");
        return;
    }
    if (! isLayer (slot))
    {
        edit ([&] (Project& p) { putSample (p, slot, s); p.at (slot).kind = s.kind; });
        return;
    }
    const auto i = (size_t) (slot - firstLayer);
    const auto before = proj.fill().layers[i];
    const int length = proj.fill().length;
    const bool first = proj.fill().empty();
    // cuts made by hand stay when another sound is tried out
    const bool plain = before.sound.path.isEmpty() || before.sound.loop != cutByTempo (s) || before.cuts == plainCuts (before.sound.loop, phraseSteps (slot), length, proj.fill().grid);
    const auto old = plainCuts (before.sound.loop, phraseSteps (slot), length, proj.fill().grid);
    const bool plainOrder = std::equal (before.unshuffled.begin(), before.unshuffled.end(), old.begin(), old.end());
    if (ownUndoStep) endGroup();
    edit ([&] (Project& p)
    {
        putSample (p, slot, s);
        auto& l = p.at (slot);
        l.kind = s.kind;
        l.loop = cutByTempo (s);
        if (l.loop) l.loopSteps = stepsAtTempo (s, lastBpm);
    }, "layer");
    edit ([&] (Project& p)                                      // the length of the loop is known now
    {
        auto& f = p.fill();
        const int steps = phraseSteps (slot);
        if (first && p.at (slot).loop) { f.length = 4; while (f.length < juce::jmin (steps, fillCells, f.every * 16)) f.length *= 2; }
        const auto uncut = plainCuts (p.at (slot).loop, steps, f.length, f.grid);
        if (plain) { f.layers[i].cuts = uncut; f.layers[i].unshuffled.clear(); }
        else if (plainOrder) f.layers[i].unshuffled.assign (uncut.begin(), uncut.end());
    }, "layer");
    if (ownUndoStep) endGroup();
}

void SpliceDrumPadProcessor::setLoop (int slot, bool on)
{
    if (isCorner (slot)) return;
    endGroup();
    edit ([&] (Project& p) { p.at (slot).loop = on; }, "loop");
    if (isLayer (slot)) edit ([&] (Project& p) { auto& l = p.fill().layers[(size_t) (slot - firstLayer)]; l.cuts = plainCuts (on, phraseSteps (slot), p.fill().length, p.fill().grid); l.unshuffled.clear(); }, "loop");
    endGroup();
}

void SpliceDrumPadProcessor::chop (int layer, Chop how)
{
    edit ([&] (Project& p)
    {
        auto& f = p.fill();
        f.layers[(size_t) layer].unshuffled.clear();
        const auto level = phraseLevels (firstLayer + layer);
        const int steps = phraseSteps (firstLayer + layer);
        if (how == Chop::random)       chopRandom (f, layer, level, random);
        else if (how == Chop::stutter) chopStutter (f, layer, level);
        else f.layers[(size_t) layer].cuts = plainCuts (f.layers[(size_t) layer].sound.loop, steps, f.length, f.grid);
    });
}

int SpliceDrumPadProcessor::addLayer()
{
    const int n = proj.fill().numLayers();
    if (n >= maxLayers) return -1;
    edit ([n] (Project& p) { p.fill().insert (n, {}); });
    return n;
}

int SpliceDrumPadProcessor::duplicateLayer (int layer)
{
    if (proj.fill().numLayers() >= maxLayers) return -1;
    edit ([layer] (Project& p) { auto& f = p.fill(); const auto l = f.layers[(size_t) layer]; f.insert (layer + 1, l); });
    return layer + 1;
}

int SpliceDrumPadProcessor::copyLayerTo (int layer, int otherFill)
{
    const auto& to = proj.fills[(size_t) otherFill];
    int at = 0;
    while (at < maxLayers && to.layers[(size_t) at].sound.path.isNotEmpty()) ++at;
    if (at >= maxLayers) return -1;
    edit ([=] (Project& p)
    {
        const auto& from = p.fill();
        auto& f = p.fills[(size_t) otherFill];
        if (f.empty()) { f.length = from.length; f.grid = from.grid; f.every = juce::jmax (f.every, (f.length + 15) / 16); }
        f.layers[(size_t) at] = from.layers[(size_t) layer];
        changeGrid (f.layers[(size_t) at], from.grid, f.grid);
    });
    return at;
}

int SpliceDrumPadProcessor::removeLayer (int layer)
{
    edit ([layer] (Project& p) { p.fill().remove (layer); });
    return juce::jmin (layer, proj.fill().numLayers() - 1);
}

int SpliceDrumPadProcessor::addRow (int c)
{
    const int n = proj.corners[(size_t) c].numRows();
    if (n >= maxRows) return -1;
    edit ([=] (Project& p) { p.corners[(size_t) c].insert (n, Accent (c == 1)); });
    return n;
}

int SpliceDrumPadProcessor::duplicateRow (int c, int row)
{
    if (proj.corners[(size_t) c].numRows() >= maxRows) return -1;
    edit ([=] (Project& p) { auto& k = p.corners[(size_t) c]; const auto a = k.rows[(size_t) row]; k.insert (row + 1, a); });
    return row + 1;
}

int SpliceDrumPadProcessor::removeRow (int c, int row)
{
    edit ([=] (Project& p) { p.corners[(size_t) c].remove (row); });
    return juce::jmin (row, proj.corners[(size_t) c].numRows() - 1);
}

int SpliceDrumPadProcessor::addRandom (int page, bool favouritesOnly, bool dryOnly)
{
    const int n = page == 1 ? proj.fill().numLayers() : proj.corners[(size_t) page - 2].numRows();
    if (n >= (page == 1 ? maxLayers : maxRows)) return -1;
    std::vector<const SampleInfo*> pool;
    for (auto& s : library.items())
    {
        const auto name = s.file.getFullPathName();
        bool there = false;                                     // not one that is in here already
        for (int i = 0; i < n; ++i) there = there || proj.at (page == 1 ? firstLayer + i : cornerSlot (page - 2, i)).path == name;
        const bool fits = page == 1 ? s.kind == Kind::fill : page == 3 ? isRiser (s) : s.kind == Kind::cymbal && ! s.loop && ! isRiser (s);
        if (fits && ! there && (! favouritesOnly || s.favourite) && (! dryOnly || page == 3 || s.loop || s.isDry())) pool.push_back (&s);
    }
    if (pool.empty()) return -2;
    const auto pick = *pool[(size_t) random.nextInt ((int) pool.size())];
    const bool unused = page == 1 ? proj.fill().empty() : proj.corners[(size_t) page - 2].empty();        // then the first row takes it
    const int slot = (page == 1 ? firstLayer : cornerSlot (page - 2, 0)) + (unused ? 0 : n);
    endGroup();
    if (! unused) edit ([=] (Project& p) { if (page == 1) p.fill().insert (n, {}); else p.corners[(size_t) page - 2].insert (n, Accent (page == 3)); }, "layer");
    setLaneSample (slot, pick, false);
    endGroup();
    return slot;
}

void SpliceDrumPadProcessor::soundsOnly (int page)
{
    edit ([=] (Project& p)
    {
        bool already = p.sounds[(size_t) page];
        for (int i = 0; i < numPages; ++i) already = already && (i == page || ! p.sounds[(size_t) i]);
        for (int i = 0; i < numPages; ++i) p.sounds[(size_t) i] = already || i == page;
    });
}

bool SpliceDrumPadProcessor::clear (int page, bool all)
{
    const auto change = [=] (Project& p)
    {
        bool any = false;
        if (page == 0)
        {
            for (auto& l : p.pattern().steps) { any = any || std::any_of (l.begin(), l.end(), [] (const Step& s) { return s.vel > 0; }); l.fill ({}); }
            if (all) for (auto& l : p.lanes) if (! l.lock) { any = any || l.path.isNotEmpty(); l.path.clear(); }
        }
        else if (page == 1)
        {
            auto& f = p.fill();
            for (auto& l : f.layers)
            {
                any = any || (l.sound.path.isNotEmpty() && (all || std::any_of (l.cuts.begin(), l.cuts.end(), [] (const Cut& c) { return c.vel > 0; })));
                l.cuts = {}; l.unshuffled.clear();
            }
            if (all) { any = any || f.numLayers() > 1; f.layers = {}; f.shown = 1; }
        }
        else
        {
            auto& k = p.corners[(size_t) page - 2];
            for (auto& r : k.rows)
            {
                any = any || (r.sound.path.isNotEmpty() && (all || std::any_of (r.steps.begin(), r.steps.end(), [] (int v) { return v > 0; })));
                r.steps = {};
            }
            if (all) { any = any || k.numRows() > 1; k.rows.fill (Accent (k.riser)); k.shown = 1; }
        }
        return any;
    };
    auto trial = proj;
    if (! change (trial)) return false;
    edit ([&] (Project& p) { change (p); });
    return true;
}

bool SpliceDrumPadProcessor::shuffle (int layer)
{
    auto f = proj.fill();
    if (! shuffleCuts (f, layer, random)) return false;
    edit ([&] (Project& p) { p.fill().layers[(size_t) layer] = f.layers[(size_t) layer]; });
    return true;
}

bool SpliceDrumPadProcessor::resetOrder (int layer)
{
    auto f = proj.fill();
    // (shuffled back into the first order by chance: then only that has to be forgotten)
    if (! resetCuts (f, layer, phraseSteps (firstLayer + layer)) && proj.fill().layers[(size_t) layer].unshuffled.empty()) return false;
    edit ([&] (Project& p) { p.fill().layers[(size_t) layer] = f.layers[(size_t) layer]; });
    return true;
}

int SpliceDrumPadProcessor::loopStepsOf (int slot) const
{
    const auto l = current != nullptr ? current->loops[(size_t) slot] : nullptr;
    return l != nullptr ? l->steps : 16;
}

std::vector<float> SpliceDrumPadProcessor::phraseLevels (int slot) const
{
    std::vector<float> level;
    const auto l = current != nullptr ? current->loops[(size_t) slot] : nullptr;
    if (l == nullptr) return level;
    const int n = l->audio.getNumSamples();
    for (int i = 0; i < l->steps; ++i)
    {
        const int a = (int) ((juce::int64) n * i / l->steps), b = (int) ((juce::int64) n * (i + 1) / l->steps);
        level.push_back (juce::jmax (l->audio.getRMSLevel (0, a, b - a), l->audio.getRMSLevel (1, a, b - a)));
    }
    if (proj.at (slot).loopSteps == 0) return level;            // a tempo in the name: it was made to fit
    int used = l->steps;
    const float quiet = *std::max_element (level.begin(), level.end()) * 0.04f;
    while (used > 1 && level[(size_t) used - 1] < quiet) --used;
    level.resize ((size_t) juce::jmin (l->steps, (used + 3) / 4 * 4));
    return level;
}

int SpliceDrumPadProcessor::phraseSteps (int slot) const { const auto n = (int) phraseLevels (slot).size(); return n > 0 ? n : 16; }

int SpliceDrumPadProcessor::randomise (int slot, bool favouritesOnly, bool dryOnly)
{
    std::vector<std::pair<int, SampleInfo>> picks;
    const int corner = slot <= -3 ? -3 - slot : isCorner (slot) ? cornerOf (slot) : -1;
    if (corner >= 0)
    {
        for (int i = cornerSlot (corner, 0); i < cornerSlot (corner, 0) + maxRows; ++i)
        {
            const auto& l = proj.at (i);
            if ((slot >= 0 && i != slot) || (slot < 0 && l.path.isEmpty())) continue;
            std::vector<const SampleInfo*> pool;
            for (auto& s : library.items())
                if ((corner == 1 ? isRiser (s) : s.kind == l.kind && ! s.loop && ! isRiser (s)) && s.file.getFullPathName() != l.path && (! favouritesOnly || s.favourite) && (! dryOnly || corner == 1 || s.isDry())) pool.push_back (&s);
            if (! pool.empty()) picks.push_back ({ i, *pool[(size_t) random.nextInt ((int) pool.size())] });
        }
        endGroup();
        for (auto& x : picks) setLaneSample (x.first, x.second, false);
        endGroup();
        return (int) picks.size();
    }
    const bool layers = slot == -2 || isLayer (slot);
    for (int i = layers ? firstLayer : 0; i < (layers ? firstCorner : (int) proj.lanes.size()); ++i)
    {
        const auto& l = proj.at (i);
        if ((slot >= 0 && i != slot) || l.lock || (slot == -2 && l.path.isEmpty())) continue;
        std::vector<const SampleInfo*> pool;
        for (auto& s : library.items())
            if (s.kind == l.kind && (layers ? l.path.isEmpty() || cutByTempo (s) == l.loop : s.loop == l.loop) && s.file.getFullPathName() != l.path
                && (! favouritesOnly || s.favourite) && (! dryOnly || s.loop || s.isDry())) pool.push_back (&s);
        if (! pool.empty()) picks.push_back ({ i, *pool[(size_t) random.nextInt ((int) pool.size())] });
    }
    if (layers)
    {
        endGroup();
        if (slot == -2 && ! proj.fill().empty()) edit ([&] (Project& p)     // all layers: new sounds start from their own order
        {
            for (int i = 0; i < maxLayers; ++i)
            {
                if (p.fill().layers[(size_t) i].sound.loop) p.fill().layers[(size_t) i].unshuffled.clear();     // a phrase: as recorded
                resetCuts (p.fill(), i, phraseSteps (firstLayer + i));
            }
        }, "layer");
        for (auto& x : picks) setLaneSample (x.first, x.second, false);
        endGroup();
    }
    else if (! picks.empty()) edit ([&] (Project& p) { for (auto& x : picks) putSample (p, x.first, x.second); });
    return (int) picks.size();
}

int SpliceDrumPadProcessor::loadPreset (const Presets& from, const juce::File& f)
{
    Project preset;
    if (! Presets::read (f, preset)) return -1;
    int left = 0;
    if (from.fills && preset.fills[0].empty()) return -1;
    edit ([&] (Project& p) { left = from.apply (p, preset); });
    return left;
}

int SpliceDrumPadProcessor::numMissing (int page) const
{
    int n = 0;
    if (page >= 2) { for (int i = 0; i < maxRows; ++i) n += isMissing (cornerSlot (page - 2, i)) ? 1 : 0; return n; }
    if (page == 1) { for (int i = 0; i < maxLayers; ++i) n += isMissing (firstLayer + i) ? 1 : 0; return n; }
    for (int i = 0; i < (int) proj.lanes.size(); ++i) n += isMissing (i) ? 1 : 0;
    return n;
}

bool SpliceDrumPadProcessor::isMissing (int lane) const
{
    return current != nullptr && proj.at (lane).path.isNotEmpty() && current->samples[(size_t) lane] == nullptr;
}

void SpliceDrumPadProcessor::rebuild()
{
    auto s = std::make_shared<Snapshot>();
    s->project = proj;
    std::vector<CachedSample> used;
    const double bpm = lastBpm;
    for (size_t i = 0; i < (size_t) maxSlots; ++i)
    {
        if (! proj.has ((int) i)) continue;
        const auto& l = proj.at ((int) i);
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
    if (reaper.available() && proj.byMidi && ++noteTimer % 5 == 1) setDawNotes (reaper.readTrack().notes);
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

void SpliceDrumPadProcessor::previewLane (int slot, int cell)
{
    const juce::SpinLock::ScopedLockType sl (commandLock);
    if (commands.size() < 32) commands.push_back ({ Command::lane, nullptr, slot, cell });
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
        else if (c.what == Command::lane) engine.previewLane (*s, c.index, c.cell);
        else if (c.what == Command::stop) engine.fadeAll();
    }
    running.clear();

    const auto& fill = s->project.fill();
    const auto& corners = s->project.corners;
    const bool free = freeRun && ! playing;
    const auto& sounds = s->project.sounds;
    int only = 0;                                               // the one page that is heard, 0 = the drums or several
    if (free)
    {
        int n = 0;
        for (int i = 0; i < numPages; ++i) if (s->project.plays (i)) { only = i; ++n; }
        if (n != 1) only = 0;
    }
    freeOnly = only;
    Engine::Transport t { false, ppq, bpm, s->project.followHost, sounds[1], sounds[0] };
    for (int c = 0; c < numCorners; ++c) t.corners[(size_t) c] = s->project.plays (c + 2);
    t.playing = playing && (s->project.followHost || sounds[1] || t.corners[0] || t.corners[1]);
    if (free)
    {
        // one page alone goes round, and it starts at once. Cymbals: every two bars. Risers: from the start of the longest, then a bar of rest
        const int before = only == 3 ? barsBefore (*s, bpm, 1) : 0, bars = only == 1 ? (fill.length + 15) / 16 : only == 2 ? 2 : before + 1;
        if (only > 0 && (! wasFree || only != wasOnly)) freePpq = only == 1 ? bars * 4.0 - fill.length * 0.25 : only == 3 ? (bars - before) * 4.0 : 0.0;
        else if (! wasFree)
        {
            // with others: from a bar line shortly before it
            const int from = freeFrom;
            const bool follows = from >= 2 && corners[(size_t) from - 2].withFill;
            const int lead = from == 1 || from == 2 ? (fill.length + 15) / 16 + (from == 1 ? 1 : 0) : from == 3 ? barsBefore (*s, bpm, 1) : 0;
            const int every = from == 1 || follows ? fill.every : from == 3 ? corners[1].every : 0;
            freePpq = s->project.plays (from) ? juce::jmax (0, every - lead) * 4.0 : 0.0;
        }
        t.playing = t.pattern = true;
        t.ppq = freePpq;
        t.fill = sounds[1];                                     // (there are no notes here, so it comes every few bars also if it waits for them)
        t.every = only == 1 ? bars : 0;
        if (only >= 2) { t.corners = {}; t.corners[(size_t) only - 2] = true; t.cornerEvery = bars; }
        else for (int c = 0; c < numCorners; ++c) t.corners[(size_t) c] = t.corners[(size_t) c] && only == 0;
        freePpq += n * bpm / 60.0 / sr;
    }
    wasFree = free;
    wasOnly = only;
    if (playing && s->project.byMidi) playByNotes (buffer, *s, t, midi);
    else { gate.reset(); engine.process (buffer, n, *s, t, &midi); }
    midi.clear();
    buffer.applyGain (juce::Decibels::decibelsToGain (s->project.master, -60.0f));

    const auto k = (juce::int64) std::floor (t.ppq * 4.0);
    const int steps = s->project.pattern().numSteps();
    shownStep = t.playing && t.pattern ? (int) (((k % steps) + steps) % steps) : -1;
    shownCell = t.playing && t.fill ? Engine::fillCell (fill, t, t.ppq) : -1;
}

void SpliceDrumPadProcessor::playByNotes (juce::AudioBuffer<float>& buffer, const Snapshot& s, Engine::Transport& t, const juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    const double start = t.ppq, perSample = t.bpm / 60.0 / sr;
    t.pattern = true;
    // Where the end of the note is not known, the fill begins with it, at its first cell. With drums it comes again every few bars, without them it goes round
    const auto& fill = s.project.fill();
    if (! s.project.plays (0) && s.project.plays (1)) t.every = (fill.length + 15) / 16;
    t.fillShift = (t.every > 0 ? t.every : fill.every) * 16 - fill.length;
    NoteList known;
    { const juce::SpinLock::ScopedTryLockType sl (commandLock); if (sl.isLocked()) known = dawNotes; }
    // the note that sounds at this place, if it began earlier
    const auto findBegun = [&] (double q) -> const DawNote*
    {
        const DawNote* found = nullptr;
        if (known != nullptr) for (auto& x : known->notes) if (x.ppq < q - 0.01 && x.ppq + x.length > q + 0.01) found = &x;
        return found;
    };
    // The fill and the risers end where the note ends. Only the DAW can know that beforehand; from a keyboard they come every few bars
    const auto findEnd = [&]
    {
        if (known == nullptr) return;                           // (or busy: what was known stays)
        gate.line = -1.0;
        gate.follows = false;
        double nearest = chordTime * 1.1;
        for (auto& x : known->spans) if (const double d = std::abs (x.first - gate.anchor); d < nearest) { nearest = d; gate.line = x.second; }
        for (auto& x : known->spans) gate.follows = gate.follows || (x.first < gate.anchor - chordTime && std::abs (x.second - gate.anchor) < chordTime);
    };
    int at = 0;
    // stops: a note ends or begins there. A step at that very place belongs to what comes then, not to what ends
    const auto playTo = [&] (int to, bool stops)
    {
        while (at < to)
        {
            int end = to;
            const double close = gate.end - 3.0 * perSample;     // (as with a note off, see below)
            const bool ends = gate.open && gate.end > 0.0 && start + to * perSample >= close;
            if (ends) end = juce::jlimit (at, to, (int) std::ceil ((close - start) / perSample - 1.0e-6));
            if (end > at)
            {
                juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), at, end - at);
                t.playing = gate.open;
                t.ppq = juce::jmax (0.0, start + at * perSample - gate.anchor);
                t.endLine = gate.open && gate.line > gate.anchor ? gate.line - gate.anchor : -1.0;
                t.afterFill = gate.follows;
                t.lastHit = end - at - 1 - (stops || ends ? juce::roundToInt (0.001 * sr) : 0);
                engine.process (part, end - at, s, t, nullptr);
                at = end;
            }
            if (ends) { gate.open = false; gate.held.reset(); gate.end = 0.0; }
        }
    };
    const bool jumped = ! gate.running || std::abs (start - gate.expected) > 0.002;
    if (jumped)
    {
        gate.reset();
        gate.end = 0.0;
        if (auto* x = findBegun (start)) { gate.open = true; gate.anchor = x->ppq; gate.end = x->ppq + x->length; }
    }
    if (gate.open) findEnd();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        int pos = juce::jlimit (0, n - 1, meta.samplePosition);
        if (m.isAllNotesOff() || m.isAllSoundOff()) { playTo (pos, true); gate.held.reset(); gate.open = false; continue; }
        if (! m.isNoteOnOrOff()) continue;
        if (m.isNoteOff()) pos = juce::jmax (at, pos - 3);      // (the place of a note is rounded: nothing of what comes on that step may slip through)
        const auto key = (size_t) ((m.getChannel() - 1) * 128 + m.getNoteNumber());
        playTo (pos, m.isNoteOn() ? ! gate.open || start + pos * perSample - gate.anchor >= chordTime : gate.held.count() == 1 && gate.held.test (key));
        gate.held.set (key, m.isNoteOn());
        if (m.isNoteOn())
        {
            const double q = start + pos * perSample;
            if (jumped && gate.open && gate.end > 0.0 && pos * 1000.0 < 5.0 * sr && findBegun (q) != nullptr) continue;     // only told again, because playback began in the middle of it
            if (gate.open && q - gate.anchor < chordTime) continue;
            gate.open = true;
            gate.anchor = q;
            gate.end = 0.0;
            gate.line = -1.0;
            findEnd();
        }
        else if (gate.held.none()) { gate.open = false; gate.end = 0.0; }
    }
    playTo (n, false);
    gate.running = true;
    gate.expected = start + n * perSample;
    t.playing = gate.open;
}

void SpliceDrumPadProcessor::setDawNotes (std::vector<DawNote> notes)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const DawNote& a, const DawNote& b) { return a.ppq < b.ppq; });
    auto spans = spansOf (notes);
    NoteList list = notes.empty() ? nullptr : std::make_shared<const Notes> (Notes { std::move (notes), std::move (spans) });
    const juce::ScopedLock sl (modelLock);
    if (dawNotes != nullptr) keepAlive (dawNotes);
    const juce::SpinLock::ScopedLockType sl2 (commandLock);
    dawNotes = list;
}

// ---- state ------------------------------------------------------------------
void SpliceDrumPadProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree t;
    { const juce::ScopedLock sl (modelLock); t = proj.toTree(); }
    t.setProperty ("viewTab", view.tab, nullptr);
    t.setProperty ("viewPage", view.page, nullptr);
    t.setProperty ("viewFillPage", view.fillPage, nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void SpliceDrumPadProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        const juce::ScopedLock sl (modelLock);
        const auto t = juce::ValueTree::fromXml (*xml);
        proj = Project::fromTree (t);
        if (getActiveEditor() == nullptr) view = { juce::jlimit (0, 3, (int) t.getProperty ("viewTab", (bool) t["viewFill"] ? 1 : 0)), juce::jlimit (0, 2, (int) t["viewPage"]), juce::jlimit (0, 2, (int) t["viewFillPage"]) };     // an open window stays as it is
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

static juce::String dated (double bpm) { return juce::String (juce::roundToInt (bpm)) + "bpm " + juce::Time::getCurrentTime().formatted ("%y%m%d-%H%M%S"); }

juce::File SpliceDrumPadProcessor::exportFill()
{
    juce::AudioBuffer<float> b;
    if (! renderFill (*current, lastBpm, sr, -1, b)) return {};
    const auto f = exportFolder().getChildFile ("Fill " + juce::String (proj.currentFill + 1) + " " + dated (lastBpm) + ".wav");
    return writeWav (f, b, sr) ? f : juce::File();
}

juce::File SpliceDrumPadProcessor::exportPhrase()
{
    juce::AudioBuffer<float> b;
    if (! renderPhrase (*current, lastBpm, sr, b)) return {};
    const auto f = exportFolder().getChildFile (exportName ("with fill " + juce::String (proj.currentFill + 1)) + ".wav");
    return writeWav (f, b, sr) ? f : juce::File();
}

juce::StringArray SpliceDrumPadProcessor::exportLayers()
{
    juce::StringArray out;
    const auto name = "Fill " + juce::String (proj.currentFill + 1) + " " + dated (lastBpm);
    for (int i = 0; i < maxLayers; ++i)
    {
        juce::AudioBuffer<float> b;
        if (! renderFill (*current, lastBpm, sr, i, b)) continue;
        const auto f = exportFolder().getChildFile (name + " layer " + juce::String (i + 1) + ".wav");
        if (writeWav (f, b, sr)) out.add (f.getFullPathName());
    }
    return out;
}

juce::File SpliceDrumPadProcessor::exportCorner (int c)
{
    juce::AudioBuffer<float> b;
    if (! renderCorner (*current, lastBpm, sr, c, -1, b)) return {};
    const auto f = exportFolder().getChildFile ((c == 1 ? "Risers " : "Cymbals ") + dated (lastBpm) + ".wav");
    return writeWav (f, b, sr) ? f : juce::File();
}

juce::StringArray SpliceDrumPadProcessor::exportRows (int c)
{
    juce::StringArray out;
    const auto name = (c == 1 ? "Risers " : "Cymbals ") + dated (lastBpm);
    for (int i = 0; i < maxRows; ++i)
    {
        juce::AudioBuffer<float> b;
        if (! renderCorner (*current, lastBpm, sr, c, i, b)) continue;
        const auto f = exportFolder().getChildFile (name + " layer " + juce::String (i + 1) + ".wav");
        if (writeWav (f, b, sr)) out.add (f.getFullPathName());
    }
    return out;
}

std::vector<ReaperTrackItems> SpliceDrumPadProcessor::exportItems (int page) { return itemsOf (collectClips (*current, lastBpm, page)); }
std::vector<ReaperTrackItems> SpliceDrumPadProcessor::exportItems (const std::vector<DawNote>& notes) { return itemsOf (collectClips (*current, lastBpm, notes)); }

std::vector<ReaperTrackItems> SpliceDrumPadProcessor::itemsOf (const std::vector<Clip>& clips) const
{
    std::vector<ReaperTrackItems> out;
    const auto snap = current;
    for (int slot = 0; slot < maxSlots; ++slot)
    {
        const auto& smp = snap->samples[(size_t) slot];
        if (! snap->project.has (slot) || smp == nullptr) continue;
        const auto& l = snap->project.at (slot);
        ReaperTrackItems t { isCorner (slot) ? (cornerOf (slot) == 1 ? "Riser " : "Cymbal ") + juce::String (rowOf (slot) + 1) : isLayer (slot) ? "Fill " + juce::String (slot - firstLayer + 1) : juce::String (kindName (l.kind)),
                             juce::Decibels::decibelsToGain (l.volume + snap->project.master, -60.0f), l.pan, {} };
        const double fileSeconds = smp->audio.getNumSamples() / smp->rate;
        for (auto& c : clips)
        {
            if (c.slot != slot) continue;
            ReaperTrackItems::Item i { c.ppq, c.seconds, juce::File (l.path), 0.0, 1.0, 0.0f, c.gain, c.loop, l.reverse != c.back, true, c.cut ? juce::jmin (0.003, c.seconds * 0.5) : 0.0 };
            if (c.rise)
            {
                const auto r = riseOf (*snap, slot);
                i.rate = std::pow (2.0, l.pitch / 12.0);
                i.offset = r.from / smp->rate + (l.reverse ? (r.seconds - c.seconds) * i.rate : 0.0);
                i.fadeOut = juce::jmin (0.003, c.seconds * 0.5);
                i.fadeIn = true;
                t.items.push_back (i);
                continue;
            }
            if (! c.loop)
            {
                i.rate = std::pow (2.0, l.pitch / 12.0);
                i.offset = l.start * fileSeconds;
                const double rest = (fileSeconds - i.offset) / i.rate, full = juce::jmin (rest, lengthToSeconds (l.length));
                if (i.reversed) i.offset = juce::jmax (0.0, i.offset + (full - c.seconds) * i.rate);
                // a shortened sound fades over its last 60 %, as in Engine::render
                // (cut off by the next hit before it is half way down: no slow fade)
                const bool fades = (full < rest - 0.0001 || i.reversed) && c.seconds > full * 0.7;
                i.fadeOut = juce::jmax (juce::jmin (0.003, c.seconds * 0.5), fades ? c.seconds - full * 0.4 : 0.0);
                if (c.fade > i.fadeOut) { i.fadeOut = c.fade; i.fast = true; }
                i.fadeIn = l.start > 0.0f || i.reversed;
                t.items.push_back (i);
                continue;
            }
            const double total = snap->loops[(size_t) slot]->steps * 15.0 / lastBpm;
            i.rate = fileSeconds / total;
            if (std::abs (i.rate - 1.0) < 0.0005) i.rate = 1.0;
            i.pitch = l.pitch;
            double at = c.offset;                               // where it starts in the loop as the file has it, at the tempo of the project
            if (c.back)    at = total - at - c.seconds;
            if (l.reverse) at = total - at - c.seconds;
            at = std::fmod (at + 4.0 * total, total);
            if (total - at < 1.0e-6) at = 0.0;
            // backwards over the start of the file: one item up to it, the next from the end of the file
            double left = c.seconds, done = 0.0;
            while (i.reversed && left > 1.0e-6)
            {
                double end = std::fmod (at + left, total);
                if (end < 1.0e-6) end = total;
                i.seconds = juce::jmin (left, end);
                i.fadeOut = juce::jmin (0.003, i.seconds * 0.5);
                i.fast = false;
                if (c.fade > i.fadeOut && left - i.seconds < 1.0e-6) { i.fadeOut = juce::jmin (i.seconds, c.fade); i.fast = true; }
                i.offset = (end - i.seconds) * i.rate;
                i.qn = c.ppq + done * lastBpm / 60.0;
                t.items.push_back (i);
                left -= i.seconds; done += i.seconds;
            }
            if (i.reversed) continue;
            if (c.fade > i.fadeOut) { i.fadeOut = c.fade; i.fast = true; }
            i.offset = at * i.rate;
            t.items.push_back (i);
        }
        if (! t.items.empty()) out.push_back (std::move (t));
    }
    return out;
}

juce::AudioProcessorEditor* SpliceDrumPadProcessor::createEditor() { return new SpliceDrumPadEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpliceDrumPadProcessor(); }
