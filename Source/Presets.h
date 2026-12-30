#pragma once
#include "Model.h"

// ============================================================================
//  Presets, one file each. Three kinds:
//    sounds    the kit (sounds, their settings, volume; not mute, solo, lock), in Documents/Splice Drum Pad/Presets. Holds the paths of the
//              samples, not the samples.
//    patterns  the steps of one pattern with its swing, in Documents/Splice Drum Pad/Pattern presets
//    fills     one fill with its samples, settings, cuts and length (not where in the song it plays), in Documents/Splice Drum Pad/Fill presets
//  Loading one kind leaves the others alone.
// ============================================================================
struct Preset
{
    juce::File file;
    juce::String name, info;
    Pattern pattern;                                            // pattern presets: for the picture in the list
    std::vector<Kind> kinds;                                    // one per lane of 'pattern'; for a fill its layers, as steps
};

struct Presets
{
    juce::File folder;
    bool patterns = false, fills = false;

    std::vector<Preset> list() const;                           // by name
    // Both return the file, or an empty File if it could not be written. add() never replaces a preset: a name in use gets a number.
    juce::File add (const juce::String& name, const Project&) const;
    juce::File rename (const juce::File&, const juce::String& name) const;
    bool write (const juce::File&, const Project&) const;
    static bool read (const juce::File&, Project&);             // sound presets of v1.2.0 - 1.2.2 also hold patterns
    bool nothingToSave (const Project&) const;
    // Puts the preset into p, by the kind of the lanes. Returns how many lanes of the preset found no room.
    int apply (Project& p, const Project& preset) const;

private:
    juce::String extension() const { return fills ? ".sdfill" : patterns ? ".sdpattern" : ".sdpreset"; }
    juce::File freeFile (const juce::String& name) const;
};
