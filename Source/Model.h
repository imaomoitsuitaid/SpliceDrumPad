#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <memory>
#include <vector>

// ============================================================================
//  What the user edits: lanes (one sound each) and patterns A-H.
//  Plain values, so undo is a copy and the audio thread gets its own snapshot.
// ============================================================================
enum class Kind { kick, snare, clap, hat, openHat, cymbal, tom, perc, drumLoop, topLoop, fill, fx, other };
constexpr int numKinds = 13;

inline const char* kindName (Kind k)
{
    static const char* n[] = { "Kick", "Snare", "Clap", "Hat", "Open hat", "Cymbal", "Tom", "Perc", "Drum loop", "Top loop", "Fill", "FX", "Other" };
    return n[(int) k];
}

// The layers of a fill are lanes too. Their place among all sounds ("slot") comes after the lanes and the preview.
constexpr int numFills = 4, maxLayers = 8, fillCells = 32;
// Two more pages with rows of sounds: cymbals, which ring on from where they start, and risers, which end there.
constexpr int numCorners = 2, maxRows = 8, cornerCells = 16;
constexpr int maxLanes = 12, numPatterns = 8, maxSteps = 64, firstNote = 36;
// Over MIDI the 16ths of a loop are notes from C4 (60) up, above the drums; see Snapshot::loopSpot().
constexpr int firstLoopNote = 60, loopNotes = 64;
// Up to v1.2.1 the n-th loop lane used notes 36.. on channel 11 + n. Items made then must go on playing.
constexpr int firstLoopChannel = 11, maxLoopChannels = 6;

struct Step
{
    juce::uint8 vel = 0, roll = 1;                              // vel 0 = off; roll = hits inside the step
    bool operator== (const Step& o) const { return vel == o.vel && roll == o.roll; }
};

struct Lane
{
    Kind kind = Kind::perc;
    juce::String path;
    bool loop = false;                                          // follows the tempo; each step plays its own slice
    int loopSteps = 0;                                          // length of the loop in 16ths, 0 = automatic
    float volume = 0.0f, pan = 0.0f, pitch = 0.0f;              // dB, -1..1, semitones
    float start = 0.0f, length = 1.0f;                          // 0..1; length 1 = to the end of the file
    bool reverse = false, mute = false, solo = false, lock = false;
};

struct Pattern
{
    int bars = 2;
    std::array<std::array<Step, maxSteps>, maxLanes> steps {};
    int numSteps() const { return bars * 16; }
};

// One 16th of a fill: which part of the sample plays there
struct Cut
{
    juce::uint8 vel = 0, roll = 1;                              // vel 0 = silent
    juce::int16 part = 0;                                       // 16th of the loop; one-shots always play from their start
    bool back = false;
    bool operator== (const Cut& o) const { return vel == o.vel && roll == o.roll && part == o.part && back == o.back; }
};

struct Layer
{
    Lane sound;
    std::array<Cut, fillCells> cuts {};                         // the last one ends at the bar line, so a new length keeps the rest in place
    std::vector<Cut> unshuffled;                                // all cells as they were before the first shuffle; empty = not shuffled
    std::vector<Cut> fine, coarse;                              // 16ths before they became 8ths, and those: switched back, nothing is lost. Not saved
    Layer() { sound.kind = Kind::fill; }
};

// Plays in the last 16ths before every n-th bar line of the song
struct Fill
{
    bool stopDrums = true;                                      // stopDrums: the pattern is silent once the fill has begun
    int every = 4, length = 16;                                 // bars, 16ths
    int grid = 1;                                               // 16ths in a cell of the screen. 2 = 8ths: only every second of the cuts is in use, and lasts twice as long
    float fade = 0.0f;                                          // 0..1: this much of every cut fades out, fast at first. 1 = right from its start
    std::array<Layer, maxLayers> layers;
    int shown = 1;                                              // rows on the screen, at least; one with a sound always shows
    int numLayers() const
    {
        int n = juce::jlimit (1, maxLayers, shown);
        for (int i = n; i < maxLayers; ++i) if (layers[(size_t) i].sound.path.isNotEmpty()) n = i + 1;
        return n;
    }
    bool insert (int at, const Layer& l)                        // false: no room
    {
        const int n = numLayers();
        if (n >= maxLayers) return false;
        for (int i = n; i > at; --i) layers[(size_t) i] = layers[(size_t) i - 1];
        layers[(size_t) at] = l;
        shown = n + 1;
        return true;
    }
    void remove (int at)
    {
        const int n = numLayers();
        for (int i = at; i + 1 < maxLayers; ++i) layers[(size_t) i] = layers[(size_t) i + 1];
        layers[(size_t) maxLayers - 1] = {};
        shown = juce::jmax (1, n - 1);
    }
    int firstCell() const { return fillCells - length; }
    bool empty() const { for (auto& l : layers) if (l.sound.path.isNotEmpty()) return false; return true; }
    // The drums go on until the first cell that plays something
    int firstPlaying (bool evenIfMuted = false) const
    {
        for (int c = firstCell(); c < fillCells; ++c)
            for (auto& l : layers) if (l.cuts[(size_t) c].vel > 0 && l.sound.path.isNotEmpty() && (evenIfMuted || ! l.sound.mute)) return c;
        return fillCells;
    }
    // which cell the k-th 16th of the song is, -1 = none
    int cellAt (juce::int64 k, int everyBars = 0) const
    {
        const juce::int64 n = (everyBars > 0 ? everyBars : every) * 16, at = ((k % n) + n) % n - (n - length);
        return at < 0 ? -1 : firstCell() + (int) at;
    }
};

// One bar in 16ths: for cymbals the one that begins on every n-th bar line of the song, for risers the one before it. Never cut up, never stretched.
struct Accent
{
    Lane sound;
    std::array<juce::uint8, cornerCells> steps {};              // strength, 0 = silent. A cymbal begins with its step, a riser ends with it: the last one is the bar line
    explicit Accent (bool riser = false) { sound.kind = riser ? Kind::fx : Kind::cymbal; steps[riser ? cornerCells - 1 : 0] = 100; }
};

struct Corner
{
    bool riser = false;                                         // which of the two it is
    bool withFill = false;                                      // withFill: right after the fill, wherever that is, instead of every n bars
    int every = 4, shown = 1;
    std::array<Accent, maxRows> rows;
    explicit Corner (bool isRiser = false) : riser (isRiser) { rows.fill (Accent (isRiser)); }
    int numRows() const
    {
        int n = juce::jlimit (1, maxRows, shown);
        for (int i = n; i < maxRows; ++i) if (rows[(size_t) i].sound.path.isNotEmpty()) n = i + 1;
        return n;
    }
    bool insert (int at, const Accent& a)                       // false: no room
    {
        const int n = numRows();
        if (n >= maxRows) return false;
        for (int i = n; i > at; --i) rows[(size_t) i] = rows[(size_t) i - 1];
        rows[(size_t) at] = a;
        shown = n + 1;
        return true;
    }
    void remove (int at)
    {
        const int n = numRows();
        for (int i = at; i + 1 < maxRows; ++i) rows[(size_t) i] = rows[(size_t) i + 1];
        rows[(size_t) maxRows - 1] = Accent (riser);
        shown = juce::jmax (1, n - 1);
    }
    bool empty() const { for (auto& r : rows) if (r.sound.path.isNotEmpty()) return false; return true; }
};

constexpr int firstLayer = maxLanes + 1, firstCorner = firstLayer + maxLayers, maxSlots = firstCorner + numCorners * maxRows;
// Where a riser ends that is on this step, in beats from the bar line: 0 or earlier
inline double riseEnd (int step) { return (step + 1 - cornerCells) * 0.25; }
inline bool isLayer (int slot) { return slot >= firstLayer && slot < firstCorner; }
inline bool isCorner (int slot) { return slot >= firstCorner; }
inline int cornerOf (int slot) { return (slot - firstCorner) / maxRows; }      // 0 cymbals, 1 risers
inline int rowOf (int slot) { return (slot - firstCorner) % maxRows; }
inline int cornerSlot (int corner, int row) { return firstCorner + corner * maxRows + row; }
// A loop as it was recorded, its end on the bar line; a one-shot once, at the start of the fill
std::array<Cut, fillCells> plainCuts (bool loop, int loopSteps, int length, int grid = 1);
// Cells of 16ths into 8ths and back, so that it sounds the same wherever that is possible
void changeGrid (Layer&, int from, int to);
void changeGrid (Fill&, int to);
// Ready-made ways to cut the part of a layer that plays. level = how loud each 16th of its loop is: nearly silent ones are not picked.
void chopRandom (Fill&, int layer, const std::vector<float>& level, juce::Random&);  // parts swapped, repeated, turned round
bool resetCuts (Fill&, int layer, int loopSteps);                                       // the order before shuffling; if not shuffled, a phrase as recorded. false: nothing to put back
bool shuffleCuts (Fill&, int layer, juce::Random&);                                    // what is there now in another order, nothing added or lost. false: nothing to move
void chopStutter (Fill&, int layer, const std::vector<float>& level);                // repeats that get faster towards the bar line

constexpr int numPages = 2 + numCorners;

struct Project
{
    std::vector<Lane> lanes;
    std::array<Pattern, numPatterns> patterns;
    std::array<Fill, numFills> fills;
    std::array<Corner, numCorners> corners { { Corner (false), Corner (true) } };
    int current = 0, currentFill = 0;
    float swing = 0.0f, master = 0.0f;                          // 0..1, dB
    double bpm = 176.0;                                         // used while the DAW is stopped; follows the DAW
    bool followHost = true;                                     // play the pattern when the DAW plays
    bool byMidi = false;                                        // all four sound only while the DAW sends a note, any note, and begin with it: the start of the note is the start of the song
    std::array<bool, numPages> sounds { { true, true, true, true } };           // drums, fill, cymbals, risers: which of them are heard. Nothing but their buttons (and an export) changes it
    bool plays (int page) const                                 // heard, and there is something to hear
    {
        if (! sounds[(size_t) page]) return false;
        if (page == 1) return ! fill().empty();
        if (page >= 2) return ! corners[(size_t) page - 2].empty();
        for (auto& l : pattern().steps) for (auto& x : l) if (x.vel > 0) return true;
        return false;
    }

    Pattern& pattern()             { return patterns[(size_t) current]; }
    const Pattern& pattern() const { return patterns[(size_t) current]; }

    Fill& fill()                   { return fills[(size_t) currentFill]; }
    const Fill& fill() const       { return fills[(size_t) currentFill]; }

    // Any sound by its slot
    bool has (int slot) const      { return slot >= firstLayer ? slot < maxSlots : slot >= 0 && slot < (int) lanes.size(); }
    Lane& at (int slot)            { return isCorner (slot) ? corners[(size_t) cornerOf (slot)].rows[(size_t) rowOf (slot)].sound : isLayer (slot) ? fill().layers[(size_t) (slot - firstLayer)].sound : lanes[(size_t) slot]; }
    const Lane& at (int slot) const { return const_cast<Project*> (this)->at (slot); }

    static Project createDefault();
    juce::ValueTree toTree() const;
    static Project fromTree (const juce::ValueTree&);

    // Channel of a loop lane in MIDI made by v1.2.1 or older, 0 if there are too many loops
    int loopChannel (int lane) const
    {
        int n = 0;
        for (int i = 0; i < lane; ++i) n += lanes[(size_t) i].loop ? 1 : 0;
        return n < maxLoopChannels ? firstLoopChannel + n : 0;
    }
};

// "length" knob to seconds: 20 ms .. 2 s, then the whole file
inline double lengthToSeconds (float v)  { return v >= 0.999f ? 1.0e6 : 0.02 * std::pow (100.0, (double) v); }
inline float  secondsToLength (double s) { return (float) juce::jlimit (0.0, 1.0, std::log (juce::jmax (0.02, s) / 0.02) / std::log (100.0)); }
