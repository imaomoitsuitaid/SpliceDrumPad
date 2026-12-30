#include "Presets.h"

static bool hasSteps (const Pattern& pat, size_t lane)
{
    return std::any_of (pat.steps[lane].begin(), pat.steps[lane].begin() + pat.numSteps(), [] (const Step& s) { return s.vel > 0; });
}

static bool hasSteps (const Project& p, size_t lane)
{
    return std::any_of (p.patterns.begin(), p.patterns.end(), [lane] (const Pattern& pat) { return hasSteps (pat, lane); });
}

static juce::String describe (const Project& p, bool pattern)
{
    if (pattern)
    {
        juce::StringArray kinds;
        for (auto& l : p.lanes) kinds.addIfNotAlreadyThere (kindName (l.kind));
        return juce::String (p.pattern().bars) + (p.pattern().bars == 1 ? " bar:  " : " bars:  ") + kinds.joinIntoString (", ");
    }
    juce::StringArray kinds;
    int sounds = 0;
    for (auto& l : p.lanes) if (l.path.isNotEmpty()) { ++sounds; kinds.addIfNotAlreadyThere (kindName (l.kind)); }
    return juce::String (sounds) + (sounds == 1 ? " sound" : " sounds") + (sounds > 0 ? ":  " + kinds.joinIntoString (", ") : juce::String());
}

// Mute, solo and lock are how you are working right now, not part of the sound: they stay as they are.
static void putSound (Lane& to, const Lane& from)
{
    const auto now = to;
    to = from;
    to.mute = now.mute; to.solo = now.solo; to.lock = now.lock;
}

static int applySounds (Project& p, const Project& kit)
{
    std::vector<const Lane*> rest;
    for (auto& l : kit.lanes) if (l.path.isNotEmpty()) rest.push_back (&l);

    // The steps, and MIDI items in the DAW, belong to a place in the list. So the lanes stay where they are and get the
    // preset's sound of their kind.
    std::vector<size_t> open;
    for (size_t i = 0; i < p.lanes.size(); ++i)
    {
        auto& l = p.lanes[i];
        const auto it = std::find_if (rest.begin(), rest.end(), [&l] (const Lane* k) { return k->kind == l.kind && k->loop == l.loop; });
        if (it != rest.end()) { putSound (l, **it); rest.erase (it); }
        else if (! hasSteps (p, i)) open.push_back (i);            // (a lane with steps keeps its sound, or part of the pattern would fall silent)
    }
    for (auto i : open)
    {
        if (rest.empty()) { p.lanes[i].path.clear(); continue; }
        putSound (p.lanes[i], *rest.front());
        rest.erase (rest.begin());
    }
    while (! rest.empty() && p.lanes.size() < (size_t) maxLanes) { p.lanes.push_back ({}); putSound (p.lanes.back(), *rest.front()); rest.erase (rest.begin()); }
    p.master = kit.master;
    return (int) rest.size();
}

static int applyPattern (Project& p, const Project& from)
{
    auto& pat = p.pattern();
    pat = {};
    pat.bars = from.pattern().bars;
    p.swing = from.swing;

    std::vector<int> target (from.lanes.size(), -1);
    std::array<bool, maxLanes> taken {};
    auto take = [&] (size_t row, size_t lane) { target[row] = (int) lane; taken[lane] = true; };
    for (size_t r = 0; r < from.lanes.size(); ++r)
        for (size_t i = 0; i < p.lanes.size() && target[r] < 0; ++i)
            if (! taken[i] && p.lanes[i].kind == from.lanes[r].kind && p.lanes[i].loop == from.lanes[r].loop) take (r, i);
    int left = 0;
    for (size_t r = 0; r < from.lanes.size(); ++r)
    {
        // no lane of this kind: an unused one becomes it, or there is a new one, ready for a sound
        for (size_t i = 0; i < p.lanes.size() && target[r] < 0; ++i)
            if (! taken[i] && p.lanes[i].path.isEmpty() && ! hasSteps (p, i)) { p.lanes[i] = from.lanes[r]; take (r, i); }
        if (target[r] < 0 && p.lanes.size() < (size_t) maxLanes) { p.lanes.push_back (from.lanes[r]); take (r, p.lanes.size() - 1); }
        if (target[r] < 0) ++left; else pat.steps[(size_t) target[r]] = from.pattern().steps[r];
    }
    return left;
}

// Into the fill you see. Where it plays (every n bars) stays, and it is switched on.
static int applyFill (Project& p, const Project& from)
{
    auto& f = p.fill();
    const auto before = f;
    f = from.fills[0];
    if (f.numEnds() == 0) f.ends = before.ends;                 // a fill without cymbals leads to those that are there
    f.on = true;
    f.byMidi = before.byMidi;
    f.every = juce::jmax (before.every, (f.length + 15) / 16);
    for (auto& l : f.layers) l.sound.mute = l.sound.solo = l.sound.lock = false;
    for (auto& e : f.ends) e.sound.mute = e.sound.solo = e.sound.lock = false;
    return 0;
}

int Presets::apply (Project& p, const Project& preset) const { return fills ? applyFill (p, preset) : patterns ? applyPattern (p, preset) : applySounds (p, preset); }

bool Presets::nothingToSave (const Project& p) const
{
    if (fills) return p.fill().firstPlaying (true) >= fillCells && p.fill().numEnds() == 0;
    for (size_t i = 0; i < p.lanes.size(); ++i) if (patterns ? hasSteps (p.pattern(), i) : p.lanes[i].path.isNotEmpty()) return false;
    return true;
}

// What goes into the file, in the format of the plug-in's own state
static juce::ValueTree onlyThePattern (const Project& p)
{
    Project q;
    q.swing = p.swing;
    q.patterns[0].bars = p.pattern().bars;
    for (size_t i = 0; i < p.lanes.size(); ++i)
    {
        if (! hasSteps (p.pattern(), i)) continue;
        q.patterns[0].steps[q.lanes.size()] = p.pattern().steps[i];
        q.lanes.push_back ({});
        q.lanes.back().kind = p.lanes[i].kind;
        q.lanes.back().loop = p.lanes[i].loop;
    }
    auto t = q.toTree();
    while (t.getNumChildren() > (int) q.lanes.size() + 1) t.removeChild (t.getNumChildren() - 1, nullptr);
    for (auto* what : { "current", "currentFill", "master", "bpm", "followHost" }) t.removeProperty (what, nullptr);
    return t;
}

static juce::ValueTree onlyTheSounds (const Project& p)
{
    auto t = p.toTree();
    for (int i = t.getNumChildren(); --i >= 0;) if (! t.getChild (i).hasType ("Lane")) t.removeChild (i, nullptr);
    for (auto* what : { "current", "currentFill", "swing", "bpm", "followHost" }) t.removeProperty (what, nullptr);
    for (auto lane : t) for (auto* what : { "mute", "solo", "lock" }) lane.removeProperty (what, nullptr);
    return t;
}

static juce::ValueTree onlyTheFill (const Project& p)
{
    Project q;
    q.fills[0] = p.fill();
    auto t = q.toTree();
    while (t.getNumChildren() > 0 && ! t.getChild (0).hasType ("Fill")) t.removeChild (0, nullptr);
    while (t.getNumChildren() > 1) t.removeChild (1, nullptr);
    for (auto* what : { "current", "currentFill", "swing", "master", "bpm", "followHost" }) t.removeProperty (what, nullptr);
    for (auto* what : { "on", "every", "byMidi" }) t.getChild (0).removeProperty (what, nullptr);
    for (auto layer : t.getChild (0)) for (auto* what : { "mute", "solo", "lock", "unshuffled" }) layer.removeProperty (what, nullptr);
    return t;
}

std::vector<Preset> Presets::list() const
{
    std::vector<Preset> out;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*" + extension()))
    {
        Project p;
        out.push_back ({ f, f.getFileNameWithoutExtension(), {}, {}, {} });
        auto& e = out.back();
        if (! read (f, p)) { e.info = "Cannot be read"; continue; }
        if (fills)
        {
            const auto& f = p.fills[0];
            int layers = 0;
            e.pattern.bars = f.length > 16 ? 2 : 1;
            for (auto& l : f.layers)
            {
                if (l.sound.path.isEmpty()) continue;
                const int n = e.pattern.numSteps();
                for (int c = fillCells - f.length; c < fillCells; ++c) e.pattern.steps[(size_t) layers][(size_t) (n - fillCells + c)] = { l.cuts[(size_t) c].vel, 1 };
                e.kinds.push_back (l.sound.kind);
                ++layers;
            }
            e.info = juce::String (f.length == 4 ? "1 beat" : f.length == 8 ? "2 beats" : f.length == 16 ? "1 bar" : "2 bars") + ",  " + juce::String (layers) + (layers == 1 ? " layer" : " layers");
            int ends = 0;
            for (auto& x : f.ends) ends += x.sound.path.isNotEmpty() ? 1 : 0;
            if (ends > 0) e.info << " + " << ends << " after";
            continue;
        }
        e.info = describe (p, patterns);
        if (patterns) { e.pattern = p.pattern(); for (auto& l : p.lanes) e.kinds.push_back (l.kind); }
    }
    std::sort (out.begin(), out.end(), [] (const Preset& a, const Preset& b) { return a.name.compareNatural (b.name) < 0; });
    return out;
}

juce::File Presets::freeFile (const juce::String& name) const
{
    auto base = juce::File::createLegalFileName (name).trim().trimCharactersAtEnd (". ");
    if (base.isEmpty()) base = fills ? "Fill 1" : patterns ? "Pattern 1" : "Preset 1";
    if (! folder.getChildFile (base + extension()).exists()) return folder.getChildFile (base + extension());
    // "Preset 1" -> "Preset 2", "Chorus" -> "Chorus 2"
    const auto stem = base.trimCharactersAtEnd ("0123456789");
    const bool numbered = stem.endsWithChar (' ') && stem.length() < base.length();
    int n = numbered ? base.substring (stem.length()).getIntValue() + 1 : 2;
    const auto start = numbered ? stem : base + " ";
    while (folder.getChildFile (start + juce::String (n) + extension()).exists()) ++n;
    return folder.getChildFile (start + juce::String (n) + extension());
}

bool Presets::write (const juce::File& f, const Project& p) const
{
    const auto xml = (fills ? onlyTheFill (p) : patterns ? onlyThePattern (p) : onlyTheSounds (p)).createXml();
    return xml != nullptr && f.getParentDirectory().createDirectory().wasOk() && xml->writeTo (f);
}

bool Presets::read (const juce::File& f, Project& p)
{
    const auto xml = juce::parseXML (f);
    if (xml == nullptr) return false;
    const auto t = juce::ValueTree::fromXml (*xml);
    if (! t.hasType ("SpliceDrumPad") || ! (t.getChildWithName ("Lane").isValid() || t.getChildWithName ("Fill").isValid())) return false;
    p = Project::fromTree (t);
    return true;
}

juce::File Presets::add (const juce::String& name, const Project& p) const
{
    const auto f = freeFile (name);
    return write (f, p) ? f : juce::File();
}

juce::File Presets::rename (const juce::File& f, const juce::String& name) const
{
    if (name.trim().isEmpty() || name.trim() == f.getFileNameWithoutExtension()) return f;
    // (only the case changed: on Windows that name counts as in use, by this very file)
    const auto to = name.trim().equalsIgnoreCase (f.getFileNameWithoutExtension()) ? f.getSiblingFile (name.trim() + extension()) : freeFile (name);
    return f.moveFileTo (to) ? to : juce::File();
}
