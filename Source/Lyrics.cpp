#include "Lyrics.h"

static bool isSmall (juce::juce_wchar c)
{
    static const juce::String small (juce::CharPointer_UTF8 ("ゃゅょぁぃぅぇぉゎャュョァィゥェォヮ"));
    return small.containsChar (c);
}
static bool isLong (juce::juce_wchar c) { return c == 0x30fc || c == 0xff5e || c == 0x301c || c == '-' || c == '+' || c == 0xff0d || c == '~'; }
static bool isLatin (juce::juce_wchar c) { return c < 0x250 && (juce::CharacterFunctions::isLetterOrDigit (c) || c == '\''); }

juce::StringArray Lyrics::split (const juce::String& text)
{
    juce::StringArray out;
    bool word = false;
    for (auto p = text.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (isLatin (c))
        {
            if (word) out.getReference (out.size() - 1) += c; else out.add (juce::String::charToString (c));
            word = true;
            continue;
        }
        word = false;
        static const juce::String skip (juce::CharPointer_UTF8 (" \t\r\n　、。，．,.!?！？「」『』（）()…♪♡☆\""));
        if (skip.containsChar (c)) continue;
        if (c == nothing[0] || c == '_') out.add ({});
        else if (isLong (c)) out.add (juce::String::charToString (0x30fc));
        else if (isSmall (c) && out.size() > 0 && out[out.size() - 1].length() == 1 && ! isLatin (out[out.size() - 1][0]) && ! isLong (out[out.size() - 1][0]))
            out.getReference (out.size() - 1) += c;
        else out.add (juce::String::charToString (c));
    }
    return out;
}

juce::String Lyrics::join (const juce::StringArray& lyrics)
{
    int n = lyrics.size();
    while (n > 0 && lyrics[n - 1].isEmpty()) --n;
    juce::String out;
    for (int i = 0; i < n; ++i)
    {
        const auto l = lyrics[i].isEmpty() ? nothing : lyrics[i];
        if (out.isNotEmpty() && isLatin (l[0]) && isLatin (out.getLastCharacter())) out << ' ';
        out << l;
    }
    return out;
}

juce::String Lyrics::forVoice (const juce::String& lyric)
{
    if (lyric.isEmpty()) return juce::String::charToString (0x3089);
    juce::String out;
    for (auto p = lyric.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (isLong (c)) out << '+';
        else out << juce::String::charToString (c >= 0x30a1 && c <= 0x30f6 && c != 0x30f4 ? c - 0x60 : c);
    }
    return out;
}

// ----------------------------------------------------------------------------
bool LyricBook::same (const std::vector<Entry>& a, const std::vector<Entry>& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const Entry& x, const Entry& y) { return x.pitch == y.pitch && std::abs (x.ppq - y.ppq) < 0.5; });
}

void LyricBook::carryOver (Take& old, std::vector<Entry>& now)
{
    auto& was = old.notes;
    bool shifted = was.size() == now.size();                // all of them together
    for (size_t i = 0; shifted && i < now.size(); ++i) shifted = std::abs ((now[i].ppq - was[i].ppq) - (now[0].ppq - was[0].ppq)) < 0.5;
    std::vector<char> usedOld (was.size(), 0), done (now.size(), 0);
    auto take = [&] (size_t o, size_t n) { now[n].lyric = was[o].lyric; usedOld[o] = done[n] = 1; };
    if (shifted) for (size_t i = 0; i < now.size(); ++i) take (i, i);
    for (const bool pitchToo : { true, false })             // those that stayed in their place
        for (size_t n = 0, o = 0; n < now.size(); ++n)
        {
            if (done[n]) continue;
            while (o < was.size() && was[o].ppq < now[n].ppq - 0.5) ++o;
            for (size_t k = o; k < was.size() && was[k].ppq < now[n].ppq + 0.5; ++k)
                if (! usedOld[k] && (! pitchToo || was[k].pitch == now[n].pitch)) { take (k, n); break; }
        }
    std::vector<size_t> restOld, restNew;
    for (size_t i = 0; i < was.size(); ++i) if (! usedOld[i]) restOld.push_back (i);
    for (size_t i = 0; i < now.size(); ++i) if (! done[i]) restNew.push_back (i);
    if (restOld.size() == restNew.size())                   // these have been moved
        for (size_t i = 0; i < restOld.size(); ++i) take (restOld[i], restNew[i]);
    for (const auto n : restNew)
    {
        if (done[n]) continue;
        for (auto g = old.gone.begin(); g != old.gone.end(); ++g)
            if (g->pitch == now[n].pitch && std::abs (g->ppq - now[n].ppq) < 0.5) { now[n].lyric = g->lyric; old.gone.erase (g); break; }
    }
    for (size_t i = 0; i < was.size(); ++i) if (! usedOld[i] && was[i].lyric.isNotEmpty()) old.gone.push_back (was[i]);
    if (old.gone.size() > 500) old.gone.erase (old.gone.begin(), old.gone.end() - 500);
}

std::vector<SungNote> LyricBook::place (const TrackReading& reading)
{
    auto& notes = reading.notes;
    std::map<juce::String, std::vector<Entry>> now;
    for (auto& [id, places] : reading.takes)
    {
        auto& list = now[id];
        for (auto& [ppq, pitch] : places) list.push_back ({ ppq, pitch, {} });
        std::sort (list.begin(), list.end(), [] (const Entry& a, const Entry& b) { return a.ppq != b.ppq ? a.ppq < b.ppq : a.pitch < b.pitch; });
    }
    for (auto& [id, list] : now)
    {
        auto known = takes.find (id);
        if (known != takes.end())
        {
            if (same (known->second.notes, list)) continue;
            carryOver (known->second, list);
            known->second.notes = list;
            continue;
        }
        Take fresh { list, {} };
        bool copied = false;
        for (auto& [otherId, other] : takes)                // a copy of an item has a new id and the same notes
            if (same (other.notes, list)) { fresh = other; copied = true; break; }
        if (! copied)                                       // glued: the same times
        {
            for (auto& e : fresh.notes)
            {
                for (auto& n : notes)
                    if (n.take == id && std::abs (n.ppq - e.ppq) < 0.01 && n.pitch == e.pitch)
                        for (auto& l : last) if (l.pitch == n.pitch && std::abs (l.start - n.start) < 0.006) e.lyric = l.lyric;
            }
        }
        takes[id] = fresh;
    }
    std::vector<SungNote> out;
    for (auto& n : notes)
    {
        SungNote s;
        static_cast<TrackNote&> (s) = n;
        for (auto& e : takes[n.take].notes) if (std::abs (e.ppq - n.ppq) < 0.01 && e.pitch == n.pitch) { s.lyric = e.lyric; break; }
        out.push_back (s);
    }
    std::stable_sort (out.begin(), out.end(), [] (const SungNote& a, const SungNote& b) { return a.start < b.start; });
    last.clear();
    for (auto& s : out) last.push_back ({ s.start, s.pitch, s.lyric });
    // one voice: the highest note of a chord, and a note ends where the next one starts
    for (size_t i = 0, sounding = 0; i < out.size(); ++i)
    {
        if (i == 0) continue;
        auto& before = out[sounding];
        if (out[i].start - before.start < 0.015)
        {
            auto& lower = out[i].pitch > before.pitch ? before : out[i];
            lower.hidden = true;
            if (&lower == &before) sounding = i;
            continue;
        }
        before.end = juce::jmin (before.end, out[i].start);
        sounding = i;
    }
    return out;
}

void LyricBook::set (const SungNote& n, const juce::String& lyric)
{
    for (auto& e : takes[n.take].notes) if (std::abs (e.ppq - n.ppq) < 0.01 && e.pitch == n.pitch) e.lyric = lyric;
    for (auto& l : last) if (l.pitch == n.pitch && std::abs (l.start - n.start) < 0.001) l.lyric = lyric;
}

juce::ValueTree LyricBook::save() const
{
    juce::ValueTree all ("Lyrics");
    for (auto& [id, take] : takes)
    {
        // also those without lyrics: they are known, not copies of another one
        juce::ValueTree t ("Take");
        t.setProperty ("id", id, nullptr);
        for (auto& e : take.notes)
            t.appendChild (juce::ValueTree ("N", { { "t", e.ppq }, { "p", e.pitch }, { "l", e.lyric } }), nullptr);
        all.appendChild (t, nullptr);
    }
    return all;
}

void LyricBook::load (const juce::ValueTree& all)
{
    takes.clear();
    last.clear();
    for (const auto& t : all)
    {
        Take take;
        for (const auto& n : t) take.notes.push_back ({ (double) n["t"], (int) n["p"], n["l"].toString() });
        takes[t["id"].toString()] = take;
    }
}

std::vector<std::vector<int>> phrasesOf (const std::vector<SungNote>& notes)
{
    std::vector<std::vector<int>> out;
    double end = -1e9;
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        if (notes[(size_t) i].hidden) continue;
        if (notes[(size_t) i].start - end > 0.2) out.emplace_back();
        out.back().push_back (i);
        end = notes[(size_t) i].end;
    }
    return out;
}
