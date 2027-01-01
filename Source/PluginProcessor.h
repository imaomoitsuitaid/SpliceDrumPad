#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "ReaperTrack.h"
#include "Singer.h"

class UtauTrack : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::Timer, private juce::ChangeListener
{
public:
    UtauTrack();
    ~UtauTrack() override;

    // ---- the song; message thread ----
    const std::vector<SungNote>& notes() const { return song; }
    std::vector<int> sungIndex() const;                     // for each note: its number among those that are sung, or -1
    void setLyrics (const std::vector<int>& noteNumbers, const juce::StringArray& lyrics);      // missing ones are emptied
    void beginEdit();                                       // a step for undo
    void undo();
    void redo();
    bool canUndo() const { return ! undoSteps.empty(); }
    bool canRedo() const { return ! redoSteps.empty(); }
    void readNow() { readTrack (true); }

    struct Choice { juce::String voice, phonemizer, color; };
    Choice choice() const { return chosen; }
    void choose (const Choice&);

    Singer singer;
    ReaperTrack reaper;
    juce::AudioProcessorValueTreeState params;
    std::atomic<double> playhead { 0 };
    std::atomic<bool> playing { false };

    // ---- juce::AudioProcessor ----
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &reaper; }
    const juce::String getName() const override { return JucePlugin_Name; }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void readTrack (bool always);
    SongSettings settings() const;
    void songChanged();
    void restore (const juce::ValueTree&);

    juce::CriticalSection bookLock;                         // the state may be asked for on another thread
    LyricBook book;
    Choice chosen;
    std::vector<SungNote> song;
    std::vector<juce::ValueTree> undoSteps, redoSteps;
    SongSettings sent;
    juce::uint32 sendAt = 0, nextRead = 0;
    bool pending = false, everRead = false;
    int turn = 0;
    std::atomic<float>* volume = nullptr;
    JUCE_DECLARE_WEAK_REFERENCEABLE (UtauTrack)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UtauTrack)
};
