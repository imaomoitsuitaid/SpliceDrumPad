// Exchanges the plug-in inside the shell while it plays, the way "Update now" does in a DAW.
//   HotReloadTest <bundle.vst3> <other core> [screenshot.png]
//   HotReloadTest --update <bundle.vst3> [screenshot.png]
//       clicks "Update now" in the open editor; SDP_RELEASE_API must point to a release with a newer core
//   HotReloadTest --drop <bundle.vst3> <SpliceDrumPad-Core1-win64.dll of a newer version> [screenshot.png]
//       drops the file onto the open editor, as from the Explorer (Windows only)
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <cstdio>
#include <thread>
#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <shlobj.h>
#endif

static int failures = 0;
static void ok (bool good, const juce::String& what) { std::printf ("%s %s\n", good ? "[OK]  " : "[FAIL]", what.toRawUTF8()); std::fflush (stdout); if (! good) ++failures; }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static constexpr double sr = 48000.0;
static constexpr int block = 256;
using Plugin = std::unique_ptr<juce::AudioPluginInstance>;

static Plugin load (const juce::String& path)
{
    juce::VST3PluginFormat vst3;
    juce::OwnedArray<juce::PluginDescription> found;
    vst3.findAllTypesForFile (found, path);
    if (found.isEmpty()) return {};
    juce::String err;
    auto p = vst3.createInstanceFromDescription (*found[0], sr, block, err);
    if (p != nullptr) { p->setPlayConfigDetails (0, 2, sr, block); p->prepareToPlay (sr, block); }
    return p;
}

static juce::String xmlText (juce::AudioProcessor& p)           // what the project file would keep of the plug-in
{
    juce::MemoryBlock m;
    p.getStateInformation (m);
    if (auto w = juce::AudioProcessor::getXmlFromBinary (m.getData(), (int) m.getSize()))
        if (auto* c = w->getChildByName ("IComponent"))
        {
            juce::MemoryBlock inner; inner.fromBase64Encoding (c->getAllSubText());
            if (auto x = juce::AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize())) return x->toString();
        }
    return {};
}

static juce::File makeTone()
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sdp-hotreload-tone.wav");
    juce::AudioBuffer<float> b (1, (int) sr);
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, 1, 16, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

static void setProject (juce::AudioProcessor& p, const juce::File& tone, double volume)
{
    juce::XmlElement xml ("SpliceDrumPad");
    xml.setAttribute ("followHost", 0); xml.setAttribute ("bpm", 150.0); xml.setAttribute ("current", 2); xml.setAttribute ("swing", 0.25);
    for (const char* kind : { "Kick", "Snare" })
    {
        auto* l = xml.createNewChildElement ("Lane");
        l->setAttribute ("kind", kind); l->setAttribute ("path", tone.getFullPathName()); l->setAttribute ("volume", volume); l->setAttribute ("lock", 1);
    }
    auto* pat = xml.createNewChildElement ("Pattern"); pat->setAttribute ("bars", 1); pat->setAttribute ("lane0", juce::String::repeatedString ("641001", 32));
    juce::MemoryBlock raw; juce::AudioProcessor::copyXmlToBinary (xml, raw);
    juce::XmlElement wrapper ("VST3PluginState");
    wrapper.createNewChildElement ("IComponent")->addTextElement (raw.toBase64Encoding());
    juce::MemoryBlock m; juce::AudioProcessor::copyXmlToBinary (wrapper, m);
    p.setStateInformation (m.getData(), (int) m.getSize());
}

// A stand-in for the DAW's audio thread: a drum hit every quarter of a second in every plug-in, in real time.
struct Player
{
    explicit Player (std::vector<juce::AudioPluginInstance*> p) : plugins (std::move (p)) { thread = std::thread ([this] { run(); }); }
    ~Player() { stop(); }
    void stop() { quit = true; if (thread.joinable()) thread.join(); }
    void run()
    {
        juce::AudioBuffer<float> buf (2, block);
        const int every = (int) (sr / 4 / block);
        auto next = std::chrono::steady_clock::now();
        for (int n = 0; ! quit; ++n)
        {
            for (size_t i = 0; i < plugins.size(); ++i)
            {
                juce::MidiBuffer m;
                if (n % every == 0) { m.addEvent (juce::MidiMessage::noteOff (1, 36), 0); m.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 1); }
                buf.clear();
                plugins[i]->processBlock (buf, m);
                const float peak = buf.getMagnitude (0, block);
                if (! (peak < 4.0f)) broken = true;
                if (i == 0) { level = peak; if (peak < 1.0e-4f) longestGap = juce::jmax (longestGap.load(), ++gap); else gap = 0; }
            }
            next += std::chrono::microseconds ((int) (1.0e6 * block / sr));
            std::this_thread::sleep_until (next);
        }
    }
    std::vector<juce::AudioPluginInstance*> plugins;
    std::atomic<bool> quit { false }, broken { false };
    std::atomic<int> longestGap { 0 };
    std::atomic<float> level { 0.0f };
    int gap = 0;
    std::thread thread;
};

struct Window : juce::DocumentWindow
{
    explicit Window (juce::AudioProcessor& p) : DocumentWindow ("HotReloadTest", juce::Colours::black, 0)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (20);
        setTopLeftPosition (0, 0);
        setVisible (true);
        setAlwaysOnTop (true);
        pump (300);
        setContentOwned (p.createEditorIfNeeded(), true);
    }
    juce::Component& editor() { return *getContentComponent(); }
};

static void screenshot (Window& w, const juce::String& file)
{
   #if JUCE_WINDOWS
    const auto img = juce::createSnapshotOfNativeWindow (w.getWindowHandle());
    juce::File f (file); f.deleteFile();
    juce::FileOutputStream os (f);
    if (img.isValid()) juce::PNGImageFormat().writeImageToStream (img, os);
   #else
    juce::ignoreUnused (w, file);
   #endif
}

#if JUCE_WINDOWS
static bool dropOnto (HWND parent, const juce::String& path)
{
    // the plug-in's window registered its drop target with OLE, which keeps it in this property of the window
    static const char* const prop = "OleDropTargetInterface";
    HWND target = nullptr;
    EnumChildWindows (parent, [] (HWND h, LPARAM out) -> BOOL { if (GetPropA (h, prop) == nullptr) return TRUE; *(HWND*) out = h; return FALSE; }, (LPARAM) &target);
    if (target == nullptr) return false;
    auto* drop = (IDropTarget*) GetPropA (target, prop);

    bool done = false;
    if (auto* pidl = ILCreateFromPathW (path.toWideCharPointer()))
    {
        IShellFolder* folder = nullptr; PCUITEMID_CHILD child = nullptr; IDataObject* data = nullptr;
        if (SUCCEEDED (SHBindToParent (pidl, IID_IShellFolder, (void**) &folder, &child)))
        {
            if (SUCCEEDED (folder->GetUIObjectOf (nullptr, 1, &child, IID_IDataObject, nullptr, (void**) &data)))
            {
                RECT r; GetWindowRect (target, &r);
                const POINTL at { (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
                DWORD effect = DROPEFFECT_COPY;
                drop->DragEnter (data, MK_LBUTTON, at, &effect); pump (50);
                effect = DROPEFFECT_COPY; drop->DragOver (MK_LBUTTON, at, &effect);
                done = effect != DROPEFFECT_NONE;
                effect = DROPEFFECT_COPY; drop->Drop (data, 0, at, &effect);
                data->Release();
            }
            folder->Release();
        }
        ILFree (pidl);
    }
    return done;
}
#endif

static int runUpdate (int argc, char** argv, bool drop)
{
    const int shot = drop ? 4 : 3;
    auto p = load (argv[2]);
    ok (p != nullptr, "loaded");
    if (p == nullptr) return 1;
    const juce::File cores (juce::SystemStats::getEnvironmentVariable ("HOTRELOAD_CORES", {}));
    setProject (*p, makeTone(), -6.0);
    const auto before = xmlText (*p);
    Window w (*p);
    w.editor().setSize (1040, 600);                             // small enough for the test machine's screen
    pump (3000);                                                // the check for updates runs when the editor opens
    Player play ({ p.get() });
    pump (500);
    auto switched = [&] { return cores.findChildFiles (juce::File::findFiles, false, "*.ok").size() > 0; };
    auto wait = [&] (int seconds) { for (int i = 0; i < seconds * 10 && ! switched(); ++i) pump (100); };
    if (drop)
    {
       #if JUCE_WINDOWS
        ok (dropOnto ((HWND) w.getWindowHandle(), argv[3]), "the editor takes the file");
       #endif
        wait (15);
    }
    else
    {
        // "Update now" sits in the bottom line, left of "+ Add lane". It is greyed out while the check runs, which takes
        // longer when the test server has only just started, so click again if nothing happened.
        const auto pos = w.editor().localPointToGlobal (juce::Point<int> (w.editor().getWidth() - 10 - 100 - 8 - 52, w.editor().getHeight() - 10 - 11));
        for (int i = 0; i < 5 && ! switched(); ++i)
        {
            std::printf ("         clicking at %d, %d\n", pos.x, pos.y);
           #if JUCE_WINDOWS
            SetCursorPos (pos.x, pos.y); pump (200);
            mouse_event (MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0); pump (100); mouse_event (MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
           #endif
            wait (4);
        }
    }
    ok (switched(), drop ? "dropped file: exchanged" : "Update now: downloaded and exchanged");
    pump (2500);
    if (argc > shot) screenshot (w, argv[shot]);
    play.stop();
    ok (! play.broken && play.longestGap <= 3, "sound went on, longest gap " + juce::String (play.longestGap.load() * 1000.0 * block / sr, 1) + " ms");
    ok (before.isNotEmpty() && xmlText (*p) == before, "same project afterwards");
    return failures;
}

int main (int argc, char** argv)
{
    if (argc < 3) return 2;
    juce::ScopedJuceInitialiser_GUI init;
    juce::SystemStats::setApplicationCrashHandler ([] (void*) { std::printf ("CRASH\n%s\n", juce::SystemStats::getStackBacktrace().toRawUTF8()); std::fflush (stdout); });
    if (juce::String (argv[1]) == "--update") return runUpdate (argc, argv, false);
    if (juce::String (argv[1]) == "--drop" && argc > 3) return runUpdate (argc, argv, true);

    const juce::File bundle (argv[1]), other (argv[2]);
    auto a = load (argv[1]), b = load (argv[1]);
    ok (a != nullptr && b != nullptr, "two instances");
    if (failures > 0) return 1;
    juce::File binary;
    for (auto& f : bundle.findChildFiles (juce::File::findFiles, true))
        if (! f.getFileName().startsWith ("core-") && f.getParentDirectory().getFileName().startsWith ("x86_64")) binary = f;
    juce::DynamicLibrary lib; lib.open (binary.getFullPathName());
    auto change = (void (*) (const char*, int*, int*)) lib.getFunction ("HotReload_switch");
    ok (change != nullptr, "shell found: " + binary.getFileName());
    if (change == nullptr) return 1;
    auto exchange = [&] (const juce::File& f) { int good = 0, bad = 0; change (f.getFullPathName().toRawUTF8(), &good, &bad); return std::make_pair (good, bad); };

    const auto tone = makeTone();
    setProject (*a, tone, -6.0);
    setProject (*b, tone, -12.0);
    pump (200);
    const juce::String before[] { xmlText (*a), xmlText (*b) };
    ok (before[0].contains ("sdp-hotreload-tone") && before[0] != before[1], "projects loaded");
    std::unique_ptr<Window> w;
   #if JUCE_WINDOWS                                             // (the X server of a headless Linux machine has no window manager)
    w = std::make_unique<Window> (*a);
   #endif
    pump (500);
    const auto size = w != nullptr ? w->editor().getBounds() : juce::Rectangle<int>();
    {
        Player play ({ a.get(), b.get() });
        pump (1000);
        ok (play.longestGap <= 2 && play.level > 0.1f, "playing");
        const auto [good, bad] = exchange (other);
        ok (good == 2 && bad == 0, "exchanged in " + juce::String (good) + " of 2 instances while playing");
        pump (1200);
        ok (play.level > 0.1f, "still playing");
        play.stop();
        ok (! play.broken && play.longestGap <= 3, "longest gap in the sound " + juce::String (play.longestGap.load() * 1000.0 * block / sr, 1) + " ms");
    }
    ok (xmlText (*a) == before[0] && xmlText (*b) == before[1], "both projects as before");
    if (w != nullptr) ok (w->editor().getWidth() == size.getWidth() && w->editor().getHeight() == size.getHeight(), "editor window kept its size");
    if (w != nullptr && argc > 3) screenshot (*w, argv[3]);

    const auto own = binary.getParentDirectory().findChildFiles (juce::File::findFiles, false, "core-*")[0];
    bool fine = true;
    {
        Player play ({ a.get(), b.get() });
        for (int i = 0; i < 20; ++i)
        {
            if (i == 10) w.reset();
            const auto [good, bad] = exchange (i % 2 == 0 ? own : other);
            fine = fine && good == 2 && bad == 0;
            pump (60);
        }
        ok (fine && ! play.broken, "20 more exchanges in a row");
    }
    ok (xmlText (*a) == before[0], "still the same project");
    const auto junk = juce::File::createTempFile (".bin"); junk.replaceWithText ("not a plug-in");
    const auto bad = exchange (junk);
    ok (bad.first == 0 && bad.second == 2 && xmlText (*b) == before[1], "a broken file changes nothing");
    junk.deleteFile(); juce::File (junk.getFullPathName() + ".trying").deleteFile();
    a.reset(); b.reset();
    pump (200);
    ok (load (argv[1]) != nullptr, "loads again after all were removed");
    tone.deleteFile();
    std::printf ("%s\n", failures == 0 ? "ALL HOT RELOAD TESTS PASSED" : "HOT RELOAD TESTS FAILED");
    return failures;
}
