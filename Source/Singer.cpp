#include "Singer.h"
#if JUCE_WINDOWS
 #define NOMINMAX
 #include <winsock2.h>
 #include <windows.h>
#else
 #include <sys/socket.h>
#endif

// The engine's process. On Windows not juce::ChildProcess: that one hands down every handle, so one plug-in's engine
// would hold the connection of another plug-in open, which then never ends.
struct EngineProcess
{
   #if JUCE_WINDOWS
    PROCESS_INFORMATION info {};
    ~EngineProcess() { if (info.hProcess != nullptr) { CloseHandle (info.hThread); CloseHandle (info.hProcess); } }
    bool start (const juce::File& exe, const juce::String& arguments)
    {
        STARTUPINFOW si {};
        si.cb = sizeof (si);
        std::wstring line ((exe.getFullPathName().quoted() + " " + arguments).toWideCharPointer());
        return CreateProcessW (nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &info) != 0;
    }
    bool isRunning() const { return WaitForSingleObject (info.hProcess, 0) == WAIT_TIMEOUT; }
   #else
    juce::ChildProcess process;
    bool start (const juce::File& exe, const juce::String& arguments) { return process.start (exe.getFullPathName().quoted() + " " + arguments, 0); }
    bool isRunning() const { return process.isRunning(); }
   #endif
};

static juce::File dataFolder()
{
    if (const auto test = juce::SystemStats::getEnvironmentVariable ("UTAUTRACK_HOME", {}); test.isNotEmpty()) return juce::File (test);
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("UtauTrack");
   #else
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share/UtauTrack");
   #endif
}

// engine/<version>/UtauTrackEngine.exe; the newest. A new one goes next to the old one, which may be running.
juce::File Singer::engineFile()
{
    juce::File best;
    juce::StringArray bestVersion;
    for (const auto& folder : dataFolder().getChildFile ("engine").findChildFiles (juce::File::findDirectories, false))
    {
       #if JUCE_WINDOWS
        const auto exe = folder.getChildFile ("UtauTrackEngine.exe");
       #else
        const auto exe = folder.getChildFile ("UtauTrackEngine");
       #endif
        if (! exe.existsAsFile()) continue;
        const auto version = juce::StringArray::fromTokens (folder.getFileName(), ".", {});
        bool newer = bestVersion.isEmpty();
        for (int i = 0; ! newer && i < 3; ++i)
        {
            if (version[i].getIntValue() == bestVersion[i].getIntValue()) continue;
            newer = version[i].getIntValue() > bestVersion[i].getIntValue();
            break;
        }
        if (newer) { best = exe; bestVersion = version; }
    }
    return best;
}

Singer::Singer() : juce::Thread ("UTAU Track singer") { startThread(); }

Singer::~Singer()
{
    signalThreadShouldExit();
    {
        const juce::ScopedLock l (writing);
        if (connection != nullptr) ::shutdown (connection->getRawSocketHandle(), 2);    // wakes the thread; the engine ends with it
    }
    stopThread (5000);
}

Singer::State Singer::state() const { const juce::ScopedLock l (lock); return st; }

// ----------------------------------------------------------------------------
void Singer::run()
{
    for (int quickFailures = 0; ! threadShouldExit();)
    {
        const auto engine = engineFile();
        auto fail = [this] (decltype (State::engine) what, const juce::String& why)
        {
            { const juce::ScopedLock l (lock); st.engine = what; st.error = why; }
            doneSeq = sentSeq.load();                       // nobody waits for it
            sendChangeMessage();
        };
        if (! engine.existsAsFile()) { fail (State::noEngine, {}); wait (3000); continue; }
        { const juce::ScopedLock l (lock); st.engine = State::starting; }
        sendChangeMessage();

        juce::StreamingSocket listener;
        EngineProcess process;
        const auto token = juce::Uuid().toString();
        const auto began = juce::Time::getMillisecondCounter();
        if (listener.createListener (0, "127.0.0.1")
            && process.start (engine, juce::String (listener.getBoundPort()) + " " + token))
        {
            while (! threadShouldExit() && process.isRunning() && juce::Time::getMillisecondCounter() - began < 60000)
            {
                if (listener.waitUntilReady (true, 200) != 1) continue;
                std::unique_ptr<juce::StreamingSocket> socket (listener.waitForNextConnection());
                if (socket == nullptr) break;
                // who is there? the first frame has the token
                int length = 0;
                char kind = 0;
                if (socket->read (&length, 4, true) != 4 || length < 2 || length > 1000 || socket->read (&kind, 1, true) != 1) continue;
                juce::MemoryBlock hello ((size_t) length - 1);
                if (socket->read (hello.getData(), length - 1, true) != length - 1 || juce::JSON::parse (hello.toString())["token"].toString() != token) continue;
                talk (*socket);
                break;
            }
        }
        if (threadShouldExit()) break;
        if (juce::Time::getMillisecondCounter() - began > 30000) quickFailures = 0;
        fail (State::failed, juce::String::fromUTF8 ("歌声エンジンが止まりました"));
        if (++quickFailures >= 4) { wait (30000); } else wait (1000);
    }
}

void Singer::talk (juce::StreamingSocket& socket)
{
    {
        const juce::ScopedLock l (writing);
        connection = &socket;
    }
    juce::String again;
    { const juce::ScopedLock l (lock); again = lastSong; }
    if (again.isNotEmpty())                                 // a restart: the song it has not heard yet
    {
        doneSeq = sentSeq.load() - 1;
        send (juce::JSON::parse (again));
    }
    juce::MemoryBlock content;
    while (! threadShouldExit())
    {
        int length = 0;
        char kind = 0;
        if (socket.read (&length, 4, true) != 4 || length < 1 || length > (1 << 30) || socket.read (&kind, 1, true) != 1) break;
        content.setSize ((size_t) length - 1);
        if (length > 1 && socket.read (content.getData(), length - 1, true) != length - 1) break;
        if (kind == 'J') receive (juce::JSON::parse (content.toString()));
        else if (kind == 'A' && content.getSize() >= 8) receiveAudio (content.getData(), content.getSize());
    }
    const juce::ScopedLock l (writing);
    connection = nullptr;
}

void Singer::send (const juce::var& message)
{
    const auto text = juce::JSON::toString (message, true);
    juce::MemoryOutputStream frame;
    frame.writeInt ((int) text.getNumBytesAsUTF8() + 1);
    frame.writeByte ('J');
    frame.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    const juce::ScopedLock l (writing);
    if (connection != nullptr) connection->write (frame.getData(), (int) frame.getDataSize());
}

// ----------------------------------------------------------------------------
void Singer::sing (const SongSettings& s, const std::vector<SungNote>& notes, double playhead)
{
    auto* song = new juce::DynamicObject();
    juce::var message (song);
    const int seq = sentSeq.load() + 1;
    song->setProperty ("type", "song");
    song->setProperty ("seq", seq);
    song->setProperty ("singer", s.voice);
    song->setProperty ("phonemizer", s.phonemizer);
    song->setProperty ("color", s.color);
    song->setProperty ("bpm", s.bpm);
    song->setProperty ("playhead", playhead);
    song->setProperty ("vibrato", s.vibrato);
    song->setProperty ("gender", s.gender);
    song->setProperty ("breath", s.breath);
    song->setProperty ("glide", s.glide);
    juce::Array<juce::var> list;
    for (auto& n : notes)
    {
        if (n.hidden) continue;
        auto* o = new juce::DynamicObject();
        o->setProperty ("s", n.start);
        o->setProperty ("e", n.end);
        o->setProperty ("p", n.pitch);
        o->setProperty ("v", n.velocity);
        o->setProperty ("l", Lyrics::forVoice (n.lyric));
        list.add (juce::var (o));
    }
    song->setProperty ("notes", list);
    {
        const juce::ScopedLock l (lock);
        lastSong = juce::JSON::toString (message, true);
        lastNotes = (size_t) list.size();
        if (st.engine == State::noEngine || st.engine == State::failed) { doneSeq = seq; }
    }
    sentSeq = seq;
    unsent = false;
    send (message);
}

void Singer::rescan() { auto* o = new juce::DynamicObject(); o->setProperty ("type", "rescan"); send (juce::var (o)); }

void Singer::receive (const juce::var& m)
{
    const auto type = m["type"].toString();
    {
        const juce::ScopedLock l (lock);
        if (type == "voices")
        {
            st.engine = State::ready;
            st.error.clear();
            st.voices.clear();
            st.phonemizers.clear();
            st.folder = m["folder"].toString();
            if (auto* a = m["voices"].getArray())
                for (auto& v : *a)
                {
                    VoiceInfo i { v["id"].toString(), v["name"].toString(), v["kind"].toString(), v["picture"].toString(), {} };
                    if (auto* c = v["colors"].getArray()) for (auto& x : *c) i.colors.add (x.toString());
                    st.voices.push_back (i);
                }
            if (auto* a = m["phonemizers"].getArray())
                for (auto& v : *a) st.phonemizers.push_back ({ v["id"].toString(), v["name"].toString(), v["tag"].toString(), v["language"].toString() });
        }
        else if (type == "plan")
        {
            st.error.clear();
            st.missing = (bool) m["missing"];
            st.phonemizer = m["phonemizer"].toString();
            st.bad.assign (lastNotes, 0);
            if (auto* a = m["bad"].getArray()) for (auto& i : *a) if ((size_t) (int) i < st.bad.size()) st.bad[(size_t) (int) i] = 1;
            plan.clear();
            std::map<juce::uint64, std::vector<float>> keptRaw;
            std::map<juce::uint64, Sound> kept;
            if (auto* a = m["phrases"].getArray())
                for (auto& p : *a)
                {
                    const auto hash = (juce::uint64) p["hash"].toString().getHexValue64();
                    plan.push_back ({ hash, (double) p["start"] });
                    if (auto r = raw.find (hash); r != raw.end()) { keptRaw[hash] = std::move (r->second); raw.erase (r); kept[hash] = sounds[hash]; }
                }
            raw = std::move (keptRaw);                      // the engine forgets the others in the same moment
            sounds = std::move (kept);
            if (plan.empty()) doneSeq = (int) m["seq"];
        }
        else if (type == "done") doneSeq = (int) m["seq"];
        else if (type == "error") { st.error = m["message"].toString(); doneSeq = (int) m["seq"]; }
    }
    if (type == "plan") publish();
    sendChangeMessage();
}

static std::shared_ptr<std::vector<float>> atRate (const std::vector<float>& in, double rate)
{
    if (rate == 44100.0 || in.empty()) return std::make_shared<std::vector<float>> (in);
    // windowed sinc, 32 zero crossings, cut below the lower of the two Nyquist frequencies
    const double step = 44100.0 / rate, cut = juce::jmin (1.0, 1.0 / step) * 0.97;
    const int half = (int) std::ceil (16 / cut), phases = 512;
    std::vector<float> table ((size_t) ((phases + 1) * 2 * half));
    for (int p = 0; p <= phases; ++p)
        for (int k = 0; k < 2 * half; ++k)
        {
            const double x = k - half + 1 - (double) p / phases, w = juce::jlimit (-1.0, 1.0, x / half);
            const double window = 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * w) + 0.08 * std::cos (juce::MathConstants<double>::twoPi * w);
            table[(size_t) (p * 2 * half + k)] = (float) (window * cut * (x == 0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x * cut) / (juce::MathConstants<double>::pi * x * cut)));
        }
    auto out = std::make_shared<std::vector<float>> ((size_t) std::ceil ((double) in.size() / step));
    for (size_t i = 0; i < out->size(); ++i)
    {
        const double at = (double) i * step;
        const auto base = (juce::int64) at;
        const float* row = table.data() + juce::roundToInt ((at - (double) base) * phases) * 2 * half;
        float sum = 0;
        for (int k = 0; k < 2 * half; ++k)
        {
            const auto j = base + k - half + 1;
            if (j >= 0 && j < (juce::int64) in.size()) sum += in[(size_t) j] * row[k];
        }
        (*out)[i] = sum;
    }
    return out;
}

void Singer::receiveAudio (const void* data, size_t bytes)
{
    juce::uint64 hash = 0;
    std::memcpy (&hash, data, 8);
    std::vector<float> samples ((bytes - 8) / 4);
    std::memcpy (samples.data(), static_cast<const char*> (data) + 8, samples.size() * 4);
    for (;;)
    {
        double r;
        { const juce::ScopedLock l (lock); r = rate; }
        auto sound = atRate (samples, r);
        const juce::ScopedLock l (lock);
        if (r != rate) continue;                            // changed meanwhile
        sounds[hash] = sound;
        raw[hash] = std::move (samples);
        break;
    }
    publish();
    sendChangeMessage();
}

void Singer::sampleRateChanged (double r)
{
    {
        const juce::ScopedLock l (lock);
        if (rate == r) return;
        rate = r;
        playRate = r;
        for (auto& [hash, samples] : raw) sounds[hash] = atRate (samples, r);
    }
    publish();
}

void Singer::publish()
{
    auto next = std::make_shared<Arrangement>();
    const juce::ScopedLock l (lock);
    st.phrases = (int) plan.size();
    st.sung = 0;
    for (auto& p : plan)
        if (auto s = sounds.find (p.hash); s != sounds.end() && s->second != nullptr) { next->push_back ({ p.start, s->second }); ++st.sung; }
    const juce::SpinLock::ScopedLockType pl (playing);
    retired.push_back (std::move (arrangement));            // freed here later, not on the audio thread
    arrangement = next;
    retired.erase (std::remove_if (retired.begin(), retired.end(), [] (auto& a) { return a.use_count() <= 1; }), retired.end());
}

// ----------------------------------------------------------------------------
void Singer::play (juce::AudioBuffer<float>& out, double seconds, bool isPlaying, bool offline)
{
    out.clear();
    if (! isPlaying) { expected = -1; gain = 0; return; }
    if (offline)                                            // a render gets everything, however long it takes to sing
        for (int ms = 0; busy() && ms < 300000 && (! unsent || ms < 5000); ms += 5) juce::Thread::sleep (5);
    const int n = out.getNumSamples();
    const double r = playRate.load();
    std::shared_ptr<const Arrangement> now;
    {
        const juce::SpinLock::ScopedLockType pl (playing);
        now = arrangement;
    }
    if (std::abs (seconds - expected) > 0.002) gain = 0;    // a jump: fade in, it may be in the middle of a word
    auto at = (juce::int64) std::llround (seconds * r);
    if (gain > 0 && std::abs (at - next) <= 1) at = next;   // no click where the host's seconds round up once and down once
    next = at + n;
    expected = seconds + n / r;
    if (now != nullptr)
    {
        auto* d = out.getWritePointer (0);
        for (auto& p : *now)
        {
            const auto from = at - (juce::int64) std::llround (p.start * r), size = (juce::int64) p.sound->size();
            if (from >= size || from + n <= 0) continue;
            const int a = (int) juce::jmax ((juce::int64) 0, -from), b = (int) juce::jmin ((juce::int64) n, size - from);
            juce::FloatVectorOperations::add (d + a, p.sound->data() + from + a, b - a);
        }
        const float step = (float) (1.0 / (0.004 * r));
        for (int i = 0; gain < 1.0f && i < n; ++i) d[i] *= (gain = juce::jmin (1.0f, gain + step));
        for (int c = 1; c < out.getNumChannels(); ++c) out.copyFrom (c, 0, out, 0, 0, n);
    }
}
