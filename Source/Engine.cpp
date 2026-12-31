#include "Engine.h"
#include <cmath>

SamplePtr loadSample (juce::AudioFormatManager& fm, const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->sampleRate <= 0.0 || r->lengthInSamples < 2) return {};
    auto s = std::make_shared<Sample>();
    s->rate = r->sampleRate;
    const int n = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 120.0));
    s->audio.setSize (2, n);
    r->read (&s->audio, 0, n, 0, true, true);                   // mono files are copied to both sides
    const float quiet = s->audio.getMagnitude (0, n) * 0.01f;
    s->audible = n;
    while (s->audible > n / 4 && std::abs (s->audio.getSample (0, s->audible - 1)) < quiet && std::abs (s->audio.getSample (1, s->audible - 1)) < quiet) --s->audible;
    return s;
}

static float hermite (const float* d, int n, double pos)
{
    const int i = (int) pos;
    const float f = (float) (pos - i);
    auto at = [&] (int k) { return k >= 0 && k < n ? d[k] : 0.0f; };
    const float a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
    const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
    return ((c3 * f + c2) * f + c1) * f + b;
}

// ---- time stretching --------------------------------------------------------
// Places where a hit starts, found as jumps in level.
static std::vector<int> findOnsets (const juce::AudioBuffer<float>& b, double rate)
{
    const int hop = juce::jmax (1, (int) (rate * 0.004)), n = b.getNumSamples() / hop;
    std::vector<float> e ((size_t) juce::jmax (1, n));
    float prevSample = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        double sum = 1.0e-9;
        for (int k = i * hop; k < (i + 1) * hop; ++k)
        {
            const float m = 0.5f * (b.getSample (0, k) + b.getSample (1, k)), d = m - 0.9f * prevSample;   // highs count more
            prevSample = m;
            sum += d * d;
        }
        e[(size_t) i] = (float) (10.0 * std::log10 (sum / hop));
    }
    float loudest = -90.0f;
    for (auto v : e) loudest = juce::jmax (loudest, v);
    std::vector<int> out { 0 };
    for (int i = 3; i < n; ++i)
    {
        const float before = (e[(size_t) i - 1] + e[(size_t) i - 2] + e[(size_t) i - 3]) / 3.0f;
        if (e[(size_t) i] - before > 7.0f && e[(size_t) i] > loudest - 36.0f)
        {
            const int at = juce::jmax (0, i * hop - hop / 2);
            if (at - out.back() > (int) (rate * 0.04)) out.push_back (at);
        }
    }
    return out;
}

LoopPtr stretchLoop (const Sample& s, int steps, double bpm, double outRate, float semitones, bool reverse)
{
    steps = juce::jmax (1, steps);
    // 1. pitch and sample rate
    const double musical = (double) s.audio.getNumSamples();
    const double speed = s.rate / outRate * std::pow (2.0, semitones / 12.0);
    const int n = juce::jmax (2, (int) (musical / speed));
    juce::AudioBuffer<float> src (2, n);
    for (int c = 0; c < 2; ++c)
    {
        auto* d = s.audio.getReadPointer (c);
        auto* o = src.getWritePointer (c);
        for (int i = 0; i < n; ++i) o[i] = hermite (d, s.audio.getNumSamples(), i * speed);
    }
    if (reverse) src.reverse (0, n);

    // 2. time
    auto out = std::make_shared<StretchedLoop>();
    out->steps = steps;
    out->bpm = bpm;
    const int outLen = juce::jmax (2, juce::roundToInt (steps * 15.0 / bpm * outRate));
    out->audio.setSize (2, outLen);
    const double ratio = (double) outLen / n;
    if (std::abs (ratio - 1.0) < 0.0005)
    {
        out->audio.clear();
        for (int c = 0; c < 2; ++c) out->audio.copyFrom (c, 0, src, c, 0, juce::jmin (n, outLen));
        return out;
    }
    out->audio.clear();
    auto on = findOnsets (src, outRate);
    on.push_back (n);
    const int hop = (int) (outRate * 0.012), search = (int) (outRate * 0.010), attack = (int) (outRate * 0.030), fade = juce::jmax (8, (int) (outRate * 0.0015));
    const float* in[2] = { src.getReadPointer (0), src.getReadPointer (1) };
    float* o[2] = { out->audio.getWritePointer (0), out->audio.getWritePointer (1) };
    for (size_t k = 0; k + 1 < on.size(); ++k)
    {
        const int a = on[k], b = on[k + 1], inLen = b - a;
        const int A = (int) std::llround (a * ratio), B = juce::jmin (outLen, (int) std::llround (b * ratio)), len = B - A;
        if (len <= 0) continue;
        std::vector<float> seg[2] = { std::vector<float> ((size_t) len + (size_t) hop, 0.0f), std::vector<float> ((size_t) len + (size_t) hop, 0.0f) };
        int done = juce::jmin (len, inLen, attack);
        for (int c = 0; c < 2; ++c) std::copy (in[c] + a, in[c] + a + done, seg[c].begin());
        int natural = a + done;                                 // where the source would simply go on
        while (done < len)
        {
            const double want = len > attack ? attack + (double) (done - attack) * juce::jmax (0, inLen - attack) / (len - attack) : done;
            const int hi = b - 2 * hop;                         // never reach into the next hit
            const int centre = juce::jlimit (a, juce::jmax (a, hi), a + (int) want);
            int best = centre; float bestScore = -1.0e9f;
            auto score = [&] (int at)
            {
                float xy = 0.0f, yy = 1.0e-6f;
                for (int i = 0; i < hop; i += 4)
                {
                    if (natural + i >= b || at + i >= b) break;
                    const float x = in[0][natural + i] + in[1][natural + i], y = in[0][at + i] + in[1][at + i];
                    xy += x * y; yy += y * y;
                }
                return xy / std::sqrt (yy);
            };
            const int lo = juce::jmax (a, centre - search), top = juce::jmin (juce::jmax (a, hi), centre + search);
            for (int at = lo; at <= top; at += 4) if (const float v = score (at); v > bestScore) { bestScore = v; best = at; }
            for (int at = juce::jmax (lo, best - 3), e = juce::jmin (top, best + 3); at <= e; ++at) if (const float v = score (at); v > bestScore) { bestScore = v; best = at; }
            // crossfade from the natural continuation into the new place
            const int xf = juce::jmin (hop, len - done);
            for (int i = 0; i < xf; ++i)
            {
                const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) hop);
                for (int c = 0; c < 2; ++c)
                    seg[c][(size_t) (done + i)] = (natural + i < b ? in[c][natural + i] : 0.0f) * (1.0f - w) + (best + i < b ? in[c][best + i] : 0.0f) * w;
            }
            done += xf;
            natural = best + xf;
        }
        for (int i = 0; i < len; ++i)
        {
            const float up = k == 0 ? 1.0f : juce::jmin (1.0f, (float) (i + 1) / (float) fade), down = juce::jmin (1.0f, (float) (len - i) / (float) fade);
            for (int c = 0; c < 2; ++c) o[c][A + i] = seg[c][(size_t) i] * up * down;
        }
    }
    return out;
}

// ---- sequence ---------------------------------------------------------------
bool Snapshot::audible (int lane) const
{
    bool solo = false;                                          // among the drums, or among the layers of the fill
    if (isCorner (lane)) for (auto& a : project.corners[(size_t) cornerOf (lane)].rows) solo = solo || a.sound.solo;
    else if (isLayer (lane)) for (auto& l : project.fill().layers) solo = solo || l.sound.solo;
    else for (auto& l : project.lanes) solo = solo || l.solo;
    auto& l = project.at (lane);
    return ! l.mute && (! solo || l.solo);
}

bool soundOfNote (const Snapshot& s, int channel, int note, int& lane, int& slice)
{
    const auto& lanes = s.project.lanes;
    const int n = (int) lanes.size();
    lane = slice = -1;
    for (int i = 0; i < n; ++i)                                 // (as made by v1.2.1 or older)
        if (lanes[(size_t) i].loop && s.project.loopChannel (i) == channel) { lane = i; slice = note - firstNote; }
    if (lane >= 0) return slice >= 0;
    int lastLoopChannel = 1;
    for (int i = 0; i < n; ++i) if (lanes[(size_t) i].loop) lastLoopChannel = s.loopSpot (i).channel;
    for (int i = 0; i < n; ++i)
    {
        if (! lanes[(size_t) i].loop) continue;
        // (a keyboard may send on any channel; without loops on it, it means channel 1)
        const auto spot = s.loopSpot (i);
        const int k = note - spot.note;
        if (k >= 0 && k < spot.size && (spot.channel == channel || (spot.channel == 1 && channel > lastLoopChannel))) { lane = i; slice = k; }
    }
    if (lane < 0) lane = note - firstNote;
    return lane >= 0 && lane < n;
}

Snapshot::LoopSpot Snapshot::loopSpot (int lane) const
{
    LoopSpot spot;
    int used = 0;
    for (int i = 0; i < (int) project.lanes.size(); ++i)
    {
        if (! project.lanes[(size_t) i].loop) continue;
        // one and two bars take the same room, so changing the sound seldom moves the loops above it
        spot.size = loops[(size_t) i] != nullptr && loops[(size_t) i]->steps > 32 ? 64 : 32;
        if (used + spot.size > loopNotes) { ++spot.channel; used = 0; }
        spot.note = firstLoopNote + used;
        if (i == lane) break;
        used += spot.size;
    }
    return spot;
}

void collectHits (const Project& p, int step, std::vector<Hit>& out)
{
    const auto& pat = p.pattern();
    for (int lane = 0; lane < (int) p.lanes.size(); ++lane)
    {
        const auto& st = pat.steps[(size_t) lane][(size_t) step];
        if (st.vel == 0) continue;
        const bool loop = p.lanes[(size_t) lane].loop;
        // swing moves every second 16th by up to a third of a step (= triplets); loops keep their own feel
        const double swing = ! loop && step % 2 == 1 ? p.swing / 3.0 : 0.0;
        const int n = juce::jmax (1, (int) st.roll);
        for (int r = 0; r < n; ++r)
            out.push_back ({ (step + swing + (double) r / n * (1.0 - swing)) * 0.25, 0.25 / n * (1.0 - swing), lane, st.vel, loop ? step : -1 });
    }
}

void collectCuts (const Project& p, int cell, std::vector<Hit>& out)
{
    const auto& f = p.fill();
    for (int i = 0; i < maxLayers; ++i)
    {
        const auto& l = f.layers[(size_t) i];
        const auto& c = l.cuts[(size_t) cell];
        if (c.vel == 0 || l.sound.path.isEmpty() || cell % f.grid != 0) continue;
        const int n = juce::jmax (1, (int) c.roll);
        // the same swing as the drums, for parts of a phrase too: every part then begins anew, or they would run on into each other
        // With steps of an 8th it is every second 8th that comes late
        const double step = f.grid * 0.25, swing = cell / f.grid % 2 == 1 ? p.swing / 3.0 : 0.0;
        // what comes before a late one ends a few ms early: a hit in the phrase often starts just ahead of its step, and would be heard twice
        const double less = cell / f.grid % 2 == 0 && l.sound.loop ? 1.0 - juce::jmin (0.05 / f.grid, (double) p.swing) : 1.0;
        const double begin = swing * step;
        double room = 0.0;
        if (f.fade > 0.0f && ! l.sound.loop)
            for (int k = cell + f.grid; k < fillCells && room <= 0.0; k += f.grid)
                if (l.cuts[(size_t) k].vel > 0) room = (k - cell) * 0.25 + (k / f.grid % 2 == 1 ? p.swing / 3.0 * step : 0.0) - begin;
        const double every = step / n * (1.0 - swing);
        for (int r = 0; r < n; ++r)
            out.push_back ({ (swing + (double) r / n * (1.0 - swing)) * step, step / n * (1.0 - swing) * less, firstLayer + i, c.vel, l.sound.loop ? (int) c.part : -1, c.back, n > 1 || p.swing > 0.0f || f.fade > 0.0f, -1.0, f.fade, r + 1 < n ? every : juce::jmax (0.0, room - r * every) });
    }
}

double shotSeconds (const Snapshot& s, int slot)
{
    const auto& smp = s.samples[(size_t) slot];
    if (smp == nullptr) return 0.0;
    const auto& l = s.project.at (slot);
    return juce::jmin ((1.0 - l.start) * smp->audio.getNumSamples() / smp->rate / std::pow (2.0, l.pitch / 12.0), lengthToSeconds (l.length));
}

Rise riseOf (const Snapshot& s, int slot)
{
    const auto& smp = s.samples[(size_t) slot];
    if (smp == nullptr) return {};
    const auto& l = s.project.at (slot);
    const double n = smp->audio.getNumSamples(), perSecond = smp->rate * std::pow (2.0, l.pitch / 12.0), most = lengthToSeconds (l.length) * perSecond;
    Rise r { l.start * n, n, 0.0 };
    if (l.reverse) r.to = juce::jmin (n, r.from + most);
    else
    {
        if (smp->audible > r.from) r.to = smp->audible;
        r.from = juce::jmax (r.from, r.to - most);
    }
    r.seconds = juce::jmax (0.0, r.to - r.from) / perSecond;
    return r;
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate;
    hits.reserve (maxSlots * 8 * 4);
    reset();
}

void Engine::reset()
{
    for (auto& v : voices) v = {};
    expectedPpq = -1.0;
    wasPlaying = false;
}

Engine::Voice& Engine::freeVoice()
{
    Voice* oldest = &voices[0];
    for (auto& v : voices)
    {
        if (! v.active) return v;
        if (v.age < oldest->age) oldest = &v;
    }
    return *oldest;
}

void Engine::releaseLane (int lane, int offset)
{
    juce::ignoreUnused (offset);                                // render() has already run up to this point
    for (auto& v : voices)
        if (v.active && v.lane == lane) { v.releasing = true; v.target = 0.0f; v.slope = (float) (1.0 / (0.003 * sr)); }
}

static void setPan (float dB, float pan, float vel, float& l, float& r)
{
    const float g = juce::Decibels::decibelsToGain (dB, -60.0f) * vel;
    l = g * juce::jmin (1.0f, 1.0f - pan);
    r = g * juce::jmin (1.0f, 1.0f + pan);
}

void Engine::playShot (const Snapshot& s, int lane, float vel, int offset, bool back, float fade, double room, double skip)
{
    const auto& l = s.project.at (lane);
    const auto& smp = s.samples[(size_t) lane];
    if (smp == nullptr) return;
    releaseLane (lane, offset);
    if (l.kind == Kind::hat)                                    // a closed hat stops the open ones
        for (int i = 0; i < (int) s.project.lanes.size(); ++i)
            if (s.project.lanes[(size_t) i].kind == Kind::openHat && ! s.project.lanes[(size_t) i].loop) releaseLane (i, offset);
    auto& v = freeVoice();
    v = {};
    v.active = true; v.lane = lane; v.sample = smp; v.age = ++counter;
    const double n = smp->audio.getNumSamples();
    v.rate = smp->rate / sr * std::pow (2.0, l.pitch / 12.0);
    v.reverse = l.reverse != back;
    v.pos = l.start * n;
    v.end = n;
    const double full = (v.end - v.pos) / v.rate;
    v.length = juce::jmin (full, lengthToSeconds (l.length) * sr);
    if (v.reverse) v.end = juce::jmin (n, v.pos + v.length * v.rate);
    setPan (l.volume, l.pan, vel, v.left, v.right);
    if (fade > 0.0f)
    {
        v.stop = room > 0.0 ? juce::jmin (v.length, room * 60.0 / bpmNow * sr) : v.length;
        v.fade = v.stop * fade;
    }
    if (skip > 0.0) v.played = skip * sr;
    v.gain = l.start > 0.0f || skip > 0.0 || v.reverse ? 0.0f : 1.0f;         // untouched starts keep their full attack
    v.slope = (float) (1.0 / (0.001 * sr));
    hitCounter[(size_t) lane].fetch_add (1, std::memory_order_relaxed);
}

void Engine::playRise (const Snapshot& s, int slot, float vel, double skip)
{
    const auto& smp = s.samples[(size_t) slot];
    const auto r = riseOf (s, slot);
    if (smp == nullptr || r.seconds - skip < 0.002) return;
    releaseLane (slot, 0);
    const auto& l = s.project.at (slot);
    auto& v = freeVoice();
    v = {};
    v.active = v.rise = true; v.lane = slot; v.sample = smp; v.age = ++counter;
    v.rate = smp->rate / sr * std::pow (2.0, l.pitch / 12.0);
    v.reverse = l.reverse;
    v.pos = r.from; v.end = r.to;
    v.played = skip * sr;
    v.length = r.seconds * sr;
    setPan (l.volume, l.pan, vel, v.left, v.right);
    v.slope = (float) (1.0 / (0.004 * sr));
    hitCounter[(size_t) slot].fetch_add (1, std::memory_order_relaxed);
}

void Engine::playSlice (const Snapshot& s, int lane, int slice, float vel, double steps, double samplesPerStep, int offset, bool retrigger, bool back, float fade)
{
    const auto& l = s.project.at (lane);
    const auto& lp = s.loops[(size_t) lane];
    if (lp == nullptr) return;
    const double perStep = (double) lp->audio.getNumSamples() / lp->steps;
    const int first = juce::roundToInt (l.start * lp->steps);
    const double at = ((slice + first) % lp->steps) * perStep;
    float left, right;
    setPan (l.volume, l.pan, vel, left, right);
    const double gate = juce::jmin (steps, l.length >= 0.999f ? 1.0e9 : lengthToSeconds (l.length) * sr / samplesPerStep) * samplesPerStep;
    hitCounter[(size_t) lane].fetch_add (1, std::memory_order_relaxed);
    if (! retrigger && ! back && l.length >= 0.999f)
        for (auto& v : voices)
            if (v.active && v.isLoop && v.lane == lane && ! v.releasing && v.rate > 0.0 && v.loop == lp)
            {
                double gap = std::abs (v.pos - at);
                gap = juce::jmin (gap, lp->audio.getNumSamples() - gap);
                if (gap < 0.008 * sr)                            // the slice that follows: play on without a seam
                {
                    v.gate = gate; v.hold = false; v.target = 1.0f; v.left = left; v.right = right;
                    v.rate = perStep / samplesPerStep;
                    return;
                }
            }
    releaseLane (lane, offset);
    auto& v = freeVoice();
    v = {};
    v.active = v.isLoop = true; v.lane = lane; v.loop = lp; v.age = ++counter;
    v.pos = at;
    v.rate = perStep / samplesPerStep;                          // 1 unless the tempo has just changed
    if (back) { v.pos = std::fmod (at + gate * v.rate, (double) lp->audio.getNumSamples()); v.rate = -v.rate; }
    v.left = left; v.right = right;
    v.gate = gate;
    v.fade = gate * fade;
    v.gain = 0.0f;
    v.slope = (float) (1.0 / (0.0015 * sr));
}

void Engine::preview (SamplePtr smp)
{
    releaseLane (maxLanes, 0);
    if (smp == nullptr) return;
    auto& v = freeVoice();
    v = {};
    v.active = true; v.lane = maxLanes; v.sample = smp; v.age = ++counter;
    v.rate = smp->rate / sr;
    v.end = smp->audio.getNumSamples();
    v.length = v.end / v.rate;
    v.gain = 1.0f;
    v.slope = (float) (1.0 / (0.003 * sr));
}

void Engine::previewLane (const Snapshot& s, int lane, int cell)
{
    if (! s.project.has (lane)) return;
    const double perStep = 15.0 / bpmNow * sr;
    if (isLayer (lane) && cell >= 0)
    {
        const auto& c = s.project.fill().layers[(size_t) (lane - firstLayer)].cuts[(size_t) cell];
        const float vel = c.vel > 0 ? (float) c.vel / 127.0f : 1.0f;                   // as loud as in the fill
        if (s.project.at (lane).loop) playSlice (s, lane, c.part, vel, (double) s.project.fill().grid, perStep, 0, true, c.back, s.project.fill().fade);
        else playShot (s, lane, vel, 0, c.back, s.project.fill().fade);
        return;
    }
    if (isCorner (lane))
    {
        const auto& steps = s.project.corners[(size_t) cornerOf (lane)].rows[(size_t) rowOf (lane)].steps;
        const float vel = cell >= 0 && steps[(size_t) cell] > 0 ? (float) steps[(size_t) cell] / 127.0f : 100.0f / 127.0f;
        if (cornerOf (lane) == 1) playRise (s, lane, vel, 0.0); else playShot (s, lane, vel, 0);
        return;
    }
    if (s.project.at (lane).loop)
    {
        if (auto& lp = s.loops[(size_t) lane]) playSlice (s, lane, 0, 1.0f, juce::jmin (isLayer (lane) ? 32 : 16, lp->steps), perStep, 0, true);
    }
    else playShot (s, lane, 1.0f, 0);
}


void Engine::fadeAll()
{
    for (auto& v : voices) if (v.active && ! v.releasing && (v.isLoop ? v.gain < 0.6f : v.played < 0.001 * sr)) v.active = false;     // only just begun, by a rounding error: as if it had not
    for (auto& v : voices)
        if (v.active) { v.releasing = true; v.target = 0.0f; v.slope = (float) (1.0 / (0.005 * sr)); if (v.isLoop) v.hold = v.rate > 0.0; }
}

void Engine::render (juce::AudioBuffer<float>& out, int from, int to)
{
    float* L = out.getWritePointer (0);
    float* R = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;
    for (auto& v : voices)
    {
        if (! v.active) continue;
        const auto& audio = v.isLoop ? v.loop->audio : v.sample->audio;
        const float* l = audio.getReadPointer (0);
        const float* r = audio.getReadPointer (1);
        const int n = audio.getNumSamples();
        for (int i = from; i < to; ++i)
        {
            if (v.isLoop)
            {
                if (v.gate <= 0.0) { v.target = 0.0f; v.hold = v.rate > 0.0; }
                v.gate -= 1.0;
            }
            const double left = v.isLoop ? v.gate : v.stop - v.played;     // of a cut that fades out
            const float down = v.fade <= 0.0 || left >= v.fade ? 1.0f : left <= 0.0 ? 0.0f : (float) fadeCurve (left / v.fade);
            if (v.gain < v.target) v.gain = juce::jmin (v.target, v.gain + v.slope);
            else if (v.gain > v.target) v.gain = juce::jmax (v.target, v.gain - v.slope);
            float g = v.gain * down;
            if (v.gain <= 0.0f && v.target <= 0.0f) { v.active = false; break; }
            double at = v.pos;
            if (! v.isLoop)
            {
                if (v.played >= v.length || (v.fade > 0.0 && left <= 0.0)) { v.active = false; break; }
                // the last 60 % of a shortened sound fades out; the end of a whole file only gets a tiny fade
                const double fade = v.rise ? juce::jmin (v.length, 0.003 * sr) : v.length * v.rate < (v.end - v.pos) - 1.0 || v.reverse ? v.length * 0.6 : juce::jmin (v.length, 0.002 * sr);
                const double rest = v.length - v.played;
                if (rest < fade) { const auto x = (float) (rest / fade); g = juce::jmin (g, v.gain * x * x * (3.0f - 2.0f * x)); }      // (the one that is further down)
                at = v.reverse ? v.end - 1.0 - v.played * v.rate : v.pos + v.played * v.rate;
                v.played += 1.0;
            }
            else if (v.hold) at = juce::jmax (0.0, v.pos - 4.0 * v.rate);      // (the end may be a sample or two late)
            L[i] += hermite (l, n, juce::jmax (0.0, at)) * g * v.left;
            if (R != nullptr) R[i] += hermite (r, n, juce::jmax (0.0, at)) * g * v.right;
            if (v.isLoop && ! v.hold)
            {
                v.pos += v.rate;
                if (v.pos >= n) v.pos -= n; else if (v.pos < 0.0) v.pos += n;
            }
        }
        if (! v.active) { v.sample.reset(); v.loop.reset(); }   // never the last owner, see SpliceDrumPadProcessor::keepAlive
    }
}

int Engine::fillCell (const Fill& f, const Transport& t, double ppq)
{
    if (t.endLine < 0.0) return f.cellAt ((juce::int64) std::floor (ppq * 4.0 + 1.0e-6) + t.fillShift, t.every);
    const auto at = (int) std::floor ((ppq - t.endLine) * 4.0 + 1.0e-6) + fillCells;
    return at >= f.firstCell() && at < fillCells ? at : -1;
}

void Engine::process (juce::AudioBuffer<float>& out, int numSamples, const Snapshot& s, const Transport& t, const juce::MidiBuffer* midi)
{
    const auto& p = s.project;
    bpmNow = t.bpm;
    const double perStep = 15.0 / t.bpm * sr, ppqPerSample = t.bpm / 60.0 / sr;
    int at = 0;
    auto renderTo = [&] (int to) { to = juce::jlimit (at, numSamples, to); if (to > at) render (out, at, to); at = to; };

    struct Event { int offset; Hit hit; };
    std::array<Event, 512> events; size_t num = 0;
    const auto& fill = p.fill();
    const int quietFrom = fill.firstPlaying();
    if (! t.playing) { for (auto& c : shownCell) c = -1; }
    double start = t.ppq;                                       // of this block
    if (wasPlaying && ! t.playing) fadeAll();
    if (hadDrums && ! t.drums) for (int i = 0; i < maxLanes; ++i) releaseLane (i, 0);
    hadDrums = t.drums;
    if (hadFill && ! t.fill) for (int i = 0; i < maxLayers; ++i) releaseLane (firstLayer + i, 0);
    hadFill = t.fill;
    for (int c = 0; c < numCorners; ++c)
    {
        if (hadCorners[(size_t) c] && ! t.corners[(size_t) c]) for (int i = 0; i < maxRows; ++i) releaseLane (cornerSlot (c, i), 0);
        hadCorners[(size_t) c] = t.corners[(size_t) c];
    }
    if (t.playing)
    {
        // Host positions carry rounding errors; go on from our own count unless the host really jumped.
        double from = t.ppq;
        const bool goesOn = wasPlaying && std::abs (from - expectedPpq) < 0.002;
        if (wasPlaying && std::abs (from - expectedPpq) < 0.002) from = expectedPpq;
        else if (wasPlaying) fadeAll();
        const double to = from + numSamples * ppqPerSample;
        const int steps = p.pattern().numSteps();
        const double patLen = steps * 0.25;
        // cymbals and risers: how often, and whether they go by the fill
        const auto follows = [&] (int c) { return t.cornerEvery == 0 && p.corners[(size_t) c].withFill; };
        const auto period = [&] (int c) { return (juce::int64) 16 * (t.cornerEvery > 0 ? t.cornerEvery : follows (c) ? (t.every > 0 ? t.every : fill.every) : p.corners[(size_t) c].every); };
        const auto cornerCell = [&] (int c, juce::int64 k)      // -1: not in that bar
        {
            if (c == 1 && t.endLine >= 0.0)
            {
                const auto at = (int) std::floor (((double) k * 0.25 - t.endLine) * 4.0 + 1.0e-6) + cornerCells;
                return at >= 0 && at < cornerCells ? at : -1;
            }
            const auto n = period (c);
            if (follows (c) && t.endLine >= 0.0) return t.afterFill && k >= 0 && k < cornerCells ? (int) k : -1;
            if (follows (c)) k += t.fillShift;
            if (c == 1) return k < 0 || k % n < n - cornerCells ? -1 : (int) (k % n - (n - cornerCells));
            const auto at = k < (follows (c) ? n : 0) ? -1 : k % n;
            return at >= 0 && at < cornerCells ? (int) at : -1;
        };
        for (auto k = (juce::int64) std::floor (from * 4.0) - 1; k <= (juce::int64) std::floor (to * 4.0); ++k)
        {
            auto add = [&] (double offset)
            {
                for (auto& h : hits)
                {
                    const double when = offset + h.ppq;
                    if (when < from - 1.0e-9 || when >= to - 1.0e-9 || ! s.audible (h.lane) || num >= events.size()) continue;
                    events[num++] = { juce::jlimit (0, numSamples - 1, (int) ((when - from) / ppqPerSample)), h };
                }
            };
            const double grid = (double) k * 0.25;
            if (grid >= from - 1.0e-9 && grid < to - 1.0e-9)
            {
                if (const int c = t.corners[0] ? cornerCell (0, k) : -1; c >= 0)
                {
                    hits.clear();
                    for (int i = 0; i < maxRows; ++i)
                        if (const auto& a = p.corners[0].rows[(size_t) i]; a.steps[(size_t) c] > 0 && a.sound.path.isNotEmpty()) hits.push_back ({ 0.0, 0.25, cornerSlot (0, i), a.steps[(size_t) c], -1 });
                    add (grid);
                }
            }
            const int cell = ! t.fill ? -1 : fillCell (fill, t, (double) k * 0.25);
            if (t.pattern && t.drums && (cell < quietFrom || ! fill.stopDrums))
            {
                const auto cycle = (juce::int64) std::floor ((double) k / steps);
                hits.clear();
                collectHits (p, (int) (k - cycle * steps), hits);
                add (cycle * patLen);
            }
            if (cell >= 0 && t.endLine < 0.0)
            {
                hits.clear();
                collectCuts (p, cell, hits);
                add ((double) k * 0.25);
            }
        }
        if (t.fill && t.endLine >= 0.0)
        {
            // the fill up to that line, which may be anywhere
            const double base = t.endLine - fillCells * 0.25;
            const auto add = [&] (const Hit& h, double when)
            {
                if (s.audible (h.lane) && num < events.size()) events[num++] = { juce::jlimit (0, numSamples - 1, (int) ((when - from) / ppqPerSample)), h };
            };
            for (int c = juce::jmax (fill.firstCell(), (int) std::floor ((from - base) * 4.0) - 2); c < fillCells && base + c * 0.25 < to; ++c)
            {
                hits.clear();
                collectCuts (p, c, hits);
                for (auto& h : hits) if (const double when = base + c * 0.25 + h.ppq; when >= from - 1.0e-9 && when < to - 1.0e-9) add (h, when);
            }
            // a hit that is not cut up and began before the note: from its middle
            for (int i = 0; ! goesOn && i < maxLayers; ++i)
            {
                const auto& l = fill.layers[(size_t) i];
                int only = -1, n = 0;
                for (int c = fill.firstCell(); c < fillCells; ++c) if (l.cuts[(size_t) c].vel > 0) { only = c; ++n; }
                if (n != 1 || l.sound.loop) continue;
                hits.clear();
                collectCuts (p, only, hits);
                for (auto h : hits)
                    if (const double when = base + only * 0.25 + h.ppq; h.lane == firstLayer + i && ! h.retrigger && when < from - 1.0e-9) { h.skip = (from - when) * 60.0 / t.bpm; add (h, from); }
            }
        }
        // risers: they begin so that they end on their step. Played from the middle: at the place where they would be.
        for (int i = 0; t.corners[1] && i < maxRows; ++i)
        {
            const int slot = cornerSlot (1, i);
            const double seconds = s.audible (slot) ? riseOf (s, slot).seconds : 0.0, perSecond = t.bpm / 60.0;
            if (seconds <= 0.0) continue;
            // (where the fill is further on, so are they)
            const double shift = follows (1) ? t.fillShift * 0.25 : 0.0, now = from + shift, until = to + shift;
            for (int c = 0; c < cornerCells; ++c)
            {
                const int vel = p.corners[1].rows[(size_t) i].steps[(size_t) c];
                if (vel == 0) continue;
                auto put = [&] (double when, double end)
                {
                    if (num < events.size() && end - when > 1.0e-6)
                        events[num++] = { juce::jlimit (0, numSamples - 1, (int) ((when - now) / ppqPerSample)), { 0.0, 0.0, slot, vel, -1, false, false, juce::jmax (0.0, seconds - (end - when) / perSecond) } };
                };
                const double after = riseEnd (c);               // the bar line, or before it
                if (t.endLine >= 0.0)
                {
                    const double end = t.endLine + after, begin = end - seconds * perSecond;
                    if (begin >= from - 1.0e-9 && begin < to - 1.0e-9) put (begin + shift, end + shift);
                    else if (! (goesOn && riseOn) && begin < from && end > from) put (now, end + shift);
                    continue;
                }
                const double every = (double) period (1) * 0.25, takes = juce::jmin (every, seconds * perSecond), first = follows (1) ? every + after : 1.0e-6;
                double end = (std::floor ((now - after) / every + 1.0e-9) + 1.0) * every + after;
                if (! (goesOn && riseOn) && end >= first && end - takes < now) put (now, end);
                for (; end - takes < until - 1.0e-9; end += every) if (end >= first && end - takes >= now - 1.0e-9) put (end - takes, end);
            }
        }
        riseOn = t.corners[1];
        for (int c = 0; c < numCorners; ++c) shownCell[(size_t) c] = t.corners[(size_t) c] ? cornerCell (c, (juce::int64) std::floor (to * 4.0 - 1.0e-6)) : -1;
        expectedPpq = to;
        start = from;
        std::stable_sort (events.begin(), events.begin() + (std::ptrdiff_t) num, [] (const Event& a, const Event& b) { return a.offset < b.offset; });
    }
    wasPlaying = t.playing;

    size_t next = 0;
    auto sequence = [&] (int until)                             // everything the pattern plays up to and including this sample
    {
        for (; next < num && events[next].offset <= until; ++next)
        {
            const auto& h = events[next].hit;
            if (events[next].offset > t.lastHit) continue;
            renderTo (events[next].offset);
            if (h.skip >= 0.0 && ! isLayer (h.lane)) playRise (s, h.lane, (float) h.vel / 127.0f, h.skip);
            else if (h.slice < 0) playShot (s, h.lane, (float) h.vel / 127.0f, at, h.back, h.fade, h.room, juce::jmax (0.0, h.skip));
            else playSlice (s, h.lane, h.slice, (float) h.vel / 127.0f, h.length * 4.0, perStep, at, h.retrigger || h.length < 0.249, h.back, h.fade);
        }
    };
    if (midi != nullptr)
        for (const auto meta : *midi)
        {
            const auto m = meta.getMessage();
            const int pos = juce::jlimit (0, juce::jmax (0, numSamples - 1), meta.samplePosition);
            sequence (pos);
            renderTo (pos);
            if (m.isAllNotesOff() || m.isAllSoundOff()) { fadeAll(); continue; }
            if (! m.isNoteOnOrOff()) continue;
            if (m.isNoteOn() && ! t.drums) continue;
            // The fill also takes the place of a pattern that sits in the DAW as MIDI. (Notes may come a hair early: those belong to the bar line.)
            if (m.isNoteOn() && t.playing && t.fill && fill.stopDrums && fillCell (fill, t, start + pos * ppqPerSample + 0.01) >= quietFrom) continue;
            int note = -1, slice = -1;
            if (! soundOfNote (s, m.getChannel(), m.getNoteNumber(), note, slice)) continue;
            if (slice >= 0)
            {
                // one slice; repeated notes on the same slice cut it, the following slice continues it
                if (m.isNoteOn() && s.audible (note)) playSlice (s, note, slice, m.getFloatVelocity(), 1.0, perStep, at, false);
                continue;
            }
            const bool loop = p.lanes[(size_t) note].loop;
            if (m.isNoteOn() && s.audible (note))
            {
                if (loop) playSlice (s, note, 0, m.getFloatVelocity(), 1.0e6, perStep, at, true);
                else playShot (s, note, m.getFloatVelocity(), at);
            }
            else if (m.isNoteOff() && loop) releaseLane (note, at);
        }
    sequence (numSamples);
    renderTo (numSamples);
}

// ---- export -----------------------------------------------------------------
static bool renderSpan (const Snapshot& s, double sampleRate, Engine::Transport t, int steps, juce::AudioBuffer<float>& out)
{
    const int total = juce::roundToInt (steps * 15.0 / t.bpm * sampleRate);
    out.setSize (2, total);
    out.clear();
    Engine e;
    e.prepare (sampleRate);
    const double from = t.ppq;
    for (int i = 0; i < total;)
    {
        const int n = juce::jmin (512, total - i);
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, i, n);
        t.ppq = from + i * t.bpm / 60.0 / sampleRate;
        e.process (part, n, s, t);
        i += n;
    }
    out.applyGain (juce::Decibels::decibelsToGain (s.project.master, -60.0f));
    const int fade = juce::jmin (total, (int) (sampleRate * 0.003));
    out.applyGainRamp (total - fade, fade, 1.0f, 0.0f);
    return out.getMagnitude (0, total) > 0.0f;
}

bool renderPattern (const Snapshot& s, double bpm, double sampleRate, int onlyLane, juce::AudioBuffer<float>& out)
{
    auto copy = s;
    if (onlyLane >= 0)
        for (int i = 0; i < (int) copy.project.lanes.size(); ++i)
        {
            auto& l = copy.project.lanes[(size_t) i];
            if (i == onlyLane) { l.mute = ! s.audible (i); l.solo = false; }
            else { l.mute = true; l.solo = false; }
        }
    return renderSpan (copy, sampleRate, { true, 0.0, bpm }, copy.project.pattern().numSteps(), out);
}

bool renderFill (const Snapshot& s, double bpm, double sampleRate, int onlyLayer, juce::AudioBuffer<float>& out)
{
    auto copy = s;
    auto& f = copy.project.fill();
    if (onlyLayer >= 0)
        for (int i = 0; i < maxLayers; ++i) { auto& l = f.layers[(size_t) i].sound; l.mute = i != onlyLayer || ! s.audible (firstLayer + i); l.solo = false; }
    return renderSpan (copy, sampleRate, { true, f.every * 4.0 - f.length * 0.25, bpm, false, true }, f.length, out);
}

int barsBefore (const Snapshot& s, double bpm, int corner)
{
    double beats = 0.0;
    for (int i = 0; corner == 1 && i < maxRows; ++i)
        for (int c = 0; c < cornerCells; ++c)
            if (s.project.corners[1].rows[(size_t) i].steps[(size_t) c] > 0 && s.audible (cornerSlot (1, i))) beats = juce::jmax (beats, riseOf (s, cornerSlot (1, i)).seconds * bpm / 60.0 - riseEnd (c));
    return juce::jmin (64, (int) std::ceil (beats / 4.0 - 0.001));
}

bool renderCorner (const Snapshot& s, double bpm, double sampleRate, int corner, int onlyRow, juce::AudioBuffer<float>& out)
{
    auto copy = s;
    auto& k = copy.project.corners[(size_t) corner];
    if (onlyRow >= 0)
        for (int i = 0; i < maxRows; ++i) { auto& l = k.rows[(size_t) i].sound; l.mute = i != onlyRow || ! s.audible (cornerSlot (corner, i)); l.solo = false; }
    double beats = 0.0;                                         // after the bar line
    for (int i = 0; i < maxRows; ++i)
        for (int c = 0; c < cornerCells; ++c)
            if (k.rows[(size_t) i].steps[(size_t) c] > 0 && copy.audible (cornerSlot (corner, i)) && copy.samples[(size_t) cornerSlot (corner, i)] != nullptr)
                beats = juce::jmax (beats, corner == 1 ? 0.0 : c * 0.25 + shotSeconds (copy, cornerSlot (corner, i)) * bpm / 60.0);
    const int before = barsBefore (s, bpm, corner);
    Engine::Transport t { true, 256.0 - before * 4.0, bpm, false, false, false };
    t.corners[(size_t) corner] = true;
    t.cornerEvery = 64;                                         // (only once)
    const int steps = before * 16 + juce::jmin (512, (int) std::ceil (beats * 4.0 - 0.001));
    return steps > 0 && renderSpan (copy, sampleRate, t, steps, out);
}

bool renderPhrase (const Snapshot& s, double bpm, double sampleRate, juce::AudioBuffer<float>& out)
{
    return renderSpan (s, sampleRate, { true, 0.0, bpm, true, true }, s.project.fill().every * 16, out);
}

static std::vector<Clip> clipsOf (const Snapshot&, double bpm, std::vector<Hit>);

std::vector<std::pair<double, double>> spansOf (const std::vector<DawNote>& notes)
{
    std::vector<std::pair<double, double>> spans;
    for (auto& n : notes)
    {
        const double end = n.ppq + n.length;
        if (! spans.empty() && n.ppq - spans.back().first < chordTime) { spans.back().second = juce::jmax (spans.back().second, end); continue; }
        const double held = spans.empty() ? 0.0 : spans.back().second;
        if (! spans.empty()) spans.back().second = juce::jmin (held, n.ppq);
        spans.push_back ({ n.ppq, held > n.ppq ? juce::jmax (held, end) : end });
    }
    return spans;
}

std::vector<Clip> collectClips (const Snapshot& s, double bpm, const std::vector<DawNote>& notes)
{
    const auto& p = s.project;
    const auto& fill = p.fill();
    const int quietFrom = fill.firstPlaying();
    const bool fillPlays = p.sounds[1] && fill.stopDrums;
    std::vector<Hit> hits;
    if (p.byMidi)
    {
        // then they do not play single sounds: the pattern runs from the start of each to its end
        const auto spans = spansOf (notes);
        std::vector<Clip> out;
        for (auto& x : spans)
        {
            hits.clear();
            const double length = x.second - x.first;
            for (int k = 0; k * 0.25 < length - 1.0e-6; ++k)
            {
                if (fillPlays && k * 0.25 - length + 1.0e-6 >= (quietFrom - fillCells) * 0.25) continue;
                const auto n = hits.size();
                collectHits (p, k % p.pattern().numSteps(), hits);
                for (auto i = n; i < hits.size(); ++i) hits[i].ppq += (k - k % p.pattern().numSteps()) * 0.25;
            }
            for (auto c : clipsOf (s, bpm, hits))
            {
                const double left = (length - c.ppq) * 60.0 / bpm;
                if (left <= 0.0005) continue;
                if (c.seconds > left) { c.seconds = left; c.cut = true; }
                c.ppq += x.first;
                out.push_back (c);
            }
        }
        return out;
    }
    for (auto& n : notes)
    {
        int lane, slice;
        if (! soundOfNote (s, n.channel, n.note, lane, slice)) continue;
        if (fillPlays && fill.cellAt ((juce::int64) std::floor ((n.ppq + 0.01) * 4.0)) >= quietFrom) continue;
        if (slice >= 0) hits.push_back ({ n.ppq, 0.25, lane, n.vel, slice });
        else if (p.lanes[(size_t) lane].loop) hits.push_back ({ n.ppq, n.length, lane, n.vel, 0, false, true });     // the loop from its start, as long as the note
        else hits.push_back ({ n.ppq, n.length, lane, n.vel, -1 });
    }
    return clipsOf (s, bpm, std::move (hits));
}

std::vector<Clip> collectClips (const Snapshot& s, double bpm, int page)
{
    const auto& p = s.project;
    std::vector<Hit> hits;
    const bool onlyFill = page == 1;
    const int steps = page >= 2 ? 0 : onlyFill ? p.fill().length : p.pattern().numSteps();
    for (int i = 0; i < steps; ++i)
    {
        const auto n = hits.size();
        if (onlyFill) { collectCuts (p, p.fill().firstCell() + i, hits); for (auto k = n; k < hits.size(); ++k) hits[k].ppq += i * 0.25; }
        else collectHits (p, i, hits);
    }
    for (int i = 0; page >= 2 && i < maxRows; ++i)              // ppq from the bar line
        for (int c = 0; c < cornerCells; ++c)
        {
            const int slot = cornerSlot (page - 2, i), vel = p.corners[(size_t) page - 2].rows[(size_t) i].steps[(size_t) c];
            if (vel == 0 || p.at (slot).path.isEmpty()) continue;
            if (page == 3) hits.push_back ({ riseEnd (c) - riseOf (s, slot).seconds * bpm / 60.0, 0.25, slot, vel, -1, false, false, 0.0 });
            else hits.push_back ({ c * 0.25, 0.25, slot, vel, -1 });
        }
    return clipsOf (s, bpm, std::move (hits));
}

static std::vector<Clip> clipsOf (const Snapshot& s, double bpm, std::vector<Hit> hits)
{
    const auto& p = s.project;
    hits.erase (std::remove_if (hits.begin(), hits.end(), [&] (const Hit& h) { return ! s.audible (h.lane) || (h.slice < 0 ? s.samples[(size_t) h.lane] == nullptr : s.loops[(size_t) h.lane] == nullptr); }), hits.end());
    std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.ppq < b.ppq; });

    const double beat = 60.0 / bpm;
    std::vector<Clip> out;
    for (size_t i = 0; i < hits.size(); ++i)
    {
        const auto& h = hits[i];
        const auto& l = p.at (h.lane);
        Clip c { h.lane, h.ppq, 0.0, 0.0, (float) h.vel / 127.0f, h.slice >= 0, h.back, false };
        if (h.skip >= 0.0) 
        {
            c.seconds = riseOf (s, h.lane).seconds; c.rise = true;
            for (size_t k = i + 1; k < hits.size(); ++k)        // the next one stops it
                if (hits[k].lane == h.lane) { c.seconds = juce::jmin (c.seconds, (hits[k].ppq - h.ppq) * beat); break; }
        }
        else if (h.slice < 0)
        {
            c.seconds = shotSeconds (s, h.lane);
            for (size_t k = i + 1; k < hits.size(); ++k)
            {
                const auto& n = hits[k];
                const bool stops = n.lane == h.lane || (l.kind == Kind::openHat && n.slice < 0 && p.at (n.lane).kind == Kind::hat && h.lane < firstLayer);
                if (! stops || n.ppq <= h.ppq) continue;
                if ((n.ppq - h.ppq) * beat < c.seconds) { c.seconds = (n.ppq - h.ppq) * beat; c.cut = true; }
                break;
            }
        }
        else
        {
            const auto& loop = *s.loops[(size_t) h.lane];
            const double perStep = 0.25 * beat, total = loop.steps * perStep;
            const bool whole = l.length >= 0.999f;
            c.seconds = juce::jmin (h.length * beat, whole ? 1.0e9 : lengthToSeconds (l.length));
            if (h.retrigger && h.length > 0.251)                // (a held note: the next one on this lane takes over)
                for (size_t k = i + 1; k < hits.size(); ++k) if (hits[k].lane == h.lane && hits[k].ppq > h.ppq) { c.seconds = juce::jmin (c.seconds, (hits[k].ppq - h.ppq) * beat); break; }
            c.offset = ((h.slice + juce::roundToInt (l.start * loop.steps)) % loop.steps) * perStep;
            c.cut = true;
            if (c.back) c.offset = std::fmod (total * 2.0 - c.offset - c.seconds, total);
            else if (whole && ! h.retrigger && h.length > 0.249)
            {
                const auto before = std::find_if (out.rbegin(), out.rend(), [&] (const Clip& x) { return x.slot == h.lane; });
                if (before != out.rend() && ! before->back && juce::approximatelyEqual (before->gain, c.gain) && std::abs (before->ppq + before->seconds / beat - c.ppq) < 1.0e-6
                    && std::abs (std::remainder (before->offset + before->seconds - c.offset, total)) < 1.0e-6)
                {
                    before->seconds += c.seconds;
                    continue;
                }
            }
        }
        c.fade = c.seconds * h.fade;
        if (c.seconds > 0.0005) out.push_back (c);
    }
    return out;
}

bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sampleRate)
{
    f.deleteFile();
    f.getParentDirectory().createDirectory();
    auto stream = f.createOutputStream();
    if (stream == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), sampleRate, 2, 24, {}, 0));
    if (w == nullptr) return false;
    stream.release();                                           // the writer owns it now
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

bool writeMidi (const juce::File& f, const Snapshot& snap)
{
    const auto& p = snap.project;
    constexpr int ticks = 960;
    juce::MidiMessageSequence seq;
    std::vector<Hit> hits;
    const double end = p.pattern().numSteps() * 0.25;
    for (int s = 0; s < p.pattern().numSteps(); ++s) collectHits (p, s, hits);
    for (auto& h : hits)
    {
        if (! snap.audible (h.lane)) continue;
        int channel = 1, note = firstNote + h.lane;
        if (h.slice >= 0)
        {
            const auto& loop = snap.loops[(size_t) h.lane];
            if (loop == nullptr) continue;
            const auto spot = snap.loopSpot (h.lane);
            channel = spot.channel;
            note = spot.note + h.slice % loop->steps;
        }
        const double on = std::round (h.ppq * ticks), off = std::round (juce::jmin (end, h.ppq + h.length) * ticks) - 1.0;
        seq.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) h.vel), on);
        seq.addEvent (juce::MidiMessage::noteOff (channel, note), juce::jmax (on + 1.0, off));
    }
    seq.updateMatchedPairs();
    auto eot = juce::MidiMessage::endOfTrack();
    seq.addEvent (eot, end * ticks);                            // keeps the item exactly as long as the pattern
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ticks);
    mf.addTrack (seq);
    f.deleteFile();
    f.getParentDirectory().createDirectory();
    auto out = f.createOutputStream();
    return out != nullptr && mf.writeTo (*out, 0);
}
