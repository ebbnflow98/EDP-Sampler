#pragma once
#include "UI.h"
#include "PluginProcessor.h"

// The Keys page's Pitch tab: the pitch envelope, laid out like Ableton Sampler's P.Env.
// P.Env (on/off) and Amount on the left, the envelope you can drag in the middle, its values on the right.
// Everything is a DAW parameter (k_pe_*), so it's automatable and saved with the project and the .sfz.

// The envelope drawn from the parameters. Squares: drag to move a level (up/down) and a time (sideways).
// Circles: drag up/down to bend that segment.
class PitchEnvGraph : public juce::Component, private juce::Timer
{
public:
    explicit PitchEnvGraph (juce::AudioProcessorValueTreeState& s) : apvts (s) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::bg);
        g.fillRoundedRectangle (r, 4);
        const bool on = value ("k_pe_on") > 0.5f;
        layoutPoints();
        // the zero line
        g.setColour (Theme::line);
        const float y0 = yOf (0);
        for (float x = area.getX(); x < area.getRight(); x += 6) g.drawLine (x, y0, x + 3, y0, 1);
        // the curve
        juce::Path p;
        p.startNewSubPath (pts[0]);
        auto seg = [&] (int a, int b, float slope)
        {
            for (int i = 1; i <= 24; ++i)
            {
                const float t = i / 24.0f;
                const float x = pts[a].x + (pts[b].x - pts[a].x) * t;
                const float y = pts[a].y + (pts[b].y - pts[a].y) * (float) shape (t, slope);
                p.lineTo (x, y);
            }
        };
        seg (0, 1, value ("k_pe_aslope"));
        seg (1, 2, value ("k_pe_dslope"));
        p.lineTo (pts[3]);
        seg (3, 4, value ("k_pe_rslope"));
        g.setColour (on ? juce::Colour (0xff7fd1ff) : Theme::dim);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        // breakpoints (squares) and slope handles (circles)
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
        for (auto* id : ids()) if (auto* q = apvts.getParameter (id)) q->beginChangeGesture();
        startSlope = grabbed >= 10 ? value (slopeIds[grabbed - 10]) : 0.0f;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (grabbed < 0) return;
        if (grabbed >= 10)
        {
            // up: a faster start (bends towards the next level sooner)
            set (slopeIds[grabbed - 10], juce::jlimit (-1.0f, 1.0f, startSlope - (e.position.y - downPos.y) / 60.0f * slopeSign (grabbed - 10)));
            return;
        }
        const float level = juce::jlimit (-100.0f, 100.0f, levelOf (e.position.y) * 100.0f);
        auto msFrom = [&] (float x0) { const float w = juce::jmax (0.0f, e.position.x - x0) / frozenK; return w * w; };   // x = k * sqrt(ms)
        switch (grabbed)
        {
            case 0: set ("k_pe_init", level); break;
            case 1: set ("k_pe_peak", level); set ("k_pe_att", msFrom (pts[0].x)); break;
            case 2: set ("k_pe_sus", level); set ("k_pe_dec", juce::jmax (1.0f, msFrom (pts[1].x))); break;
            case 3: set ("k_pe_sus", level); break;
            case 4: set ("k_pe_end", level); set ("k_pe_rel", juce::jmax (1.0f, msFrom (pts[3].x))); break;
            default: break;
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (grabbed < 0) return;
        for (auto* id : ids()) if (auto* q = apvts.getParameter (id)) q->endChangeGesture();
        grabbed = -1;
        frozenK = 0;
    }

    // where the points are drawn (for tests)
    std::array<juce::Point<float>, 5> points() { layoutPoints(); return pts; }

private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::Rectangle<float> area;
    std::array<juce::Point<float>, 5> pts;
    float k = 1, frozenK = 0, startSlope = 0;
    int grabbed = -1;
    juce::Point<float> downPos;
    juce::String lastKey;
    static constexpr const char* slopeIds[3] = { "k_pe_aslope", "k_pe_dslope", "k_pe_rslope" };

    static std::vector<const char*> ids()
    {
        return { "k_pe_init", "k_pe_peak", "k_pe_sus", "k_pe_end", "k_pe_att", "k_pe_dec", "k_pe_rel", "k_pe_aslope", "k_pe_dslope", "k_pe_rslope" };
    }
    float value (const char* id) const { auto* v = apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
    void set (const char* id, float v)
    {
        if (auto* q = apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v));
        repaint();
    }
    static double shape (double x, double slope) { return Voice::shape (x, slope); }
    float yOf (float level) const { return area.getCentreY() - level * area.getHeight() / 2; }
    float levelOf (float y) const { return (area.getCentreY() - y) / (area.getHeight() / 2); }
    // a segment going down drags the other way, so "up" always means "bend up"
    float slopeSign (int seg)
    {
        const float a = seg == 0 ? pts[0].y : seg == 1 ? pts[1].y : pts[3].y, b = seg == 0 ? pts[1].y : seg == 1 ? pts[2].y : pts[4].y;
        return b <= a ? 1.0f : -1.0f;
    }

    // times on a square-root scale, so a 5 ms attack and a 5 s release both show; the sustain is a fixed stretch
    void layoutPoints()
    {
        area = getLocalBounds().toFloat().reduced (10, 10);
        const float att = value ("k_pe_att"), dec = value ("k_pe_dec"), rel = value ("k_pe_rel");
        const float hold = area.getWidth() * 0.18f;
        const float sum = std::sqrt (att) + std::sqrt (dec) + std::sqrt (rel);
        k = frozenK > 0 ? frozenK : juce::jmin ((area.getWidth() - hold) / juce::jmax (1.0f, sum), (area.getWidth() - hold) / (3 * std::sqrt (200.0f)));
        float x = area.getX();
        pts[0] = { x, yOf (value ("k_pe_init") / 100) };
        x += k * std::sqrt (att);  pts[1] = { x, yOf (value ("k_pe_peak") / 100) };
        x += k * std::sqrt (dec);  pts[2] = { x, yOf (value ("k_pe_sus") / 100) };
        x += hold;                 pts[3] = { x, pts[2].y };
        x += k * std::sqrt (rel);  pts[4] = { juce::jmin (x, area.getRight()), yOf (value ("k_pe_end") / 100) };
    }
    std::array<juce::Point<float>, 3> slopeHandles()
    {
        auto mid = [&] (int a, int b, float slope) { return juce::Point<float> ((pts[a].x + pts[b].x) / 2, pts[a].y + (pts[b].y - pts[a].y) * (float) shape (0.5, slope)); };
        return { mid (0, 1, value ("k_pe_aslope")), mid (1, 2, value ("k_pe_dslope")), mid (3, 4, value ("k_pe_rslope")) };
    }
    void timerCallback() override
    {
        // repaint when a value changes (from the boxes, automation, or loading)
        juce::String key;
        for (auto* id : ids()) key << value (id) << ",";
        key << value ("k_pe_on");
        if (key != lastKey) { lastKey = key; repaint(); }
    }
};

class PitchEnvPanel : public juce::Component
{
public:
    explicit PitchEnvPanel (SamplerProcessor& p) : proc (p), graph (p.apvts)
    {
        onBtn.setClickingTogglesState (true);
        onBtn.setTooltip ("Turns the pitch envelope on");
        onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "k_pe_on", onBtn);
        addAndMakeVisible (onBtn);
        addAndMakeVisible (graph);
        auto attach = [&] (BarSlider& b, const char* id, const char* tip)
        {
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, b.slider));
            b.slider.setTooltip (tip);
            addAndMakeVisible (b);
        };
        attach (amount, "k_pe_amount", "How far the envelope bends the pitch at 100 % (semitones)");
        attach (initial, "k_pe_init", "Where the envelope starts (% of Amount)");
        attach (peak, "k_pe_peak", "The level at the end of the attack");
        attach (sustain, "k_pe_sus", "The level while the key is held");
        attach (endLvl, "k_pe_end", "The level at the end of the release");
        attach (attack, "k_pe_att", "Initial to Peak");
        attach (decay, "k_pe_dec", "Peak to Sustain");
        attach (releaseT, "k_pe_rel", "Sustain to End, after the key is let go");
        attach (timeVel, "k_pe_timevel", "Harder notes make the times shorter (+) or longer (-)");
        attach (loopTime, "k_pe_time", "Loop and Trigger: how long Sustain takes to get back to Initial before the next round");
        loopMode.attach (p.apvts, "k_pe_loop");
        loopMode.box.setTooltip ("None: once. Loop: round again while the key is held. Trigger: the same, but letting go waits for the attack and decay to finish");
        addAndMakeVisible (loopMode);
    }

    void paint (juce::Graphics& g) override
    {
        // a line between the left column and the envelope, like Ableton's
        g.setColour (Theme::line);
        g.drawVerticalLine (graph.getX() - 10, (float) graph.getY(), (float) graph.getBottom());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto left = r.removeFromLeft (110).withHeight (juce::jmin (r.getHeight(), 136));   // as tall as the envelope
        onBtn.setBounds (left.removeFromTop (26).withWidth (70));
        amount.setBounds (left.removeFromBottom (46).withWidth (90));
        r.removeFromLeft (20);
        graph.setBounds (r.removeFromLeft (360).withHeight (juce::jmin (r.getHeight(), 136)));
        r.removeFromLeft (20);
        // two rows of five, like Ableton: Initial Peak Sustain End Loop / Attack Decay Release Time<Vel Time
        const int w = 96;
        auto row = [&] (std::initializer_list<juce::Component*> cs, int y)
        {
            int x = r.getX();
            for (auto* c : cs) { c->setBounds (x, r.getY() + y, w - 8, 46); x += w; }
        };
        row ({ &initial, &peak, &sustain, &endLvl, &loopMode }, 0);
        row ({ &attack, &decay, &releaseT, &timeVel, &loopTime }, 60);
    }

    PitchEnvGraph& envelope() { return graph; }
    juce::TextButton& onButton() { return onBtn; }

private:
    SamplerProcessor& proc;
    PitchEnvGraph graph;
    juce::TextButton onBtn { "P.Env" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> atts;
public:
    BarSlider amount { "Amount" }, initial { "Initial" }, peak { "Peak" }, sustain { "Sustain" }, endLvl { "End" },
              attack { "Attack" }, decay { "Decay" }, releaseT { "Release" }, timeVel { "Time<Vel" }, loopTime { "Time" };
    Choice loopMode { "Loop", { "None", "Trigger", "Loop" } };
};
