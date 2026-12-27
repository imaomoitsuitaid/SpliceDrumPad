#pragma once
#include "Model.h"

// ============================================================================
//  Presets: the whole kit (sounds and their settings) with its patterns A-H, one file each in
//  Documents/Splice Drum Pad/Presets. They hold the paths of the samples, not the samples.
// ============================================================================
struct Preset
{
    juce::File file;
    juce::String name, info;
};

struct Presets
{
    juce::File folder;

    std::vector<Preset> list() const;                           // by name
    // Both return the file, or an empty File if it could not be written. add() never replaces a preset: a name in use gets a number.
    juce::File add (const juce::String& name, const Project&) const;
    juce::File rename (const juce::File&, const juce::String& name) const;
    static bool write (const juce::File&, const Project&);
    static bool read (const juce::File&, Project&);

private:
    juce::File freeFile (const juce::String& name) const;
};
