#pragma once
#include "UI.h"
#include "PluginProcessor.h"

// The Keys page's Pitch and Filter/Global tabs, laid out like Ableton Sampler's Pitch/Osc and Filter/Global pages.
// Everything is a DAW parameter, so it's automatable and saved with the project and the .sfz.

//==============================================================================
// Which parameters an envelope uses, and how its levels are drawn
struct EnvSpec
{
    juce::String prefix;                 // "k_pe_", "k_fe_", or "" for the volume envelope
    bool volume = false;                 // levels in dB (Initial, Peak) and Sustain in % gain; no End
    juce::String id (const char* what) const
    {
        if (! volume) return prefix + what;
        const juce::String w (what);
        if (w == "init") return "k_a_init";
        if (w == "peak") return "k_a_peak";
        if (w == "sus") return "k_sustain";
        if (w == "att") return "k_attack";
        if (w == "dec") return "k_decay";
        if (w == "rel") return "k_release";
        return "k_a_" + w;               // aslope, dslope, rslope, loop, time, timevel
    }
};

// The envelope drawn from the parameters. Squares: drag to move a level (up/down) and a time (sideways).
// Circles: drag up/down to bend that segment.
class EnvGraph : public juce::Component, private juce::Timer
{
public:
    EnvGraph (juce::AudioProcessorValueTreeState& s, EnvSpec sp) : apvts (s), spec (std::move (sp)) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::bg);
        g.fillRoundedRectangle (r, 4);
        const bool on = spec.volume || value (spec.prefix + "on") > 0.5f;
        layoutPoints();
        if (! spec.volume)
        {
            g.setColour (Theme::line);
            const float y0 = yOf (0);
            for (float x = area.getX(); x < area.getRight(); x += 6) g.drawLine (x, y0, x + 3, y0, 1);
        }
        juce::Path p;
        p.startNewSubPath (pts[0]);
        auto seg = [&] (int a, int b, float slope)
        {
            for (int i = 1; i <= 24; ++i)
            {
                const float t = i / 24.0f;
                p.lineTo (pts[a].x + (pts[b].x - pts[a].x) * t, pts[a].y + (pts[b].y - pts[a].y) * (float) EnvGen::shape (t, slope));
            }
        };
        seg (0, 1, value (spec.id ("aslope")));
        seg (1, 2, value (spec.id ("dslope")));
        p.lineTo (pts[3]);
        seg (3, 4, value (spec.id ("rslope")));
        g.setColour (on ? juce::Colour (0xff7fd1ff) : Theme::dim);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        for (int i = 0; i < 5; ++i)
        {
            g.setColour (on ? Theme::accent : Theme::dim);
            g.drawRect (juce::Rectangle<float> (8, 8).withCentre (pts[i]), 1.5f);
        }
        for (auto& c : slopeHandles())
        {
            g.setColour ((on ? Theme::accent : Theme::dim).withAlpha (0.7f));
            g.fillEllipse (juce::Rectangle<float> (6, 6).withCentre (c));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        layoutPoints();
        grabbed = -1;
        float best = 10;
        for (int i = 0; i < 5; ++i) if (auto d = pts[i].getDistanceFrom (e.position); d < best) { best = d; grabbed = i; }
        auto hs = slopeHandles();
        for (int i = 0; i < 3; ++i) if (auto d = hs[(size_t) i].getDistanceFrom (e.position); d < best) { best = d; grabbed = 10 + i; }
        if (grabbed < 0) return;
        frozenK = k;                                 // keep the time scale still while dragging
        downPos = e.position;
        for (auto& id : ids()) if (auto* q = apvts.getParameter (id)) q->beginChangeGesture();
        startSlope = grabbed >= 10 ? value (slopeId (grabbed - 10)) : 0.0f;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (grabbed < 0) return;
        if (grabbed >= 10)
        {
            set (slopeId (grabbed - 10), juce::jlimit (-1.0f, 1.0f, startSlope - (e.position.y - downPos.y) / 60.0f * slopeSign (grabbed - 10)));
            return;
        }
        const float lvl = levelOf (e.position.y);
        auto msFrom = [&] (float x0) { const float w = juce::jmax (0.0f, e.position.x - x0) / frozenK; return w * w; };   // x = k * sqrt(ms)
        switch (grabbed)
        {
            case 0: setLevel ("init", lvl); break;
            case 1: setLevel ("peak", lvl); set (spec.id ("att"), msFrom (pts[0].x)); break;
            case 2: setLevel ("sus", lvl); set (spec.id ("dec"), juce::jmax (1.0f, msFrom (pts[1].x))); break;
            case 3: setLevel ("sus", lvl); break;
            case 4: if (! spec.volume) setLevel ("end", lvl); set (spec.id ("rel"), juce::jmax (1.0f, msFrom (pts[3].x))); break;
            default: break;
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (grabbed < 0) return;
        for (auto& id : ids()) if (auto* q = apvts.getParameter (id)) q->endChangeGesture();
        grabbed = -1;
        frozenK = 0;
    }

    std::array<juce::Point<float>, 5> points() { layoutPoints(); return pts; }    // (for tests)

private:
    juce::AudioProcessorValueTreeState& apvts;
    EnvSpec spec;
    juce::Rectangle<float> area;
    std::array<juce::Point<float>, 5> pts;
    float k = 1, frozenK = 0, startSlope = 0;
    int grabbed = -1;
    juce::Point<float> downPos;
    juce::String lastKey;

    juce::String slopeId (int i) const { return spec.id (i == 0 ? "aslope" : i == 1 ? "dslope" : "rslope"); }
    std::vector<juce::String> ids() const
    {
        std::vector<juce::String> v;
        for (auto* w : { "init", "peak", "sus", "end", "att", "dec", "rel", "aslope", "dslope", "rslope" })
            if (! (spec.volume && juce::String (w) == "end")) v.push_back (spec.id (w));
        return v;
    }
    float value (const juce::String& id) const { auto* v = apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
    void set (const juce::String& id, float v)
    {
        if (auto* q = apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v));
        repaint();
    }
    // a level as drawn: pitch and filter -1..1 (of Amount), volume 0..1 (-70..0 dB)
    float levelValue (const char* what) const
    {
        if (! spec.volume) return value (spec.id (what)) / 100;
        if (juce::String (what) == "end") return 0;
        if (juce::String (what) == "sus")
        {
            const float pc = value ("k_sustain");
            return pc <= 0.0316f ? 0 : juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (pc / 100) + 70) / 70);
        }
        return (value (spec.id (what)) + 70) / 70;
    }
    void setLevel (const char* what, float lvl)
    {
        if (! spec.volume) { set (spec.id (what), juce::jlimit (-100.0f, 100.0f, lvl * 100)); return; }
        const float db = juce::jlimit (-70.0f, 0.0f, lvl * 70 - 70);
        if (juce::String (what) == "sus") set ("k_sustain", db <= -69.9f ? 0.0f : juce::Decibels::decibelsToGain (db) * 100);
        else set (spec.id (what), db);
    }
    float yOf (float level) const
    {
        if (spec.volume) return area.getBottom() - level * area.getHeight();
        return area.getCentreY() - level * area.getHeight() / 2;
    }
    float levelOf (float y) const
    {
        if (spec.volume) return juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / area.getHeight());
        return juce::jlimit (-1.0f, 1.0f, (area.getCentreY() - y) / (area.getHeight() / 2));
    }
    // a segment going down drags the other way, so "up" always bends it up
    float slopeSign (int seg)
    {
        const float a = seg == 0 ? pts[0].y : seg == 1 ? pts[1].y : pts[3].y, b = seg == 0 ? pts[1].y : seg == 1 ? pts[2].y : pts[4].y;
        return b <= a ? 1.0f : -1.0f;
    }
    // times on a square-root scale, so a 5 ms attack and a 5 s release both show; the sustain is a fixed stretch
    void layoutPoints()
    {
        area = getLocalBounds().toFloat().reduced (10, 10);
        const float att = value (spec.id ("att")), dec = value (spec.id ("dec")), rel = value (spec.id ("rel"));
        const float hold = area.getWidth() * 0.18f;
        const float sum = std::sqrt (att) + std::sqrt (dec) + std::sqrt (rel);
        k = frozenK > 0 ? frozenK : juce::jmin ((area.getWidth() - hold) / juce::jmax (1.0f, sum), (area.getWidth() - hold) / (3 * std::sqrt (200.0f)));
        float x = area.getX();
        pts[0] = { x, yOf (levelValue ("init")) };
        x += k * std::sqrt (att);  pts[1] = { x, yOf (levelValue ("peak")) };
        x += k * std::sqrt (dec);  pts[2] = { x, yOf (levelValue ("sus")) };
        x += hold;                 pts[3] = { x, pts[2].y };
        x += k * std::sqrt (rel);  pts[4] = { juce::jmin (x, area.getRight()), yOf (levelValue ("end")) };
    }
    std::array<juce::Point<float>, 3> slopeHandles()
    {
        auto mid = [&] (int a, int b, float slope) { return juce::Point<float> ((pts[a].x + pts[b].x) / 2, pts[a].y + (pts[b].y - pts[a].y) * (float) EnvGen::shape (0.5, slope)); };
        return { mid (0, 1, value (spec.id ("aslope"))), mid (1, 2, value (spec.id ("dslope"))), mid (3, 4, value (spec.id ("rslope"))) };
    }
    void timerCallback() override
    {
        juce::String key;
        for (auto& id : ids()) key << value (id) << ",";
        key << value (spec.prefix + "on");
        if (key != lastKey) { lastKey = key; repaint(); }
    }
};

//==============================================================================
// Attaching boxes to parameters
// A panel holding one must call clear() in its destructor (or declare it after the boxes): the links have to go
// before the boxes they're linked to, or closing the window crashes.
struct Attacher
{
    juce::AudioProcessorValueTreeState& apvts;
    void clear() { sliders.clear(); buttons.clear(); }
    ~Attacher() { jassert (sliders.empty() && buttons.empty()); }
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliders;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttons;
    // (in EDP Drum Rack these parameters don't exist and the page isn't shown: then the box is left unattached)
    void bar (juce::Component& parent, BarSlider& b, const juce::String& id, const juce::String& tip)
    {
        parent.addAndMakeVisible (b);
        if (apvts.getParameter (id) == nullptr) return;
        sliders.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, b.slider));
        b.slider.setTooltip (tip);
        parent.addAndMakeVisible (b);
    }
    void toggle (juce::Component& parent, juce::Button& b, const juce::String& id, const juce::String& tip)
    {
        b.setClickingTogglesState (true);
        parent.addAndMakeVisible (b);
        if (apvts.getParameter (id) == nullptr) return;
        buttons.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id, b));
        b.setTooltip (tip);
        parent.addAndMakeVisible (b);
    }
    void choice (juce::Component& parent, Choice& c, const juce::String& id, const juce::String& tip)
    {
        c.attach (apvts, id);
        c.box.setTooltip (tip);
        parent.addAndMakeVisible (c);
    }
};

//==============================================================================
// One envelope with its button, Amount and value boxes (Ableton's P.Env / F.Env / the volume envelope)
class EnvPanel : public juce::Component
{
public:
    ~EnvPanel() override { att.clear(); }     // the links go before the boxes (see Attacher)
    // title: "P.Env" / "F.Env" (a button that turns it on), or "" for the volume envelope (always on).
    // beside: the boxes to the right of the envelope (the Pitch page); else under it (Filter/Global).
    EnvPanel (juce::AudioProcessorValueTreeState& s, EnvSpec sp, const juce::String& title, const juce::String& amountTip, bool fieldsBeside)
        : spec (std::move (sp)), att { s }, graph (s, spec), beside (fieldsBeside)
    {
        addAndMakeVisible (graph);
        const bool v = spec.volume;
        if (! v)
        {
            onBtn.setButtonText (title);
            att.toggle (*this, onBtn, spec.id ("on"), "Turns the " + title + " on");
            att.bar (*this, amount, spec.id ("amount"), amountTip);
            att.bar (*this, endLvl, spec.id ("end"), "The level at the end of the release");
        }
        att.bar (*this, initial, spec.id ("init"), "Where the envelope starts");
        att.bar (*this, peak, spec.id ("peak"), "The level at the end of the attack");
        att.bar (*this, sustain, spec.id ("sus"), "The level while the key is held");
        att.bar (*this, attack, spec.id ("att"), "Initial to Peak");
        att.bar (*this, decay, spec.id ("dec"), "Peak to Sustain");
        att.bar (*this, releaseT, spec.id ("rel"), v ? "Sustain to silence, after the key is let go" : "Sustain to End, after the key is let go");
        att.bar (*this, timeVel, spec.id ("timevel"), "Harder notes make the times shorter (+) or longer (-)");
        att.bar (*this, loopTime, spec.id ("time"), "Loop and Trigger: how long Sustain takes to get back to Initial before the next round");
        att.choice (*this, loopMode, spec.id ("loop"),
                    "None: once. Loop: round again while the key is held. Trigger: the same, but letting go waits for the attack and decay to finish");
    }

    void paint (juce::Graphics& g) override
    {
        if (beside)
        {
            g.setColour (Theme::line);
            g.drawVerticalLine (graph.getX() - 10, (float) graph.getY(), (float) graph.getBottom());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int gh = 120;
        if (! spec.volume)
        {
            auto left = r.removeFromLeft (beside ? 100 : 84).withHeight (gh);
            onBtn.setBounds (left.removeFromTop (26).withWidth (70));
            amount.setBounds (left.removeFromBottom (46).withWidth (beside ? 84 : 76));
            r.removeFromLeft (beside ? 14 : 8);
        }
        else r.removeFromLeft (graphIndent);
        auto place = [&] (std::initializer_list<juce::Component*> cs, int x, int y)
        {
            for (auto* c : cs) { if (c != nullptr) c->setBounds (x, y, fieldW - 6, 46); x += fieldW; }
        };
        if (beside)
        {
            graph.setBounds (r.removeFromLeft (juce::jlimit (200, 360, r.getWidth() - 20 - 5 * fieldW)).withHeight (gh + 16));
            r.removeFromLeft (20);
            place ({ &initial, &peak, &sustain, &endLvl, &loopMode }, r.getX(), r.getY());
            place ({ &attack, &decay, &releaseT, &timeVel, &loopTime }, r.getX(), r.getY() + 60);
        }
        else
        {
            graph.setBounds (r.removeFromTop (gh));
            const int y = gh + 10;
            if (spec.volume) place ({ &initial, &peak, &sustain, nullptr, &loopMode }, 0, y);
            else             place ({ &initial, &peak, &sustain, &endLvl, &loopMode }, 0, y);
            place ({ &attack, &decay, &releaseT, &timeVel, &loopTime }, 0, y + 54);
        }
    }
    int preferredHeight() const { return beside ? 136 : 120 + 10 + 54 + 46; }

    EnvGraph& envelope() { return graph; }
    juce::TextButton& onButton() { return onBtn; }

    EnvSpec spec;
    Attacher att;
    EnvGraph graph;
    bool beside;
    int fieldW = 88, graphIndent = 0;
    juce::TextButton onBtn;
    BarSlider amount { "Amount" }, initial { "Initial" }, peak { "Peak" }, sustain { "Sustain" }, endLvl { "End" },
              attack { "Attack" }, decay { "Decay" }, releaseT { "Release" }, timeVel { "Time<Vel" }, loopTime { "Time" };
    Choice loopMode { "Loop", { "None", "Trigger", "Loop" } };
};

//==============================================================================
// The Pitch tab: the pitch envelope, then Spread, Transp, Detune / Zn Shft, Glide, Time (Ableton's Pitch/Osc page)
class PitchEnvPanel : public juce::Component
{
public:
    ~PitchEnvPanel() override { att.clear(); }     // the links go before the boxes (see Attacher)
    explicit PitchEnvPanel (SamplerProcessor& p)
        : env (p.apvts, { "k_pe_", false }, "P.Env", "How far the envelope bends the pitch at 100 % (semitones)", true), att { p.apvts }
    {
        addAndMakeVisible (env);
        env.fieldW = 80;
        att.bar (*this, spread, "k_spread", "Two voices per note, detuned apart (up to 25 cents each way) and spread left and right");
        att.bar (*this, transp, "k_transpose", "Transpose (semitones)");
        att.bar (*this, detuneB, "k_detune", "Fine tune (cents)");
        att.bar (*this, zshift, "k_zshift", "Plays the zones of other keys (this many semitones away), at the keys' own pitch");
        att.choice (*this, glide, "k_glide", "Portamento: every note slides from the last one. Glide: only when the keys overlap (legato)");
        att.bar (*this, glideTime, "k_glidetime", "How long the slide takes");
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::line);
        g.drawVerticalLine (spread.getX() - 14, (float) env.getY(), (float) env.getY() + 136);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto right = r.removeFromRight (3 * 88 + 10);
        env.setBounds (r.withHeight (env.preferredHeight()));
        right.removeFromLeft (10);
        int x = right.getX();
        for (auto* c : { (juce::Component*) &spread, (juce::Component*) &transp, (juce::Component*) &detuneB }) { c->setBounds (x, right.getY(), 80, 46); x += 88; }
        x = right.getX();
        for (auto* c : { (juce::Component*) &zshift, (juce::Component*) &glide, (juce::Component*) &glideTime }) { c->setBounds (x, right.getY() + 60, 80, 46); x += 88; }
    }

    EnvGraph& envelope() { return env.envelope(); }
    juce::TextButton& onButton() { return env.onButton(); }

    EnvPanel env;
    Attacher att;
    BarSlider& amount = env.amount;
    BarSlider& attack = env.attack;
    BarSlider spread { "Spread" }, transp { "Transp" }, detuneB { "Detune" }, zshift { "Zn Shft" }, glideTime { "Time" };
    Choice glide { "Glide", { "Off", "Portamento", "Glide" } };
};

//==============================================================================
// The filter's response, with a dot to drag: sideways for Freq, up/down for Res
class FilterGraph : public juce::Component, private juce::Timer
{
public:
    explicit FilterGraph (juce::AudioProcessorValueTreeState& s) : apvts (s) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::bg);
        g.fillRoundedRectangle (r, 4);
        auto a = area();
        g.setFont (Theme::font (11));
        for (float f : { 100.0f, 1000.0f, 10000.0f })
        {
            const float x = xOf (f, a);
            g.setColour (Theme::line);
            g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            g.setColour (Theme::dim);
            g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x + 3, a.getBottom() - 14, 30, 14), juce::Justification::left);
        }
        const int type = juce::roundToInt (value ("k_ftype"));
        const bool four = value ("k_f_slope") > 0.5f;
        const double fc = value ("k_cutoff"), q = value ("k_reso");
        juce::Path p;
        for (int i = 0; i <= 200; ++i)
        {
            const float x = a.getX() + a.getWidth() * i / 200.0f;
            const double f = fOf (x, a);
            double m = type == 0 ? 1.0 : magnitude (type, f / fc, q);
            if (four && type > 0) m *= magnitude (type, f / fc, q);
            const double db = juce::jlimit (-60.0, 24.0, 20 * std::log10 (juce::jmax (1.0e-6, m)));
            const float y = a.getY() + (float) ((12 - db) / 72.0) * a.getHeight();
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (type > 0 ? juce::Colour (0xff7fd1ff) : Theme::dim);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        g.setColour (Theme::accent);
        g.drawEllipse (juce::Rectangle<float> (14, 14).withCentre (dotPos()), 2.0f);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        for (auto* id : { "k_cutoff", "k_reso" }) if (auto* q = apvts.getParameter (id)) q->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto a = area();
        set ("k_cutoff", (float) juce::jlimit (20.0, 20000.0, fOf (e.position.x, a)));
        // up: more resonance (0.5 at the bottom to 10 at the top, on a log scale)
        const float t = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
        set ("k_reso", 0.5f * std::pow (20.0f, t));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        for (auto* id : { "k_cutoff", "k_reso" }) if (auto* q = apvts.getParameter (id)) q->endChangeGesture();
    }
    juce::Point<float> dotPos() const
    {
        auto a = area();
        const float t = std::log (juce::jmax (0.5f, value ("k_reso")) / 0.5f) / std::log (20.0f);
        return { xOf (value ("k_cutoff"), a), a.getBottom() - t * a.getHeight() };
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::String lastKey;
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (6, 8); }
    float value (const char* id) const { auto* v = apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
    void set (const char* id, float v) { if (auto* q = apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); repaint(); }
    static float xOf (double f, juce::Rectangle<float> a) { return a.getX() + a.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
    static double fOf (float x, juce::Rectangle<float> a) { return 20.0 * std::pow (1000.0, (x - a.getX()) / a.getWidth()); }
    // a 2-pole state-variable filter's response at w = f / fc
    static double magnitude (int type, double w, double q)
    {
        const double re = 1 - w * w, im = w / q, den = std::sqrt (re * re + im * im);
        switch (type)
        {
            case 1: return 1 / den;
            case 2: return w * w / den;
            case 3: return (w / q) / den;
            case 4: return std::abs (re) / den;
            default: return 1;
        }
    }
    void timerCallback() override
    {
        juce::String key;
        for (auto* id : { "k_ftype", "k_f_slope", "k_cutoff", "k_reso" }) key << value (id) << ",";
        if (key != lastKey) { lastKey = key; repaint(); }
    }
};

//==============================================================================
// The Filter/Global tab: Filter (and Shaper) | F.Env | Volume and its envelope, Pan, Time, Voices
class FilterGlobalPanel : public juce::Component, private juce::Timer
{
public:
    ~FilterGlobalPanel() override { att.clear(); }     // the links go before the boxes (see Attacher)
    explicit FilterGlobalPanel (SamplerProcessor& p)
        : apvts (p.apvts), att { p.apvts }, graph (p.apvts),
          fenv (p.apvts, { "k_fe_", false }, "F.Env", "How far the envelope moves the cutoff at 100 % (semitones)", false),
          venv (p.apvts, { "", true }, {}, {}, false)
    {
        // Filter: the button turns it on with the last type; the type buttons pick one
        filterBtn.setClickingTogglesState (true);
        filterBtn.setTooltip ("Turns the filter on");
        filterBtn.onClick = [this] { setType (filterBtn.getToggleState() ? lastType : 0); };
        addAndMakeVisible (filterBtn);
        const juce::StringArray names { "LP", "HP", "BP", "Notch" }, tips { "Low-pass", "High-pass", "Band-pass", "Notch" };
        for (int i = 0; i < 4; ++i)
        {
            auto* b = typeBtns.add (new juce::TextButton (names[i]));
            b->setTooltip (tips[i]);
            b->setConnectedEdges ((i % 2 == 1 ? juce::Button::ConnectedOnLeft : 0) | (i % 2 == 0 ? juce::Button::ConnectedOnRight : 0));
            b->onClick = [this, i] { lastType = i + 1; setType (i + 1); };
            addAndMakeVisible (b);
        }
        addAndMakeVisible (graph);
        slope.onChange = [this] (int i) { if (auto* q = apvts.getParameter ("k_f_slope")) q->setValueNotifyingHost ((float) i); };
        addAndMakeVisible (slope);
        att.bar (*this, freq, "k_cutoff", "Cutoff frequency (or drag the dot sideways)");
        att.bar (*this, res, "k_reso", "Resonance (or drag the dot up and down)");
        att.bar (*this, drive, "k_f_drive", "Drives the filter harder");
        att.bar (*this, fvel, "k_f_vel", "Harder notes open the filter (up to 4 octaves)");
        att.bar (*this, fkey, "k_f_key", "The cutoff follows the key (100 %: an octave per octave, from C3)");
        // Shaper
        att.toggle (*this, shaperBtn, "k_sh_on", "Waveshaping distortion after the filter");
        att.choice (*this, shType, "k_sh_type", "Soft and Hard clip, Sine fold, or 4-bit");
        att.bar (*this, shAmount, "k_sh_amount", "How hard");
        addAndMakeVisible (fenv);
        addAndMakeVisible (venv);
        fenv.fieldW = venv.fieldW = 72;
        venv.graphIndent = 84;
        // Volume and the global settings
        att.bar (*this, volume, "master", "Volume");
        att.bar (*this, volVel, "k_velsens", "How much velocity changes the volume");
        att.bar (*this, pan, "k_pan", "Pan");
        att.bar (*this, panRnd, "k_panrnd", "Each note panned somewhere at random, up to this far");
        att.bar (*this, time, "k_time", "Scales all the envelopes' times (+100 %: 8 times as long)");
        att.bar (*this, timeKey, "k_timekey", "Higher keys make the envelopes' times shorter (+) or longer (-), from C3");
        att.choice (*this, voices, "k_voices", "How many notes play at once; more steal the oldest");
        att.toggle (*this, retrig, "k_retrig", "Retrigger: playing a key that's still sounding stops the old note");
        startTimerHz (10);
        sync();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::line);
        const float bottom = (float) juce::jmax (shaperBtn.getBottom(), pan.getBottom());
        g.drawVerticalLine (fenv.getX() - 12, 0, bottom);
        g.drawVerticalLine (venv.getX() - 12, 0, bottom);
        g.drawHorizontalLine (shType.getY() - 10, 0, (float) fenv.getX() - 24);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int colW = (r.getWidth() - 48) / 3;
        auto fcol = r.removeFromLeft (colW);
        r.removeFromLeft (24);
        auto ecol = r.removeFromLeft (colW);
        r.removeFromLeft (24);
        auto vcol = r;
        // Filter: button and types, the response; Slope Freq Res / Drive Vel Key; Shaper
        {
            auto top = fcol.removeFromTop (120);
            auto b = top.removeFromLeft (76);
            filterBtn.setBounds (b.removeFromTop (26));
            b.removeFromTop (8);
            for (int i = 0; i < 4; ++i) typeBtns[i]->setBounds (b.getX() + (i % 2) * 38, b.getY() + (i / 2) * 26, 38, 24);
            top.removeFromLeft (8);
            graph.setBounds (top);
            const int w = juce::jmin (88, fcol.getWidth() / 4), y = fcol.getY() + 10;
            slope.setBounds (fcol.getX(), y, 2 * w - 6, 46);
            freq.setBounds (fcol.getX() + 2 * w, y, w - 6, 46);
            res.setBounds (fcol.getX() + 3 * w, y, w - 6, 46);
            drive.setBounds (fcol.getX(), y + 54, 2 * w - 6, 46);
            fvel.setBounds (fcol.getX() + 2 * w, y + 54, w - 6, 46);
            fkey.setBounds (fcol.getX() + 3 * w, y + 54, w - 6, 46);
            const int sy = y + 54 + 46 + 20;
            shaperBtn.setBounds (fcol.getX(), sy + 20, 76, 26);
            shType.setBounds (fcol.getX() + 2 * w, sy, w - 6, 46);
            shAmount.setBounds (fcol.getX() + 3 * w, sy, w - 6, 46);
        }
        // F.Env
        fenv.setBounds (ecol.withHeight (fenv.preferredHeight()));
        // Volume and Vol<Vel beside the volume envelope; the envelope's boxes and the global ones under it
        {
            venv.setBounds (vcol.withHeight (venv.preferredHeight()));
            volume.setBounds (vcol.getX(), vcol.getY(), 76, 46);
            volVel.setBounds (vcol.getX(), vcol.getY() + 74, 76, 46);
            const int y = venv.getBottom() + 8, w = juce::jmin (72, (vcol.getWidth() - 30) / 5);
            int x = vcol.getX();
            for (auto* c : { (juce::Component*) &pan, (juce::Component*) &panRnd, (juce::Component*) &time, (juce::Component*) &timeKey, (juce::Component*) &voices })
            { c->setBounds (x, y, w - 6, 46); x += w; }
            retrig.setBounds (x, y + 22, 26, 24);
        }
    }

    FilterGraph& filterGraph() { return graph; }

    juce::AudioProcessorValueTreeState& apvts;
    Attacher att;
    juce::TextButton filterBtn { "Filter" }, shaperBtn { "Shaper" }, retrig { "R" };
    juce::OwnedArray<juce::TextButton> typeBtns;
    FilterGraph graph;
    RadioField slope { "Slope", { "12", "24" } };
    BarSlider freq { "Freq" }, res { "Res" }, drive { "Drive" }, fvel { "Vel" }, fkey { "Key" }, shAmount { "Amount" },
              volume { "Volume" }, volVel { "Vol<Vel" }, pan { "Pan" }, panRnd { "Pan<Rnd" }, time { "Time" }, timeKey { "Time<Key" };
    Choice shType { "Type", { "Soft", "Hard", "Sine", "4 Bit" } }, voices { "Voices", { "1", "2", "3", "4", "5", "6", "8", "10", "12", "16", "24", "32" } };
    EnvPanel fenv, venv;

private:
    int lastType = 1;
    void setType (int t)
    {
        if (auto* q = apvts.getParameter ("k_ftype")) q->setValueNotifyingHost (q->convertTo0to1 ((float) t));
        sync();
    }
    // the buttons follow the parameters (automation, loading)
    void sync()
    {
        if (apvts.getRawParameterValue ("k_ftype") == nullptr || apvts.getRawParameterValue ("k_f_slope") == nullptr) return;   // EDP Drum Rack
        const int t = juce::roundToInt (apvts.getRawParameterValue ("k_ftype")->load());
        if (t > 0) lastType = t;
        filterBtn.setToggleState (t > 0, juce::dontSendNotification);
        for (int i = 0; i < 4; ++i)
        {
            typeBtns[i]->setToggleState (lastType == i + 1, juce::dontSendNotification);
            typeBtns[i]->setAlpha (t > 0 ? 1.0f : 0.5f);
        }
        slope.select (apvts.getRawParameterValue ("k_f_slope")->load() > 0.5f ? 1 : 0);
    }
    void timerCallback() override { sync(); }
};
