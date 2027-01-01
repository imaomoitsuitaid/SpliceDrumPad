#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <map>
#include <vector>

// ============================================================================
//  Which note sings what. The notes belong to REAPER and change there at any time; the lyrics are kept here, for every
//  take by the place of the note in it. So they stay where they are when items are moved, cut, looped or copied.
// ============================================================================
struct TrackNote                        // a note as the DAW plays it
{
    double start, end;                  // seconds in the project
    int pitch, velocity;
    juce::String take;                  // GUID
    double ppq;                         // its place in the take
};

struct TrackReading
{
    std::vector<TrackNote> notes;       // what is heard
    std::map<juce::String, std::vector<std::pair<double, int>>> takes;      // every note of these takes, place and pitch, also those outside the item or muted
};

struct SungNote : TrackNote
{
    juce::String lyric;                 // empty: nothing written yet
    bool hidden = false;                // the lower note of a chord: one voice sings one note
};

namespace Lyrics
{
    // One piece per note: きゃ is one, っ and ー have their own, Latin letters go by the word. "・" leaves a note out.
    juce::StringArray split (const juce::String&);
    juce::String join (const juce::StringArray&);           // the other way round, without the empty ones at the end
    juce::String forVoice (const juce::String& lyric);      // what OpenUtau gets: hiragana, "+" for ー, ら where nothing is written
    inline const juce::String nothing = juce::String::charToString (0x30fb);
}

class LyricBook
{
public:
    // The notes of the track have been read again: takes over what moved, and gives every note its lyric.
    std::vector<SungNote> place (const TrackReading&);
    void set (const SungNote&, const juce::String& lyric);

    juce::ValueTree save() const;
    void load (const juce::ValueTree&);

private:
    struct Entry { double ppq; int pitch; juce::String lyric; };
    struct Take { std::vector<Entry> notes, gone; };        // gone: deleted notes, in case they come back with undo
    static bool same (const std::vector<Entry>&, const std::vector<Entry>&);
    static void carryOver (Take& old, std::vector<Entry>& now);
    std::map<juce::String, Take> takes;
    struct Sung { double start; int pitch; juce::String lyric; };
    std::vector<Sung> last;                                 // by time, for glued items
};

// The lines of the lyric: notes without a real pause between them
std::vector<std::vector<int>> phrasesOf (const std::vector<SungNote>&);
