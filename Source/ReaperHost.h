#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

// ============================================================================
//  REAPER lets plug-ins call its own functions. With them a drop can become what a
//  plain file drop cannot: one track per sound, one item per hit, each at its place.
// ============================================================================
struct ReaperTrackItems
{
    struct Item { double qn, seconds, offset; float gain; juce::File file; bool loop, cut; };   // qn from the drop; offset into the file; cut = ends before the sound does
    juce::String name;
    juce::Colour colour;
    std::vector<Item> items;
};

// The same colours as in the editor
inline juce::Colour kindColour (Kind k)
{
    static constexpr juce::uint32 c[] = { 0xffe0705f, 0xffe6a552, 0xffe8cf5c, 0xff6fc276, 0xff57c0a8, 0xff58b4d6, 0xff6c93e8, 0xff9f85e6, 0xffd879b8, 0xffb58ad8, 0xffe58a94, 0xff93a4b8, 0xff8d939e };
    return juce::Colour (c[(int) k]);
}

class ReaperHost : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication (Steinberg::FUnknown*) override;
    bool available() const { return ready; }

    enum class Result { done, notOnTimeline, failed };
    // New tracks below the one under the mouse, items from the mouse position (on the grid if snapping is on). One undo step.
    Result dropAtMouse (const std::vector<ReaperTrackItems>&, const juce::String& undoName, const std::function<void()>& alsoInThisStep);

private:
    bool ready = false;
    struct Functions;
    std::shared_ptr<Functions> f;
};
