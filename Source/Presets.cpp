#include "Presets.h"

static const char* const extension = ".sdpreset";

static juce::String describe (const Project& p)
{
    juce::String used;
    for (int i = 0; i < numPatterns; ++i)
        for (auto& lane : p.patterns[(size_t) i].steps)
            if (std::any_of (lane.begin(), lane.end(), [] (const Step& s) { return s.vel > 0; })) { used << (char) ('A' + i); break; }
    const auto sounds = std::count_if (p.lanes.begin(), p.lanes.end(), [] (const Lane& l) { return l.path.isNotEmpty(); });
    return (used.isEmpty() ? juce::String ("No steps") : (used.length() == 1 ? "Pattern " : "Patterns ") + used)
         + ",  " + juce::String (sounds) + (sounds == 1 ? " sound,  " : " sounds,  ") + juce::String (juce::roundToInt (p.bpm)) + " BPM";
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
    const auto xml = p.toTree().createXml();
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
