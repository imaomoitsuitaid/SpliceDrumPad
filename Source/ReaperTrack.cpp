#include "ReaperTrack.h"
#include <cstring>

#if JUCE_WINDOWS
 #define UT_CALL __stdcall
#else
 #define UT_CALL
#endif

namespace
{
    // The two interfaces needed, laid out like the ones in REAPER's and Steinberg's SDKs
    struct Unknown
    {
        virtual juce::int32  UT_CALL queryInterface (const char* iid, void** obj) = 0;
        virtual juce::uint32 UT_CALL addRef() = 0;
        virtual juce::uint32 UT_CALL release() = 0;
    protected:
        ~Unknown() = default;
    };
    struct ReaperApplication : public Unknown
    {
        virtual void* UT_CALL getReaperApi (const char* name) = 0;
        virtual void* UT_CALL getReaperParent (juce::uint32 what) = 0;      // 1 = the track, 3 = the project
    protected:
        ~ReaperApplication() = default;
    };
   #if JUCE_WINDOWS                                             // {79655E36-77EE-4267-A573-FEF74912C27C}
    const unsigned char reaperId[16] = { 0x36, 0x5e, 0x65, 0x79, 0xee, 0x77, 0x67, 0x42, 0xa5, 0x73, 0xfe, 0xf7, 0x49, 0x12, 0xc2, 0x7c };
   #else
    const unsigned char reaperId[16] = { 0x79, 0x65, 0x5e, 0x36, 0x77, 0xee, 0x42, 0x67, 0xa5, 0x73, 0xfe, 0xf7, 0x49, 0x12, 0xc2, 0x7c };
   #endif
}

struct ReaperTrack::Functions
{
    int    (*CountTrackMediaItems) (void*);
    void*  (*GetTrackMediaItem) (void*, int);
    double (*GetMediaItemInfo_Value) (void*, const char*);
    void*  (*GetActiveTake) (void*);
    bool   (*TakeIsMIDI) (void*);
    double (*GetMediaItemTakeInfo_Value) (void*, const char*);
    bool   (*GetSetMediaItemTakeInfo_String) (void*, const char*, char*, bool);
    void*  (*GetMediaItemTake_Source) (void*);
    double (*GetMediaSourceLength) (void*, bool*);
    int    (*MIDI_CountEvts) (void*, int*, int*, int*);
    bool   (*MIDI_GetNote) (void*, int, bool*, bool*, double*, double*, int*, int*, int*);
    double (*MIDI_GetProjQNFromPPQPos) (void*, double);
    double (*TimeMap2_timeToQN) (void*, double);
    double (*TimeMap2_QNToTime) (void*, double);
    double (*TimeMap2_GetDividedBpmAtTime) (void*, double);
    int    (*GetProjectStateChangeCount) (void*);
    void   (*SetEditCurPos2) (void*, double, bool, bool);
};

ReaperTrack::~ReaperTrack() { if (host != nullptr) static_cast<ReaperApplication*> (host)->release(); }

void ReaperTrack::setIHostApplication (Steinberg::FUnknown* app)
{
    f = nullptr;
    if (host != nullptr) static_cast<ReaperApplication*> (std::exchange (host, nullptr))->release();
    if (app == nullptr) return;
    void* obj = nullptr;
    if (reinterpret_cast<Unknown*> (app)->queryInterface (reinterpret_cast<const char*> (reaperId), &obj) != 0 || obj == nullptr) return;
    auto* reaper = static_cast<ReaperApplication*> (obj);
    host = reaper;                                              // (released later)
    auto all = std::make_shared<Functions>();
    bool ok = true;
    #define UT_GET(name) ok = (*(void**) &all->name = reaper->getReaperApi (#name)) != nullptr && ok;
    UT_GET (CountTrackMediaItems) UT_GET (GetTrackMediaItem) UT_GET (GetMediaItemInfo_Value) UT_GET (GetActiveTake) UT_GET (TakeIsMIDI)
    UT_GET (GetMediaItemTakeInfo_Value) UT_GET (GetSetMediaItemTakeInfo_String) UT_GET (GetMediaItemTake_Source) UT_GET (GetMediaSourceLength)
    UT_GET (MIDI_CountEvts) UT_GET (MIDI_GetNote) UT_GET (MIDI_GetProjQNFromPPQPos) UT_GET (TimeMap2_timeToQN) UT_GET (TimeMap2_QNToTime)
    UT_GET (TimeMap2_GetDividedBpmAtTime) UT_GET (GetProjectStateChangeCount) UT_GET (SetEditCurPos2)
    #undef UT_GET
    if (ok) f = all;
}

static void* projectOf (void* host) { return static_cast<ReaperApplication*> (host)->getReaperParent (3); }

bool ReaperTrack::setTestReading (const TrackReading& r) { test = std::make_unique<TrackReading> (r); return true; }

bool ReaperTrack::changed()
{
    if (f == nullptr) return test != nullptr;
    const int now = f->GetProjectStateChangeCount (projectOf (host));
    return std::exchange (lastChange, now) != now;
}

double ReaperTrack::tempoAt (double seconds) const { return f != nullptr ? f->TimeMap2_GetDividedBpmAtTime (projectOf (host), seconds) : 120.0; }
void ReaperTrack::goTo (double seconds) const { if (f != nullptr) f->SetEditCurPos2 (projectOf (host), seconds, false, false); }

TrackReading ReaperTrack::read() const
{
    TrackReading out;
    if (test != nullptr) return *test;
    if (f == nullptr) return out;
    auto* track = static_cast<ReaperApplication*> (host)->getReaperParent (1);
    auto* project = projectOf (host);
    if (track == nullptr) return out;
    for (int i = 0; i < f->CountTrackMediaItems (track); ++i)
    {
        auto* item = f->GetTrackMediaItem (track, i);
        auto* take = f->GetActiveTake (item);
        if (take == nullptr || ! f->TakeIsMIDI (take)) continue;
        char id[128] = {};
        f->GetSetMediaItemTakeInfo_String (take, "GUID", id, false);
        const bool silent = f->GetMediaItemInfo_Value (item, "B_MUTE") > 0.5;
        const double from = f->GetMediaItemInfo_Value (item, "D_POSITION"), to = from + f->GetMediaItemInfo_Value (item, "D_LENGTH");
        const double first = f->TimeMap2_timeToQN (project, from), last = f->TimeMap2_timeToQN (project, to), hair = 0.002;
        bool inBeats = false;
        double round = f->GetMediaSourceLength (f->GetMediaItemTake_Source (take), &inBeats);
        if (! inBeats) round = f->TimeMap2_timeToQN (project, from + round) - first;
        round /= juce::jmax (0.01, f->GetMediaItemTakeInfo_Value (take, "D_PLAYRATE"));
        const int transpose = juce::roundToInt (f->GetMediaItemTakeInfo_Value (take, "D_PITCH"));
        const bool loops = f->GetMediaItemInfo_Value (item, "B_LOOPSRC") > 0.5 && round > 0.01;
        int notes = 0, others = 0, texts = 0;
        f->MIDI_CountEvts (take, &notes, &others, &texts);
        auto& all = out.takes[id];
        for (int n = 0; n < notes; ++n)
        {
            bool selected = false, muted = false;
            double start = 0.0, end = 0.0;
            int channel = 0, pitch = 0, vel = 0;
            if (! f->MIDI_GetNote (take, n, &selected, &muted, &start, &end, &channel, &pitch, &vel)) continue;
            pitch = juce::jlimit (0, 127, pitch + transpose);
            all.push_back ({ start, pitch });
            if (silent || muted || vel <= 0) continue;
            const double a = f->MIDI_GetProjQNFromPPQPos (take, start), length = f->MIDI_GetProjQNFromPPQPos (take, end) - a;
            for (double at = loops ? a + std::ceil ((first - hair - a) / round) * round : a; at < last - hair; at += round)
            {
                if (at >= first - hair)
                    out.notes.push_back ({ f->TimeMap2_QNToTime (project, juce::jmax (at, first)), f->TimeMap2_QNToTime (project, juce::jmin (at + length, last)),
                                           pitch, vel, id, start });
                if (! loops) break;
            }
        }
    }
    return out;
}
