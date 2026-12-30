#include "PluginProcessor.h"
#include <set>
#include "PluginEditor.h"

using namespace juce;

namespace
{
    // (String (v, 0) would print every digit, so whole numbers go through roundToInt)
    String msString (float v, int)  { return v >= 1000 ? String (v / 1000, 2) + " s" : v < 10 ? String (v, 1) + " ms" : String (roundToInt (v)) + " ms"; }
    String pctString (float v, int) { return String (roundToInt (v * 100)) + " %"; }
    String hzString (float v, int)  { return v < 1000 ? String (roundToInt (v)) + " Hz" : String (v / 1000, 2) + " kHz"; }
    String dbString (float v, int)  { return v <= -59.9f ? String ("-inf dB") : String (v, 1) + " dB"; }

    NormalisableRange<float> skewed (float lo, float hi, float centre)
    {
        NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }
    StringArray voiceChoices() { return { "1", "2", "3", "4", "5", "6", "8", "10", "12", "16", "24", "32" }; }
    auto attr (std::function<String (float, int)> fn) { return AudioParameterFloatAttributes().withStringFromValueFunction (std::move (fn)); }
}

AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout (int kind, std::vector<std::unique_ptr<AudioProcessorParameterGroup>>& spare)
{
    struct Layout
    {
        AudioProcessorValueTreeState::ParameterLayout real;
        std::vector<std::unique_ptr<AudioProcessorParameterGroup>>& spare;
        int kind;
        // pad groups go to the host unless this is EDP Sampler; Keys groups unless this is EDP Drum Rack
        void add (std::unique_ptr<AudioProcessorParameterGroup> g)
        {
            const bool isKeys = g->getID() == "keys" || g->getID() == "keyssel" || g->getID() == "keyspenv" || g->getID() == "keysfg";
            if (kind < 0 || (kind == keys) == isKeys) real.add (std::move (g));
            else spare.push_back (std::move (g));
        }
        void add (std::unique_ptr<AudioParameterFloat> p) { real.add (std::move (p)); }
        void add (std::unique_ptr<AudioParameterChoice> p) { real.add (std::move (p)); }
    } layout { {}, spare, kind };
    auto pid = [] (const String& s) { return ParameterID { s, 1 }; };

    layout.add (std::make_unique<AudioParameterFloat> (pid ("master"), "Master Volume", NormalisableRange<float> (-60, 12, 0.1f, 2.0f), 0.0f, attr (dbString)));

    auto keys = std::make_unique<AudioProcessorParameterGroup> ("keys", "Keys", " | ");
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_transpose"), "Keys Transpose", NormalisableRange<float> (-48, 48, 1), 0.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " st"; })));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_detune"), "Keys Detune", NormalisableRange<float> (-100, 100, 1), 0.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " ct"; })));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_velsens"), "Keys Velocity", NormalisableRange<float> (0, 100, 1), 100.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " %"; })));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_attack"), "Keys Attack", skewed (0, 10000, 100), 2.0f, attr (msString)));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_decay"), "Keys Decay", skewed (1, 20000, 600), 600.0f, attr (msString)));
    // (a level in %, shown in dB like Ableton's)
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_sustain"), "Keys Sustain", NormalisableRange<float> (0, 100, 0.1f), 100.0f,
                                                         attr ([] (float v, int) { return v <= 0.0316f ? String ("-inf dB") : String (Decibels::gainToDecibels (v / 100.0f), 1) + " dB"; })));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_release"), "Keys Release", skewed (1, 20000, 600), 300.0f, attr (msString)));
    keys->addChild (std::make_unique<AudioParameterChoice> (pid ("k_ftype"), "Keys Filter", StringArray { "Off", "Low-pass", "High-pass", "Band-pass", "Notch" }, 0));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_cutoff"), "Keys Cutoff", skewed (20, 20000, 1000), 20000.0f, attr (hzString)));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_reso"), "Keys Resonance", skewed (0.5f, 10, 2), 0.707f, attr ([] (float v, int) { return String (v, 2); })));
    keys->addChild (std::make_unique<AudioParameterFloat> (pid ("k_bend"), "Keys Bend Range", NormalisableRange<float> (0, 24, 1), 2.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " st"; })));
    layout.add (std::move (keys));

    for (int p = 0; p < numParamPads; ++p)
    {
        const auto note = Notes::name (baseNote + p);
        auto g = std::make_unique<AudioProcessorParameterGroup> ("pad" + String (p + 1), "Pad " + note, " | ");
        auto id = [p, pid] (const char* n) { return pid (padParamID (p, n)); };
        auto nm = [note] (const char* n) { return "Pad " + note + " " + n; };
        g->addChild (std::make_unique<AudioParameterFloat> (id ("volume"), nm ("Volume"), NormalisableRange<float> (-60, 12, 0.1f, 2.0f), 0.0f, attr (dbString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("pan"), nm ("Pan"), NormalisableRange<float> (-1, 1, 0.01f), 0.0f,
            attr ([] (float v, int) { const int n = roundToInt (std::abs (v) * 50); return n == 0 ? String ("C") : String (n) + (v < 0 ? "L" : "R"); })));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("tune"), nm ("Transpose"), NormalisableRange<float> (-48, 48, 1), 0.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " st"; })));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("fine"), nm ("Detune"), NormalisableRange<float> (-50, 50, 1), 0.0f, attr ([] (float v, int) { return String (roundToInt (v)) + " ct"; })));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("velsens"), nm ("Velocity"), NormalisableRange<float> (0, 1), 0.5f, attr (pctString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("start"), nm ("Start"), NormalisableRange<float> (0, 1), 0.0f, attr (pctString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("end"), nm ("End"), NormalisableRange<float> (0, 1), 1.0f, attr (pctString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("attack"), nm ("Attack"), skewed (0, 2000, 50), 0.0f, attr (msString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("decay"), nm ("Decay"), skewed (1, 10000, 400), 600.0f, attr (msString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("sustain"), nm ("Sustain"), NormalisableRange<float> (0, 1), 1.0f, attr (pctString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("release"), nm ("Release"), skewed (1, 5000, 200), 50.0f, attr (msString)));
        g->addChild (std::make_unique<AudioParameterChoice> (id ("ftype"), nm ("Filter"), StringArray { "Off", "Low-pass", "High-pass", "Band-pass" }, 0));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("cutoff"), nm ("Cutoff"), skewed (20, 20000, 1000), 20000.0f, attr (hzString)));
        g->addChild (std::make_unique<AudioParameterFloat> (id ("reso"), nm ("Resonance"), skewed (0.5f, 10, 2), 0.707f, attr ([] (float v, int) { return String (v, 2); })));
        g->addChild (std::make_unique<AudioParameterChoice> (id ("mode"), nm ("Trigger"), StringArray { "One-Shot", "Gate" }, 0));
        g->addChild (std::make_unique<AudioParameterChoice> (id ("choke"), nm ("Choke"), StringArray { "None", "1", "2", "3", "4", "5", "6", "7", "8" }, 0));
        g->addChild (std::make_unique<AudioParameterBool> (id ("reverse"), nm ("Reverse"), false));
        layout.add (std::move (g));
    }
    // chain selectors come last so projects made before layers keep their parameter order
    auto sel = std::make_unique<AudioProcessorParameterGroup> ("selectors", "Selectors", " | ");
    for (int p = 0; p < numParamPads; ++p)
        sel->addChild (std::make_unique<AudioParameterFloat> (pid (padParamID (p, "select")), "Pad " + Notes::name (baseNote + p) + " Selector",
                                                              NormalisableRange<float> (0, 127, 1), 0.0f, attr ([] (float v, int) { return String (roundToInt (v)); })));
    layout.add (std::move (sel));
    // scratching, also last for the same reason
    auto scr = std::make_unique<AudioProcessorParameterGroup> ("scratch", "Scratch", " | ");
    for (int p = 0; p < numParamPads; ++p)
    {
        const auto note = Notes::name (baseNote + p);
        scr->addChild (std::make_unique<AudioParameterChoice> (pid (padParamID (p, "scratch")), "Pad " + note + " Scratch", StringArray { "Off", "Jump", "Scrub" }, 0));
        scr->addChild (std::make_unique<AudioParameterFloat> (pid (padParamID (p, "position")), "Pad " + note + " Position",
                                                              NormalisableRange<float> (0, 1), 0.0f, attr ([] (float v, int) { return String (v * 100, 1) + " %"; })));
    }
    layout.add (std::move (scr));
    // outputs, last too
    auto outs = std::make_unique<AudioProcessorParameterGroup> ("outputs", "Outputs", " | ");
    StringArray outNames { "Main" };
    for (int i = 2; i <= numOutputs; ++i) outNames.add ("Out " + String (i));
    for (int p = 0; p < numParamPads; ++p)
        outs->addChild (std::make_unique<AudioParameterChoice> (pid (padParamID (p, "output")), "Pad " + Notes::name (baseNote + p) + " Output", outNames, 0));
    layout.add (std::move (outs));
    // looping, last too
    auto lp = std::make_unique<AudioProcessorParameterGroup> ("loops", "Loops", " | ");
    for (int p = 0; p < numParamPads; ++p)
    {
        const auto note = Notes::name (baseNote + p);
        auto id = [p, pid] (const char* n) { return pid (padParamID (p, n)); };
        lp->addChild (std::make_unique<AudioParameterChoice> (id ("loop"), "Pad " + note + " Loop", StringArray { "No loop", "Continuous", "Sustain" }, 0));
        lp->addChild (std::make_unique<AudioParameterFloat> (id ("loopstart"), "Pad " + note + " Loop Start", NormalisableRange<float> (0, 1), 0.0f, attr (pctString)));
        lp->addChild (std::make_unique<AudioParameterFloat> (id ("loopend"), "Pad " + note + " Loop End", NormalisableRange<float> (0, 1), 1.0f, attr (pctString)));
        lp->addChild (std::make_unique<AudioParameterFloat> (id ("xfade"), "Pad " + note + " Crossfade", skewed (0, 2000, 100), 0.0f, attr (msString)));
    }
    layout.add (std::move (lp));
    // Keys: the Selector, last too
    auto ks = std::make_unique<AudioProcessorParameterGroup> ("keyssel", "Keys Selector", " | ");
    ks->addChild (std::make_unique<AudioParameterFloat> (pid ("k_select"), "Keys Selector", NormalisableRange<float> (0, 127, 1), 0.0f,
                                                         attr ([] (float v, int) { return String (roundToInt (v)); })));
    layout.add (std::move (ks));
    // Keys: the pitch envelope (Ableton Sampler's P.Env), last of all
    auto pe = std::make_unique<AudioProcessorParameterGroup> ("keyspenv", "Keys Pitch Envelope", " | ");
    auto pct = attr ([] (float v, int) { return String (roundToInt (v)) + " %"; });
    pe->addChild (std::make_unique<AudioParameterBool> (pid ("k_pe_on"), "Pitch Env On", false));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_amount"), "Pitch Env Amount", NormalisableRange<float> (-48, 48, 0.01f), 0.0f,
                                                         attr ([] (float v, int) { return String (v, std::abs (v - std::round (v)) < 0.005f ? 0 : 2) + " st"; })));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_init"), "Pitch Env Initial", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_peak"), "Pitch Env Peak", NormalisableRange<float> (-100, 100, 0.1f), 100.0f, pct));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_sus"), "Pitch Env Sustain", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_end"), "Pitch Env End", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_att"), "Pitch Env Attack", skewed (0, 20000, 300), 0.0f, attr (msString)));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_dec"), "Pitch Env Decay", skewed (1, 60000, 600), 600.0f, attr (msString)));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_rel"), "Pitch Env Release", skewed (1, 60000, 600), 50.0f, attr (msString)));
    auto slope = attr ([] (float v, int) { return String (roundToInt (v * 100)) + " %"; });
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_aslope"), "Pitch Env Attack Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.0f, slope));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_dslope"), "Pitch Env Decay Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_rslope"), "Pitch Env Release Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope));
    pe->addChild (std::make_unique<AudioParameterChoice> (pid ("k_pe_loop"), "Pitch Env Loop", StringArray { "None", "Trigger", "Loop" }, 0));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_time"), "Pitch Env Loop Time", skewed (1, 20000, 300), 100.0f, attr (msString)));
    pe->addChild (std::make_unique<AudioParameterFloat> (pid ("k_pe_timevel"), "Pitch Env Time<Vel", NormalisableRange<float> (-100, 100, 1), 0.0f, pct));
    layout.add (std::move (pe));

    // Keys: Ableton Sampler's Filter/Global page (and the Pitch page's Spread, Zone Shift and Glide)
    auto fg = std::make_unique<AudioProcessorParameterGroup> ("keysfg", "Keys Filter & Global", " | ");
    auto dbText = attr ([] (float v, int) { return v <= -69.95f ? String ("-inf dB") : String (v, 1) + " dB"; });
    auto stText = attr ([] (float v, int) { return String (v, std::abs (v - std::round (v)) < 0.005f ? 0 : 2) + " st"; });
    auto fl = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a)
    { fg->addChild (std::make_unique<AudioParameterFloat> (pid (id), name, r, def, a)); };
    // filter
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_f_slope"), "Filter Slope", StringArray { "12 dB", "24 dB" }, 0));
    fl ("k_f_drive", "Filter Drive", NormalisableRange<float> (0, 24, 0.01f), 0.0f, dbText);
    fl ("k_f_vel", "Filter Vel", NormalisableRange<float> (0, 100, 0.1f), 0.0f, pct);
    fl ("k_f_key", "Filter Key", NormalisableRange<float> (0, 100, 0.1f), 0.0f, pct);
    // filter envelope (like the pitch envelope; Amount in semitones of cutoff)
    fg->addChild (std::make_unique<AudioParameterBool> (pid ("k_fe_on"), "Filter Env On", false));
    fl ("k_fe_amount", "Filter Env Amount", NormalisableRange<float> (-72, 72, 0.01f), 0.0f, stText);
    fl ("k_fe_init", "Filter Env Initial", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct);
    fl ("k_fe_peak", "Filter Env Peak", NormalisableRange<float> (-100, 100, 0.1f), 100.0f, pct);
    fl ("k_fe_sus", "Filter Env Sustain", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct);
    fl ("k_fe_end", "Filter Env End", NormalisableRange<float> (-100, 100, 0.1f), 0.0f, pct);
    fl ("k_fe_att", "Filter Env Attack", skewed (0, 20000, 300), 0.0f, attr (msString));
    fl ("k_fe_dec", "Filter Env Decay", skewed (1, 60000, 600), 600.0f, attr (msString));
    fl ("k_fe_rel", "Filter Env Release", skewed (1, 60000, 600), 50.0f, attr (msString));
    fl ("k_fe_aslope", "Filter Env Attack Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.0f, slope);
    fl ("k_fe_dslope", "Filter Env Decay Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope);
    fl ("k_fe_rslope", "Filter Env Release Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope);
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_fe_loop"), "Filter Env Loop", StringArray { "None", "Trigger", "Loop" }, 0));
    fl ("k_fe_time", "Filter Env Loop Time", skewed (1, 20000, 300), 100.0f, attr (msString));
    fl ("k_fe_timevel", "Filter Env Time<Vel", NormalisableRange<float> (-100, 100, 1), 0.0f, pct);
    // shaper
    fg->addChild (std::make_unique<AudioParameterBool> (pid ("k_sh_on"), "Shaper On", false));
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_sh_type"), "Shaper Type", StringArray { "Soft", "Hard", "Sine", "4 Bit" }, 0));
    fl ("k_sh_amount", "Shaper Amount", NormalisableRange<float> (0, 100, 0.1f), 0.0f, pct);
    // volume envelope (Attack, Decay, Sustain and Release are the Keys ones above)
    fl ("k_a_init", "Volume Env Initial", NormalisableRange<float> (-70, 0, 0.1f), -70.0f, dbText);
    fl ("k_a_peak", "Volume Env Peak", NormalisableRange<float> (-70, 0, 0.1f), 0.0f, dbText);
    fl ("k_a_aslope", "Volume Env Attack Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.0f, slope);
    fl ("k_a_dslope", "Volume Env Decay Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope);
    fl ("k_a_rslope", "Volume Env Release Slope", NormalisableRange<float> (-1, 1, 0.01f), 0.6f, slope);
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_a_loop"), "Volume Env Loop", StringArray { "None", "Trigger", "Loop" }, 0));
    fl ("k_a_time", "Volume Env Loop Time", skewed (1, 20000, 300), 100.0f, attr (msString));
    fl ("k_a_timevel", "Volume Env Time<Vel", NormalisableRange<float> (-100, 100, 1), 0.0f, pct);
    // global
    fl ("k_pan", "Keys Pan", NormalisableRange<float> (-100, 100, 1), 0.0f,
        attr ([] (float v, int) { const int p = roundToInt (v); return p == 0 ? String ("C") : String (std::abs (p)) + (p < 0 ? "L" : "R"); }));
    fl ("k_panrnd", "Keys Pan<Rnd", NormalisableRange<float> (0, 100, 0.1f), 0.0f, pct);
    fl ("k_time", "Keys Env Time", NormalisableRange<float> (-100, 100, 1), 0.0f, pct);
    fl ("k_timekey", "Keys Env Time<Key", NormalisableRange<float> (-100, 100, 1), 0.0f, pct);
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_voices"), "Keys Voices", voiceChoices(), voiceChoices().size() - 1));
    fg->addChild (std::make_unique<AudioParameterBool> (pid ("k_retrig"), "Keys Retrigger", true));
    // pitch page: Spread, Zone Shift, Glide
    fl ("k_spread", "Keys Spread", NormalisableRange<float> (0, 100, 0.1f), 0.0f, pct);
    fl ("k_zshift", "Keys Zone Shift", NormalisableRange<float> (-48, 48, 1), 0.0f, stText);
    fg->addChild (std::make_unique<AudioParameterChoice> (pid ("k_glide"), "Keys Glide", StringArray { "Off", "Portamento", "Glide" }, 0));
    fl ("k_glidetime", "Keys Glide Time", skewed (0, 5000, 300), 50.0f, attr (msString));
    layout.add (std::move (fg));
    // Peak limit: samples louder than this are turned down so their loudest point is here (quieter ones are left alone).
    // Last, so every parameter from before keeps its place.
    layout.add (std::make_unique<AudioParameterChoice> (pid ("peaklimit"), "Peak Limit", peakLimitNames(), 0));
    return std::move (layout.real);
}

//==============================================================================
SamplerProcessor::SamplerProcessor (int k)
    : AudioProcessor ([k]
      {
          auto b = BusesProperties().withOutput ("Main", AudioChannelSet::stereo(), true);
          if (k != keys)      // EDP Sampler has one stereo output; the drums have 17
              for (int i = 2; i <= numOutputs; ++i) b = b.withOutput ("Out " + String (i), AudioChannelSet::stereo(), true);
          return b;
      }()),
      kind (k),
      apvts (*this, nullptr, "Sampler", createLayout (k, spareGroups))
{
    for (auto& grp : spareGroups)
        for (auto* p : grp->getParameters (true))
            if (auto* r = dynamic_cast<RangedAudioParameter*> (p)) spareParams[r->getParameterID()] = r;
    mode = kind == keys ? keys : drum;
    formatManager.registerBasicFormats();
    program = new Program();
    for (auto& p : playheads) p.store (-1.0f);

    for (int i = 0; i < numPadValues; ++i)
    {
        padRanges[(size_t) i] = padTemplate (i)->getNormalisableRange();
        padRanges[(size_t) i].interval = 0;      // mappings move smoothly, even on stepped settings like Transpose
    }
    for (auto& row : modTarget) row.fill (-1.0f);
    for (auto& row : modNow) row.fill (-1.0f);
    for (auto& row : modShown) for (auto& v : row) v = -1.0f;

    for (int n = 0; n < numPads; ++n)
        for (int i = 0; i < numPadValues; ++i)
        {
            padStore[(size_t) n][(size_t) i] = padTemplate (i)->convertFrom0to1 (padTemplate (i)->getDefaultValue());
            padPtrs[(size_t) n][(size_t) i] = isParamPad (n) ? apvts.getRawParameterValue (padParamID (n - baseNote, padValueName (i)))
                                                             : &padStore[(size_t) n][(size_t) i];
        }
    auto g = [this] (const char* n)
    {
        if (auto* v = apvts.getRawParameterValue (n)) return v;
        auto* t = spareParams.at (n);           // the other plugin's setting: stays at its default
        return &spareValues.emplace_back (t->convertFrom0to1 (t->getDefaultValue()));
    };
    master = g ("master"); peakLimit = g ("peaklimit"); kTranspose = g ("k_transpose"); kDetune = g ("k_detune"); kVelsens = g ("k_velsens");
    kAttack = g ("k_attack"); kDecay = g ("k_decay"); kSustain = g ("k_sustain"); kRelease = g ("k_release");
    kFtype = g ("k_ftype"); kCutoff = g ("k_cutoff"); kReso = g ("k_reso"); kBend = g ("k_bend");
    kSelect = g ("k_select");
    for (auto* id : { "k_pe_on", "k_pe_amount", "k_pe_init", "k_pe_peak", "k_pe_sus", "k_pe_end", "k_pe_att", "k_pe_dec", "k_pe_rel",
                      "k_pe_aslope", "k_pe_dslope", "k_pe_rslope", "k_pe_loop", "k_pe_time", "k_pe_timevel" })
        kPenv.push_back (g (id));
    for (auto* id : { "k_fe_on", "k_fe_amount", "k_fe_init", "k_fe_peak", "k_fe_sus", "k_fe_end", "k_fe_att", "k_fe_dec", "k_fe_rel",
                      "k_fe_aslope", "k_fe_dslope", "k_fe_rslope", "k_fe_loop", "k_fe_time", "k_fe_timevel" })
        kFenv.push_back (g (id));
    for (auto* id : { "k_a_init", "k_a_peak", "k_a_aslope", "k_a_dslope", "k_a_rslope", "k_a_loop", "k_a_time", "k_a_timevel",
                      "k_f_slope", "k_f_drive", "k_f_vel", "k_f_key", "k_sh_on", "k_sh_type", "k_sh_amount",
                      "k_pan", "k_panrnd", "k_time", "k_timekey", "k_voices", "k_retrig", "k_spread", "k_zshift", "k_glide", "k_glidetime" })
        kGlob[id] = g (id);

    startTimer (500);
}

SamplerProcessor::~SamplerProcessor() { stopTimer(); }

bool SamplerProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    if (o != AudioChannelSet::stereo() && o != AudioChannelSet::mono()) return false;
    for (int i = 1; i < l.outputBuses.size(); ++i)      // extra outputs: stereo, or switched off
        if (! l.outputBuses[i].isDisabled() && l.outputBuses[i] != AudioChannelSet::stereo()) return false;
    return true;
}

void SamplerProcessor::prepareToPlay (double sr, int)
{
    currentRate = sr;
    for (auto& v : voices) v.prepare (sr);
    keyboardState.reset();
    pedal = false;
}

//==============================================================================
Program::Ptr SamplerProcessor::getProgram() const
{
    const SpinLock::ScopedLockType sl (programLock);
    return program;
}

void SamplerProcessor::swapProgram (Program::Ptr p)
{
    Program::Ptr old;
    {
        const SpinLock::ScopedLockType sl (programLock);
        old = program;
        program = p;
    }
    if (old != nullptr) programPool.add (old);
    ++version;
    ++modReset;      // mappings may have changed: controllers take over again from their next message
}

void SamplerProcessor::syncReaperNoteNames()
{
    if (! inReaper()) return;
    std::array<String, 128> want;
    if (getMode() == drum)
    {
        auto prog = getProgram();
        for (int n = 0; n < numPads && n < 128; ++n)
            if (! prog->pads[(size_t) n].empty()) want[(size_t) n] = prog->pads[(size_t) n].displayName();
    }
    if (want == reaperNoteNames) return;
    auto Set = reaper.fn<bool (*) (void*, void*, int, int, const char*)> ("SetTrackMIDINoteNameEx");
    auto Get = reaper.fn<const char* (*) (void*, void*, int, int)> ("GetTrackMIDINoteNameEx");
    void* track = reaper.parent (1);
    void* proj = reaper.parent (3);
    if (Set == nullptr || track == nullptr) return;
    for (int n = 0; n < 128; ++n)
    {
        const auto& w = want[(size_t) n];
        const auto& had = reaperNoteNames[(size_t) n];
        if (w == had) continue;
        if (w.isEmpty())
        {
            // the pad was cleared: take the name off, unless someone has renamed the note in REAPER since
            const char* cur = Get != nullptr ? Get (proj, track, n, 0) : nullptr;
            if (cur == nullptr || String::fromUTF8 (cur) == had) Set (proj, track, n, -1, "");
        }
        else
        {
            const char* cur = Get != nullptr ? Get (proj, track, n, 0) : nullptr;
            if (cur == nullptr || String::fromUTF8 (cur) != w) Set (proj, track, n, -1, w.toRawUTF8());   // -1: every MIDI channel
        }
    }
    reaperNoteNames = want;
}

void SamplerProcessor::timerCallback()
{
    syncReaperNoteNames();
    // free what nothing (not even a sounding voice) uses any more
    for (int i = programPool.size(); --i >= 0;)
        if (programPool.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
            programPool.remove (i);
    for (auto it = sampleCache.begin(); it != sampleCache.end();)
        it = it->second->getReferenceCount() == 1 ? sampleCache.erase (it) : std::next (it);
}

SampleData::Ptr SamplerProcessor::loadSample (const File& f)
{
    const auto key = f.getFullPathName();
    if (auto it = sampleCache.find (key); it != sampleCache.end()) return it->second;

    std::unique_ptr<AudioFormatReader> reader (formatManager.createReaderFor (f));
    if (reader == nullptr) return nullptr;
    const auto len = (int) jmin (reader->lengthInSamples, (int64) (reader->sampleRate * 180.0));
    if (len < 2) return nullptr;

    SampleData::Ptr s = new SampleData();
    const int ch = (int) jmin (2u, reader->numChannels);
    s->buffer.setSize (ch, len);
    reader->read (&s->buffer, 0, len, 0, true, ch > 1);
    s->sampleRate = reader->sampleRate;
    s->file = f;
    const auto& md = reader->metadataValues;
    if (md.containsKey ("MidiUnityNote")) s->rootFromFile = md["MidiUnityNote"].getIntValue();
    if (md["NumSampleLoops"].getIntValue() > 0 && md.containsKey ("Loop0Start"))
    {
        s->loopStart = md["Loop0Start"].getIntValue();
        s->loopEnd = md["Loop0End"].getIntValue();
    }
    s->peak = s->buffer.getMagnitude (0, s->length());
    sampleCache[key] = s;
    return s;
}

void SamplerProcessor::setParam (const String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

const char* SamplerProcessor::padValueName (int idx)
{
    static const char* names[] = { "volume", "pan", "tune", "fine", "velsens", "start", "end", "attack", "decay",
                                   "sustain", "release", "ftype", "cutoff", "reso", "mode", "choke", "reverse", "select", "scratch", "position", "output", "loop", "loopstart", "loopend", "xfade" };
    return names[jlimit (0, numPadValues - 1, idx)];
}

RangedAudioParameter* SamplerProcessor::findParam (const String& id) const
{
    if (auto* p = apvts.getParameter (id)) return p;
    auto it = spareParams.find (id);
    return it != spareParams.end() ? it->second : nullptr;
}

RangedAudioParameter* SamplerProcessor::padTemplate (int idx) const
{
    return findParam (padParamID (0, padValueName (idx)));
}

void SamplerProcessor::setPadValue (int note, int idx, float v)
{
    if (note < 0 || note >= numPads || idx < 0 || idx >= numPadValues) return;
    auto* t = padTemplate (idx);
    v = t->convertFrom0to1 (t->convertTo0to1 (v));     // clamp and snap like the parameter would
    if (isParamPad (note)) setParam (padParamID (note - baseNote, padValueName (idx)), v);
    else padStore[(size_t) note][(size_t) idx] = v;
}

void SamplerProcessor::beginPadGesture (int note, int idx)
{
    if (isParamPad (note)) if (auto* p = apvts.getParameter (padParamID (note - baseNote, padValueName (idx)))) p->beginChangeGesture();
}

void SamplerProcessor::endPadGesture (int note, int idx)
{
    if (isParamPad (note)) if (auto* p = apvts.getParameter (padParamID (note - baseNote, padValueName (idx)))) p->endChangeGesture();
}

PadParams SamplerProcessor::getPadParams (int note) const
{
    auto v = [this, note] (int i) { return getPadValue (note, i); };
    PadParams pp;
    pp.volume = v (0); pp.pan = v (1); pp.tune = v (2); pp.fine = v (3); pp.velsens = v (4); pp.start = v (5); pp.end = v (6);
    pp.attack = v (7); pp.decay = v (8); pp.sustain = v (9); pp.release = v (10);
    pp.ftype = roundToInt (v (11)); pp.cutoff = v (12); pp.q = v (13);
    pp.mode = roundToInt (v (14)); pp.choke = roundToInt (v (15)); pp.reverse = v (16) > 0.5f; pp.select = v (17);
    pp.scratch = roundToInt (v (18)); pp.position = v (19); pp.output = roundToInt (v (20));
    pp.loop = roundToInt (v (21)); pp.loopStart = v (22); pp.loopEnd = v (23); pp.xfade = v (24);
    return pp;
}

void SamplerProcessor::setPadParams (int note, const PadParams& pp)
{
    const float vals[] = { pp.volume, pp.pan, pp.tune, pp.fine, pp.velsens, pp.start, pp.end, pp.attack, pp.decay, pp.sustain,
                           pp.release, (float) pp.ftype, pp.cutoff, pp.q, (float) pp.mode, (float) pp.choke, pp.reverse ? 1.0f : 0.0f, pp.select, (float) pp.scratch, pp.position, (float) pp.output,
                                                (float) pp.loop, pp.loopStart, pp.loopEnd, pp.xfade };
    for (int i = 0; i < numPadValues; ++i) setPadValue (note, i, vals[i]);
}

const std::vector<const char*>& SamplerProcessor::keysExtraIds()
{
    static const std::vector<const char*> ids {
        "k_f_slope", "k_f_drive", "k_f_vel", "k_f_key",
        "k_fe_on", "k_fe_amount", "k_fe_init", "k_fe_peak", "k_fe_sus", "k_fe_end", "k_fe_att", "k_fe_dec", "k_fe_rel",
        "k_fe_aslope", "k_fe_dslope", "k_fe_rslope", "k_fe_loop", "k_fe_time", "k_fe_timevel",
        "k_sh_on", "k_sh_type", "k_sh_amount",
        "k_a_init", "k_a_peak", "k_a_aslope", "k_a_dslope", "k_a_rslope", "k_a_loop", "k_a_time", "k_a_timevel",
        "k_pan", "k_panrnd", "k_time", "k_timekey", "k_voices", "k_retrig", "k_spread", "k_zshift", "k_glide", "k_glidetime" };
    return ids;
}

KeysGlobals SamplerProcessor::getKeysGlobals() const
{
    KeysGlobals g;
    g.attack = kAttack->load(); g.decay = kDecay->load(); g.sustain = kSustain->load(); g.release = kRelease->load();
    g.ftype = roundToInt (kFtype->load()); g.cutoff = kCutoff->load(); g.q = kReso->load(); g.velsens = kVelsens->load();
    g.select = kSelect->load(); g.selectorCc = keysSelectorCc.load();
    g.penv = pitchEnv();
    for (auto* id : keysExtraIds()) if (auto* v = apvts.getRawParameterValue (id)) g.settings[id] = v->load();
    return g;
}

void SamplerProcessor::applyKeysGlobals (const KeysGlobals& g)
{
    if (g.hasAttack) setParam ("k_attack", g.attack);
    if (g.hasDecay) setParam ("k_decay", g.decay);
    if (g.hasSustain) setParam ("k_sustain", g.sustain);
    if (g.hasRelease) setParam ("k_release", g.release);
    if (g.hasFilter) { setParam ("k_ftype", (float) g.ftype); setParam ("k_cutoff", g.cutoff); setParam ("k_reso", g.q); }
    setParam ("k_select", g.hasSelect ? g.select : 0.0f);
    {
        // the pitch envelope: as saved, or the defaults (off) for an instrument without one
        const auto& p = g.penv;
        setParam ("k_pe_on", p.on ? 1.0f : 0.0f); setParam ("k_pe_amount", p.amount);
        setParam ("k_pe_init", p.init * 100); setParam ("k_pe_peak", p.peak * 100); setParam ("k_pe_sus", p.sus * 100); setParam ("k_pe_end", p.end * 100);
        setParam ("k_pe_att", p.attMs); setParam ("k_pe_dec", p.decMs); setParam ("k_pe_rel", p.relMs);
        setParam ("k_pe_aslope", p.attSlope); setParam ("k_pe_dslope", p.decSlope); setParam ("k_pe_rslope", p.relSlope);
        setParam ("k_pe_loop", (float) p.loop); setParam ("k_pe_time", p.loopMs); setParam ("k_pe_timevel", p.timeVel);
    }
    // the Filter/Global page and the rest: as saved, or their defaults for an instrument without them
    for (auto* id : keysExtraIds())
        if (auto* q = apvts.getParameter (id))
        {
            auto it = g.settings.find (id);
            setParam (id, it != g.settings.end() ? it->second : q->convertFrom0to1 (q->getDefaultValue()));
        }
    keysSelectorCc = g.selectorCc;
    keysCcValue = -1;
}

void SamplerProcessor::setMode (Mode m)
{
    mode = (int) m;
    ++version;
}

String SamplerProcessor::getKitName() const
{
    auto f = getKitFile();
    if (f == File()) return {};
    auto n = f.getFileNameWithoutExtension();
    return n.endsWithIgnoreCase (".sfz") ? n.dropLastCharacters (4) : n;
}

//============================================================================== drum pads
bool SamplerProcessor::loadPad (int pad, const File& f)
{
    if (pad < 0 || pad >= numPads) return false;
    auto s = loadSample (f);
    if (s == nullptr) return false;
    auto p = getProgram()->copy();
    Layer l; l.path = f.getFullPathName(); l.sample = s;
    p->pads[(size_t) pad] = {};
    p->pads[(size_t) pad].layers.push_back (l);
    swapProgram (p);
    return true;
}

int SamplerProcessor::addLayers (int pad, const Array<File>& files)
{
    if (pad < 0 || pad >= numPads) return 0;
    auto p = getProgram()->copy();
    auto& slot = p->pads[(size_t) pad];
    const bool spread = slot.isSpread();      // ranges the user hasn't changed are re-spread to fit the new ones
    int added = 0;
    for (auto& f : files)
    {
        if ((int) slot.layers.size() >= maxLayers) break;
        auto s = loadSample (f);
        if (s == nullptr) continue;
        Layer l; l.path = f.getFullPathName(); l.sample = s;
        slot.layers.push_back (l);
        ++added;
    }
    if (added == 0) return 0;
    if (spread) slot.spread();
    swapProgram (p);
    return added;
}

void SamplerProcessor::setLayer (int pad, int index, const Layer& l)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    auto& ls = p->pads[(size_t) pad].layers;
    if (index < 0 || index >= (int) ls.size()) return;
    auto& d = ls[(size_t) index];
    d.selLo = jlimit (0, 127, jmin (l.selLo, l.selHi)); d.selHi = jlimit (0, 127, jmax (l.selLo, l.selHi));
    d.velLo = jlimit (1, 127, jmin (l.velLo, l.velHi)); d.velHi = jlimit (1, 127, jmax (l.velLo, l.velHi));
    d.volume = jlimit (-60.0f, 24.0f, l.volume);
    d.tune = jlimit (-48.0f, 48.0f, l.tune);
    swapProgram (p);
}

void SamplerProcessor::removeLayer (int pad, int index)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    auto& slot = p->pads[(size_t) pad];
    if (index < 0 || index >= (int) slot.layers.size()) return;
    const bool spread = slot.isSpread();
    slot.layers.erase (slot.layers.begin() + index);
    if (spread) slot.spread();
    swapProgram (p);
}

void SamplerProcessor::moveLayer (int pad, int from, int to)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    auto& ls = p->pads[(size_t) pad].layers;
    if (from < 0 || from >= (int) ls.size() || to < 0 || to >= (int) ls.size() || from == to) return;
    auto l = ls[(size_t) from];
    ls.erase (ls.begin() + from);
    ls.insert (ls.begin() + to, l);
    swapProgram (p);
}

bool SamplerProcessor::replaceLayerSample (int pad, int index, const File& f)
{
    if (pad < 0 || pad >= numPads) return false;
    auto s = loadSample (f);
    if (s == nullptr) return false;
    auto p = getProgram()->copy();
    auto& ls = p->pads[(size_t) pad].layers;
    if (index < 0 || index >= (int) ls.size()) return false;
    ls[(size_t) index].path = f.getFullPathName();
    ls[(size_t) index].sample = s;
    swapProgram (p);
    return true;
}

void SamplerProcessor::spreadLayers (int pad)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    p->pads[(size_t) pad].spread();
    swapProgram (p);
}

void SamplerProcessor::setPadCycle (int pad, int cycle)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    p->pads[(size_t) pad].cycle = jlimit (0, 2, cycle);
    swapProgram (p);
}

std::vector<int> SamplerProcessor::playingLayers (int pad, int velocity) const
{
    std::vector<int> out;
    if (pad < 0 || pad >= numPads) return out;
    auto p = getProgram();
    const int sel = roundToInt (modPosition (pad, selectorIdx) >= 0 ? padRanges[(size_t) selectorIdx].convertFrom0to1 (modPosition (pad, selectorIdx))
                                                                     : getPadValue (pad, selectorIdx));
    auto& ls = p->pads[(size_t) pad].layers;
    for (int i = 0; i < (int) ls.size(); ++i) if (ls[(size_t) i].matches (sel, velocity)) out.push_back (i);
    return out;
}

void SamplerProcessor::setPadLabel (int pad, const String& label)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    p->pads[(size_t) pad].label = PadSlot::cleanLabel (label);
    swapProgram (p);
}

void SamplerProcessor::clearPad (int pad)
{
    if (pad < 0 || pad >= numPads) return;
    auto p = getProgram()->copy();
    p->pads[(size_t) pad] = {};
    swapProgram (p);
}

//============================================================================== keys zones
int SamplerProcessor::rootFromName (const String& fileName)
{
    const auto base = fileName.upToLastOccurrenceOf (".", false, false);
    const int n = base.length();
    // a note name not glued to a letter on its left: C3, F#2, Bb1, C-1
    for (int i = 0; i < n; ++i)
    {
        const auto c = CharacterFunctions::toLowerCase (base[i]);
        if (c < 'a' || c > 'g' || (i > 0 && CharacterFunctions::isLetter (base[i - 1]))) continue;
        int j = i + 1;
        if (j < n && (base[j] == '#' || base[j] == 'b')) ++j;
        if (j < n && base[j] == '-') ++j;
        if (j < n && CharacterFunctions::isDigit (base[j])) ++j; else continue;
        if (j < n && CharacterFunctions::isDigit (base[j])) continue;      // two digits: not an octave
        const auto v = Notes::parse (base.substring (i, j), 3);
        if (v >= 0) return v;
    }
    // a bare MIDI number between separators: _60_, -072-
    StringArray parts;
    parts.addTokens (base, " _-.", "");
    for (auto& t : parts)
        if (t.length() >= 2 && t.length() <= 3 && t.containsOnly ("0123456789") && t.getIntValue() <= 127)
            return t.getIntValue();
    return -1;
}

int SamplerProcessor::layerFromName (const String& fileName)
{
    const auto base = fileName.upToLastOccurrenceOf (".", false, false).toLowerCase();
    StringArray t;
    t.addTokens (base, " _-.", "");
    static const StringArray dyn { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
    for (auto& s : t)
    {
        for (auto prefix : { "vel", "vl", "layer", "v", "l" })
            if (s.startsWith (prefix) && s.length() > (int) strlen (prefix) && s.substring ((int) strlen (prefix)).containsOnly ("0123456789"))
                return s.substring ((int) strlen (prefix)).getIntValue();
        if (dyn.contains (s)) return dyn.indexOf (s) + 1;
        if (s == "soft" || s == "quiet" || s == "light") return 2;
        if (s == "med" || s == "medium" || s == "mid") return 4;
        if (s == "hard" || s == "loud" || s == "strong") return 6;
    }
    return 0;
}

static void autoMap (std::vector<Zone>& zs, size_t from)
{
    std::set<int> layers;
    for (size_t i = from; i < zs.size(); ++i) layers.insert (zs[i].layer);
    for (int L : layers)
    {
        std::vector<int> roots;
        for (size_t i = from; i < zs.size(); ++i) if (zs[i].layer == L) roots.push_back (zs[i].root);
        std::sort (roots.begin(), roots.end());
        roots.erase (std::unique (roots.begin(), roots.end()), roots.end());
        for (size_t i = from; i < zs.size(); ++i)
        {
            auto& z = zs[i];
            if (z.layer != L) continue;
            const auto k = (size_t) (std::find (roots.begin(), roots.end(), z.root) - roots.begin());
            z.lokey = k == 0 ? 0 : (roots[k - 1] + z.root) / 2 + 1;
            z.hikey = k == roots.size() - 1 ? 127 : (z.root + roots[k + 1]) / 2;
        }
    }
    std::map<int, std::vector<Zone*>> byRoot;
    for (size_t i = from; i < zs.size(); ++i) byRoot[zs[i].root].push_back (&zs[i]);
    for (auto& [root, list] : byRoot)
    {
        std::vector<int> ls;
        for (auto* z : list) ls.push_back (z->layer);
        std::sort (ls.begin(), ls.end());
        ls.erase (std::unique (ls.begin(), ls.end()), ls.end());
        const int n = (int) ls.size();
        for (auto* z : list)
        {
            const int i = (int) (std::find (ls.begin(), ls.end(), z->layer) - ls.begin());
            z->lovel = i == 0 ? 1 : roundToInt (i * 127.0 / n) + 1;
            z->hivel = i == n - 1 ? 127 : roundToInt ((i + 1) * 127.0 / n);
        }
    }
}

int SamplerProcessor::addKeysSamples (const Array<File>& files)
{
    auto p = getProgram()->copy();
    undoStack.push_back (p->zones); redoStack.clear();
    const size_t from = p->zones.size();
    for (auto& f : files)
    {
        auto s = loadSample (f);
        if (s == nullptr) continue;
        Zone z;
        z.path = f.getFullPathName();
        z.sample = s;
        int root = rootFromName (f.getFileName());
        if (root < 0 && s->rootFromFile > 0 && s->rootFromFile < 128) root = s->rootFromFile;
        z.root = root < 0 ? 60 : root;
        z.layer = layerFromName (f.getFileName());
        if (s->loopStart >= 0 && s->loopEnd > s->loopStart)
        {
            z.loop = LoopMode::continuous; z.loopStart = s->loopStart; z.loopEnd = s->loopEnd;
        }
        p->zones.push_back (z);
    }
    const int added = (int) (p->zones.size() - from);
    if (added == 0) { undoStack.pop_back(); return 0; }
    autoMap (p->zones, from);
    selectedZone = (int) from;
    swapProgram (p);
    return added;
}

void SamplerProcessor::beginZoneGesture() { undoStack.push_back (getProgram()->zones); redoStack.clear(); }
void SamplerProcessor::endZoneGesture (bool changed) { if (! changed && ! undoStack.empty()) undoStack.pop_back(); }

void SamplerProcessor::setZone (int index, const Zone& z, bool recordUndo)
{
    auto p = getProgram()->copy();
    if (index < 0 || index >= (int) p->zones.size()) return;
    if (recordUndo) { undoStack.push_back (p->zones); redoStack.clear(); }
    p->zones[(size_t) index] = z;
    swapProgram (p);
}

void SamplerProcessor::setZones (std::vector<Zone> zs, bool recordUndo)
{
    auto p = getProgram()->copy();
    if (recordUndo) { undoStack.push_back (p->zones); redoStack.clear(); }
    p->zones = std::move (zs);
    selectedZone = jlimit (0, jmax (0, (int) p->zones.size() - 1), selectedZone);
    swapProgram (p);
}

void SamplerProcessor::deleteZone (int index)
{
    auto zs = getProgram()->zones;
    if (index < 0 || index >= (int) zs.size()) return;
    zs.erase (zs.begin() + index);
    setZones (zs);
}

void SamplerProcessor::duplicateZone (int index)
{
    auto zs = getProgram()->zones;
    if (index < 0 || index >= (int) zs.size()) return;
    zs.push_back (zs[(size_t) index]);
    selectedZone = (int) zs.size() - 1;
    setZones (zs);
}

void SamplerProcessor::autoMapZones()
{
    auto zs = getProgram()->zones;
    autoMap (zs, 0);
    setZones (zs);
}

bool SamplerProcessor::undo()
{
    if (undoStack.empty()) return false;
    auto p = getProgram()->copy();
    redoStack.push_back (p->zones);
    p->zones = undoStack.back(); undoStack.pop_back();
    selectedZone = jlimit (0, jmax (0, (int) p->zones.size() - 1), selectedZone);
    swapProgram (p);
    return true;
}

bool SamplerProcessor::redo()
{
    if (redoStack.empty()) return false;
    auto p = getProgram()->copy();
    undoStack.push_back (p->zones);
    p->zones = redoStack.back(); redoStack.pop_back();
    swapProgram (p);
    return true;
}

//============================================================================== SFZ files
String SamplerProcessor::loadSfz (const File& f)
{
    if (! f.existsAsFile()) return "Could not open " + f.getFileName();
    const auto parsed = Sfz::parseFile (f);
    auto p = getProgram()->copy();
    int missing = 0;

    if (getMode() == drum)
    {
        int skipped = 0;
        auto pads = Sfz::toPads (parsed, skipped);
        p->pads = {};
        p->mappings.clear();
        int n = 0;
        for (int i = 0; i < numPads; ++i)
        {
            if (! pads[(size_t) i]) { setPadParams (i, PadParams()); continue; }
            auto& d = *pads[(size_t) i];
            auto pp = d.pp;
            auto& slot = p->pads[(size_t) i];
            slot.cycle = d.cycle;
            slot.layers = d.layers;
            slot.label = d.label;
            for (auto& l : slot.layers)
            {
                l.sample = loadSample (File (l.path));
                if (l.sample == nullptr) ++missing;
            }
            if (auto s = slot.layers.front().sample)
            {
                pp.start = jmin (1.0f, (float) d.offset / (float) s->length());
                pp.end = d.end > 0 ? jmin (1.0f, (float) (d.end + 1) / (float) s->length()) : 1.0f;
                if (d.loopStart >= 0) pp.loopStart = jmin (1.0f, (float) d.loopStart / (float) s->length());
                if (d.loopEnd >= 0) pp.loopEnd = jmin (1.0f, (float) (d.loopEnd + 1) / (float) s->length());
                if (pp.loop > 0 && d.loopStart < 0 && d.loopEnd < 0 && s->loopStart >= 0 && s->loopEnd > s->loopStart)
                {   // a loop without points: the WAV's own
                    pp.loopStart = (float) s->loopStart / (float) s->length();
                    pp.loopEnd = (float) (s->loopEnd + 1) / (float) s->length();
                }
            }
            setPadParams (i, pp);
            for (auto& m : d.maps) p->mappings.push_back (m);
            ++n;
        }
        drumFile = f;
        swapProgram (p);
        auto msg = "Loaded " + getKitName() + ": " + String (n) + " pads";
        int layers = 0;
        for (auto& s : p->pads) layers += s.layers.size() > 1 ? (int) s.layers.size() : 0;
        if (layers > 0) msg << ", " << layers << " layers";
        if (skipped > 0) msg << ", " << skipped << " region" << (skipped == 1 ? "" : "s") << " skipped";
        if (parsed.foundNearby > 0) msg << ", " << parsed.foundNearby << " found elsewhere";
        if (missing > 0) msg << ", " << missing << " missing";
        return msg;
    }

    KeysGlobals g;
    auto zs = Sfz::toZones (parsed, g);
    for (auto& z : zs)
    {
        z.sample = loadSample (File (z.path));
        if (z.sample == nullptr) ++missing;
    }
    undoStack.push_back (p->zones); redoStack.clear();
    p->zones = zs;
    applyKeysGlobals (g);
    keysFile = f;
    selectedZone = 0;
    swapProgram (p);
    auto msg = "Loaded " + getKitName() + ": " + String ((int) zs.size()) + " zones";
    if (parsed.foundNearby > 0) msg << ", " << parsed.foundNearby << " found elsewhere";
        if (missing > 0) msg << ", " << missing << " missing";
    return msg;
}

String SamplerProcessor::saveSfz (const File& target, bool collect)
{
    auto f = target.hasFileExtension ("sfz") || target.getFileName().endsWithIgnoreCase (".sfz.txt") ? target : target.withFileExtension ("sfz");
    const auto dir = f.getParentDirectory();
    auto name = f.getFileNameWithoutExtension();
    if (name.endsWithIgnoreCase (".sfz")) name = name.dropLastCharacters (4);
    auto prog = getProgram();

    StringArray paths;
    if (getMode() == drum) for (auto& s : prog->pads) for (auto& l : s.layers) paths.addIfNotAlreadyThere (l.path);
    else for (auto& z : prog->zones) paths.addIfNotAlreadyThere (z.path);
    paths.removeEmptyStrings();
    if (paths.isEmpty()) return "Could not save: no samples";

    Sfz::Collected c;
    if (collect)
    {
        c = Sfz::collect (paths, dir.getChildFile (name + " Samples"));
        if (c.error.isNotEmpty()) return "Could not save: " + c.error;
    }
    auto mapPath = [&] (const String& p) { return collect && c.newPath.count (p) ? c.newPath[p] : p; };

    String text;
    if (getMode() == drum)
    {
        std::array<PadParams, numPads> pp;
        for (int i = 0; i < numPads; ++i) pp[(size_t) i] = getPadParams (i);
        text = Sfz::writeDrum (name, *prog, pp, dir, mapPath);
    }
    else text = Sfz::writeKeys (name, *prog, getKeysGlobals(), dir, mapPath);

    if (juce::StringArray keep; f.existsAsFile() && PresetLibrary::readTagLine (f.loadFileAsString(), keep))
        text = PresetLibrary::withTagLine (text, keep);      // saving over a preset keeps its tags
    if (! dir.createDirectory() || ! f.replaceWithText (text)) return "Could not save: can't write " + f.getFullPathName();

    if (collect)
    {
        auto p = prog->copy();
        for (auto& s : p->pads) for (auto& l : s.layers) l.path = mapPath (l.path);
        for (auto& z : p->zones) z.path = mapPath (z.path);
        swapProgram (p);
    }
    (getMode() == drum ? drumFile : keysFile) = f;
    ++version;

    String msg = (collect ? "Collected and saved " : "Saved ") + name;
    if (collect)
    {
        msg << " (" << c.copied << " sample" << (c.copied == 1 ? "" : "s") << " copied to \"" << name << " Samples\"";
        if (c.missing > 0) msg << ", " << c.missing << " missing not copied";
        msg << ")";
    }
    return msg;
}

void SamplerProcessor::clearAll()
{
    auto p = getProgram()->copy();
    if (getMode() == drum)
    {
        p->pads = {};
        p->mappings.clear();
        for (int i = 0; i < numPads; ++i) setPadParams (i, PadParams());
        drumFile = File();
    }
    else
    {
        undoStack.push_back (p->zones); redoStack.clear();
        p->zones.clear();
        keysFile = File();
    }
    swapProgram (p);
}

//============================================================================== missing samples
int SamplerProcessor::countMissing() const
{
    auto p = getProgram();
    int n = 0;
    StringArray seen;     // files, not uses of them
    if (getMode() == drum) { for (auto& s : p->pads) for (auto& l : s.layers) if (l.missing()) seen.addIfNotAlreadyThere (l.path); }
    else for (auto& z : p->zones) if (z.missing()) seen.addIfNotAlreadyThere (z.path);
    n = seen.size();
    return n;
}

String SamplerProcessor::firstMissingName() const
{
    auto p = getProgram();
    if (getMode() == drum) { for (auto& s : p->pads) if (auto* l = s.firstMissing()) return File (l->path).getFileName(); }
    else for (auto& z : p->zones) if (z.missing()) return File (z.path).getFileName();
    return {};
}

int SamplerProcessor::relinkIn (const File& dir, bool recursive)
{
    auto p = getProgram()->copy();
    std::map<String, File> found;      // lower-case file name -> file
    StringArray wanted;
    for (auto& s : p->pads) for (auto& l : s.layers) if (l.missing()) wanted.add (File (l.path).getFileName().toLowerCase());
    for (auto& z : p->zones) if (z.missing()) wanted.add (File (z.path).getFileName().toLowerCase());
    if (wanted.isEmpty() || ! dir.isDirectory()) return 0;

    for (const auto& e : RangedDirectoryIterator (dir, recursive, "*", File::findFiles))
    {
        const auto n = e.getFile().getFileName().toLowerCase();
        if (n.startsWith (".") || n.endsWith (".asd") || n.endsWith (".reapeaks")) continue;   // hidden / analysis files
        if (wanted.contains (n) && ! found.count (n)) found[n] = e.getFile();
    }

    int fixed = 0;
    std::map<String, std::pair<String, SampleData::Ptr>> done;   // old path -> new path, sample
    auto fix = [&] (String& path, SampleData::Ptr& sample)
    {
        if (auto d = done.find (path); d != done.end()) { std::tie (path, sample) = d->second; return; }
        auto it = found.find (File (path).getFileName().toLowerCase());
        if (it == found.end()) return;
        auto s = loadSample (it->second);
        if (s == nullptr) return;
        done[path] = { it->second.getFullPathName(), s };
        path = it->second.getFullPathName(); sample = s; ++fixed;
    };
    for (auto& s : p->pads) for (auto& l : s.layers) if (l.missing()) fix (l.path, l.sample);
    for (auto& z : p->zones) if (z.missing()) fix (z.path, z.sample);
    if (fixed > 0) swapProgram (p);
    return fixed;
}

int SamplerProcessor::locate (int index, const File& f)
{
    auto p = getProgram()->copy();
    auto s = loadSample (f);
    if (s == nullptr) return 0;
    if (getMode() == drum)
    {
        if (index < 0 || index >= numPads) return 0;
        auto& ls = p->pads[(size_t) index].layers;
        if (ls.empty()) { Layer l; l.path = f.getFullPathName(); l.sample = s; ls.push_back (l); }
        else
        {
            auto it = std::find_if (ls.begin(), ls.end(), [] (const Layer& l) { return l.missing(); });   // the first missing layer
            if (it == ls.end()) it = ls.begin();
            const auto old = it->path;
            for (auto& l : ls) if (l.path == old) { l.path = f.getFullPathName(); l.sample = s; }
        }
    }
    else
    {
        if (index < 0 || index >= (int) p->zones.size()) return 0;
        const auto old = p->zones[(size_t) index].path;
        for (auto& z : p->zones) if (z.path == old) { z.path = f.getFullPathName(); z.sample = s; }
    }
    swapProgram (p);
    return 1 + relinkIn (f.getParentDirectory(), false);
}

int SamplerProcessor::searchFolder (const File& dir) { return relinkIn (dir, true); }

//============================================================================== audio
float SamplerProcessor::padValue (int note, int idx) const
{
    const float m = modNow[(size_t) note][(size_t) idx];
    return m < 0 ? getPadValue (note, idx) : padRanges[(size_t) idx].convertFrom0to1 (m);
}

LiveParams SamplerProcessor::padLive (int note) const
{
    auto v = [this, note] (int i) { return padValue (note, i); };
    LiveParams lp;
    lp.attackMs = v (7); lp.decayMs = v (8); lp.sustain = v (9); lp.releaseMs = v (10);
    lp.ftype = roundToInt (v (11)); lp.cutoff = v (12); lp.q = v (13);
    lp.semis = v (2) + v (3) * 0.01;
    const float vol = v (0);
    const float g = vol <= -59.9f ? 0.0f : Decibels::decibelsToGain (vol);
    const float ang = (v (1) + 1.0f) * MathConstants<float>::pi * 0.25f;
    lp.gainL = g * std::cos (ang) * MathConstants<float>::sqrt2;
    lp.gainR = g * std::sin (ang) * MathConstants<float>::sqrt2;
    lp.scratch = roundToInt (v (18));
    lp.position = v (19);
    return lp;
}

LiveParams SamplerProcessor::keysLive() const
{
    LiveParams lp;
    lp.attackMs = kAttack->load(); lp.decayMs = kDecay->load(); lp.sustain = kSustain->load() / 100; lp.releaseMs = kRelease->load();
    lp.ftype = roundToInt (kFtype->load()); lp.cutoff = kCutoff->load(); lp.q = kReso->load();
    lp.semis = kTranspose->load() + kDetune->load() * 0.01 + bend * kBend->load();
    lp.penv = pitchEnv();
    lp.fenv = filterEnv();
    lp.aenv = volumeEnv(); lp.useAenv = true;
    lp.slope24 = gv ("k_f_slope") > 0.5f; lp.driveDb = gv ("k_f_drive");
    lp.fVel = gv ("k_f_vel"); lp.fKey = gv ("k_f_key");
    lp.shaper = gv ("k_sh_on") > 0.5f ? 1 + roundToInt (gv ("k_sh_type")) : 0; lp.shAmount = gv ("k_sh_amount") / 100;
    return lp;
}

Voice* SamplerProcessor::freeVoice()
{
    for (auto& v : voices) if (! v.active()) return &v;
    Voice* oldest = &voices[0];
    for (auto& v : voices) if (v.order() < oldest->order()) oldest = &v;
    return oldest;
}

void SamplerProcessor::handleMidi (const MidiMessage& m, const Program& prog, const std::array<LiveParams, numPads>& pl, const LiveParams& kl)
{
    const bool isDrum = mode.load() == drum;
    if (m.isController() && m.getControllerNumber() == keysSelectorCc.load()) keysCcValue = m.getControllerValue();   // Keys: CC moves the Selector
    if (m.isNoteOn())
    {
        const int note = m.getNoteNumber();
        const int vel = jlimit (1, 127, (int) m.getVelocity());
        const float fv = vel / 127.0f;
        keyDown[(size_t) note] = true;

        if (isDrum)
        {
            const int pad = note;
            padFlash[(size_t) pad] = fv;
            auto& slot = prog.pads[(size_t) pad];
            if (slot.layers.empty()) return;

            // the layers the Selector and velocity pick; with round robin / random only one of them
            const int sel = roundToInt (padValue (pad, selectorIdx));
            std::array<int, maxLayers> hits {};
            int nh = 0;
            for (int i = 0; i < (int) slot.layers.size() && nh < maxLayers; ++i)
                if (slot.layers[(size_t) i].sample != nullptr && slot.layers[(size_t) i].matches (sel, vel)) hits[(size_t) nh++] = i;
            if (nh == 0) return;
            if (nh > 1 && slot.cycle == PadSlot::roundRobin) { hits[0] = hits[(size_t) (rrCount[(size_t) pad]++ % (juce::uint32) nh)]; nh = 1; }
            else if (nh > 1 && slot.cycle == PadSlot::random) { hits[0] = hits[(size_t) rng.nextInt (nh)]; nh = 1; }

            auto pp = getPadParams (pad);
            pp.start = padValue (pad, 5); pp.end = padValue (pad, 6); pp.velsens = padValue (pad, 4);
            if (pp.choke > 0)
                for (auto& v : voices) if (v.active() && v.chokeGroup() == pp.choke) v.choke();

            for (int h = 0; h < nh; ++h)
            {
                auto& layer = slot.layers[(size_t) hits[(size_t) h]];
                auto s = layer.sample;
                VoiceStart st;
                st.sample = s; st.note = note; st.pad = pad; st.choke = pp.choke;
                const double last = s->length() - 1;
                double a = jlimit (0.0, 1.0, (double) pp.start) * last, b = jlimit (0.0, 1.0, (double) pp.end) * last;
                if (b < a) std::swap (a, b);
                if (b - a < 1) b = jmin (last, a + 1);
                st.startFrame = a; st.endFrame = b; st.reverse = pp.reverse;
                st.loop = pp.mode == 0 ? LoopMode::oneShot : LoopMode::none;
                const int lm = roundToInt (padValue (pad, loopIdx));
                if (lm > 0 && ! pp.reverse)    // the same looping as Keys zones (forwards only)
                {
                    double ls = jlimit (0.0, 1.0, (double) jmin (padValue (pad, loopStartIdx), padValue (pad, loopEndIdx))) * last;
                    double le = jlimit (0.0, 1.0, (double) jmax (padValue (pad, loopStartIdx), padValue (pad, loopEndIdx))) * last;
                    ls = jlimit (a, b, ls); le = jlimit (a, b, le);
                    if (le - ls >= 2)
                    {
                        st.loop = lm == 1 ? LoopMode::continuous : LoopMode::sustain;
                        st.loopStart = ls; st.loopEnd = le;
                        st.loopXfade = padValue (pad, xfadeIdx) * 0.001 * s->sampleRate;
                    }
                }
                st.semis = layer.tune;
                st.gainL = st.gainR = (1.0f + pp.velsens * (fv - 1.0f)) * Decibels::decibelsToGain (layer.volume, -60.0f) * peakLimitGain (*s);
                freeVoice()->start (std::move (st), ++voiceCounter, pl[(size_t) pad]);
            }
            return;
        }

        const int ksel = keysSelector();
        // Ableton-style global settings: Retrigger, Voices, Zone Shift, Glide, Time and Time<Key, Pan, Spread
        if (gv ("k_retrig") > 0.5f)
            for (auto& v : voices) if (v.active() && v.pad() < 0 && v.note() == note && ! v.isChoking()) v.choke();      // the same key again: the old one stops
        {
            const int limit = voicesFor (roundToInt (gv ("k_voices")));
            for (;;)
            {
                // notes sounding (each can have several voices: layers, Spread)
                std::set<int> notes; const Voice* oldest = nullptr;
                for (auto& v : voices)
                    if (v.active() && v.pad() < 0 && ! v.isChoking()) { notes.insert (v.note()); if (oldest == nullptr || v.order() < oldest->order()) oldest = &v; }
                if ((int) notes.size() < limit || oldest == nullptr) break;
                const int gone = oldest->note();
                for (auto& v : voices) if (v.active() && v.pad() < 0 && v.note() == gone) v.choke();
            }
        }
        const int zoneNote = jlimit (0, 127, note + roundToInt (gv ("k_zshift")));      // Zone Shift: other zones, same pitch
        bool otherKeyHeld = false;
        for (int k = 0; k < 128; ++k) if (k != note && keyDown[(size_t) k]) otherKeyHeld = true;
        const int glideMode = roundToInt (gv ("k_glide"));
        const double glideSemis = lastKeysNote >= 0 && (glideMode == 1 || (glideMode == 2 && otherKeyHeld)) ? (double) (lastKeysNote - note) : 0.0;
        lastKeysNote = note;
        const double envScale = std::pow (8.0, gv ("k_time") / 100.0) * std::pow (2.0, -gv ("k_timekey") / 100.0 * (note - 60) / 12.0);
        const float panRnd = gv ("k_panrnd") / 100.0f * (rng.nextFloat() * 2.0f - 1.0f) * 100.0f;
        const float spread = gv ("k_spread") / 100.0f;
        for (auto& z : prog.zones)
        {
            if (zoneNote < z.lokey || zoneNote > z.hikey || vel < z.lovel || vel > z.hivel || z.sample == nullptr) continue;
            if (ksel < z.selLo || ksel > z.selHi) continue;
            auto& s = *z.sample;
            VoiceStart st;
            st.sample = z.sample; st.note = note; st.zone = (int) (&z - prog.zones.data());
            st.velocity = vel / 127.0f;
            st.envScale = envScale;
            st.glideSemis = glideSemis; st.glideMs = gv ("k_glidetime");
            const int last = s.length() - 1;
            st.endFrame = (z.end < 0 || z.end > last) ? last : z.end;
            st.startFrame = jlimit (0.0, jmax (0.0, st.endFrame - 1), (double) z.offset);
            st.reverse = z.reverse;
            st.loop = z.reverse ? (z.loop == LoopMode::oneShot ? LoopMode::oneShot : LoopMode::none) : z.loop;   // backwards: no loop, like the drum pads
            st.loopEnd = (z.loopEnd < 0 || z.loopEnd > st.endFrame) ? st.endFrame : z.loopEnd;
            st.loopStart = jlimit (0.0, jmax (0.0, st.loopEnd - 1), (double) z.loopStart);
            if ((st.loop == LoopMode::continuous || st.loop == LoopMode::sustain) && st.loopEnd - st.loopStart < 2) st.loop = LoopMode::none;
            st.loopXfade = z.xfade * 0.001 * s.sampleRate;
            st.pingPong = z.pingPong;
            st.loopTune = std::pow (2.0, z.loopDetune / 1200.0);
            st.relTune = std::pow (2.0, z.releaseDetune / 1200.0);
            if (st.loop == LoopMode::sustain && z.releaseLoop > 0)
            {
                const double rs = z.releaseLoopStart < 0 ? (st.loopEnd + st.endFrame) / 2 : (double) z.releaseLoopStart;
                st.relLoopStart = jlimit (st.startFrame, jmax (st.startFrame, st.endFrame - 2), rs);
                st.relLoop = st.endFrame - st.relLoopStart >= 2 ? z.releaseLoop : 0;
                st.relXfade = z.releaseXfade * 0.001 * s.sampleRate;
            }
            st.semis = (note - z.root) * z.keytrack / 100.0 + z.tune / 100.0;

            const float vt = z.veltrack / 100.0f * kVelsens->load() / 100.0f;
            float g = Decibels::decibelsToGain (z.volume, -144.0f) * (1 - vt + vt * fv * fv) * peakLimitGain (s);
            if (z.xinHi > z.xinLo) g *= std::sqrt (jlimit (0.0f, 1.0f, (float) (vel - z.xinLo) / (float) (z.xinHi - z.xinLo)));
            if (z.xoutHi > z.xoutLo) g *= std::sqrt (1.0f - jlimit (0.0f, 1.0f, (float) (vel - z.xoutLo) / (float) (z.xoutHi - z.xoutLo)));
            const float ang = (jlimit (-100.0f, 100.0f, z.pan + gv ("k_pan") + panRnd) / 100.0f + 1.0f) * MathConstants<float>::pi * 0.25f;
            st.gainL = g * std::cos (ang) * MathConstants<float>::sqrt2;
            st.gainR = g * std::sin (ang) * MathConstants<float>::sqrt2;
            if (spread > 0)
            {
                // Spread: two voices, detuned apart (up to +-25 cents) and spread left and right
                VoiceStart a = st, b = st;
                a.semis += spread * 0.25; b.semis -= spread * 0.25;
                const float k = MathConstants<float>::sqrt2 * 0.5f;
                a.gainL *= k * (1.0f + spread); a.gainR *= k * (1.0f - spread);
                b.gainL *= k * (1.0f - spread); b.gainR *= k * (1.0f + spread);
                freeVoice()->start (std::move (a), ++voiceCounter, kl);
                freeVoice()->start (std::move (b), ++voiceCounter, kl);
            }
            else freeVoice()->start (std::move (st), ++voiceCounter, kl);
        }
    }
    else if (m.isNoteOff())
    {
        const int note = m.getNoteNumber();
        keyDown[(size_t) note] = false;
        for (auto& v : voices) if (v.active() && v.note() == note) v.noteOff (! isDrum && pedal);
    }
    if (m.isController())          handleController (Mapping::cc, m.getControllerNumber(), m.getChannel(), m.getControllerValue() / 127.0f, prog);
    else if (m.isPitchWheel())     handleController (Mapping::pitchBend, 0, m.getChannel(), m.getPitchWheelValue() / 16383.0f, prog);
    else if (m.isChannelPressure()) handleController (Mapping::aftertouch, 0, m.getChannel(), m.getChannelPressureValue() / 127.0f, prog);

    if (m.isNoteOnOrOff()) {}
    else if (m.isSustainPedalOn())  pedal = true;
    else if (m.isSustainPedalOff()) { pedal = false; for (auto& v : voices) v.pedalUp(); }
    else if (m.isPitchWheel())      bend = (m.getPitchWheelValue() - 8192) / 8192.0;
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices) v.kill();
        for (auto& k : keyDown) k = false;
        pedal = false;
    }
}

void SamplerProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    if (mode.load() != lastMode) { for (auto& v : voices) v.kill(); lastMode = mode.load(); }

    Program::Ptr prog;
    {
        const SpinLock::ScopedTryLockType sl (programLock);
        if (! sl.isLocked()) return;          // being swapped right now: skip one block
        prog = program;
    }

    // pitch bend first so this block's notes start at the right pitch
    for (const auto meta : midi) { auto m = meta.getMessage(); if (m.isPitchWheel()) bend = (m.getPitchWheelValue() - 8192) / 8192.0; }

    // mappings: reset after edits, then glide each active setting towards its controller value (~15 ms)
    if (modReset.load() != modResetSeen)
    {
        modResetSeen = modReset.load();
        for (auto& row : modTarget) row.fill (-1.0f);
        for (auto& row : modNow) row.fill (-1.0f);
        for (auto& row : modShown) for (auto& v : row) v = -1.0f;
    }
    {
        const float k = 1.0f - std::exp (-(float) n / (0.015f * (float) currentRate));
        for (int p = 0; p < numPads; ++p)
            for (int i = 0; i < numPadValues; ++i)
            {
                const float t = modTarget[(size_t) p][(size_t) i];
                if (t < 0) continue;
                float& now = modNow[(size_t) p][(size_t) i];
                now = std::abs (t - now) < 1.0e-4f ? t : now + (t - now) * k;
                modShown[(size_t) p][(size_t) i] = now;
            }
    }

    // live settings of every pad with a sample (in Drum mode)
    std::array<LiveParams, numPads> pl;
    if (mode.load() == drum)
        for (int p = 0; p < numPads; ++p) if (! prog->pads[(size_t) p].layers.empty()) { pl[(size_t) p] = padLive (p); pl[(size_t) p].block = n; }
    if (const float ks = kSelect->load(); ks != lastKSelect) { if (lastKSelect >= 0) keysCcValue = -1; lastKSelect = ks; }
    const auto kl = keysLive();
    for (auto& v : voices) if (v.active()) v.update (v.pad() >= 0 ? pl[(size_t) v.pad()] : kl);

    // outputs: Main, and the extra ones the host has switched on (a pad on one that's off plays through Main)
    std::array<AudioBuffer<float>, numOutputs> outs;
    std::array<int, numPads> padOut {};
    const int buses = getBusCount (false);
    for (int b = 0; b < numOutputs; ++b)
        if (b < buses && getBus (false, b) != nullptr && getBus (false, b)->isEnabled() && getBus (false, b)->getNumberOfChannels() > 0
            && getChannelIndexInProcessBlockBuffer (false, b, 0) + getBus (false, b)->getNumberOfChannels() <= buffer.getNumChannels())
            outs[(size_t) b] = getBusBuffer (buffer, false, b);
    if (outs[0].getNumChannels() == 0) outs[0] = AudioBuffer<float> (buffer.getArrayOfWritePointers(), jmin (2, buffer.getNumChannels()), n);
    if (mode.load() == drum)
        for (int p = 0; p < numPads; ++p)
        {
            const int o = jlimit (0, numOutputs - 1, roundToInt (padValue (p, outputIdx)));
            padOut[(size_t) p] = outs[(size_t) o].getNumChannels() > 0 ? o : 0;
        }
    auto renderAll = [&] (int from, int count)
    {
        for (auto& v : voices)
            if (v.active()) v.render (outs[(size_t) (v.pad() >= 0 ? padOut[(size_t) v.pad()] : 0)], from, count);
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int t = jlimit (0, n, meta.samplePosition);
        if (t > pos) renderAll (pos, t - pos);
        pos = t;
        handleMidi (meta.getMessage(), *prog, pl, kl);
    }
    if (n > pos) renderAll (pos, n - pos);

    // playheads for the waveform: each pad's newest voice
    {
        std::array<juce::uint64, numPads> newest {};
        std::array<float, numPads> ph;
        ph.fill (-1.0f);
        for (auto& v : voices)
            if (v.active() && v.pad() >= 0 && v.order() >= newest[(size_t) v.pad()]) { newest[(size_t) v.pad()] = v.order(); ph[(size_t) v.pad()] = v.playhead(); }
        for (int p = 0; p < numPads; ++p) playheads[(size_t) p].store (ph[(size_t) p], std::memory_order_relaxed);
    }
    {
        juce::uint64 newest = 0; int z = -1; float zp = -1;
        for (auto& v : voices)
            if (v.active() && v.pad() < 0 && v.order() >= newest) { newest = v.order(); z = v.zone(); zp = v.samplePos(); }
        keysPlayZone.store (z, std::memory_order_relaxed);
        keysPlayPos.store (zp, std::memory_order_relaxed);
    }

    const float m = master->load();
    buffer.applyGain (m <= -59.9f ? 0.0f : Decibels::decibelsToGain (m));
}

//============================================================================== MIDI mappings
juce::String SamplerProcessor::padValueLabel (int idx) const
{
    static const char* names[] = { "Volume", "Pan", "Transpose", "Detune", "Vel > Vol", "Start", "End", "Attack", "Decay",
                                   "Sustain", "Release", "Filter", "Frequency", "Resonance", "Trigger", "Choke", "Reverse", "Selector", "Scratch", "Position", "Output", "Loop", "Loop Start", "Loop End", "Crossfade" };
    return names[jlimit (0, numPadValues - 1, idx)];
}

void SamplerProcessor::applyMapping (const Mapping& mp, float v)
{
    auto& r = padRanges[(size_t) mp.param];
    const float a = r.convertTo0to1 (jlimit (r.start, r.end, mp.min)), b = r.convertTo0to1 (jlimit (r.start, r.end, mp.max));
    const float target = a + (b - a) * jlimit (0.0f, 1.0f, v);
    auto& now = modNow[(size_t) mp.pad][(size_t) mp.param];
    if (now < 0) now = r.convertTo0to1 (jlimit (r.start, r.end, getPadValue (mp.pad, mp.param)));   // glide from where it was
    modTarget[(size_t) mp.pad][(size_t) mp.param] = target;
}

void SamplerProcessor::handleController (int source, int number, int channel, float v, const Program& prog)
{
    if (learnPad.load() >= 0 && learnedSource.load() < 0 && ! (source == Mapping::cc && (number == 64 || number >= 120)))
    {
        learnedNumber = number; learnedChannel = channel;
        learnedSource = source;                    // set last: the message thread waits for this
    }
    if (mode.load() != drum) return;
    for (auto& mp : prog.mappings)
        if (mp.source == source && (source != Mapping::cc || mp.number == number) && (mp.channel == 0 || mp.channel == channel)
            && mp.pad >= 0 && mp.pad < numPads && isMappable (mp.param))
            applyMapping (mp, v);
}

Mapping SamplerProcessor::defaultMapping (int pad, int param, int source, int number, int channel) const
{
    Mapping m;
    m.pad = pad; m.param = param; m.source = source; m.number = number; m.channel = channel;
    auto& r = padRanges[(size_t) param];
    m.min = r.start; m.max = r.end;
    const float base = getPadValue (pad, param);
    if (param == 2) { const float w = source == Mapping::pitchBend ? 2.0f : 12.0f; m.min = jmax (r.start, base - w); m.max = jmin (r.end, base + w); }
    if (param == 3 && source == Mapping::pitchBend) { m.min = -50; m.max = 50; }
    return m;
}

void SamplerProcessor::addMapping (const Mapping& mp)
{
    auto p = getProgram()->copy();
    p->mappings.erase (std::remove_if (p->mappings.begin(), p->mappings.end(), [&] (const Mapping& o) { return o.sameTarget (mp); }), p->mappings.end());
    p->mappings.push_back (mp);
    swapProgram (p);
    ++modReset;
}

void SamplerProcessor::setMapping (int index, const Mapping& mp)
{
    auto p = getProgram()->copy();
    if (index < 0 || index >= (int) p->mappings.size()) return;
    p->mappings[(size_t) index] = mp;
    swapProgram (p);
    ++modReset;
}

void SamplerProcessor::removeMapping (int index)
{
    auto p = getProgram()->copy();
    if (index < 0 || index >= (int) p->mappings.size()) return;
    p->mappings.erase (p->mappings.begin() + index);
    swapProgram (p);
    ++modReset;
}

void SamplerProcessor::removeMappingsFor (int pad, int param)
{
    auto p = getProgram()->copy();
    p->mappings.erase (std::remove_if (p->mappings.begin(), p->mappings.end(), [&] (const Mapping& o) { return o.pad == pad && o.param == param; }), p->mappings.end());
    swapProgram (p);
    ++modReset;
}

void SamplerProcessor::clearMappings()
{
    auto p = getProgram()->copy();
    p->mappings.clear();
    swapProgram (p);
    ++modReset;
}

void SamplerProcessor::startLearn (int pad, int param)
{
    learnedSource = -1;
    learnParam = param;
    learnPad = pad;
}

String SamplerProcessor::finishLearn()
{
    const int src = learnedSource.load(), pad = learnPad.load();
    if (pad < 0 || src < 0) return {};
    auto m = defaultMapping (pad, learnParam.load(), src, learnedNumber.load(), learnedChannel.load());
    learnPad = -1; learnedSource = -1;
    addMapping (m);
    auto* t = padTemplate (m.param);
    auto txt = [t, &m] (float v) { return t->getText (m.param == 2 || m.param == 3 ? t->convertTo0to1 (v) : t->convertTo0to1 (v), 0); };
    return m.sourceName() + " > " + Notes::name (pad) + " " + padValueLabel (m.param) + " (" + txt (m.min) + " to " + txt (m.max) + ")";
}

//============================================================================== state
void SamplerProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();
    auto p = getProgram();
    ValueTree s ("SAMPLER");
    s.setProperty ("mode", mode.load(), nullptr);
    s.setProperty ("drumFile", drumFile.getFullPathName(), nullptr);
    s.setProperty ("keysFile", keysFile.getFullPathName(), nullptr);
    s.setProperty ("selPad", selectedPad, nullptr);
    s.setProperty ("selZone", selectedZone, nullptr);
    s.setProperty ("drumView", drumView, nullptr);
    s.setProperty ("kselcc", keysSelectorCc.load(), nullptr);
    s.setProperty ("keysAxis", keysYAxis, nullptr);
    s.setProperty ("keysSnap", keysSnap, nullptr);
    s.setProperty ("keysMapHidden", keysMapHidden, nullptr);
    s.setProperty ("uiScale", uiScale, nullptr);
    s.setProperty ("pads", numPads, nullptr);       // pads are MIDI notes (older projects: 16 pads from note 36)
    for (int n = 0; n < numPads; ++n)
    {
        // settings of pads that aren't DAW parameters, when they differ from the defaults
        bool custom = false;
        StringArray vals;
        if (! isParamPad (n))
            for (int i = 0; i < numPadValues; ++i)
            {
                const float v = getPadValue (n, i);
                vals.add (String (v, 6));
                auto* t = padTemplate (i);
                if (std::abs (v - t->convertFrom0to1 (t->getDefaultValue())) > 1e-6f) custom = true;
            }
        auto& slot = p->pads[(size_t) n];
        if (slot.empty() && ! custom) continue;
        ValueTree pad ("PAD", { { "note", n }, { "path", slot.path() } });   // path: the first layer, for older versions
        if (custom) pad.setProperty ("values", vals.joinIntoString (" "), nullptr);
        if (slot.cycle != PadSlot::together) pad.setProperty ("cycle", slot.cycle, nullptr);
        if (slot.label.isNotEmpty()) pad.setProperty ("label", slot.label, nullptr);
        for (auto& l : slot.layers)
            pad.appendChild (ValueTree ("LAYER", { { "path", l.path }, { "sl", l.selLo }, { "sh", l.selHi }, { "vl", l.velLo }, { "vh", l.velHi },
                                                   { "vol", l.volume }, { "tune", l.tune } }), nullptr);
        s.appendChild (pad, nullptr);
    }
    for (auto& z : p->zones)
        s.appendChild (ValueTree ("ZONE", { { "path", z.path }, { "lokey", z.lokey }, { "hikey", z.hikey }, { "root", z.root },
            { "lovel", z.lovel }, { "hivel", z.hivel }, { "tune", z.tune }, { "volume", z.volume }, { "pan", z.pan },
            { "offset", z.offset }, { "end", z.end }, { "loop", (int) z.loop }, { "ls", z.loopStart }, { "le", z.loopEnd }, { "xf", z.xfade }, { "sl", z.selLo }, { "sh", z.selHi },
            { "xil", z.xinLo }, { "xih", z.xinHi }, { "xol", z.xoutLo }, { "xoh", z.xoutHi },
            { "ktrk", z.keytrack }, { "vtrk", z.veltrack }, { "layer", z.layer } }), nullptr);
    for (auto& m : p->mappings)
        s.appendChild (ValueTree ("MAP", { { "pad", m.pad }, { "param", m.param }, { "source", m.source }, { "number", m.number },
                                           { "channel", m.channel }, { "min", m.min }, { "max", m.max } }), nullptr);
    state.removeChild (state.getChildWithName ("SAMPLER"), nullptr);
    state.appendChild (s, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void SamplerProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = ValueTree::fromXml (*xml);
    auto s = tree.getChildWithName ("SAMPLER");
    tree.removeChild (s, nullptr);
    apvts.replaceState (tree);

    for (int n = 0; n < numPads; ++n)
        for (int i = 0; i < numPadValues; ++i)
            padStore[(size_t) n][(size_t) i] = padTemplate (i)->convertFrom0to1 (padTemplate (i)->getDefaultValue());

    // a project from before the split: EDP Sampler had the drum pads too. Their DAW parameters
    // (pads 36-51) aren't EDP Sampler's any more, so their saved values go into padStore.
    if (kind == keys)
        for (auto c : tree)
            if (c.hasType ("PARAM"))
            {
                const String id = c["id"];
                if (! id.startsWithChar ('p') || ! id.containsChar ('_')) continue;
                const int pad = id.substring (1).getIntValue() - 1;
                const String name = id.fromFirstOccurrenceOf ("_", false, false);
                if (pad < 0 || pad >= numParamPads) continue;
                for (int i = 0; i < numPadValues; ++i)
                    if (name == padValueName (i)) padStore[(size_t) (baseNote + pad)][(size_t) i] = (float) c["value"];
            }

    auto p = new Program();
    for (auto c : s)
    {
        if (c.hasType ("PAD"))
        {
            const int n = c.hasProperty ("note") ? (int) c["note"] : baseNote + (int) c["i"];
            if (n < 0 || n >= numPads) continue;
            auto& slot = p->pads[(size_t) n];
            slot.cycle = jlimit (0, 2, (int) c.getProperty ("cycle", 0));
            slot.label = c.getProperty ("label").toString();
            for (auto lc : c)
                if (lc.hasType ("LAYER"))
                {
                    Layer l;
                    l.path = lc["path"].toString();
                    l.sample = l.path.isEmpty() ? nullptr : loadSample (File (l.path));
                    l.selLo = lc.getProperty ("sl", 0); l.selHi = lc.getProperty ("sh", 127);
                    l.velLo = lc.getProperty ("vl", 1); l.velHi = lc.getProperty ("vh", 127);
                    l.volume = lc.getProperty ("vol", 0.0f); l.tune = lc.getProperty ("tune", 0.0f);
                    slot.layers.push_back (l);
                }
            const String path = c["path"];
            if (slot.layers.empty() && path.isNotEmpty())   // saved before layers existed
            {
                Layer l; l.path = path; l.sample = loadSample (File (path));
                slot.layers.push_back (l);
            }
            auto vals = StringArray::fromTokens (c["values"].toString(), " ", "");
            if (! isParamPad (n) && vals.size() >= 17)       // 17 values before the Selector existed
                for (int i = 0; i < jmin (numPadValues, vals.size()); ++i) padStore[(size_t) n][(size_t) i] = vals[i].getFloatValue();
        }
        else if (c.hasType ("MAP"))
        {
            Mapping m;
            m.pad = c["pad"]; m.param = c["param"]; m.source = c["source"]; m.number = c["number"]; m.channel = c["channel"];
            m.min = c["min"]; m.max = c["max"];
            if (m.pad >= 0 && m.pad < numPads && isMappable (m.param)) p->mappings.push_back (m);
        }
        else if (c.hasType ("ZONE"))
        {
            Zone z;
            z.path = c["path"]; z.sample = loadSample (File (z.path));
            z.lokey = c["lokey"]; z.hikey = c["hikey"]; z.root = c["root"]; z.lovel = c["lovel"]; z.hivel = c["hivel"];
            z.tune = c["tune"]; z.volume = c["volume"]; z.pan = c["pan"]; z.offset = c["offset"]; z.end = c["end"];
            z.loop = (LoopMode) (int) c["loop"]; z.loopStart = c["ls"]; z.loopEnd = c["le"]; z.xfade = c.getProperty ("xf", 0.0f);
            z.selLo = c.getProperty ("sl", 0); z.selHi = c.getProperty ("sh", 127);
            z.xinLo = c["xil"]; z.xinHi = c["xih"]; z.xoutLo = c["xol"]; z.xoutHi = c["xoh"];
            z.keytrack = c["ktrk"]; z.veltrack = c["vtrk"]; z.layer = c["layer"];
            p->zones.push_back (z);
        }
    }
    // EDP Drum Rack is always drums; EDP Sampler is keys, unless the project is an older one with drums in it
    mode = kind == drum ? (int) drum : (int) s.getProperty ("mode", kind == keys ? (int) keys : (int) drum);
    drumFile = s["drumFile"].toString().isEmpty() ? File() : File (s["drumFile"].toString());
    keysFile = s["keysFile"].toString().isEmpty() ? File() : File (s["keysFile"].toString());
    selectedPad = jlimit (0, numPads - 1, (int) s.getProperty ("selPad", baseNote));
    if (! s.hasProperty ("pads")) selectedPad = jlimit (0, numPads - 1, baseNote + (int) s.getProperty ("selPad", 0));
    drumView = jlimit (0, numPads - 16, ((int) s.getProperty ("drumView", baseNote) / 4) * 4);
    keysSelectorCc = (int) s.getProperty ("kselcc", -1);
    keysYAxis = (int) s.getProperty ("keysAxis", 0);
    keysSnap = (bool) s.getProperty ("keysSnap", false);
    keysMapHidden = (bool) s.getProperty ("keysMapHidden", false);
    uiScale = jlimit (0.6f, 2.0f, (float) s.getProperty ("uiScale", 1.0f));
    selectedZone = jmax (0, (int) s.getProperty ("selZone", 0));
    undoStack.clear(); redoStack.clear();
    swapProgram (p);
    ++modReset;
}

AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #ifdef EDP_PLUGIN_KIND
    return new SamplerProcessor (EDP_PLUGIN_KIND);      // set by CMakeLists.txt: 0 = EDP Drum Rack, 1 = EDP Sampler
   #else
    return new SamplerProcessor();
   #endif
}

//============================================================================== multi-out
int SamplerProcessor::autoAssignOutputs()
{
    auto prog = getProgram();
    int next = 1;
    for (int p = 0; p < numPads; ++p)
    {
        const bool has = ! prog->pads[(size_t) p].empty();
        const int o = has && next < outputCount() ? next++ : 0;
        if (has || roundToInt (getPadValue (p, outputIdx)) != 0)
        {
            beginPadGesture (p, outputIdx);
            setPadValue (p, outputIdx, (float) o);
            endPadGesture (p, outputIdx);
        }
    }
    return next - 1;
}

void SamplerProcessor::allOutputsToMain()
{
    for (int p = 0; p < numPads; ++p)
        if (roundToInt (getPadValue (p, outputIdx)) != 0)
        {
            beginPadGesture (p, outputIdx);
            setPadValue (p, outputIdx, 0);
            endPadGesture (p, outputIdx);
        }
}

std::vector<OutputTrack> SamplerProcessor::outputTracks() const
{
    auto prog = getProgram();
    std::map<int, StringArray> names;
    for (int p = 0; p < numPads; ++p)
    {
        const auto& slot = prog->pads[(size_t) p];
        const int o = roundToInt (getPadValue (p, outputIdx));
        if (! slot.empty() && o > 0) names[o].add (slot.displayName());   // the name you gave the pad, if any
    }
    std::vector<OutputTrack> out;
    for (auto& [o, n] : names) out.push_back ({ o, n.joinIntoString (" + ") });
    return out;
}

String SamplerProcessor::makeReaperTracks()
{
    if (outputCount() <= 1) return oneOutputNote();
    if (! inReaper()) return "Only works in REAPER (VST3)";
    if (outputTracks().empty()) autoAssignOutputs();
    else
    {
        // pads with a sample still on Main (added since the tracks were made): the next free outputs
        auto prog = getProgram();
        std::set<int> used;
        for (int p = 0; p < numPads; ++p) if (! prog->pads[(size_t) p].empty()) used.insert (roundToInt (getPadValue (p, outputIdx)));
        int next = 1;
        for (int p = 0; p < numPads; ++p)
        {
            if (prog->pads[(size_t) p].empty() || roundToInt (getPadValue (p, outputIdx)) != 0) continue;
            while (used.count (next)) ++next;
            if (next >= outputCount()) break;            // all 16 extra outputs taken: the rest stay on Main
            beginPadGesture (p, outputIdx);
            setPadValue (p, outputIdx, (float) next);
            endPadGesture (p, outputIdx);
            used.insert (next);
        }
    }
    return buildOutputTracks (reaper, outputTracks());
}

bool SamplerProcessor::loopPointsFromFile (int pad)
{
    if (pad < 0 || pad >= numPads) return false;
    auto prog = getProgram();
    auto s = prog->pads[(size_t) pad].sample();
    if (s == nullptr || s->loopStart < 0 || s->loopEnd <= s->loopStart) return false;
    const float len = (float) s->length();
    for (auto [i, v] : { std::pair<int, float> { loopStartIdx, (float) s->loopStart / len }, { loopEndIdx, (float) (s->loopEnd + 1) / len } })
    {
        beginPadGesture (pad, i);
        setPadValue (pad, i, v);
        endPadGesture (pad, i);
    }
    return true;
}
