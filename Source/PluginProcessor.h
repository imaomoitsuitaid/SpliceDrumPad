#pragma once
#include <bitset>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Library.h"
#include "Presets.h"
#include "ReaperHost.h"
#include "../HotReload/HotReloadCore.h"

class SpliceDrumPadProcessor : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::Timer
{
    std::unique_ptr<juce::SharedResourcePointer<Library>> shared;   // must stay above 'library', which is set up from it

public:
    // library: only given by the tests
    explicit SpliceDrumPadProcessor (Library* library = nullptr);
    ~SpliceDrumPadProcessor() override;

    // ---- editing (message thread) ----
    const Project& project() const { return proj; }
    // Every change goes through here. Edits with the same non-empty group in a row (one drag) are one undo step.
    void edit (const std::function<void (Project&)>&, const juce::String& group = {});
    void endGroup() { lastGroup.clear(); }
    void undo();
    void redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    void setLaneSample (int slot, const SampleInfo&, bool ownUndoStep = true);
    // Follow the tempo or not; a layer of the fill then starts from the uncut sound
    void setLoop (int slot, bool);
    enum class Chop { plain, random, stutter };
    void chop (int layer, Chop);
    // Rows of the fill you see. They give back the layer to select, -1 = no room
    int addLayer();
    int duplicateLayer (int layer);                             // sound, settings and cuts, right below
    int copyLayerTo (int layer, int otherFill);                 // the layer it went to
    int removeLayer (int layer);
    int addRow (int corner);                                    // the same for cymbals and risers: the row to select, -1 = no room
    int duplicateRow (int corner, int row);
    int removeRow (int corner, int row);
    // A new layer or row with a random sound in it. page: 1 fill, 2 cymbals, 3 risers. The slot, -1 = no room, -2 = nothing to pick from
    int addRandom (int page, bool favouritesOnly, bool dryOnly);
    // What the Clear buttons do, the same on every page (0 drums, 1.. as above): only what is placed, or the sounds too. false: there was nothing
    bool clear (int page, bool soundsToo);
    bool shuffle (int layer);                                   // the cuts of this layer in another order. false: nothing to move
    bool resetOrder (int layer);                                // as before shuffling, or as recorded. false: it is already
    int loopStepsOf (int slot) const;                           // 16ths of the loop in this slot, 16 if there is none
    // How loud each 16th of the loop is, without the fading tail of a sample that has no tempo, in whole beats
    std::vector<float> phraseLevels (int slot) const;
    int phraseSteps (int slot) const;
    // Another sound of the same kind for one lane, or for all lanes that are not locked (-1), or all layers of the fill (-2), all cymbals (-3), all risers (-4). Returns how many changed.
    int randomise (int slot, bool favouritesOnly, bool dryOnly);

    // One undo step. Returns how many lanes of the preset found no room, -1 if the file cannot be read.
    int loadPreset (const Presets&, const juce::File&);
    int numMissing (int page = 0) const;                                     // lanes whose file could not be read

    void previewFile (const juce::File&);
    void previewLane (int slot, int cell = -1);
    void stopAll();
    // The plug-in's own Play button. What is heard is up to Project::sounds; if that is one page alone (not the drums), it goes round and round.
    // Otherwise it starts so that you soon hear something of this page (1 fill, 2 cymbals, 3 risers).
    void setFreeRun (bool b, int page = 0) { freeFrom = page; freeRun = b; }
    int playingOnly() const { return freeRun ? freeOnly.load() : 0; }
    // The buttons that say what is heard. only: this one alone, or all of them again if it is already
    void setSounds (int page, bool on) { edit ([=] (Project& p) { p.sounds[(size_t) page] = on; }); }
    void soundsOnly (int page);
    bool isFreeRunning() const { return freeRun; }
    int playingStep() const { return shownStep; }               // -1 = not playing
    int playingCell() const { return shownCell; }               // of the fill
    int playingCorner (int corner) const { return engine.shownCell[(size_t) corner]; }
    double currentBpm() const { return lastBpm; }
    void setTempo (double b) { if (b >= 30.0 && b <= 400.0) lastBpm = b; }   // stand-alone app: there is no DAW to follow
    bool hostIsPlaying() const { return hostPlaying; }
    bool isMissing (int slot) const;                            // a file is set but could not be read
    SnapshotPtr getSnapshot() const { return current; }

    juce::File exportFolder() const;
    juce::File exportMidi();
    juce::File exportWav();
    juce::StringArray exportStems();
    juce::File exportFill();
    juce::File exportPhrase();                                  // the drums up to the bar line, with the fill
    juce::StringArray exportLayers();
    // For REAPER: one track per lane (or layer of the fill), one item per hit, straight from the sample files.
    std::vector<ReaperTrackItems> exportItems (int page);
    std::vector<ReaperTrackItems> exportItems (const std::vector<DawNote>&);     // the drums as these notes play them
    juce::File exportCorner (int corner);
    juce::StringArray exportRows (int corner);

    // What the window showed last, for the next time it opens. Saved with the project, not part of undo.
    struct View { int tab = 0, page = 0, fillPage = 0; std::array<int, 4> slot { { 0, firstLayer, cornerSlot (0, 0), cornerSlot (1, 0) } }; } view;
    ReaperHost reaper;
    // Where the notes on the track are (REAPER only), so that playback may also begin in the middle of one. Kept up to date while "Only on MIDI" is on.
    void setDawNotes (std::vector<DawNote>);
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &reaper; }

    Library& library;
    Presets presets { exportFolder().getChildFile ("Presets") }, patternPresets { exportFolder().getChildFile ("Pattern presets"), true }, fillPresets { exportFolder().getChildFile ("Fill presets"), false, true };
    Engine engine;

    // ---- AudioProcessor ----
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void timerCallback() override;
    void rebuild();                                             // proj -> snapshot for the audio thread
    void keepAlive (std::shared_ptr<const void> p) { graveyard.push_back (std::move (p)); }
    std::vector<ReaperTrackItems> itemsOf (const std::vector<Clip>&) const;
    juce::String exportName (const juce::String& what) const;

    Project proj;
    juce::CriticalSection modelLock;                            // hosts may save / load state from another thread
    std::vector<Project> undoStack, redoStack;
    juce::String lastGroup;

    // what the snapshot is built from
    struct CachedSample { juce::String path; SamplePtr sample; };
    std::vector<CachedSample> samples;
    struct LoopKey { SamplePtr sample; int steps; double bpm, rate; float pitch; bool reverse; LoopPtr loop; };
    std::array<LoopKey, maxSlots> loopCache {};
    std::vector<std::shared_ptr<const void>> graveyard;         // so that the audio thread never frees memory

    SnapshotPtr current;
    juce::SpinLock snapshotLock, commandLock;
    struct Command { enum { none, file, lane, stop } what = none; SamplePtr sample; int index = 0, cell = -1; };
    std::vector<Command> commands, running;

    std::atomic<bool> freeRun { false }, hostPlaying { false };
    std::atomic<int> freeOnly { 0 }, freeFrom { 0 };
    std::atomic<int> shownStep { -1 }, shownCell { -1 };
    std::atomic<double> lastBpm { 176.0 };
    // "Only on MIDI": each note is a song of its own, from its start to its end
    void playByNotes (juce::AudioBuffer<float>&, const Snapshot&, Engine::Transport&, const juce::MidiBuffer&);
    struct NoteGate
    {
        bool follows = false;                                   // right after another one, as far as is known
        double line = -1.0;                                     // where the note will end, if the DAW has told. < 0: unknown
        std::bitset<16 * 128> held;
        bool open = false, running = false;
        double anchor = 0.0, end = 0.0, expected = 0.0;         // end: only known if the DAW was asked
        void reset() { held.reset(); open = running = false; }
    } gate;
    // REAPER only: where the notes on the track are, for playback that begins in the middle of one
    struct Notes { std::vector<DawNote> notes; std::vector<std::pair<double, double>> spans; };
    using NoteList = std::shared_ptr<const Notes>;
    NoteList dawNotes;
    int noteTimer = 0;
    double freePpq = 0.0, sr = 44100.0, seenBpm = 0.0;
    bool wasFree = false;
    int wasOnly = 0;
    juce::Random random;
};
