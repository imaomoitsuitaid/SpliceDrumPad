#include "Library.h"
#include <cmath>
#include <set>

// ---- names ------------------------------------------------------------------
// "PercCombo_2.wav" -> perc, combo; "drm128" -> drm
static juce::StringArray words (const juce::String& s)
{
    juce::StringArray out;
    juce::String cur;
    juce::juce_wchar prev = 0;
    auto flush = [&] { if (cur.isNotEmpty()) out.add (cur.toLowerCase()); cur.clear(); };
    for (auto p = s.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (! juce::CharacterFunctions::isLetter (c)) flush();
        else
        {
            if (juce::CharacterFunctions::isUpperCase (c) && juce::CharacterFunctions::isLowerCase (prev)) flush();
            cur << juce::String::charToString (c);
        }
        prev = c;
    }
    flush();
    return out;
}

static bool any (const juce::StringArray& w, std::initializer_list<const char*> list)
{
    for (auto* x : list) if (w.contains (x)) return true;
    return false;
}

// -1 = nothing recognised
static int kindFromWords (const juce::StringArray& w)
{
    const bool hat = any (w, { "hat", "hats", "hihat", "hihats", "hh", "hi-hat" });
    if (any (w, { "ohat", "ohats", "ohh", "openhat", "openhats", "openhihat" }) || (hat && any (w, { "open", "opened" }))) return (int) Kind::openHat;
    if (hat || any (w, { "chh", "chat", "closedhat", "closedhihat" }))                                return (int) Kind::hat;
    if (any (w, { "snare", "snares", "snr", "rim", "rims", "rimshot", "rimshots", "sidestick" }))     return (int) Kind::snare;
    if (any (w, { "clap", "claps", "snap", "snaps", "fingersnap" }))                                  return (int) Kind::clap;
    if (any (w, { "kick", "kicks", "kik", "bassdrum" }))                                              return (int) Kind::kick;
    if (any (w, { "crash", "crashes", "ride", "rides", "cymbal", "cymbals", "splash", "china" }))     return (int) Kind::cymbal;
    if (any (w, { "tom", "toms" }))                                                                   return (int) Kind::tom;
    if (any (w, { "perc", "percs", "percussion", "conga", "congas", "bongo", "bongos", "shaker", "shakers", "tamb", "tambourine", "cowbell",
                  "triangle", "timbale", "timbales", "clave", "claves", "woodblock", "tabla", "djembe", "cabasa", "guiro", "block" })) return (int) Kind::perc;
    if (any (w, { "fx", "sfx", "riser", "risers", "sweep", "sweeps", "impact", "impacts", "foley", "transition", "whoosh", "uplifter", "uplifters", "downlifter", "downlifters", "swell", "swells", "buildup", "glitch" })) return (int) Kind::fx;
    return -1;
}

bool isRiser (const juce::String& fileName)
{
    const auto w = words (fileName.upToLastOccurrenceOf (".", false, false));
    return any (w, { "riser", "risers", "rise", "rises", "rising", "uplifter", "uplifters", "swell", "swells", "build", "buildup", "reverse", "reversed", "rev" })
        || (any (w, { "sweep", "sweeps", "whoosh" }) && any (w, { "up" }));
}

bool isRiser (const SampleInfo& s)
{
    return isRiser (s.file.getFileName()) || any (words (s.file.getParentDirectory().getFileName()), { "riser", "risers", "uplifter", "uplifters", "swell", "swells" });
}

static bool isMusical (const juce::StringArray& w)
{
    return any (w, { "bass", "basses", "vocal", "vocals", "vox", "chord", "chords", "synth", "synths", "melody", "melodic", "lead", "leads", "pad", "pads", "guitar",
                     "piano", "keys", "arp", "arps", "stab", "stabs", "pluck", "plucks", "string", "strings", "brass", "sax", "flute", "organ", "music", "songstarter" });
}

Classified classify (const juce::String& relativePath, double seconds)
{
    juce::StringArray parts;
    parts.addTokens (relativePath.replaceCharacter ('\\', '/'), "/", "");
    const auto name = words (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false));
    // Pack names mislead ("Drum & Bass", "Brooklyn Breaks"), so they only count when nothing else is known.
    juce::StringArray folders;
    for (int i = parts.size() - 2; i >= 1; --i)
        if (! (i == 1 && parts.size() > 3)) folders.addArray (words (parts[i]));
    const auto packWords = words (parts.size() > 1 ? parts[0] : juce::String());

    auto isLoopWord = [] (const juce::StringArray& w) { return any (w, { "loop", "loops", "break", "breaks", "breakbeat", "beat", "beats", "groove", "grooves", "bpm", "ful", "full", "top", "tops" }); };
    auto isShotWord = [] (const juce::StringArray& w) { return any (w, { "oneshot", "oneshots", "shot", "shots", "hit", "hits" }); };
    const bool longEnough = seconds <= 0.0 || seconds > 1.0;
    const bool saysShot = isShotWord (name) || (! isLoopWord (name) && isShotWord (folders));
    const bool loop = longEnough && ! saysShot && (isLoopWord (name) || isLoopWord (folders)
                                                   || (tempoFromName (parts[parts.size() - 1]) > 0.0 && seconds > 1.2));

    if (any (name, { "fill", "fills" }) || any (folders, { "fill", "fills" }))
        if (! isMusical (name)) return { Kind::fill, seconds > 0.45 && (loop || tempoFromName (parts[parts.size() - 1]) > 0.0) };

    int k = kindFromWords (name);
    if (loop)
    {
        const bool full = any (name, { "full", "ful", "beat", "beats", "break", "breaks", "drum", "drums" });
        if (any (name, { "top", "tops" })) return { Kind::topLoop, true };
        if (full && ! any (name, { "perc", "percussion" }) && k != (int) Kind::hat) return { Kind::drumLoop, true };
        if (isMusical (name)) return { Kind::other, true };
        if (k < 0) k = kindFromWords (folders);
        if (k == (int) Kind::hat || k == (int) Kind::openHat || k == (int) Kind::cymbal || k == (int) Kind::perc) return { Kind::topLoop, true };
        if (k == (int) Kind::fx) return { Kind::fx, true };
        const bool drums = k >= 0 || any (folders, { "drum", "drums", "beat", "beats", "break", "breaks", "groove", "grooves" })
                                  || (! isMusical (folders) && any (packWords, { "drum", "drums", "beat", "beats", "break", "breaks", "breakbeat" }));
        return { drums ? Kind::drumLoop : Kind::other, true };
    }
    if (k >= 0) return { (Kind) k, false };
    if (isMusical (name)) return { Kind::other, false };
    k = kindFromWords (folders);
    if (k >= 0) return { (Kind) k, false };
    if (isMusical (folders)) return { Kind::other, false };
    k = kindFromWords (packWords);
    return { k >= 0 ? (Kind) k : Kind::other, false };
}

double tempoFromName (const juce::String& fileName)
{
    const auto s = fileName.upToLastOccurrenceOf (".", false, false).toLowerCase();
    double plain = 0.0;
    for (int i = 0; i < s.length();)
    {
        if (! juce::CharacterFunctions::isDigit (s[i])) { ++i; continue; }
        int e = i;
        while (e < s.length() && juce::CharacterFunctions::isDigit (s[e])) ++e;
        const int v = s.substring (i, e).getIntValue();
        if (e - i <= 3 && v >= 60 && v <= 220)
        {
            const auto before = s.substring (0, i).trimCharactersAtEnd (" _-");
            const auto after  = s.substring (e).trimCharactersAtStart (" _-");
            if (after.startsWith ("bpm") || before.endsWith ("bpm")) return v;
            const bool leadingZero = s[i] == '0';
            if (! leadingZero && (e - i == 3 || v >= 70)) plain = v;         // the last one wins: "drum_loop_80_172"
        }
        i = e;
    }
    return plain;
}

int guessLoopSteps (const juce::String& fileName, double seconds)
{
    if (seconds <= 0.0) return 16;
    if (const double bpm = tempoFromName (fileName); bpm > 0.0)
    {
        const double beats = seconds * bpm / 60.0;
        const int whole = juce::roundToInt (beats);
        if (whole >= 1 && std::abs (beats - whole) < 0.12) return whole * 4;
        if (beats >= 1.0) return juce::jmax (1, (int) std::floor (beats)) * 4;   // a tail after the last beat
    }
    int best = 16; double bestScore = 1.0e9;                    // no usable tempo: the power of two nearest to 130 bpm
    for (int beats : { 1, 2, 4, 8, 16, 32, 64 })
    {
        const double score = std::abs (std::log2 (beats * 60.0 / seconds / 130.0));
        if (score < bestScore) { bestScore = score; best = beats * 4; }
    }
    return best;
}

float measureTail (const juce::AudioBuffer<float>& b, double sampleRate)
{
    const int hop = juce::jmax (1, (int) (sampleRate * 0.005));
    std::vector<float> env;
    for (int i = 0; i < b.getNumSamples(); i += hop)
    {
        float m = 0.0f;
        for (int c = 0; c < b.getNumChannels(); ++c) m = juce::jmax (m, b.getMagnitude (c, i, juce::jmin (hop, b.getNumSamples() - i)));
        env.push_back (m);
    }
    const auto peak = std::max_element (env.begin(), env.end());
    if (peak == env.end() || *peak < 1.0e-5f) return -1.0f;
    auto last = env.end() - 1;
    while (last > peak && *last < *peak * 0.0316f) --last;
    return (float) ((last - peak + 1) * hop / sampleRate);
}

// ---- library ----------------------------------------------------------------
Library::Library (const juce::File& settingsFile) : juce::Thread ("Splice folder scan")
{
    formats.registerBasicFormats();
    juce::PropertiesFile::Options o;
    o.applicationName = "SpliceDrumPad";
    o.filenameSuffix = ".settings";
    o.folderName = "SpliceDrumPad";
    o.osxLibrarySubFolder = "Application Support";
    o.millisecondsBeforeSaving = 500;
    props = settingsFile == juce::File() ? std::make_unique<juce::PropertiesFile> (o) : std::make_unique<juce::PropertiesFile> (settingsFile, o);
    cacheFile = props->getFile().getSiblingFile ("samples.cache");
    favourites.addLines (props->getValue ("favourites"));
    favourites.removeEmptyStrings();
    const auto saved = props->getValue ("folder");
    folder = saved.isNotEmpty() ? juce::File (saved) : findSpliceFolder();
}

void Library::scanOnce()
{
    if (! scanned && folder.isDirectory()) startThread (juce::Thread::Priority::low);
    scanned = true;
}

Library::~Library()
{
    cancelPendingUpdate();
    stopThread (10000);
    props->saveIfNeeded();
}

juce::File Library::findSpliceFolder()
{
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    for (auto f : { docs.getChildFile ("Splice/Samples/packs"), docs.getChildFile ("Splice/Samples"), home.getChildFile ("Splice/Samples/packs"),
                    home.getChildFile ("Splice/sounds/packs"), home.getChildFile ("Documents/Splice/Samples/packs"), docs.getChildFile ("Splice"), home.getChildFile ("Splice") })
        if (f.isDirectory()) return f;
    return {};
}

void Library::setFolder (const juce::File& f)
{
    folder = f;
    props->setValue ("folder", f.getFullPathName());
    rescan();
}

void Library::rescan()
{
    scanned = true;
    stopThread (10000);
    if (folder.isDirectory()) startThread (juce::Thread::Priority::low);
    sendChangeMessage();
}

void Library::toggleFavourite (const juce::String& path)
{
    if (favourites.contains (path)) favourites.removeString (path); else favourites.add (path);
    props->setValue ("favourites", favourites.joinIntoString ("\n"));
    for (auto& i : list) if (i.file.getFullPathName() == path) i.favourite = favourites.contains (path);
    sendChangeMessage();
}

const SampleInfo* Library::find (const juce::String& path) const
{
    for (auto& i : list) if (i.file.getFullPathName() == path) return &i;
    return nullptr;
}

void Library::run()
{
    const auto root = folder;
    // path \t size \t time \t seconds \t tail : files that did not change are not opened again
    struct Cached { juce::int64 size, time; double seconds; float tail; };
    std::map<juce::String, Cached> cache;
    {
        juce::StringArray lines;
        cacheFile.readLines (lines);
        for (auto& l : lines)
        {
            const auto t = juce::StringArray::fromTokens (l, "\t", "");
            if (t.size() == 5) cache[t[0]] = { t[1].getLargeIntValue(), t[2].getLargeIntValue(), t[3].getDoubleValue(), t[4].getFloatValue() };
        }
    }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::vector<SampleInfo> found;
    juce::String newCache;
    auto lastPublish = juce::Time::getMillisecondCounter();
    auto publish = [&]
    {
        { const juce::ScopedLock sl (pendingLock); pending = found; }
        triggerAsyncUpdate();
        lastPublish = juce::Time::getMillisecondCounter();
    };
    for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg", juce::File::findFiles))
    {
        if (threadShouldExit()) return;
        const auto f = entry.getFile();
        if (f.getFileName().startsWith ("._")) continue;
        SampleInfo s;
        s.file = f;
        const auto path = f.getFullPathName();
        const auto rel = f.getRelativePathFrom (root);
        const auto size = entry.getFileSize(), time = entry.getModificationTime().toMilliseconds();
        if (auto c = cache.find (path); c != cache.end() && c->second.size == size && c->second.time == time)
        {
            s.seconds = c->second.seconds;
            s.tail = c->second.tail;
        }
        else
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr || r->sampleRate <= 0.0) continue;
            s.seconds = (double) r->lengthInSamples / r->sampleRate;
            if (s.seconds < 4.0)
            {
                juce::AudioBuffer<float> b ((int) juce::jmin (2u, r->numChannels), (int) r->lengthInSamples);
                r->read (&b, 0, b.getNumSamples(), 0, true, true);
                s.tail = measureTail (b, r->sampleRate);
            }
        }
        newCache << path << "\t" << size << "\t" << time << "\t" << juce::String (s.seconds, 4) << "\t" << juce::String (s.tail, 4) << "\n";
        const auto c = classify (rel, s.seconds);
        s.kind = c.kind;
        s.loop = c.loop;
        s.pack = rel.replaceCharacter ('\\', '/').upToFirstOccurrenceOf ("/", false, false);
        s.lower = rel.toLowerCase().replaceCharacters ("_-", "  ") + " " + rel.toLowerCase();
        found.push_back (std::move (s));
        if (juce::Time::getMillisecondCounter() - lastPublish > 1500) publish();
    }
    std::sort (found.begin(), found.end(), [] (const SampleInfo& a, const SampleInfo& b)
               { return a.file.getFileName().compareNatural (b.file.getFileName()) < 0; });
    cacheFile.getParentDirectory().createDirectory();
    cacheFile.replaceWithText (newCache);
    publish();
}

void Library::handleAsyncUpdate()
{
    {
        const juce::ScopedLock sl (pendingLock);
        list = std::move (pending);
        pending.clear();
    }
    for (auto& i : list) i.favourite = favourites.contains (i.file.getFullPathName());
    sendChangeMessage();
}
