#include "Model.h"

Project Project::createDefault()
{
    Project p;
    for (auto k : { Kind::kick, Kind::snare, Kind::hat, Kind::openHat, Kind::clap, Kind::perc, Kind::topLoop, Kind::fx })
    {
        Lane l;
        l.kind = k;
        l.loop = k == Kind::topLoop;
        p.lanes.push_back (l);
    }
    return p;
}

juce::ValueTree Project::toTree() const
{
    juce::ValueTree t ("SpliceDrumPad");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("current", current, nullptr);
    t.setProperty ("swing", swing, nullptr);
    t.setProperty ("master", master, nullptr);
    t.setProperty ("bpm", bpm, nullptr);
    t.setProperty ("followHost", followHost, nullptr);
    for (auto& l : lanes)
    {
        juce::ValueTree c ("Lane");
        c.setProperty ("kind", juce::String (kindName (l.kind)), nullptr);
        c.setProperty ("path", l.path, nullptr);
        c.setProperty ("loop", l.loop, nullptr);
        c.setProperty ("loopSteps", l.loopSteps, nullptr);
        c.setProperty ("volume", l.volume, nullptr);
        c.setProperty ("pan", l.pan, nullptr);
        c.setProperty ("pitch", l.pitch, nullptr);
        c.setProperty ("start", l.start, nullptr);
        c.setProperty ("length", l.length, nullptr);
        c.setProperty ("reverse", l.reverse, nullptr);
        c.setProperty ("mute", l.mute, nullptr);
        c.setProperty ("solo", l.solo, nullptr);
        c.setProperty ("lock", l.lock, nullptr);
        t.appendChild (c, nullptr);
    }
    for (int i = 0; i < numPatterns; ++i)
    {
        auto& p = patterns[(size_t) i];
        juce::ValueTree c ("Pattern");
        c.setProperty ("bars", p.bars, nullptr);
        for (size_t l = 0; l < lanes.size(); ++l)
        {
            juce::String s;                                     // three hex digits per step: velocity, roll
            for (auto& st : p.steps[l])
                s << juce::String::toHexString ((int) st.vel).paddedLeft ('0', 2) << juce::String::toHexString ((int) st.roll);
            c.setProperty ("lane" + juce::String ((int) l), s, nullptr);
        }
        t.appendChild (c, nullptr);
    }
    return t;
}

Project Project::fromTree (const juce::ValueTree& t)
{
    if (! t.hasType ("SpliceDrumPad")) return createDefault();
    Project p;
    p.current = juce::jlimit (0, numPatterns - 1, (int) t["current"]);
    p.swing = juce::jlimit (0.0f, 1.0f, (float) t["swing"]);
    p.master = juce::jlimit (-60.0f, 12.0f, (float) t["master"]);
    p.bpm = juce::jlimit (30.0, 400.0, (double) t.getProperty ("bpm", 176.0));
    p.followHost = t.getProperty ("followHost", true);
    int pat = 0;
    for (auto c : t)
    {
        if (c.hasType ("Lane") && (int) p.lanes.size() < maxLanes)
        {
            Lane l;
            for (int k = 0; k < numKinds; ++k)
                if (c["kind"].toString() == kindName ((Kind) k)) l.kind = (Kind) k;
            l.path = c["path"].toString();
            l.loop = c["loop"];
            l.loopSteps = juce::jlimit (0, 1024, (int) c["loopSteps"]);
            l.volume = juce::jlimit (-60.0f, 12.0f, (float) c["volume"]);
            l.pan = juce::jlimit (-1.0f, 1.0f, (float) c["pan"]);
            l.pitch = juce::jlimit (-24.0f, 24.0f, (float) c["pitch"]);
            l.start = juce::jlimit (0.0f, 0.95f, (float) c["start"]);
            l.length = juce::jlimit (0.0f, 1.0f, (float) c.getProperty ("length", 1.0f));
            l.reverse = c["reverse"]; l.mute = c["mute"]; l.solo = c["solo"]; l.lock = c["lock"];
            p.lanes.push_back (l);
        }
        else if (c.hasType ("Pattern") && pat < numPatterns)
        {
            auto& q = p.patterns[(size_t) pat++];
            const int bars = c["bars"];
            q.bars = bars >= 4 ? 4 : bars == 1 ? 1 : 2;
            for (size_t l = 0; l < (size_t) maxLanes; ++l)
            {
                const auto s = c["lane" + juce::String ((int) l)].toString();
                for (int i = 0; i < maxSteps && i * 3 + 2 < s.length(); ++i)
                {
                    q.steps[l][(size_t) i].vel  = (juce::uint8) juce::jlimit (0, 127, s.substring (i * 3, i * 3 + 2).getHexValue32());
                    q.steps[l][(size_t) i].roll = (juce::uint8) juce::jlimit (1, 8, s.substring (i * 3 + 2, i * 3 + 3).getHexValue32());
                }
            }
        }
    }
    if (p.lanes.empty()) return createDefault();
    return p;
}
