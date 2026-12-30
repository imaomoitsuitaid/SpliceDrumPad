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
    };
    juce::String name;
    float gain, pan;
    std::vector<Item> items;
};

class ReaperHost : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication (Steinberg::FUnknown*) override;
    bool available() const { return ready; }

    enum class Result { done, notOnTimeline, notOnTrack, failed };
    // onNewTracks: below the one under the mouse. Otherwise on the tracks there are: from the one under the mouse downwards, or,
    // if that one has the name of one of the sounds, every sound on the track with its name. What finds no track gets a new one.
    // Items from the mouse position (on the grid if snapping is on). One undo step.
    Result dropAtMouse (const std::vector<ReaperTrackItems>&, bool onNewTracks, const juce::String& undoName, const std::function<void()>& alsoInThisStep);

private:
    bool ready = false;
    struct Functions;
    std::shared_ptr<Functions> f;
};
