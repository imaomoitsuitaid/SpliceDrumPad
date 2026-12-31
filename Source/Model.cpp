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

static juce::ValueTree soundToTree (const Lane& l, const char* type)
{
    juce::ValueTree c (type);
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
    return c;
}

static Lane soundFromTree (const juce::ValueTree& c)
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
    return l;
}

static std::array<Cut, fillCells> toEighths (const std::array<Cut, fillCells>& in)
{
    std::array<Cut, fillCells> out {};
    for (size_t c = 0; c < in.size(); c += 2)
    {
        const auto a = in[c], b = in[c + 1];
        auto& x = out[c];
        x = a.vel > 0 ? a : b;
        if (x.vel == 0) x = {};
        if (a.vel == 0 || b.vel == 0) continue;
        if (a.part == b.part && a.back == b.back) x.roll = (juce::uint8) juce::jmin (8, a.roll + b.roll);       // the same twice
        else if (a.back && b.back && a.part == b.part + 1) x.part = b.part;                                      // one 8th backwards
    }
    return out;
}

static std::array<Cut, fillCells> toSixteenths (const std::array<Cut, fillCells>& in, bool loop)
{
    std::array<Cut, fillCells> out {};
    for (size_t c = 0; c < in.size(); c += 2)
    {
        auto a = in[c], b = a;
        if (a.vel == 0) continue;
        if (a.roll > 1) { b.roll = (juce::uint8) (a.roll / 2); a.roll = (juce::uint8) (a.roll - b.roll); }
        else if (! loop) b = {};
        else ++(a.back ? a : b).part;
        out[c] = a; out[c + 1] = b;
    }
    return out;
}

void changeGrid (Layer& l, int from, int to)
{
    if (from == to) return;
    const auto convert = [&] (const std::array<Cut, fillCells>& x) { return to == 2 ? toEighths (x) : toSixteenths (x, l.sound.loop); };
    const auto before = l.cuts;
    l.cuts = convert (before);
    if (to == 2) { l.fine.assign (before.begin(), before.end()); l.coarse.assign (l.cuts.begin(), l.cuts.end()); }
    else
    {
        if (l.fine.size() == before.size() && std::equal (before.begin(), before.end(), l.coarse.begin())) std::copy (l.fine.begin(), l.fine.end(), l.cuts.begin());
        l.fine.clear(); l.coarse.clear();
    }
    if (l.unshuffled.size() == before.size())
    {
        auto u = before;
        std::copy (l.unshuffled.begin(), l.unshuffled.end(), u.begin());
        u = convert (u);
        l.unshuffled.assign (u.begin(), u.end());
    }
}

void changeGrid (Fill& f, int to)
{
    for (auto& l : f.layers) changeGrid (l, f.grid, to);
    f.grid = to;
}

std::array<Cut, fillCells> plainCuts (bool loop, int loopSteps, int length, int grid)
{
    if (grid == 2) return toEighths (plainCuts (loop, loopSteps, length));
    std::array<Cut, fillCells> out {};
    if (! loop) { out[(size_t) (fillCells - length)] = { 100, 1, 0, false }; return out; }
    for (int i = 0; i < fillCells; ++i)
        if (const int part = loopSteps - fillCells + i; part >= 0) out[(size_t) i] = { 100, 1, (juce::int16) part, false };
    return out;
}

static bool isLoud (const std::vector<float>& level, int part, float share)
{
    return juce::isPositiveAndBelow (part, (int) level.size()) && level[(size_t) part] >= share * *std::max_element (level.begin(), level.end());
}

void chopRandom (Fill& f, int layer, const std::vector<float>& level, juce::Random& r)
{
    const int loopSteps = juce::jmax (1, (int) level.size());
    auto& l = f.layers[(size_t) layer];
    const auto before = l.cuts;
    const auto plain = plainCuts (true, loopSteps, f.length);
    const int first = f.firstCell();
    const auto silent = [&] { for (int c = first; c < fillCells; ++c) if (l.cuts[(size_t) c].vel > 0) return false; return true; };
    const auto roll = [&]
    {
        if (! l.sound.loop)                                     // hits, denser towards the end
        {
            for (int c = first; c < fillCells; ++c)
            {
                const float along = (float) (c - first) / (float) f.length;
                const bool strong = c % 4 == 0;
                l.cuts[(size_t) c] = r.nextFloat() < (strong ? 0.75f : 0.2f + 0.45f * along)
                                       ? Cut { (juce::uint8) (strong ? 110 : 60 + r.nextInt (45)), (juce::uint8) (r.nextFloat() < 0.25f * along ? 2 : 1), 0, false } : Cut {};
                if (c % f.grid != 0) l.cuts[(size_t) c] = {};
            }
            return;
        }
        // Eighths change places, so it stays a rhythm. On the beat there is always a part from a beat.
        const int from = juce::jmax (0, loopSteps - f.length) & ~3, parts = juce::jmax (1, (loopSteps - from) / 4);
        for (int c = first; c < fillCells; c += 2)
        {
            const float x = r.nextFloat();
            int other = from + 4 * r.nextInt (parts) + c % 4;
            for (int again = 0; again < 12 && ! isLoud (level, other, 0.15f) && ! isLoud (level, other + 1, 0.15f); ++again)
                other = from + 4 * r.nextInt (parts) + (again < 6 ? c % 4 : 2 * r.nextInt (2));
            const int here = x < 0.4f && plain[(size_t) c].vel > 0 ? plain[(size_t) c].part : juce::jmin (other, loopSteps - 1);
            Cut a { 100, 1, (juce::int16) here, false }, b { 100, 1, (juce::int16) ((here + 1) % loopSteps), false };
            if (x > 0.6f && x < 0.8f) b = a;                                    // the same part twice
            else if (x >= 0.8f && x < 0.92f) { b = a; b.roll = (juce::uint8) (r.nextBool() ? 2 : 3); }
            else if (x >= 0.92f) { a.back = b.back = true; std::swap (a.part, b.part); }
            l.cuts[(size_t) c] = a;
            l.cuts[(size_t) c + 1] = b;
        }
        if (f.grid == 2) l.cuts = toEighths (l.cuts);
    };
    for (int tries = 0; tries < 50 && (l.cuts == before || silent()); ++tries) roll();        // every press gives something new that can be heard
}

bool resetCuts (Fill& f, int layer, int loopSteps)
{
    auto& l = f.layers[(size_t) layer];
    const auto before = l.cuts;
    const auto plain = plainCuts (l.sound.loop, loopSteps, f.length, f.grid);
    if (l.unshuffled.size() == l.cuts.size())
    {
        std::copy (l.unshuffled.begin(), l.unshuffled.end(), l.cuts.begin());
        // a shorter length since then can leave nothing of it
        if (std::none_of (l.cuts.begin() + f.firstCell(), l.cuts.end(), [] (const Cut& c) { return c.vel > 0; })) l.cuts = plain;
    }
    else if (l.sound.loop) l.cuts = plain;
    l.unshuffled.clear();
    return l.cuts != before;
}

bool shuffleCuts (Fill& f, int layer, juce::Random& r)
{
    auto& cuts = f.layers[(size_t) layer].cuts;
    auto& original = f.layers[(size_t) layer].unshuffled;
    const auto before = cuts;
    const int first = f.firstCell();
    for (int unit : { 2, 1 })                                   // eighths, so it stays a rhythm; 16ths if that changes nothing or is too short
    {
        const int n = f.length / unit;
        if (unit < f.grid || (n < 4 && unit > f.grid)) continue;
        for (int tries = 0; tries < 20; ++tries)
        {
            for (int i = n - 1; i > 0; --i)
                for (int k = 0, j = r.nextInt (i + 1); k < unit; ++k)
                    std::swap (cuts[(size_t) (first + i * unit + k)], cuts[(size_t) (first + j * unit + k)]);
            if (cuts == before) continue;
            if (original.empty()) original.assign (before.begin(), before.end());
            return true;
        }
    }
    return false;
}

void chopStutter (Fill& f, int layer, const std::vector<float>& level)
{
    const int loopSteps = juce::jmax (1, (int) level.size());
    auto& l = f.layers[(size_t) layer];
    const int first = f.firstCell(), n = f.length;
    const auto plain = plainCuts (true, loopSteps, n);
    int part = juce::jmax (0, loopSteps - n / 2) & ~1;           // what is repeated: the part at the middle, or the next one with a hit
    for (int i = 0; i < loopSteps && ! isLoud (level, part, 0.35f); ++i) part = (part + 1) % loopSteps;
    for (int i = 0; i < n; ++i)
    {
        auto& c = l.cuts[(size_t) (first + i)];
        if (l.sound.loop)
        {
            // first half as recorded, then the part at the middle: every 8th, every 16th, twice per 16th
            if (i < n / 2) { c = plain[(size_t) (first + i)]; continue; }
            const bool second = i < n * 3 / 4 && i % 2 == 1;
            c = { 100, (juce::uint8) (i >= n * 7 / 8 ? 2 : 1), (juce::int16) ((part + (second ? 1 : 0)) % loopSteps), false };
        }
        else
        {
            const bool on = i < n / 2 ? i % 4 == 0 : i < n * 3 / 4 ? i % 2 == 0 : true;
            c = on ? Cut { (juce::uint8) (60 + 60 * i / n), (juce::uint8) (i >= n * 7 / 8 ? 2 : 1), 0, false } : Cut {};
        }
    }
    if (f.grid == 2) l.cuts = toEighths (l.cuts);
}

juce::ValueTree Project::toTree() const
{
    juce::ValueTree t ("SpliceDrumPad");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("current", current, nullptr);
    t.setProperty ("currentFill", currentFill, nullptr);
    t.setProperty ("swing", swing, nullptr);
    t.setProperty ("master", master, nullptr);
    t.setProperty ("bpm", bpm, nullptr);
    t.setProperty ("followHost", followHost, nullptr);
    t.setProperty ("onlyOnMidi", byMidi, nullptr);
    static const char* pages[] = { "drums", "fill", "cymbals", "risers" };
    for (int i = 0; i < numPages; ++i) t.setProperty (juce::String ("hear_") + pages[i], sounds[(size_t) i], nullptr);
    for (auto& l : lanes)
    {
        t.appendChild (soundToTree (l, "Lane"), nullptr);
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
    for (int i = 0; i < numFills; ++i)
    {
        auto& f = fills[(size_t) i];
        juce::ValueTree c ("Fill");
        c.setProperty ("stopDrums", f.stopDrums, nullptr);
        c.setProperty ("every", f.every, nullptr);
        c.setProperty ("length", f.length, nullptr);
        c.setProperty ("grid", f.grid, nullptr);
        c.setProperty ("fade", f.fade, nullptr);
        c.setProperty ("shown", f.numLayers(), nullptr);
        for (int k = 0; k < f.numLayers(); ++k)
        {
            const auto& l = f.layers[(size_t) k];
            auto y = soundToTree (l.sound, "Layer");
            auto write = [&] (const char* name, const auto& all)
            {
                juce::String s;                                     // seven hex digits per cell: velocity, roll, backwards, part
                for (auto& x : all)
                    s << juce::String::toHexString ((int) x.vel).paddedLeft ('0', 2) << juce::String::toHexString ((int) x.roll)
                      << (x.back ? "1" : "0") << juce::String::toHexString ((int) x.part).paddedLeft ('0', 3);
                y.setProperty (name, s, nullptr);
            };
            write ("cuts", l.cuts);
            if (! l.unshuffled.empty()) write ("unshuffled", l.unshuffled);
            c.appendChild (y, nullptr);
        }
        t.appendChild (c, nullptr);
    }
    for (auto& k : corners)
    {
        juce::ValueTree c (k.riser ? "Risers" : "Cymbals");
        c.setProperty ("withFill", k.withFill, nullptr);
        if (k.riser) c.setProperty ("upToLine", true, nullptr);
        c.setProperty ("every", k.every, nullptr);
        c.setProperty ("shown", k.numRows(), nullptr);
        for (int i = 0; i < k.numRows(); ++i)
        {
            auto y = soundToTree (k.rows[(size_t) i].sound, "Row");
            juce::String s;                                     // two hex digits per step
            for (auto v : k.rows[(size_t) i].steps) s << juce::String::toHexString ((int) v).paddedLeft ('0', 2);
            y.setProperty ("steps", s, nullptr);
            c.appendChild (y, nullptr);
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
    p.currentFill = juce::jlimit (0, numFills - 1, (int) t["currentFill"]);
    p.swing = juce::jlimit (0.0f, 1.0f, (float) t["swing"]);
    p.master = juce::jlimit (-60.0f, 12.0f, (float) t["master"]);
    p.bpm = juce::jlimit (30.0, 400.0, (double) t.getProperty ("bpm", 176.0));
    p.followHost = t.getProperty ("followHost", true);
    int pat = 0, nextFill = 0;
    // v1.8.0 kept cymbals and risers inside each fill. They move to their own pages; those of fills that were not in use come muted.
    auto fromFill = [&p] (const juce::ValueTree& y, bool inUse, bool fillWasOn)
    {
        const bool riser = y["lead"];
        auto& k = p.corners[riser ? 1 : 0];
        Accent a (riser);
        a.sound = soundFromTree (y);
        a.sound.loop = false;
        if (a.sound.path.isEmpty()) return;
        if (! riser) for (int b = 0; b < 4; ++b) a.steps[(size_t) b * 4] = (juce::uint8) juce::jlimit (0, 127, (int) y["beat" + juce::String (b + 1)]);
        for (auto& r : k.rows) if (r.sound.path == a.sound.path && r.steps == a.steps) return;
        if (! inUse) a.sound.mute = true;
        if (inUse) { p.sounds[riser ? 3 : 2] = fillWasOn; k.withFill = true; }
        k.insert (k.empty() ? 0 : k.numRows(), a);
        if (k.numRows() > 1 && k.rows[(size_t) k.numRows() - 1].sound.path.isEmpty()) k.shown = k.numRows() - 1;
    };
    for (bool inUse : { true, false })
    {
        int n = 0;
        for (auto c : t)
        {
            if (! c.hasType ("Fill")) continue;
            const bool current = n++ == p.currentFill;
            if (current == inUse) for (auto y : c) if (y.hasType ("End")) fromFill (y, inUse, c.getProperty ("on", true));
        }
    }
    for (auto c : t)
    {
        if (c.hasType ("Lane") && (int) p.lanes.size() < maxLanes)
        {
            p.lanes.push_back (soundFromTree (c));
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
        else if (c.hasType ("Cymbals") || c.hasType ("Risers"))
        {
            const bool riser = c.hasType ("Risers");
            auto& k = p.corners[riser ? 1 : 0];
            k = Corner (riser);
            k.withFill = c["withFill"];
            k.shown = juce::jlimit (1, maxRows, (int) c["shown"]);
            for (int n : { 1, 2, 4, 8, 16 }) if ((int) c["every"] == n) k.every = n;
            for (int i = 0; i < juce::jmin (maxRows, c.getNumChildren()); ++i)
            {
                auto& r = k.rows[(size_t) i];
                r.sound = soundFromTree (c.getChild (i));
                r.sound.loop = false;
                const auto s = c.getChild (i)["steps"].toString();
                for (int b = 0; b < cornerCells; ++b) r.steps[(size_t) b] = (juce::uint8) juce::jlimit (0, 127, s.substring (b * 2, b * 2 + 2).getHexValue32());
                if (riser && ! c["upToLine"])                   // before v1.10.1 the steps came after the bar line: now it ends on the line
                {
                    const auto loudest = *std::max_element (r.steps.begin(), r.steps.end());
                    r.steps = {};
                    r.steps.back() = loudest;
                }
            }
        }
        else if (c.hasType ("Fill") && nextFill < numFills)
        {
            auto& f = p.fills[(size_t) nextFill++];
            f.stopDrums = c.getProperty ("stopDrums", true);
            f.shown = juce::jlimit (1, maxLayers, (int) c["shown"]);     // (before v1.7.0 there were always four: those with a sound show)
            const int every = c["every"], length = c["length"];
            for (int n : { 1, 2, 4, 8, 16 }) if (every == n) f.every = n;         // (fill presets have none)
            for (int n : { 4, 8, 16, 32 }) if (length == n) f.length = n;
            f.length = juce::jmin (f.length, f.every * 16);
            f.grid = (int) c["grid"] == 2 ? 2 : 1;
            f.fade = juce::jlimit (0.0f, 1.0f, (float) c["fade"]);
            for (int i = 0; i < juce::jmin (maxLayers, c.getNumChildren()); ++i)
            {
                if (! c.getChild (i).hasType ("Layer")) break;
                auto& l = f.layers[(size_t) i];
                l.sound = soundFromTree (c.getChild (i));
                auto read = [&] (const char* name, auto& all)
                {
                    const auto s = c.getChild (i)[name].toString();
                    for (int k = 0; k < fillCells && k * 7 + 6 < s.length(); ++k)
                    {
                        auto hex = [&] (int from, int n) { return s.substring (k * 7 + from, k * 7 + from + n).getHexValue32(); };
                        all[(size_t) k] = { (juce::uint8) juce::jlimit (0, 127, hex (0, 2)), (juce::uint8) juce::jlimit (1, 8, hex (2, 1)), (juce::int16) hex (4, 3), hex (3, 1) != 0 };
                    }
                };
                read ("cuts", l.cuts);
                if (c.getChild (i).hasProperty ("unshuffled")) { l.unshuffled.resize (fillCells); read ("unshuffled", l.unshuffled); }
            }
        }
    }
    if (p.lanes.empty()) p.lanes = createDefault().lanes;
    p.byMidi = t["onlyOnMidi"];
    if (! t.hasProperty ("onlyOnMidi"))                         // before v1.12.0 each fill had this for itself
    {
        int n = 0;
        for (auto c : t) if (c.hasType ("Fill") && n++ == p.currentFill) p.byMidi = c["byMidi"];
    }
    if (t.hasProperty ("hear_drums"))
    {
        static const char* pages[] = { "drums", "fill", "cymbals", "risers" };
        for (int i = 0; i < numPages; ++i) p.sounds[(size_t) i] = t.getProperty (juce::String ("hear_") + pages[i], true);
    }
    else
    {
        // before v1.10.0 each fill, the cymbals and the risers had a switch of their own. One without any sound was off just because of that.
        int n = 0;
        for (auto c : t)
        {
            if (c.hasType ("Fill")) { if (n++ == p.currentFill && ! p.fill().empty()) p.sounds[1] = c["on"]; }
            else if (c.hasType ("Cymbals") && ! p.corners[0].empty()) p.sounds[2] = c["on"];
            else if (c.hasType ("Risers") && ! p.corners[1].empty()) p.sounds[3] = c["on"];
        }
    }
    return p;
}
