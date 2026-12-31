#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

// ============================================================================
//  REAPER lets plug-ins call its own functions. With them a drop can become what a
//  plain file drop cannot: one track per sound, one item per hit, each at its place.
// ============================================================================
struct ReaperTrackItems
{
    // The user's own sample file, played from offset (seconds into the file) at a rate. reversed: that stretch of the file backwards.
    struct Item
    {
        double qn, seconds;                                     // from the drop; length in the project
        juce::File file;
        double offset, rate;
        float pitch, gain;                                      // pitch: semitones on top of the rate, for loops, which keep their pitch
        bool loop, reversed, fadeIn;
        double fadeOut;                                         // seconds
        bool fast = false;                                      // the fade out falls fast at first, as fadeCurve does
    };
    juce::String name;
    float gain, pan;
    std::vector<Item> items;
};

class ReaperHost : public juce::VST3ClientExtensions
{
public:
    ~ReaperHost() override;
    void setIHostApplication (Steinberg::FUnknown*) override;
    bool available() const { return ready; }

    enum class Result { done, notOnTimeline, notOnTrack, failed };
    // onNewTracks: below the one under the mouse. Otherwise on the tracks there are: from the one under the mouse downwards, or,
    // if that one has the name of one of the sounds, every sound on the track with its name. What finds no track gets a new one.
    // Items from the mouse position (on the grid if snapping is on). One undo step.
    Result dropAtMouse (const std::vector<ReaperTrackItems>&, bool onNewTracks, const juce::String& undoName, const std::function<void()>& alsoInThisStep);

    // The notes in the MIDI items of the track this plug-in is on, as REAPER plays them: loops repeated, muted ones left out.
    struct TrackMidi { void* track = nullptr; std::vector<void*> items; std::vector<DawNote> notes; };
    TrackMidi readTrack() const;
    // At the places of those notes, on new tracks right below that track; or on tracks there are with the names of the sounds, new ones for the rest.
    // muteMidi: the items it came from. One undo step.
    Result placeOnTracks (const std::vector<ReaperTrackItems>&, const TrackMidi&, bool onNewTracks, bool muteMidi, const juce::String& undoName, const std::function<void()>& alsoInThisStep);

private:
    struct Free { void* track; juce::String name; int number; };
    std::vector<Free> freeTracks() const;                       // those without an instrument: audio there would not be heard
    Result place (const std::vector<ReaperTrackItems>&, const std::vector<void*>& places, int index, double qn, const juce::String& undoName, const std::function<void()>& alsoInThisStep);
    bool ready = false;
    void* host = nullptr;                                       // REAPER's side of this very plug-in
    struct Functions;
    std::shared_ptr<Functions> f;
};
