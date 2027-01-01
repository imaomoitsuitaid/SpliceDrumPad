#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Lyrics.h"

// REAPER lets plug-ins call its own functions. With them the whole melody is known before it is played.
class ReaperTrack : public juce::VST3ClientExtensions
{
public:
    ~ReaperTrack() override;
    void setIHostApplication (Steinberg::FUnknown*) override;
    bool available() const { return f != nullptr; }

    bool changed();                                         // since the last call; only says "maybe"
    TrackReading read() const;                              // the MIDI items of the track this plug-in is on: loops repeated, muted ones left out
    double tempoAt (double seconds) const;
    void goTo (double seconds) const;                       // the edit cursor
    bool setTestReading (const TrackReading&);              // tests only: pretend

private:
    void* host = nullptr;
    struct Functions;
    std::shared_ptr<Functions> f;
    int lastChange = -1;
    std::unique_ptr<TrackReading> test;
};
