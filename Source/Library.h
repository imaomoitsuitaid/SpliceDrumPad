#pragma once
#include "Model.h"
#include <juce_events/juce_events.h>
#include <map>

// ============================================================================
//  The sample folder: what is in it, what kind of sound each file is, favourites.
//  One per process, shared by all instances (juce::SharedResourcePointer).
// ============================================================================
bool isRiser (const juce::String& fileName);                   // goes up to a bar line instead of starting on one

struct SampleInfo
{
    juce::File file;
    juce::String pack, lower;                                   // pack = first folder; lower = text for searching
    Kind kind = Kind::other;
    bool loop = false, favourite = false;
    double seconds = 0.0;
    float tail = -1.0f;                                         // seconds until the sound has fallen by 30 dB; -1 = not measured
    bool isDry() const { return tail >= 0.0f && tail < 0.16f; }
};

struct Classified { Kind kind; bool loop; };
Classified classify (const juce::String& relativePath, double seconds);
double tempoFromName (const juce::String& fileName);            // 0 = none
int guessLoopSteps (const juce::String& fileName, double seconds);
bool isRiser (const SampleInfo&);                             // by its name or that of its folder
float measureTail (const juce::AudioBuffer<float>&, double sampleRate);

class Library : public juce::ChangeBroadcaster, private juce::Thread, private juce::AsyncUpdater
{
public:
    // settingsFile / folder: only given by the tests
    explicit Library (const juce::File& settingsFile = {});
    ~Library() override;

    const std::vector<SampleInfo>& items() const { return list; }           // message thread
    juce::File getFolder() const { return folder; }
    void setFolder (const juce::File&);
    void rescan();
    void scanOnce();                                            // the first editor starts the scan
    bool isScanning() const { return isThreadRunning(); }

    bool isFavourite (const juce::String& path) const { return favourites.contains (path); }
    void toggleFavourite (const juce::String& path);
    const SampleInfo* find (const juce::String& path) const;

    // Shared by all projects: where the drag into REAPER puts the sounds
    bool usesExistingTracks() const { return props->getBoolValue ("existingTracks"); }
    void setExistingTracks (bool b) { props->setValue ("existingTracks", b); }
    void saveNow() { props->saveIfNeeded(); }

    static juce::File findSpliceFolder();
    juce::AudioFormatManager formats;

private:
    void run() override;
    void handleAsyncUpdate() override;

    std::unique_ptr<juce::PropertiesFile> props;
    juce::File folder, cacheFile;
    bool scanned = false;
    juce::StringArray favourites;
    std::vector<SampleInfo> list, pending;
    juce::CriticalSection pendingLock;
};
