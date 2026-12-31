#include "ReaperHost.h"
#include <cstring>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #define SDP_CALL __stdcall
#else
 #define SDP_CALL
#endif

namespace
{
    // The two interfaces needed, laid out like the ones in REAPER's and Steinberg's SDKs
    struct Unknown
    {
        virtual juce::int32  SDP_CALL queryInterface (const char* iid, void** obj) = 0;
        virtual juce::uint32 SDP_CALL addRef() = 0;
        virtual juce::uint32 SDP_CALL release() = 0;
    protected:
        ~Unknown() = default;
    };
    struct ReaperApplication : public Unknown
    {
        virtual void* SDP_CALL getReaperApi (const char* name) = 0;
        virtual void* SDP_CALL getReaperParent (juce::uint32 what) = 0;      // 1 = the track
    protected:
        ~ReaperApplication() = default;
    };
   #if JUCE_WINDOWS                                             // {79655E36-77EE-4267-A573-FEF74912C27C}
    const unsigned char reaperId[16] = { 0x36, 0x5e, 0x65, 0x79, 0xee, 0x77, 0x67, 0x42, 0xa5, 0x73, 0xfe, 0xf7, 0x49, 0x12, 0xc2, 0x7c };
   #else
    const unsigned char reaperId[16] = { 0x79, 0x65, 0x5e, 0x36, 0x77, 0xee, 0x42, 0x67, 0xa5, 0x73, 0xfe, 0xf7, 0x49, 0x12, 0xc2, 0x7c };
   #endif
}

struct ReaperHost::Functions
{
    void*  (*GetMainHwnd)();
    void   (*GetMousePosition) (int*, int*);
    void*  (*GetThingFromPoint) (int, int, char*, int);
    void   (*GetSet_ArrangeView2) (void*, bool, int, int, double*, double*);
    double (*SnapToGrid) (void*, double);
    int    (*GetToggleCommandState) (int);
    double (*GetCursorPosition)();
    int    (*CountTracks) (void*);
    void   (*InsertTrackAtIndex) (int, bool);
    void*  (*GetTrack) (void*, int);
    double (*GetMediaTrackInfo_Value) (void*, const char*);
    bool   (*SetMediaTrackInfo_Value) (void*, const char*, double);
    bool   (*GetSetMediaTrackInfo_String) (void*, const char*, char*, bool);
    int    (*TrackFX_GetInstrument) (void*);
    void*  (*AddMediaItemToTrack) (void*);
    bool   (*SetMediaItemInfo_Value) (void*, const char*, double);
    void*  (*AddTakeToMediaItem) (void*);
    void*  (*PCM_Source_CreateFromFile) (const char*);
    bool   (*SetMediaItemTake_Source) (void*, void*);
    bool   (*SetMediaItemTakeInfo_Value) (void*, const char*, double);
    bool   (*GetSetMediaItemTakeInfo_String) (void*, const char*, char*, bool);
    double (*TimeMap2_timeToQN) (void*, double);
    double (*TimeMap2_QNToTime) (void*, double);
    void   (*SelectAllMediaItems) (void*, bool);
    void   (*Undo_OnStateChange2) (void*, const char*);
    void   (*Undo_BeginBlock2) (void*);
    void   (*Undo_EndBlock2) (void*, const char*, int);
    void   (*PreventUIRefresh) (int);
    void   (*TrackList_AdjustWindows) (bool);
    void   (*UpdateArrange)();
    void   (*Main_OnCommand) (int, int);
    int    (*CountTrackMediaItems) (void*);
    void*  (*GetTrackMediaItem) (void*, int);
    double (*GetMediaItemInfo_Value) (void*, const char*);
    void*  (*GetActiveTake) (void*);
    bool   (*TakeIsMIDI) (void*);
    double (*GetMediaItemTakeInfo_Value) (void*, const char*);
    void*  (*GetMediaItemTake_Source) (void*);
    double (*GetMediaSourceLength) (void*, bool*);
    int    (*MIDI_CountEvts) (void*, int*, int*, int*);
    bool   (*MIDI_GetNote) (void*, int, bool*, bool*, double*, double*, int*, int*, int*);
    double (*MIDI_GetProjQNFromPPQPos) (void*, double);
};

ReaperHost::~ReaperHost() { if (host != nullptr) static_cast<ReaperApplication*> (host)->release(); }

void ReaperHost::setIHostApplication (Steinberg::FUnknown* app)
{
    ready = false;
    if (host != nullptr) static_cast<ReaperApplication*> (std::exchange (host, nullptr))->release();
    if (app == nullptr) return;
    void* obj = nullptr;
    if (reinterpret_cast<Unknown*> (app)->queryInterface (reinterpret_cast<const char*> (reaperId), &obj) != 0 || obj == nullptr) return;
    auto* reaper = static_cast<ReaperApplication*> (obj);
    f = std::make_shared<Functions>();
    bool all = true;
    #define SDP_GET(name) all = (*(void**) &f->name = reaper->getReaperApi (#name)) != nullptr && all;
    SDP_GET (GetMainHwnd) SDP_GET (GetMousePosition) SDP_GET (GetThingFromPoint) SDP_GET (GetSet_ArrangeView2) SDP_GET (SnapToGrid) SDP_GET (GetToggleCommandState)
    SDP_GET (GetCursorPosition) SDP_GET (CountTracks) SDP_GET (InsertTrackAtIndex) SDP_GET (GetTrack) SDP_GET (GetMediaTrackInfo_Value)
    SDP_GET (SetMediaTrackInfo_Value) SDP_GET (GetSetMediaTrackInfo_String) SDP_GET (TrackFX_GetInstrument) SDP_GET (AddMediaItemToTrack)
    SDP_GET (SetMediaItemInfo_Value) SDP_GET (AddTakeToMediaItem) SDP_GET (PCM_Source_CreateFromFile) SDP_GET (SetMediaItemTake_Source)
    SDP_GET (SetMediaItemTakeInfo_Value) SDP_GET (GetSetMediaItemTakeInfo_String) SDP_GET (TimeMap2_timeToQN) SDP_GET (TimeMap2_QNToTime)
    SDP_GET (SelectAllMediaItems) SDP_GET (Undo_OnStateChange2) SDP_GET (Undo_BeginBlock2) SDP_GET (Undo_EndBlock2) SDP_GET (PreventUIRefresh) SDP_GET (TrackList_AdjustWindows)
    SDP_GET (UpdateArrange) SDP_GET (Main_OnCommand)
    SDP_GET (CountTrackMediaItems) SDP_GET (GetTrackMediaItem) SDP_GET (GetMediaItemInfo_Value) SDP_GET (GetActiveTake) SDP_GET (TakeIsMIDI) SDP_GET (GetMediaItemTakeInfo_Value)
    SDP_GET (GetMediaItemTake_Source) SDP_GET (GetMediaSourceLength) SDP_GET (MIDI_CountEvts) SDP_GET (MIDI_GetNote) SDP_GET (MIDI_GetProjQNFromPPQPos)
    #undef SDP_GET
    host = reaper;                                              // (released later)
    ready = all;
}

template <typename F>
static juce::String nameOf (const F& f, void* track)
{
    std::vector<char> text (4096, 0);
    if (track != nullptr) f.GetSetMediaTrackInfo_String (track, "P_NAME", text.data(), false);
    return juce::String::fromUTF8 (text.data()).trim();
}

// REAPER has no name for the free space below the last track, so the window under the mouse is compared with its track view
static bool isTrackView (void* main, int x, int y)
{
   #if JUCE_WINDOWS
    auto* view = GetDlgItem ((HWND) main, 1000);
    return view != nullptr && WindowFromPoint (POINT { x, y }) == view;
   #else
    juce::ignoreUnused (main, x, y);
    return false;
   #endif
}

ReaperHost::Result ReaperHost::dropAtMouse (const std::vector<ReaperTrackItems>& tracks, bool onNewTracks, const juce::String& undoName, const std::function<void()>& alsoInThisStep)
{
    if (! ready) return Result::failed;
    int x = 0, y = 0;
    f->GetMousePosition (&x, &y);
    char what[256] = {};
    auto* under = f->GetThingFromPoint (x, y, what, (int) sizeof (what));
    const juce::String thing (what);
    double at = 0.0, end = 0.0;
    if (thing.startsWith ("arrange") || (thing.isEmpty() && isTrackView (f->GetMainHwnd(), x, y)))
    {
        f->GetSet_ArrangeView2 (nullptr, false, x, x + 1, &at, &end);
        if (f->GetToggleCommandState (1157) == 1) at = f->SnapToGrid (nullptr, at);     // Options: Toggle snapping
    }
    else if (thing.startsWith ("tcp")) at = f->GetCursorPosition();
    else return Result::notOnTimeline;
    at = juce::jmax (0.0, at);

    const int number = under != nullptr ? (int) f->GetMediaTrackInfo_Value (under, "IP_TRACKNUMBER") : 0;       // -1 = master
    int index = number > 0 ? number : number < 0 ? 0 : f->CountTracks (nullptr);
    std::vector<void*> places (tracks.size(), nullptr);         // nullptr: a new track
    if (! onNewTracks)
    {
        if (number <= 0) return Result::notOnTrack;
        auto free = freeTracks();
        const auto dropped = nameOf (*f, under);
        const bool byName = std::any_of (tracks.begin(), tracks.end(), [&] (const ReaperTrackItems& t) { return t.name.equalsIgnoreCase (dropped); });
        int last = 0;
        for (size_t k = 0; k < tracks.size(); ++k)
        {
            auto best = free.end();
            for (auto i = free.begin(); i != free.end(); ++i)
                if (byName ? i->name.equalsIgnoreCase (tracks[k].name) && (best == free.end() || std::abs (i->number - number) < std::abs (best->number - number))
                           : i->number >= number && best == free.end()) best = i;
            if (best == free.end()) continue;
            places[k] = best->track;
            last = juce::jmax (last, best->number);
            free.erase (best);
        }
        index = last > 0 ? last : number;
    }
    return place (tracks, places, index, f->TimeMap2_timeToQN (nullptr, at), undoName, alsoInThisStep);
}

std::vector<ReaperHost::Free> ReaperHost::freeTracks() const
{
    std::vector<Free> free;
    for (int i = 0; i < f->CountTracks (nullptr); ++i)
    {
        auto* t = f->GetTrack (nullptr, i);
        if (f->TrackFX_GetInstrument (t) < 0 && f->GetMediaTrackInfo_Value (t, "B_SHOWINTCP") > 0.5) free.push_back ({ t, nameOf (*f, t), i + 1 });
    }
    return free;
}

ReaperHost::TrackMidi ReaperHost::readTrack() const
{
    TrackMidi out;
    if (! ready) return out;
    out.track = static_cast<ReaperApplication*> (host)->getReaperParent (1);
    if (out.track == nullptr) return out;
    for (int i = 0; i < f->CountTrackMediaItems (out.track); ++i)
    {
        auto* item = f->GetTrackMediaItem (out.track, i);
        auto* take = f->GetActiveTake (item);
        if (take == nullptr || ! f->TakeIsMIDI (take) || f->GetMediaItemInfo_Value (item, "B_MUTE") > 0.5) continue;
        const double from = f->GetMediaItemInfo_Value (item, "D_POSITION"), to = from + f->GetMediaItemInfo_Value (item, "D_LENGTH");
        const double first = f->TimeMap2_timeToQN (nullptr, from), last = f->TimeMap2_timeToQN (nullptr, to), hair = 0.002;
        bool inBeats = false;
        double round = f->GetMediaSourceLength (f->GetMediaItemTake_Source (take), &inBeats);
        if (! inBeats) round = f->TimeMap2_timeToQN (nullptr, from + round) - first;
        round /= juce::jmax (0.01, f->GetMediaItemTakeInfo_Value (take, "D_PLAYRATE"));
        const bool loops = f->GetMediaItemInfo_Value (item, "B_LOOPSRC") > 0.5 && round > 0.01;
        int notes = 0, others = 0, texts = 0;
        f->MIDI_CountEvts (take, &notes, &others, &texts);
        const auto before = out.notes.size();
        for (int n = 0; n < notes; ++n)
        {
            bool selected = false, muted = false;
            double start = 0.0, end = 0.0;
            int channel = 0, pitch = 0, vel = 0;
            if (! f->MIDI_GetNote (take, n, &selected, &muted, &start, &end, &channel, &pitch, &vel) || muted || vel <= 0) continue;
            const double a = f->MIDI_GetProjQNFromPPQPos (take, start), length = f->MIDI_GetProjQNFromPPQPos (take, end) - a;
            for (double at = loops ? a + std::ceil ((first - hair - a) / round) * round : a; at < last - hair; at += round)
            {
                if (at >= first - hair) out.notes.push_back ({ juce::jmax (at, first), juce::jmin (length, last - at), channel + 1, pitch, vel });
                if (! loops) break;
            }
        }
        if (out.notes.size() > before) out.items.push_back (item);
    }
    std::stable_sort (out.notes.begin(), out.notes.end(), [] (const DawNote& a, const DawNote& b) { return a.ppq < b.ppq; });
    return out;
}

ReaperHost::Result ReaperHost::placeOnTracks (const std::vector<ReaperTrackItems>& tracks, const TrackMidi& midi, bool onNewTracks, bool muteMidi, const juce::String& undoName, const std::function<void()>& alsoInThisStep)
{
    if (! ready || midi.track == nullptr) return Result::failed;
    const int number = (int) f->GetMediaTrackInfo_Value (midi.track, "IP_TRACKNUMBER");
    int index = juce::jmax (0, number);
    std::vector<void*> places (tracks.size(), nullptr);
    if (! onNewTracks)
    {
        auto free = freeTracks();
        for (size_t k = 0; k < tracks.size(); ++k)
        {
            auto best = free.end();
            for (auto i = free.begin(); i != free.end(); ++i)
                if (i->name.equalsIgnoreCase (tracks[k].name) && (best == free.end() || std::abs (i->number - number) < std::abs (best->number - number))) best = i;
            if (best == free.end()) continue;
            places[k] = best->track;
            index = juce::jmax (index, best->number);
            free.erase (best);
        }
    }
    return place (tracks, places, index, 0.0, undoName, [&]
    {
        if (muteMidi) for (auto* item : midi.items) f->SetMediaItemInfo_Value (item, "B_MUTE", 1);
        if (alsoInThisStep) alsoInThisStep();
    });
}

ReaperHost::Result ReaperHost::place (const std::vector<ReaperTrackItems>& tracks, const std::vector<void*>& places, int index, double qn, const juce::String& undoName, const std::function<void()>& alsoInThisStep)
{
    int made = 0;
    f->PreventUIRefresh (1);
    f->Undo_OnStateChange2 (nullptr, "Splice Drum Pad: edit");      // what undoing the drop goes back to: the plug-in as it is now
    f->Undo_BeginBlock2 (nullptr);
    f->SelectAllMediaItems (nullptr, false);
    std::vector<void*> forwards, backwards;
    for (size_t k = 0; k < tracks.size(); ++k)
    {
        const auto& t = tracks[k];
        auto* track = places[k];
        const bool isNew = track == nullptr;
        if (isNew)
        {
            f->InsertTrackAtIndex (index, true);
            track = f->GetTrack (nullptr, index++);
            if (track == nullptr) continue;
            std::string name = t.name.toStdString();
            f->GetSetMediaTrackInfo_String (track, "P_NAME", name.data(), true);
            f->SetMediaTrackInfo_Value (track, "D_VOL", t.gain);
            f->SetMediaTrackInfo_Value (track, "D_PAN", t.pan);
        }
        for (auto& i : t.items)
        {
            auto* source = f->PCM_Source_CreateFromFile (i.file.getFullPathName().toRawUTF8());
            if (source == nullptr) continue;
            auto* item = f->AddMediaItemToTrack (track);
            auto* take = f->AddTakeToMediaItem (item);
            f->SetMediaItemTake_Source (take, source);
            std::string label = i.file.getFileNameWithoutExtension().toStdString();
            f->GetSetMediaItemTakeInfo_String (take, "P_NAME", label.data(), true);
            f->SetMediaItemTakeInfo_Value (take, "D_PLAYRATE", i.rate);
            f->SetMediaItemTakeInfo_Value (take, "B_PPITCH", i.loop ? 1 : 0);
            f->SetMediaItemTakeInfo_Value (take, "D_PITCH", i.pitch);
            // (a riser may begin before the place of the drop; what lies before the start of the project is left out)
            const double place = f->TimeMap2_QNToTime (nullptr, qn + i.qn), early = juce::jlimit (0.0, i.seconds - 0.001, -place);
            f->SetMediaItemTakeInfo_Value (take, "D_STARTOFFS", i.offset + (i.reversed ? 0.0 : early * i.rate));
            f->SetMediaItemInfo_Value (item, "D_POSITION", juce::jmax (0.0, place));
            f->SetMediaItemInfo_Value (item, "D_LENGTH", i.seconds - early);
            f->SetMediaItemInfo_Value (item, "D_VOL", isNew ? i.gain : i.gain * t.gain);      // the faders of a track that was there stay as they are
            if (! isNew) f->SetMediaItemTakeInfo_Value (take, "D_PAN", t.pan);
            f->SetMediaItemInfo_Value (item, "B_LOOPSRC", i.loop ? 1 : 0);
            f->SetMediaItemInfo_Value (item, "D_FADEINLEN", i.fadeIn ? 0.0015 : 0.0);
            f->SetMediaItemInfo_Value (item, "D_FADEOUTLEN", i.fadeOut);
            f->SetMediaItemInfo_Value (item, "C_FADEOUTSHAPE", i.fast ? 2 : 5);      // like in the plug-in: 5 = slow start and end, 2 = the square of what is left
            (i.reversed ? backwards : forwards).push_back (item);
            ++made;
        }
    }
    if (! backwards.empty())
    {
        for (auto* item : backwards) f->SetMediaItemInfo_Value (item, "B_UISEL", 1);
        f->Main_OnCommand (41051, 0);                           // Item properties: Toggle take reverse
    }
    for (auto* item : forwards) f->SetMediaItemInfo_Value (item, "B_UISEL", 1);
    if (made > 0 && alsoInThisStep) alsoInThisStep();
    f->Undo_EndBlock2 (nullptr, undoName.toRawUTF8(), -1);
    f->PreventUIRefresh (-1);
    f->TrackList_AdjustWindows (false);
    f->UpdateArrange();
    if (made > 0) f->Main_OnCommand (40047, 0);                  // Peaks: Build any missing peaks
    return made > 0 ? Result::done : Result::failed;
}
