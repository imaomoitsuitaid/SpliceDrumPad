#pragma once
#include "Model.h"

// ============================================================================
//  Turns a Project into sound. No GUI, no files: used by the plug-in, the WAV
//  export and the tests alike.
// ============================================================================
struct Sample
{
    juce::AudioBuffer<float> audio;                             // always stereo
    double rate = 44100.0;
    int audible = 0;                                            // samples until only silence is left, 0 = all of it
};
using SamplePtr = std::shared_ptr<const Sample>;

// A loop stretched to one tempo: 'steps' sixteenths long, at the output sample rate.
struct StretchedLoop
{
    juce::AudioBuffer<float> audio;
    int steps = 16;
    double bpm = 120.0;
};
using LoopPtr = std::shared_ptr<const StretchedLoop>;

SamplePtr loadSample (juce::AudioFormatManager&, const juce::File&);
// Pitch stays (apart from 'semitones'), hits stay sharp: attacks are copied, only what rings after them is stretched.
LoopPtr stretchLoop (const Sample&, int steps, double bpm, double outRate, float semitones, bool reverse);

struct Snapshot
{
    Project project;
    std::array<SamplePtr, maxSlots> samples;                    // by slot: lanes, then the layers of the current fill
    std::array<LoopPtr, maxSlots> loops;
    bool audible (int lane) const;
    // Where the 16ths of a loop lane are in MIDI: 'size' notes from 'note' up. Loops share channel 1 with the drums; only
    // those that no longer fit below the top of the keyboard go to channel 2 and so on.
    struct LoopSpot { int channel = 1, note = firstLoopNote, size = 32; };
    LoopSpot loopSpot (int lane) const;
};
// Which sound a note in the DAW is for. slice: the 16th of a loop, -1 = the whole sound. false: none
bool soundOfNote (const Snapshot&, int channel, int note, int& lane, int& slice);
using SnapshotPtr = std::shared_ptr<const Snapshot>;

// Everything one pattern plays, in order. Shared by the sequencer and the MIDI export.
struct Hit { double ppq, length; int lane, vel, slice; bool back = false, retrigger = false; double skip = -1.0;       // slice -1 = one-shot; skip >= 0: a riser or an uncut hit of the fill, from this second on
             float fade = 0.0f; double room = 0.0; };           // see Fill::fade. room: beats up to the next one on this layer, 0 = none (one-shots only)
void collectHits (const Project&, int step, std::vector<Hit>&); // appends the hits of one step, ppq from the pattern start
void collectCuts (const Project&, int cell, std::vector<Hit>&);  // the same for one cell of the fill, ppq from the start of the cell

inline double fadeCurve (double left) { return left * left; }   // left: 1 at the start of the fade, 0 at its end

// A riser: the part of the file that plays (samples), and how long that takes. A shortened one keeps its end.
struct Rise { double from = 0.0, to = 0.0, seconds = 0.0; };
Rise riseOf (const Snapshot&, int slot);
double shotSeconds (const Snapshot&, int slot);

class Engine
{
public:
    void prepare (double sampleRate);
    void reset();

    struct Transport { bool playing = false; double ppq = 0.0, bpm = 120.0; bool pattern = true, fill = false;
                       bool drums = true;                       // false: neither the pattern nor MIDI sounds, only the fill
                       int every = 0;                           // bars from fill to fill, 0 = as set in the fill
                       int fillShift = 0;                       // 16ths: this much further on for the fill and what goes by it
                       std::array<bool, numCorners> corners {}; // cymbals, risers
                       int cornerEvery = 0;                     // bars, 0 = as set there
                       double endLine = -1.0;                  // >= 0: the fill and the risers come once, and this is the line they end on, not every few bars
                       bool afterFill = false;                  // with endLine: another one ended where this began, so cymbals "right after the fill" come now
                       int lastHit = 1 << 30; };                // sample after which nothing begins, because it all ends right then
    static int fillCell (const Fill&, const Transport&, double ppq);     // the cell of the fill that plays there, -1 = none
    // Adds the pattern (if playing), the MIDI input and previews to the buffer.
    void process (juce::AudioBuffer<float>&, int numSamples, const Snapshot&, const Transport&, const juce::MidiBuffer* midi = nullptr);
    void preview (SamplePtr);                                   // audio thread
    void previewLane (const Snapshot&, int slot, int cell = -1); // audio thread; cell: only this part of a fill
    void fadeAll();
    std::array<std::atomic<int>, numCorners> shownCell { { { -1 }, { -1 } } };     // of the cymbals and risers, -1 = not in that bar
    std::array<std::atomic<int>, maxSlots> hitCounter {};       // for the lights in the editor

private:
    struct Voice
    {
        bool active = false, isLoop = false, releasing = false, heldByMidi = false;
        int lane = -1, delay = 0;
        SamplePtr sample; LoopPtr loop;
        double pos = 0.0, end = 0.0, rate = 1.0;                // in source samples; reversed one-shots run from end to pos
        bool reverse = false, rise = false;                     // rise: no slow fade at the end, that is the loudest place
        bool hold = false;                                      // loops: fades out standing still, so nothing of the next hit slips through
        float left = 1.0f, right = 1.0f;
        double played = 0.0, length = 0.0;                      // output samples
        double fade = 0.0, stop = 0.0;                          // cuts of the fill: the last samples before stop (loops: the gate) fade out
        float gain = 0.0f, target = 1.0f, slope = 0.01f;
        double gate = 0.0;                                      // loops: output samples until the slice ends
        juce::uint32 age = 0;
    };
    void playShot (const Snapshot&, int lane, float vel, int offset, bool back = false, float fade = 0.0f, double room = 0.0, double skip = 0.0);
    void playSlice (const Snapshot&, int lane, int slice, float vel, double steps, double samplesPerStep, int offset, bool retrigger, bool back = false, float fade = 0.0f);
    void playRise (const Snapshot&, int slot, float vel, double skip);
    void releaseLane (int lane, int offset);
    Voice& freeVoice();
    void render (juce::AudioBuffer<float>&, int from, int to);

    std::array<Voice, 48> voices;
    double sr = 44100.0, expectedPpq = -1.0, bpmNow = 120.0;
    std::array<bool, numCorners> hadCorners {};
    bool wasPlaying = false, hadDrums = true, hadFill = false, riseOn = false;
    juce::uint32 counter = 0;
    std::vector<Hit> hits;
};

bool renderPattern (const Snapshot&, double bpm, double sampleRate, int onlyLane, juce::AudioBuffer<float>& out);
bool renderFill (const Snapshot&, double bpm, double sampleRate, int onlyLayer, juce::AudioBuffer<float>& out);   // -1 = all layers
bool renderCorner (const Snapshot&, double bpm, double sampleRate, int corner, int onlyRow, juce::AudioBuffer<float>& out);     // begins barsBefore() before the bar line, goes on until the cymbals have died away
int barsBefore (const Snapshot&, double bpm, int corner);       // whole bars that the risers need
bool renderPhrase (const Snapshot&, double bpm, double sampleRate, juce::AudioBuffer<float>& out);                // the pattern up to and including the fill
// Every hit as a piece of its own. One-shots end where the next hit cuts them; neighbouring slices of a loop stay in one piece.
struct Clip { int slot; double ppq, seconds, offset; float gain; bool loop, back, cut, rise = false; double fade = 0.0; };       // offset: seconds into the loop at the tempo of the project (back: into the loop played backwards). fade: the last seconds of it, see fadeCurve
std::vector<Clip> collectClips (const Snapshot&, double bpm, int page);   // 0 pattern, 1 fill, 2 cymbals, 3 risers
// The drums as notes in the DAW play them. ppq from the start of the song; notes that the fill silences are left out.
constexpr double chordTime = 0.04;                               // beats: notes that begin this close together are one start
struct DawNote { double ppq, length; int channel, note, vel; };
std::vector<Clip> collectClips (const Snapshot&, double bpm, const std::vector<DawNote>&);
// From where to where the pattern runs with "Only on MIDI": a new note ends what is there and starts again. notes in order
std::vector<std::pair<double, double>> spansOf (const std::vector<DawNote>& notes);
bool writeWav (const juce::File&, const juce::AudioBuffer<float>&, double sampleRate);
bool writeMidi (const juce::File&, const Snapshot&);
