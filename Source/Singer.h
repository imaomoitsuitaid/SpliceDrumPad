#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Lyrics.h"

// ============================================================================
//  The voice: a program of its own (UtauTrackEngine, OpenUtau's core) that gets the song and sends back sung phrases.
//  Here: starts it, talks to it, keeps the phrases at the sample rate of the DAW, and plays them.
// ============================================================================
struct VoiceInfo { juce::String id, name, kind, picture; juce::StringArray colors; };
struct PhonemizerInfo { juce::String id, name, tag, language; };

struct SongSettings
{
    juce::String voice, phonemizer, color;
    double bpm = 120, vibrato = 0, gender = 0, breath = 0, glide = 80;
    bool operator== (const SongSettings& o) const
    {
        return voice == o.voice && phonemizer == o.phonemizer && color == o.color && bpm == o.bpm && vibrato == o.vibrato && gender == o.gender && breath == o.breath && glide == o.glide;
    }
};

class Singer : private juce::Thread, public juce::ChangeBroadcaster
{
public:
    Singer();
    ~Singer() override;

    // message thread
    void sing (const SongSettings&, const std::vector<SungNote>&, double playhead);    // hidden notes are left out
    void rescan();
    void sampleRateChanged (double);
    void unsentChanges (bool b) { unsent = b; }             // an offline render waits for these too

    struct State
    {
        enum { starting, ready, noEngine, failed } engine = starting;
        juce::String error, phonemizer;
        bool missing = false;                               // the voice is not on this computer
        int phrases = 0, sung = 0;
        std::vector<char> bad;                              // for each note of the song last sent: the voice has no such sound
        std::vector<VoiceInfo> voices;
        std::vector<PhonemizerInfo> phonemizers;
        juce::String folder;
    };
    State state() const;
    bool busy() const { return unsent || doneSeq.load() != sentSeq.load(); }

    // audio thread
    void play (juce::AudioBuffer<float>&, double seconds, bool playing, bool offline);

    static juce::File engineFile();

private:
    void run() override;
    void talk (juce::StreamingSocket&);
    void receive (const juce::var&);
    void receiveAudio (const void*, size_t);
    void send (const juce::var&);
    void publish();                                         // the phrases that are there, for the audio thread

    using Sound = std::shared_ptr<std::vector<float>>;
    struct Placed { double start; Sound sound; };
    using Arrangement = std::vector<Placed>;
    struct Planned { juce::uint64 hash; double start; };

    mutable juce::CriticalSection lock;                     // everything in this block
    State st;
    std::vector<Planned> plan;
    std::map<juce::uint64, std::vector<float>> raw;         // 44.1 kHz, as sung
    std::map<juce::uint64, Sound> sounds;                   // at the rate of the DAW
    double rate = 44100;
    juce::String lastSong;
    size_t lastNotes = 0;

    juce::SpinLock playing;
    std::shared_ptr<const Arrangement> arrangement;
    std::vector<std::shared_ptr<const Arrangement>> retired;    // let go of when the audio thread has
    std::atomic<double> playRate { 44100 };
    juce::int64 next = 0;
    double expected = -1;
    float gain = 0;

    juce::CriticalSection writing;
    juce::StreamingSocket* connection = nullptr;            // (under writing)
    std::atomic<int> sentSeq { 0 }, doneSeq { 0 };
    std::atomic<bool> unsent { true };
};
