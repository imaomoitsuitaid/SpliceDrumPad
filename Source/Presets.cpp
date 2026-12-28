#include "Presets.h"

static const char* const extension = ".sdpreset";

static juce::String describe (const Project& p)
{
    juce::StringArray kinds;
    int sounds = 0;
    for (auto& l : p.lanes) if (l.path.isNotEmpty()) { ++sounds; kinds.addIfNotAlreadyThere (kindName (l.kind)); }
    return juce::String (sounds) + (sounds == 1 ? " sound" : " sounds") + (sounds > 0 ? ":  " + kinds.joinIntoString (", ") : juce::String());
}

int Presets::apply (Project& p, const Project& kit)
{
    std::vector<const Lane*> rest;
    for (auto& l : kit.lanes) if (l.path.isNotEmpty()) rest.push_back (&l);

    auto hasSteps = [&p] (size_t lane)
    {
        for (auto& pat : p.patterns) for (auto& s : pat.steps[lane]) if (s.vel > 0) return true;
        return false;
    };
    // The steps, and MIDI items in the DAW, belong to a place in the list. So the lanes stay where they are and get the
    // preset's sound of their kind.
    std::vector<size_t> open;
    for (size_t i = 0; i < p.lanes.size(); ++i)
    {
        auto& l = p.lanes[i];
        const auto it = std::find_if (rest.begin(), rest.end(), [&l] (const Lane* k) { return k->kind == l.kind && k->loop == l.loop; });
        if (it != rest.end()) { l = **it; rest.erase (it); }
        else if (! hasSteps (i)) open.push_back (i);            // (a lane with steps keeps its sound, or part of the pattern would fall silent)
    }
    for (auto i : open)
    {
        if (rest.empty()) { p.lanes[i].path.clear(); continue; }
        p.lanes[i] = *rest.front();
        rest.erase (rest.begin());
    }
    while (! rest.empty() && p.lanes.size() < (size_t) maxLanes) { p.lanes.push_back (*rest.front()); rest.erase (rest.begin()); }
    p.master = kit.master;
    return (int) rest.size();
}

std::vector<Preset> Presets::list() const
{
    std::vector<Preset> out;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension))
    {
        Project p;
        out.push_back ({ f, f.getFileNameWithoutExtension(), read (f, p) ? describe (p) : "Cannot be read" });
    }
    std::sort (out.begin(), out.end(), [] (const Preset& a, const Preset& b) { return a.name.compareNatural (b.name) < 0; });
    return out;
}

juce::File Presets::freeFile (const juce::String& name) const
{
    auto base = juce::File::createLegalFileName (name).trim().trimCharactersAtEnd (". ");
    if (base.isEmpty()) base = "Preset 1";
    if (! folder.getChildFile (base + extension).exists()) return folder.getChildFile (base + extension);
    // "Preset 1" -> "Preset 2", "Chorus" -> "Chorus 2"
    const auto stem = base.trimCharactersAtEnd ("0123456789");
    const bool numbered = stem.endsWithChar (' ') && stem.length() < base.length();
    int n = numbered ? base.substring (stem.length()).getIntValue() + 1 : 2;
    const auto start = numbered ? stem : base + " ";
    while (folder.getChildFile (start + juce::String (n) + extension).exists()) ++n;
    return folder.getChildFile (start + juce::String (n) + extension);
}

bool Presets::write (const juce::File& f, const Project& p)
{
    auto t = p.toTree();
    for (int i = t.getNumChildren(); --i >= 0;) if (t.getChild (i).hasType ("Pattern")) t.removeChild (i, nullptr);
    for (auto* what : { "current", "swing", "bpm", "followHost" }) t.removeProperty (what, nullptr);
    const auto xml = t.createXml();
    return xml != nullptr && f.getParentDirectory().createDirectory().wasOk() && xml->writeTo (f);
}

bool Presets::read (const juce::File& f, Project& p)
{
    const auto xml = juce::parseXML (f);
    if (xml == nullptr) return false;
    const auto t = juce::ValueTree::fromXml (*xml);
    if (! t.hasType ("SpliceDrumPad") || ! t.getChildWithName ("Lane").isValid()) return false;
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
    const auto to = name.trim().equalsIgnoreCase (f.getFileNameWithoutExtension()) ? f.getSiblingFile (name.trim() + extension) : freeFile (name);
    return f.moveFileTo (to) ? to : juce::File();
}
