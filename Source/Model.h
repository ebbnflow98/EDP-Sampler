#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <optional>
#include <set>
#include <map>
#include <functional>

//==============================================================================
// A loaded audio file. Reference counted: the audio thread can keep playing it
// while the UI replaces it. Only ever freed on the message thread (see SampleCache).
struct SampleData : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;

    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::File file;
    int rootFromFile = -1;               // WAV 'smpl' chunk unity note, -1 if none
    int loopStart = -1, loopEnd = -1;    // WAV 'smpl' chunk loop, -1 if none

    int length() const noexcept          { return buffer.getNumSamples(); }
    juce::String name() const            { return file.getFileNameWithoutExtension(); }
};

enum class LoopMode { none = 0, oneShot, continuous, sustain };

//==============================================================================
// One sample mapped to a range of keys and velocities (an SFZ <region>), Keys mode.
struct Zone
{
    juce::String path;            // where the file is (absolute)
    SampleData::Ptr sample;       // null when the file is missing
    int lokey = 0, hikey = 127, root = 60;
    int lovel = 1, hivel = 127;
    float tune = 0.0f;            // cents
    float volume = 0.0f;          // dB
    float pan = 0.0f;             // -100 .. 100
    int offset = 0;               // frames
    int end = -1;                 // last frame, -1 = to the end
    LoopMode loop = LoopMode::none;
    int loopStart = 0, loopEnd = -1;
    float xfade = 0;              // loop crossfade, ms
    bool reverse = false;         // plays backwards, from End to Start (loops don't apply)
    bool pingPong = false;        // the sustain loop goes back and forth (Ableton: Back-and-Forth Sustain Loop)
    int releaseLoop = 0;          // with LoopMode::sustain, after note-off: 0 play to End, 1 loop, 2 back and forth
    int releaseLoopStart = -1;    // where that release loop starts (it ends at End); -1 = halfway between Loop end and End
    float loopDetune = 0;         // cents, while playing the sustain loop (Ableton: the loop's Detune)
    float releaseXfade = 0;       // ms, the release loop's crossfade
    float releaseDetune = 0;      // cents, while playing the release loop
    int selLo = 0, selHi = 127;   // plays when the instrument's Selector is in this range (like a chain)
    int xinLo = 0, xinHi = 0;     // velocity fade in (inactive when hi <= lo)
    int xoutLo = 127, xoutHi = 127;
    float keytrack = 100.0f;      // cents per key
    float veltrack = 100.0f;      // %
    int layer = 0;                // velocity layer rank, used by auto-map

    bool missing() const { return sample == nullptr && path.isNotEmpty(); }
};

// One sample on a drum pad. A pad can have several; the pad's Selector and the note's velocity
// pick which ones play (like the chains of an Ableton Instrument Rack with its Chain Selector).
struct Layer
{
    juce::String path;
    SampleData::Ptr sample;
    int selLo = 0, selHi = 127;     // plays when the pad's Selector is in this range
    int velLo = 1, velHi = 127;     // and the note's velocity is in this one
    float volume = 0;               // dB, added to the pad's volume
    float tune = 0;                 // semitones, added to the pad's transpose

    bool missing() const { return sample == nullptr && path.isNotEmpty(); }
    bool matches (int sel, int vel) const { return sel >= selLo && sel <= selHi && vel >= velLo && vel <= velHi; }
    juce::String name() const { return juce::File (path).getFileNameWithoutExtension(); }
};

// One drum pad: its layers. Its sound settings are plugin parameters (automatable).
struct PadSlot
{
    enum Cycle { together = 0, roundRobin = 1, random = 2 };   // when several layers match
    std::vector<Layer> layers;
    int cycle = together;

    bool empty() const        { return layers.empty(); }
    bool hasSample() const    { for (auto& l : layers) if (l.sample != nullptr) return true; return false; }
    bool missing() const      { for (auto& l : layers) if (l.missing()) return true; return false; }
    const Layer* firstMissing() const { for (auto& l : layers) if (l.missing()) return &l; return nullptr; }
    juce::String path() const { return layers.empty() ? juce::String() : layers.front().path; }
    SampleData::Ptr sample() const { return layers.empty() ? nullptr : layers.front().sample; }
    juce::String name() const { return layers.empty() ? juce::String() : layers.front().name(); }

    // even, non-overlapping selector ranges for all layers (what "Spread" does)
    static std::pair<int, int> spreadRange (int i, int count)
    {
        return { (int) std::floor (128.0 * i / count + 0.5), (int) std::floor (128.0 * (i + 1) / count + 0.5) - 1 };
    }
    bool isSpread() const
    {
        for (int i = 0; i < (int) layers.size(); ++i)
            if (std::make_pair (layers[(size_t) i].selLo, layers[(size_t) i].selHi) != spreadRange (i, (int) layers.size())) return false;
        return true;
    }
    void spread() { for (int i = 0; i < (int) layers.size(); ++i) std::tie (layers[(size_t) i].selLo, layers[(size_t) i].selHi) = spreadRange (i, (int) layers.size()); }
};

//==============================================================================
// A MIDI controller driving one setting of one drum pad.
struct Mapping
{
    enum Source { cc = 0, pitchBend = 1, aftertouch = 2 };
    int pad = 36;            // MIDI note of the pad
    int param = 2;           // setting, in PadParams order (2 = transpose)
    int source = cc;
    int number = 1;          // CC number (for cc)
    int channel = 0;         // 0 = any channel, 1..16
    float min = 0, max = 1;  // the setting's value at controller 0 and at the top

    bool sameTarget (const Mapping& o) const { return pad == o.pad && param == o.param && source == o.source && (source != cc || number == o.number) && channel == o.channel; }

    juce::String sourceName() const
    {
        juce::String s = source == pitchBend ? "Pitch bend" : source == aftertouch ? "Aftertouch" : "CC " + juce::String (number);
        return channel > 0 ? s + " (ch " + juce::String (channel) + ")" : s;
    }
};

//==============================================================================
// Everything that says which sample plays where. Never edited in place:
// a changed copy is swapped in, so the audio thread always sees a whole one.
struct Program : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Program>;
    static constexpr int numPads = 128;     // one pad per MIDI note, like Ableton's Drum Rack

    std::array<PadSlot, numPads> pads;
    std::vector<Zone> zones;
    std::vector<Mapping> mappings;     // Drum mode controller mappings

    Ptr copy() const
    {
        Ptr p = new Program();
        p->pads = pads;
        p->zones = zones;
        p->mappings = mappings;
        return p;
    }
};

// The pitch envelope (Keys), as in Ableton's Sampler: Initial -> Attack -> Peak -> Decay -> Sustain (held)
// -> Release -> End. Levels are -1..1 of Amount (semitones). Slopes -1..1 bend each segment (0: straight).
struct PitchEnvParams
{
    bool on = false;
    float amount = 0;                                   // semitones at level 1
    float init = 0, peak = 1, sus = 0, end = 0;         // -1..1
    float attMs = 0, decMs = 600, relMs = 50;
    float attSlope = 0, decSlope = 0, relSlope = 0;
    int loop = 0;                                       // 0 None, 1 Trigger, 2 Loop
    float loopMs = 100;                                 // Loop / Trigger: Sustain back to Initial in this time
    float timeVel = 0;                                  // %: + makes the times shorter for harder notes
};

//==============================================================================
// Snap: the zero crossing nearest frame f (where the waveform, all channels together, crosses the centre line),
// so Start, End and loop points don't click. Looks up to 'reach' frames either way; f itself if there's none.
inline int zeroCrossingNear (const juce::AudioBuffer<float>& b, int f, int reach = 4096)
{
    const int n = b.getNumSamples();
    if (n < 2) return f;
    f = juce::jlimit (0, n - 1, f);
    auto v = [&] (int i) { float s = 0; for (int c = 0; c < b.getNumChannels(); ++c) s += b.getSample (c, i); return s; };
    for (int d = 0; d <= reach; ++d)
        for (int i : { f - d, f + d - 1 })
        {
            if (i < 0 || i + 1 >= n) continue;
            const float a = v (i), c = v (i + 1);
            if ((a <= 0 && c > 0) || (a >= 0 && c < 0)) return std::abs (a) <= std::abs (c) ? i : i + 1;   // the one nearer zero
        }
    return f;
}

//==============================================================================
namespace Notes
{
    // Note names in Ableton's convention: C3 = MIDI 60.
    inline juce::String name (int n)
    {
        return juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, n), true, true, 3);
    }

    // Parses "60", "C3", "F#2", "Bb1", "C-2" (Ableton convention, C3 = 60). Returns -1 if not a note.
    inline int parse (juce::String s, int octaveForMiddleC = 3)
    {
        s = s.trim();
        if (s.isEmpty()) return -1;
        if (s.containsOnly ("-0123456789"))
            return juce::jlimit (0, 127, s.getIntValue());

        static const int pcs[] = { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
        auto c = juce::CharacterFunctions::toLowerCase (s[0]);
        if (c < 'a' || c > 'g') return -1;
        int pc = pcs[c - 'a'];
        int i = 1;
        if (s[1] == '#') { ++pc; i = 2; }
        else if (s[1] == 'b' && s.length() > 2) { --pc; i = 2; }
        auto rest = s.substring (i);
        if (rest.isEmpty() || ! rest.containsOnly ("-0123456789")) return -1;
        return juce::jlimit (0, 127, (rest.getIntValue() + 5 - octaveForMiddleC) * 12 + pc);
    }
}
