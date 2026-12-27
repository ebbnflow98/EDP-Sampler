#pragma once

#include "Model.h"

// Settings a voice reads every block (so knob moves affect sounding notes).

struct LiveParams
{
    float attackMs = 0, decayMs = 600, sustain = 1, releaseMs = 50;
    int ftype = 0; float cutoff = 20000, q = 0.707f;
    double semis = 0;             // added pitch (drum pad tune, or keys transpose + detune + bend)
    float gainL = 1, gainR = 1;   // drum pad volume/pan (keys: 1)
    int scratch = 0;              // drum pads: 0 off, 1 jump (the playhead jumps to Position), 2 scrub (it follows Position)
    double position = 0;          // 0..1 of the part that plays (start to end)
    int block = 512;              // samples until the next update (scrubbing glides across it)
    PitchEnvParams penv;          // Keys only
};

// Fixed at note-on.
struct VoiceStart
{
    SampleData::Ptr sample;
    int note = 60;
    int pad = -1;                 // drum pad, or -1 in Keys mode
    double startFrame = 0, endFrame = 0;
    bool reverse = false;
    LoopMode loop = LoopMode::none;
    double loopStart = 0, loopEnd = 0;
    double loopXfade = 0;         // loop crossfade length in frames (0: none)
    bool pingPong = false;        // the sustain loop goes back and forth
    int relLoop = 0;              // after release (LoopMode::sustain): 0 to the end, 1 loop, 2 back and forth
    double relLoopStart = 0;      // the release loop: from here to endFrame
    double relXfade = 0;          // the release loop's crossfade, frames
    double loopTune = 1, relTune = 1;   // pitch ratios while in the sustain loop / the release loop (their Detune)
    double semis = 0;             // static pitch offset (key distance from root, zone tune)
    float gainL = 1, gainR = 1;   // zone level, velocity, crossfades, zone pan
    int choke = 0;
    int zone = -1;                // Keys: which zone it plays
    float velocity = 1;           // 0..1 (the pitch envelope's Time<Vel)
};

class Voice
{
public:
    void prepare (double sr) { sampleRate = sr; kill(); }

    bool active() const noexcept        { return isActive; }
    int note() const noexcept           { return st.note; }
    int pad() const noexcept            { return st.pad; }
    int chokeGroup() const noexcept     { return st.choke; }
    int zone() const noexcept           { return st.zone; }
    float samplePos() const noexcept    { return st.sample == nullptr ? 0.0f : (float) (pos / juce::jmax (1, st.sample->length())); }
    juce::uint64 order() const noexcept { return ord; }
    bool released() const noexcept      { return rel; }

    void start (VoiceStart s, juce::uint64 orderNum, const LiveParams& lp)
    {
        st = std::move (s);
        ord = orderNum;
        // the crossfade needs audio before the loop start, and can't be longer than the loop
        st.loopXfade = juce::jlimit (0.0, juce::jmin (st.loopStart, st.loopEnd - st.loopStart), st.loopXfade);
        st.relXfade = juce::jlimit (0.0, juce::jmax (0.0, juce::jmin (st.relLoopStart, st.endFrame - st.relLoopStart)), st.relXfade);
        pos = st.reverse ? st.endFrame : st.startFrame;
        dir = 1;
        baseInc = st.sample->sampleRate / sampleRate;
        env = 0; stage = 0; rel = false; held = false; choking = false; chokeGain = 1;
        f1L = f2L = f1R = f2R = 0;
        xfLeft = 0; dcL = dcR = dcInL = dcInR = 0; scrubGain = 0; wasScrubbing = false;
        lastPosition = lp.position;
        if (lp.scratch > 0) pos = frameAt (lp.position);   // Jump and Scrub start at Position
        scrubTo = frameAt (lp.position);
        update (lp);
        pe = PeState();
        isActive = true;
    }

    void update (const LiveParams& lp)
    {
        // Jump: Position moved, so the playhead goes there (crossfaded so it doesn't click)
        if (isActive && lp.scratch == 1 && std::abs (lp.position - lastPosition) > 1.0e-5) jumpTo (frameAt (lp.position));
        lastPosition = lp.position;
        // Scrub: the playhead glides to Position over the next block
        scrubFrom = scrubTo;
        scrubTo = frameAt (lp.position);
        scrubN = 0;
        live = lp;
        inc = baseInc * std::pow (2.0, (st.semis + lp.semis) / 12.0);
        attackStep = lp.attackMs > 0 ? 1.0f / (float) (lp.attackMs * 0.001 * sampleRate) : 1.0f;
        decayCoef = (float) std::exp (-6.9 / (juce::jmax (1.0f, lp.decayMs) * 0.001 * sampleRate));
        releaseCoef = (float) std::exp (-6.9 / (juce::jmax (1.0f, lp.releaseMs) * 0.001 * sampleRate));
        const double fc = juce::jlimit (20.0, sampleRate * 0.45, (double) lp.cutoff);
        const double g = std::tan (juce::MathConstants<double>::pi * fc / sampleRate);
        fk = 1.0 / juce::jmax (0.1, (double) lp.q);
        fa1 = 1.0 / (1.0 + g * (g + fk)); fa2 = g * fa1; fa3 = g * fa2;
    }

    // Note-off. With the sustain pedal down the voice waits for the pedal.
    void noteOff (bool pedalDown)
    {
        if (! isActive || rel) return;
        if (pedalDown) { held = true; return; }
        release();
    }
    void pedalUp() { if (isActive && held && ! rel) { held = false; release(); } }

    void choke()
    {
        if (! isActive || choking) return;
        choking = true;
        chokeStep = 1.0f / (float) (0.004 * sampleRate);
    }

    void kill() { isActive = false; st.sample = nullptr; }

    // where the playhead is, 0..1 of the part that plays (for the waveform)
    float playhead() const noexcept
    {
        const double a = st.startFrame, b = st.endFrame;
        if (b <= a) return 0;
        const double f = (pos - a) / (b - a);
        return (float) juce::jlimit (0.0, 1.0, st.reverse ? 1.0 - f : f);
    }

    void render (juce::AudioBuffer<float>& out, int startSample, int num)
    {
        if (! isActive) return;
        const auto& buf = st.sample->buffer;
        const int len = buf.getNumSamples();
        const float* s0 = buf.getReadPointer (0);
        const float* s1 = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
        float* L = out.getWritePointer (0);
        float* R = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;
        const float gL = st.gainL * live.gainL, gR = st.gainR * live.gainR;

        if (live.scratch == 2) { renderScrub (out, startSample, num); return; }
        if (wasScrubbing) wasScrubbing = false;   // carries on from where the hand left it

        for (int i = startSample; i < startSample + num; ++i)
        {
            // the sustain loop while the key is held (or always, with release Off); then, after release,
            // the release loop between relLoopStart and the end (like Ableton's Sampler)
            const bool susLoop = ! st.reverse && (st.loop == LoopMode::continuous || (st.loop == LoopMode::sustain && ! rel));
            const bool relLooping = ! st.reverse && ! susLoop && rel && st.loop == LoopMode::sustain && st.relLoop > 0;
            const bool looping = susLoop || relLooping;
            const bool wraps = susLoop && ! st.pingPong;      // forward loop: read across the loop seam
            const double remaining = st.reverse ? pos - st.startFrame : st.endFrame - pos;
            if (! looping && remaining <= 0) { kill(); return; }

            const int i0 = (int) pos;
            const float f = (float) (pos - i0);
            float l = hermite (s0, len, i0, f, wraps);
            float r = s1 == s0 ? l : hermite (s1, len, i0, f, wraps);
            // loop crossfade: the end of a forward loop fades into the audio just before the loop start,
            // which is where the playhead continues after jumping back (the sustain loop, or the release loop)
            const bool relWraps = relLooping && st.relLoop == 1;
            const double seamA = relWraps ? st.relLoopStart : st.loopStart, seamB = relWraps ? st.endFrame : st.loopEnd + 1;
            const double seamX = relWraps ? st.relXfade : st.loopXfade;
            if ((wraps || relWraps) && seamX >= 1)
            {
                const double fadeFrom = seamB - seamX;
                if (pos > fadeFrom)
                {
                    const double t = juce::jlimit (0.0, 1.0, (pos - fadeFrom) / seamX);
                    const double other = pos - (seamB - seamA);
                    const int j0 = (int) other; const float jf = (float) (other - j0);
                    const float ol = hermite (s0, len, j0, jf, false), orr = s1 == s0 ? ol : hermite (s1, len, j0, jf, false);
                    const float a = (float) std::cos (t * juce::MathConstants<double>::halfPi), b = (float) std::sin (t * juce::MathConstants<double>::halfPi);
                    l = l * a + ol * b; r = r * a + orr * b;
                }
            }
            if (xfLeft > 0)   // the old playhead fading out after a jump
            {
                const float a = (float) xfLeft / (float) xfLen;
                const int j0 = (int) xfPos; const float jf = (float) (xfPos - j0);
                const float ol = hermite (s0, len, j0, jf, false), orr = s1 == s0 ? ol : hermite (s1, len, j0, jf, false);
                l = l * (1 - a) + ol * a; r = r * (1 - a) + orr * a;
                xfPos = juce::jlimit (0.0, (double) len - 1, xfPos + (st.reverse ? -inc : inc));
                --xfLeft;
            }

            // envelope: linear attack, exponential decay to sustain, exponential release
            if (stage == 0)      { env += attackStep; if (env >= 1) { env = 1; stage = 1; } }
            else if (stage == 1) { env = live.sustain + (env - live.sustain) * decayCoef; if (live.sustain <= 0 && env < 1.0e-4f) { kill(); return; } }
            else                 { env *= releaseCoef; if (env < 1.0e-4f) { kill(); return; } }

            if (choking) { chokeGain -= chokeStep; if (chokeGain <= 0) { kill(); return; } }

            const float edge = looping ? 1.0f : (float) juce::jmin (1.0, remaining / (inc * 32.0));
            const float g = env * edge * chokeGain;
            l *= g; r *= g;

            if (live.ftype > 0)
            {
                l = svf (l, f1L, f2L);
                r = svf (r, f1R, f2R);
            }

            if (R != nullptr) { L[i] += l * gL; R[i] += r * gR; }
            else L[i] += 0.5f * (l * gL + r * gR);

            // Detune: the sustain loop and the release loop can each be retuned while they play
            const double tune = susLoop && pos >= st.loopStart ? st.loopTune
                              : relLooping && pos >= st.relLoopStart ? st.relTune : 1.0;
            const double penv = live.penv.on ? std::exp2 (pitchEnvStep() / 12.0) : 1.0;
            pos += st.reverse ? -inc * penv : inc * tune * penv * dir;
            if (susLoop)
            {
                if (! st.pingPong) { if (pos >= st.loopEnd + 1) pos -= st.loopEnd - st.loopStart + 1; }
                else bounce (st.loopStart, st.loopEnd);
            }
            else if (relLooping)
            {
                if (st.relLoop == 1) { if (pos >= st.endFrame) pos -= st.endFrame - st.relLoopStart; }
                else bounce (st.relLoopStart, st.endFrame);
            }
        }
    }

private:
    // In Scrub mode the note lasts while it's held, even for one-shot pads.
    void release()
    {
        // the pitch envelope: Release (in Trigger mode, once the attack and decay have run)
        if (live.penv.loop == 1 && (pe.stage == 0 || pe.stage == 1 || pe.stage == 4)) pe.pendingRelease = true;
        else { pe.from = pe.value; pe.stage = 3; pe.t = 0; }
        if (st.loop != LoopMode::oneShot || live.scratch == 2) { rel = true; stage = 2; }
        if (st.loop == LoopMode::sustain) dir = 1;      // released: on towards the end
    }

    // the pitch envelope, one sample on: its value in semitones
    struct PeState { int stage = 0; double t = 0, from = 0; double value = 0; bool started = false, pendingRelease = false; };
    PeState pe;
public:
    static double shape (double x, double slope)          // 0..1 -> 0..1; slope > 0: fast start, < 0: slow start
    {
        x = juce::jlimit (0.0, 1.0, x);
        if (slope > 0) return 1.0 - std::pow (1.0 - x, 1.0 + 3.0 * slope);
        if (slope < 0) return std::pow (x, 1.0 - 3.0 * slope);
        return x;
    }
private:
    double pitchEnvStep()
    {
        const auto& p = live.penv;
        const double tv = juce::jmax (0.02, 1.0 - p.timeVel / 100.0 * st.velocity);     // Time<Vel
        const double sr = sampleRate / 1000.0 * tv;                                     // samples per ms, scaled
        if (! pe.started) { pe.started = true; pe.stage = 0; pe.t = 0; pe.from = p.init; }
        auto len = [&] (float ms) { return juce::jmax (1.0, ms * sr); };
        switch (pe.stage)
        {
            case 0:     // attack: from Initial (or where a loop left it) to Peak
                pe.value = pe.from + (p.peak - pe.from) * shape (pe.t / len (p.attMs), p.attSlope);
                if (++pe.t >= len (p.attMs)) { pe.stage = 1; pe.t = 0; }
                break;
            case 1:     // decay: Peak to Sustain
                pe.value = p.peak + (p.sus - p.peak) * shape (pe.t / len (p.decMs), p.decSlope);
                if (++pe.t >= len (p.decMs))
                {
                    pe.t = 0;
                    if (pe.pendingRelease) { pe.pendingRelease = false; pe.from = p.sus; pe.stage = 3; }
                    else if (p.loop != 0 && ! rel) { pe.from = p.sus; pe.stage = 4; }     // still held: round again
                    else pe.stage = 2;
                }
                break;
            case 2:     // sustain
                pe.value = p.sus;
                break;
            case 3:     // release: to End
                pe.value = pe.from + (p.end - pe.from) * shape (pe.t / len (p.relMs), p.relSlope);
                if (pe.t < len (p.relMs)) ++pe.t;
                break;
            case 4:     // Loop / Trigger: Sustain back to Initial in Time, then the attack again
                pe.value = pe.from + (p.init - pe.from) * juce::jlimit (0.0, 1.0, pe.t / len (p.loopMs));
                if (++pe.t >= len (p.loopMs)) { pe.stage = 0; pe.t = 0; pe.from = p.init; }
                break;
            default: break;
        }
        return pe.value * p.amount;
    }

    // back and forth between a and b: turn round at either end
    void bounce (double a, double b)
    {
        if (dir > 0 && pos >= b)      { pos = b - (pos - b); dir = -1; }
        else if (dir < 0 && pos <= a) { pos = a + (a - pos); dir = 1; }
        pos = juce::jlimit (a, b, pos);
    }

    double frameAt (double p) const
    {
        p = juce::jlimit (0.0, 1.0, p);
        const double a = st.startFrame, b = juce::jmax (st.startFrame, st.endFrame);
        return st.reverse ? b - p * (b - a) : a + p * (b - a);
    }

    void jumpTo (double frame)
    {
        xfPos = pos;
        xfLen = juce::jmax (1, (int) (0.003 * sampleRate));
        xfLeft = xfLen;
        pos = frame;
    }

    // Scrub: the playhead follows Position like a hand on a record. Its speed is the playback speed
    // (backwards plays reversed); standing still is silent.
    void renderScrub (juce::AudioBuffer<float>& out, int startSample, int num)
    {
        const auto& buf = st.sample->buffer;
        const int len = buf.getNumSamples();
        const float* d0 = buf.getReadPointer (0);
        const float* d1 = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
        float* L = out.getWritePointer (0);
        float* R = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;
        const float gL = st.gainL * live.gainL, gR = st.gainR * live.gainR;
        const double lo = juce::jmin (st.startFrame, st.endFrame), hi = juce::jmax (st.startFrame, st.endFrame);
        const double a = 1.0 - std::exp (-1.0 / (0.006 * sampleRate));          // two 6 ms smoothing stages
        const float ga = 1.0f - (float) std::exp (-1.0 / (0.003 * sampleRate));  // 3 ms for the level
        const double maxStep = baseInc * 16;
        if (! wasScrubbing) { wasScrubbing = true; sm1 = sm2 = pos; }

        for (int i = startSample; i < startSample + num; ++i)
        {
            const double t = scrubFrom + (scrubTo - scrubFrom) * juce::jmin (1.0, (double) ++scrubN / juce::jmax (1, live.block));
            sm1 += a * (t - sm1);
            sm2 += a * (sm1 - sm2);
            const double prev = pos;
            pos = juce::jlimit (lo, hi, prev + juce::jlimit (-maxStep, maxStep, sm2 - prev));
            const double speed = std::abs (pos - prev) / baseInc;               // 1 = normal speed
            const float want = (float) juce::jlimit (0.0, 1.0, (speed - 0.02) / 0.15);
            scrubGain += ga * (want - scrubGain);

            const int i0 = (int) pos;
            const float f = (float) (pos - i0);
            float l = hermite (d0, len, i0, f, false);
            float r = d1 == d0 ? l : hermite (d1, len, i0, f, false);
            // no DC from a slowly moving record
            const float yl = l - dcInL + 0.9995f * dcL, yr = r - dcInR + 0.9995f * dcR;
            dcInL = l; dcInR = r; dcL = yl; dcR = yr;

            if (stage == 0)      { env += attackStep; if (env >= 1) { env = 1; stage = 1; } }
            else if (stage == 1) { env = live.sustain + (env - live.sustain) * decayCoef; if (live.sustain <= 0 && env < 1.0e-4f) { kill(); return; } }
            else                 { env *= releaseCoef; if (env < 1.0e-4f) { kill(); return; } }
            if (choking) { chokeGain -= chokeStep; if (chokeGain <= 0) { kill(); return; } }

            const float g = env * chokeGain * scrubGain;
            l = yl * g; r = yr * g;
            if (live.ftype > 0) { l = svf (l, f1L, f2L); r = svf (r, f1R, f2R); }
            if (R != nullptr) { L[i] += l * gL; R[i] += r * gR; }
            else L[i] += 0.5f * (l * gL + r * gR);
        }
    }

    float svf (float x, double& ic1, double& ic2) const
    {
        const double v3 = x - ic2;
        const double v1 = fa1 * ic1 + fa2 * v3;
        const double v2 = ic2 + fa2 * ic1 + fa3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        return (float) (live.ftype == 1 ? v2 : live.ftype == 2 ? x - fk * v1 - v2 : v1);
    }

    float hermite (const float* d, int len, int i, float f, bool looping) const noexcept
    {
        const int ll = (int) (st.loopEnd - st.loopStart + 1);
        auto at = [&] (int k)
        {
            if (looping && k > (int) st.loopEnd) k -= ll;
            return d[juce::jlimit (0, len - 1, k)];
        };
        const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
        const float c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a;
        return ((a * f - b) * f + c) * f + x0;
    }

    VoiceStart st;
    LiveParams live;
    double sampleRate = 44100, pos = 0, inc = 1, baseInc = 1;
    double dir = 1;               // +1 forwards, -1 backwards (back-and-forth loops)
    float env = 0, attackStep = 1, decayCoef = 0, releaseCoef = 0, chokeGain = 1, chokeStep = 0;
    int stage = 0;
    bool isActive = false, rel = false, held = false, choking = false;
    // scratching
    double lastPosition = 0, scrubFrom = 0, scrubTo = 0, sm1 = 0, sm2 = 0, xfPos = 0;
    int scrubN = 0, xfLeft = 0, xfLen = 1;
    float scrubGain = 0, dcL = 0, dcR = 0, dcInL = 0, dcInR = 0;
    bool wasScrubbing = false;
    double fa1 = 0, fa2 = 0, fa3 = 0, fk = 1, f1L = 0, f2L = 0, f1R = 0, f2R = 0;
    juce::uint64 ord = 0;
};
