#pragma once

#include "UI.h"
#include "PitchEnv.h"

// Shared key range for the zone map and the keyboard under it.
struct KeyView
{
    int lo = 24, hi = 95;
    float keyW (float width) const { return width / (float) (hi - lo + 1); }

    void fit (const std::vector<Zone>& zs)
    {
        if (zs.empty()) { lo = 24; hi = 95; return; }
        int a = 127, b = 0;
        for (auto& z : zs) { a = juce::jmin (a, z.root); b = juce::jmax (b, z.root); }
        a = juce::jmax (0, ((a - 12) / 12) * 12);
        b = juce::jmin (127, ((b + 12) / 12) * 12 + 11);
        while (b - a < 47) { if (a > 0) a -= 12; else b += 12; }
        lo = juce::jmax (0, a); hi = juce::jmin (127, b);
    }
    static bool black (int n) { const int m = n % 12; return m == 1 || m == 3 || m == 6 || m == 8 || m == 10; }
};

//==============================================================================
class ZoneMap : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    ZoneMap (SamplerProcessor& p, KeyView& v, std::function<void()> changed) : proc (p), view (v), onChange (std::move (changed))
    {
        setWantsKeyboardFocus (true);
    }

    static constexpr float padT = 8, padB = 18;
    float velY (int v) const { return padT + (127 - v) / 127.0f * ((float) getHeight() - padT - padB); }
    // the vertical axis: velocity, or the chain (the instrument's Selector)
    bool chainAxis() const { return proc.keysYAxis == 1; }
    int yLo (const Zone& z) const { return chainAxis() ? z.selLo : z.lovel; }
    int yHi (const Zone& z) const { return chainAxis() ? z.selHi : z.hivel; }
    void setY (Zone& z, int lo, int hi) const { if (chainAxis()) { z.selLo = lo; z.selHi = hi; } else { z.lovel = lo; z.hivel = hi; } }
    juce::Rectangle<float> zoneRect (const Zone& z) const
    {
        const float u = view.keyW ((float) getWidth());
        const float x0 = (z.lokey - view.lo) * u, x1 = (z.hikey - view.lo + 1) * u;
        return { x0, velY (yHi (z)), x1 - x0, velY (yLo (z)) + 1 - velY (yHi (z)) };
    }

    struct Hit { int index = -1; char part = 0; };   // part: l r t b m
    Hit hitAt (juce::Point<float> pt) const
    {
        auto prog = proc.getProgram();
        const auto& zs = prog->zones;
        std::vector<int> order;
        if (proc.selectedZone >= 0 && proc.selectedZone < (int) zs.size()) order.push_back (proc.selectedZone);
        for (int i = (int) zs.size(); --i >= 0;) if (i != proc.selectedZone) order.push_back (i);
        for (int i : order)
        {
            auto r = zoneRect (zs[(size_t) i]);
            if (! r.expanded (4).contains (pt)) continue;
            const float e = juce::jmin (6.0f, r.getWidth() / 3);
            const char part = pt.x - r.getX() < e ? 'l' : r.getRight() - pt.x < e ? 'r' : pt.y - r.getY() < 5 ? 't' : r.getBottom() - pt.y < 5 ? 'b' : 'm';
            return { i, part };
        }
        return {};
    }

    // drag API (also used by tests)
    void beginDrag (juce::Point<float> pt)
    {
        auto h = hitAt (pt);
        drag = h;
        if (h.index < 0) return;
        proc.selectedZone = h.index;
        orig = proc.getProgram()->zones[(size_t) h.index];
        start = pt; moved = false;
        proc.beginZoneGesture();
        onChange();
    }
    void dragTo (juce::Point<float> pt)
    {
        if (drag.index < 0) return;
        const int dk = juce::roundToInt ((pt.x - start.x) / view.keyW ((float) getWidth()));
        const int dv = juce::roundToInt (-(pt.y - start.y) / (((float) getHeight() - padT - padB) / 127.0f));
        auto z = orig;
        using juce::jlimit;
        switch (drag.part)
        {
            case 'l': z.lokey = jlimit (0, orig.hikey, orig.lokey + dk); break;
            case 'r': z.hikey = jlimit (orig.lokey, 127, orig.hikey + dk); break;
            case 't': setY (z, yLo (orig), jlimit (yLo (orig), 127, yHi (orig) + dv)); break;
            case 'b': setY (z, jlimit (0, yHi (orig), yLo (orig) + dv), yHi (orig)); break;
            default:
            {
                const int k = jlimit (-orig.lokey, 127 - orig.hikey, dk), v = jlimit (-yLo (orig), 127 - yHi (orig), dv);
                z.lokey += k; z.hikey += k; z.root = jlimit (0, 127, z.root + k);
                setY (z, yLo (orig) + v, yHi (orig) + v);
            }
        }
        if (z.lokey != orig.lokey || z.hikey != orig.hikey || z.lovel != orig.lovel || z.hivel != orig.hivel
            || z.selLo != orig.selLo || z.selHi != orig.selHi) moved = true;
        proc.setZone (drag.index, z, false);
        onChange();
    }
    void endDrag()
    {
        if (drag.index >= 0) proc.endZoneGesture (moved);
        drag = {};
        onChange();
    }

    void mouseDown (const juce::MouseEvent& e) override { grabKeyboardFocus(); beginDrag (e.position); if (drag.index < 0) { onChange(); } }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override { endDrag(); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        auto h = hitAt (e.position);
        hover = h.index;
        setMouseCursor (h.index < 0 ? juce::MouseCursor::NormalCursor : (h.part == 'l' || h.part == 'r') ? juce::MouseCursor::LeftRightResizeCursor
                        : (h.part == 't' || h.part == 'b') ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { proc.deleteZone (proc.selectedZone); onChange(); return true; }
        return false;
    }

    bool isInterestedInFileDrag (const juce::StringArray& f) override { return audioFilesIn (f).size() > 0; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropping = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        dropping = false;
        proc.addKeysSamples (audioFilesIn (f));
        onChange();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const float w = (float) getWidth(), h = (float) getHeight(), u = view.keyW (w);
        g.setColour (Theme::field);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
        for (int n = view.lo; n <= view.hi; ++n)
            if (KeyView::black (n)) { g.setColour (Colour (0xff17171a)); g.fillRect ((n - view.lo) * u, 0.0f, u, h); }
        g.setFont (Theme::font (11));
        for (int n = view.lo; n <= view.hi; ++n)
            if (n % 12 == 0)
            {
                g.setColour (Colour (0xff2a2a2f)); g.fillRect ((n - view.lo) * u, 0.0f, 1.0f, h);
                g.setColour (Colour (0xff8a8a92)); g.drawText (Notes::name (n), Rectangle<float> ((n - view.lo) * u + 4, h - 16, 40, 14), Justification::left);
            }
        for (int v : { 32, 64, 96 }) { g.setColour (Colour (0xff222226)); g.fillRect (0.0f, velY (v), w, 1.0f); }

        auto prog = proc.getProgram();
        const auto& zs = prog->zones;
        std::map<String, int> sampleIndex;
        for (auto& z : zs) if (! sampleIndex.count (z.path)) sampleIndex[z.path] = (int) sampleIndex.size();
        auto drawZone = [&] (int i)
        {
            auto& z = zs[(size_t) i];
            auto r = zoneRect (z).getIntersection ({ 0, 0, w, h });
            if (r.isEmpty()) return;
            const bool sel = i == proc.selectedZone;
            auto c = z.sample == nullptr ? Theme::missing : Theme::zone (sampleIndex[z.path]);
            g.setColour (c.withAlpha (sel ? 0.42f : 0.24f)); g.fillRect (r.reduced (1, 0));
            g.setColour (c); g.drawRect (r.reduced (1, 0), sel ? 2.0f : 1.0f);
            if (z.root >= view.lo && z.root <= view.hi) g.fillRect ((z.root - view.lo + 0.5f) * u - 1, r.getY(), 2.0f, r.getHeight());
            if (sel)
            {
                g.setColour (Theme::accent);
                g.fillRect (r.getX() - 1, r.getCentreY() - 8, 4.0f, 16.0f);
                g.fillRect (r.getRight() - 3, r.getCentreY() - 8, 4.0f, 16.0f);
            }
        };
        for (int i = 0; i < (int) zs.size(); ++i) if (i != proc.selectedZone) drawZone (i);
        if (proc.selectedZone >= 0 && proc.selectedZone < (int) zs.size()) drawZone (proc.selectedZone);

        if (chainAxis())   // where the Selector is
        {
            const float y = velY (proc.keysSelector()) + 0.5f * (velY (0) - velY (1));
            g.setColour (Colours::white.withAlpha (0.8f));
            g.fillRect (0.0f, y - 0.75f, w, 1.5f);
            g.setFont (Theme::font (11));
            g.drawText ("Selector " + String (proc.keysSelector()), Rectangle<float> (w - 90, jlimit (0.0f, h - 16, y - 15), 84, 14), Justification::right);
        }
        g.setColour (Theme::dim); g.setFont (Theme::font (11));
        g.drawText (chainAxis() ? "chain" : "velocity", Rectangle<float> (4, 4, 80, 14), Justification::left);
        if (zs.empty())
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (15));
            g.drawText ("Drop samples or a folder", getLocalBounds(), Justification::centred);
        }
        if (hover >= 0 && hover < (int) zs.size())
        {
            auto& z = zs[(size_t) hover];
            auto t = File (z.path).getFileName() + "  |  keys " + Notes::name (z.lokey) + "-" + Notes::name (z.hikey) + "  |  root " + Notes::name (z.root)
                     + "  |  vel " + String (z.lovel) + "-" + String (z.hivel) + "  |  chain " + String (z.selLo) + "-" + String (z.selHi);
            g.setFont (Theme::font (12));
            auto tr = Rectangle<int> (getWidth() - 12 - GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) - 12, 6,
                                      GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 12, 20);
            g.setColour (Theme::field.withAlpha (0.9f)); g.fillRoundedRectangle (tr.toFloat(), 4);
            g.setColour (Theme::text); g.drawText (t, tr, Justification::centred);
        }
        if (dropping) { g.setColour (Theme::accent); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 6, 2); }
    }

private:
    SamplerProcessor& proc;
    KeyView& view;
    std::function<void()> onChange;
    Hit drag;
    Zone orig;
    juce::Point<float> start;
    bool moved = false, dropping = false;
    int hover = -1;
};

//==============================================================================
class KeyboardView : public juce::Component
{
public:
    KeyboardView (SamplerProcessor& p, KeyView& v) : proc (p), view (v) {}

    int noteAt (juce::Point<float> pt) const
    {
        const float u = view.keyW ((float) getWidth()), h = (float) getHeight();
        if (pt.y < h * 0.6f) { const int n = (int) (pt.x / u) + view.lo; if (KeyView::black (n)) return juce::jlimit (0, 127, n); }
        const int oct = (int) (pt.x / (u * 12));
        const int wi = juce::jlimit (0, 6, (int) ((pt.x - oct * u * 12) / (u * 12 / 7)));
        static const int w[] = { 0, 2, 4, 5, 7, 9, 11 };
        return juce::jlimit (0, 127, view.lo + oct * 12 + w[wi]);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const float u = view.keyW ((float) getWidth()), h = (float) getHeight();
        g.fillAll (Theme::field);
        static const int wi[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
        for (int n = view.lo; n <= view.hi; ++n)
        {
            if (KeyView::black (n)) continue;
            const float x = ((n - view.lo) / 12) * u * 12 + wi[n % 12] * u * 12 / 7;
            g.setColour (proc.keyDown[(size_t) n].load() ? Theme::accent : Colour (0xffe4e4e8));
            g.fillRect (x + 0.5f, 0.0f, u * 12 / 7 - 1, h);
        }
        for (int n = view.lo; n <= view.hi; ++n)
            if (KeyView::black (n))
            {
                g.setColour (proc.keyDown[(size_t) n].load() ? Theme::accent : Colour (0xff1e1e22));
                g.fillRect ((n - view.lo + 0.1f) * u, 0.0f, u * 0.8f, h * 0.6f);
            }
        g.setColour (Theme::accent);
        std::set<int> roots;
        for (auto& z : proc.getProgram()->zones) roots.insert (z.root);
        for (int r : roots) if (r >= view.lo && r <= view.hi) g.fillEllipse ((r - view.lo + 0.5f) * u - 3, h - 12, 6, 6);
    }

    void mouseDown (const juce::MouseEvent& e) override { play (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (noteAt (e.position) != current) play (e); }
    void mouseUp (const juce::MouseEvent&) override { if (current >= 0) proc.keyboardState.noteOff (1, current, 0.0f); current = -1; }

private:
    void play (const juce::MouseEvent& e)
    {
        if (current >= 0) proc.keyboardState.noteOff (1, current, 0.0f);
        current = noteAt (e.position);
        const float vel = juce::jlimit (0.05f, 1.0f, (20 + 107 * e.position.y / (float) getHeight()) / 127.0f);
        proc.keyboardState.noteOn (1, current, vel);
    }
    SamplerProcessor& proc;
    KeyView& view;
    int current = -1;
};

//==============================================================================
class KeysPage : public juce::Component
{
public:
    explicit KeysPage (SamplerProcessor& p) : proc (p), map (p, view, [this] { refresh(); }), keyboard (p, view)
    {
        addAndMakeVisible (map);
        addAndMakeVisible (keyboard);
        hint.setText ({}, juce::dontSendNotification);
        hint.setFont (Theme::font (12)); hint.setColour (juce::Label::textColourId, Theme::dim);
        addAndMakeVisible (hint);
        for (auto* b : { &undoB, &redoB, &autoB, &dupB, &delB, &mapBtn, &velAxis, &chainAxis }) addAndMakeVisible (b);
        velAxis.setConnectedEdges (juce::Button::ConnectedOnRight);
        chainAxis.setConnectedEdges (juce::Button::ConnectedOnLeft);
        velAxis.onClick = [this] { setAxis (0); };
        chainAxis.onClick = [this] { setAxis (1); };
        chainAxis.setTooltip ("Zones by chain: each plays when the Selector is inside its range");
        mapBtn.onClick = [this] { proc.keysMapHidden = ! proc.keysMapHidden; layoutChanged(); };
        for (auto* b : { &prevZone, &nextZone }) addAndMakeVisible (b);
        prevZone.setTooltip ("Previous zone"); nextZone.setTooltip ("Next zone");
        prevZone.onClick = [this] { stepZone (-1); };
        nextZone.onClick = [this] { stepZone (1); };
        addAndMakeVisible (selector);
        selCc.addItem ("No CC", 1);
        for (int i = 0; i < 128; ++i) selCc.addItem ("CC " + juce::String (i), i + 2);
        selCc.onChange = [this] { proc.keysSelectorCc = selCc.getSelectedId() - 2; proc.keysCcValue = -1; };
        selCc.setTooltip ("A MIDI controller that moves the Selector");
        selCcLabel.setText ("Selector CC", juce::dontSendNotification);
        selCcLabel.setFont (Theme::font (12)); selCcLabel.setColour (juce::Label::textColourId, Theme::dim); selCcLabel.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (selCc); addAndMakeVisible (selCcLabel);
        undoB.onClick = [this] { proc.undo(); refresh(); };
        redoB.onClick = [this] { proc.redo(); refresh(); };
        autoB.onClick = [this] { proc.autoMapZones(); refresh(); };
        dupB.onClick = [this] { proc.duplicateZone (proc.selectedZone); refresh(); };
        delB.onClick = [this] { proc.deleteZone (proc.selectedZone); refresh(); };
        autoB.setTooltip ("Spread key ranges halfway between root notes and split velocity layers evenly");

        zoneTitle.setFont (Theme::font (15, true));
        addAndMakeVisible (zoneTitle);
        for (auto* f : { &fLo, &fHi, &fXin, &fXout, &fSel })
            addAndMakeVisible (f);
        for (auto* b : { &bOfs, &bEnd, &bLoVel, &bHiVel, &bTune, &bVol, &bPan, &bLs, &bLe, &bXf })
            addAndMakeVisible (b);
        revB.button.setTooltip ("Play the zone backwards (from End to Start; loops don't apply)");
        revB.button.onClick = [this] { edit ([this] (Zone& z) { z.reverse = revB.button.getToggleState(); }); };
        addAndMakeVisible (revB);
        // Loop modes, as in Ableton's Sampler: a sustain loop while the key is held, then what happens on release
        auto tip = [] (RadioField& r, const juce::StringArray& tips) { for (int i = 0; i < r.buttons.size(); ++i) r.buttons[i]->setTooltip (tips[i]); };
        tip (susModes, { "No sustain loop: plays from Start to End",
                         "Loops between Loop start and Loop end while the key is held",
                         "Plays to Loop end, then back to Loop start, and so on, while the key is held" });
        tip (relModes, { "Keeps looping through the release",
                         "On release, plays on from the loop to End",
                         "On release, plays on to End, then loops between Release loop and End",
                         "On release, plays on to End, then back and forth between Release loop and End" });
        susModes.onChange = [this] (int i) { edit ([i] (Zone& z)
        {
            if (i == 0) { if (z.loop != LoopMode::oneShot) z.loop = LoopMode::none; return; }
            if (z.loop != LoopMode::continuous && z.loop != LoopMode::sustain) z.loop = LoopMode::continuous;
            z.pingPong = i == 2;
            if (z.sample != nullptr && (z.loopEnd < 0 || z.loopEnd <= z.loopStart))
            { z.loopStart = z.sample->length() / 2; z.loopEnd = z.sample->length() - 1; }
        }); };
        relModes.onChange = [this] (int i) { edit ([i] (Zone& z)
        {
            if (z.loop != LoopMode::continuous && z.loop != LoopMode::sustain) return;   // needs a sustain loop
            z.loop = i == 0 ? LoopMode::continuous : LoopMode::sustain;
            if (i > 0) z.releaseLoop = i - 1;
        }); };
        oneShotF.button.setTooltip ("Plays to End even after the key is let go (no loops)");
        oneShotF.button.onClick = [this] { edit ([this] (Zone& z)
        {
            z.loop = oneShotF.button.getToggleState() ? LoopMode::oneShot : LoopMode::none;
        }); };
        bRel.onChange = [this] (double v, bool first) { edit ([this, v] (Zone& z)
        {
            const int f = snap (z, (int) v);
            const int last = z.sample ? z.sample->length() - 1 : f + 2;
            z.releaseLoopStart = juce::jlimit (z.offset, juce::jmax (z.offset, (z.end < 0 ? last : z.end) - 2), f);
        }, first); };
        for (juce::Component* c : { (juce::Component*) &susModes, (juce::Component*) &relModes, (juce::Component*) &oneShotF, (juce::Component*) &bRel })
            addAndMakeVisible (c);
        fXin.ed.setTextToShowWhenEmpty ("e.g. 40-80", Theme::dim); fXout.ed.setTextToShowWhenEmpty ("e.g. 80-110", Theme::dim);

        auto note = [this] (Field& f, std::function<void (Zone&, int)> set)
        {
            f.onCommit = [this, set] (const juce::String& s) { const int n = Notes::parse (s); if (n >= 0) edit ([&] (Zone& z) { set (z, n); }); };
        };
        note (fLo, [] (Zone& z, int n) { z.lokey = juce::jmin (n, z.hikey); });
        note (fHi, [] (Zone& z, int n) { z.hikey = juce::jmax (n, z.lokey); });
        auto num = [this] (Field& f, std::function<void (Zone&, double)> set)
        {
            f.onCommit = [this, set] (const juce::String& s) { if (s.trim().isNotEmpty()) { const double v = s.getDoubleValue(); edit ([&] (Zone& z) { set (z, v); }); } };
        };
        // bars: range, then what dragging changes (the zone keeps them in order, e.g. Low vel <= High vel)
        auto bar = [this] (BarSlider& b, std::function<void (Zone&, double)> set)
        {
            b.onChange = [this, set] (double v, bool first) { edit ([&] (Zone& z) { set (z, v); }, first); };
        };
        bLoVel.slider.setRange (0, 127, 1);
        bHiVel.slider.setRange (0, 127, 1);
        bTune.slider.setRange (-100, 100, 1);
        bVol.slider.setRange (-60, 12, 0.1);
        bPan.slider.setRange (-100, 100, 1);
        bXf.slider.setRange (0, 2000, 0.1);
        bXf.slider.setSkewFactorFromMidPoint (100);      // finer at the short end, like the drum pads' Crossfade
        bar (bLoVel, [] (Zone& z, double v) { z.lovel = juce::jlimit (0, z.hivel, (int) v); });
        bar (bHiVel, [] (Zone& z, double v) { z.hivel = juce::jlimit (z.lovel, 127, (int) v); });
        bar (bTune, [] (Zone& z, double v) { z.tune = (float) v; });
        bar (bVol, [] (Zone& z, double v) { z.volume = (float) v; });
        bar (bPan, [] (Zone& z, double v) { z.pan = (float) v; });
        // Start and End: where in the sample it plays from and to (End at the last sample = to the end)
        bar (bOfs, [this] (Zone& z, double v)
        {
            v = snap (z, (int) v);
            const int last = z.sample ? z.sample->length() - 1 : (int) v + 1;
            z.offset = juce::jlimit (0, juce::jmax (0, (z.end < 0 ? last : z.end) - 1), (int) v);
        });
        bar (bEnd, [this] (Zone& z, double v)
        {
            v = snap (z, (int) v);
            const int last = z.sample ? z.sample->length() - 1 : (int) v;
            const int e = juce::jlimit (z.offset + 1, juce::jmax (z.offset + 1, last), (int) v);
            z.end = e >= last ? -1 : e;
        });
        bar (bLs, [this] (Zone& z, double v) { z.loopStart = juce::jmax (0, snap (z, (int) v)); });          // range: the sample, set in refreshInspector
        bar (bLe, [this] (Zone& z, double v) { z.loopEnd = juce::jmax (z.loopStart + 1, snap (z, (int) v)); });
        // Root: the note the sample plays at its own pitch, shown and typed as a note name
        bRoot.slider.setRange (0, 127, 1);
        bRoot.slider.textFromValueFunction = [] (double v) { return Notes::name ((int) v); };
        bRoot.slider.valueFromTextFunction = [this] (const juce::String& t) { const int n = Notes::parse (t); return n >= 0 ? (double) n : bRoot.slider.getValue(); };
        bar (bRoot, [] (Zone& z, double v) { z.root = juce::jlimit (0, 127, (int) v); });
        addAndMakeVisible (bRoot);
        snapF.button.setTooltip ("Snap Start, End and the loop points to zero crossings, so they don't click");
        snapF.button.onClick = [this] { proc.keysSnap = snapF.button.getToggleState(); };
        addAndMakeVisible (snapF);
        // Detune and crossfade for the loops, as in Ableton's Sampler
        bLoopDet.slider.setRange (-50, 50, 1);
        bRelDet.slider.setRange (-50, 50, 1);
        bRelXf.slider.setRange (0, 2000, 0.1);
        bRelXf.slider.setSkewFactorFromMidPoint (100);
        bar (bLoopDet, [] (Zone& z, double v) { z.loopDetune = (float) v; });
        bar (bRelDet, [] (Zone& z, double v) { z.releaseDetune = (float) v; });
        bar (bRelXf, [] (Zone& z, double v) { z.releaseXfade = (float) v; });
        bLoopDet.slider.setTooltip ("Retunes the sustain loop while it plays (cents), to match the rest of the sample");
        bRelDet.slider.setTooltip ("Retunes the release loop while it plays (cents)");
        bRelXf.slider.setTooltip ("Crossfade at the release loop's seam (ms), so it doesn't click");
        for (auto* b : { &bLoopDet, &bRelXf, &bRelDet }) addAndMakeVisible (b);
        // tabs
        int ti = 0;
        addChildComponent (pitchPanel);
        addChildComponent (filterPanel);
        for (auto* t : { &tabZone, &tabPitch, &tabInst, &tabEnv })
        {
            t->setClickingTogglesState (true);
            t->setRadioGroupId (7301, juce::dontSendNotification);
            t->setConnectedEdges ((t != &tabZone ? juce::Button::ConnectedOnLeft : 0) | (t != &tabEnv ? juce::Button::ConnectedOnRight : 0));
            t->onClick = [this, ti] { showTab (ti); };
            addAndMakeVisible (t);
            ++ti;
        }
        bar (bXf, [] (Zone& z, double v) { z.xfade = (float) v; });
        auto range = [this] (Field& f, bool in)
        {
            f.onCommit = [this, in] (const juce::String& s)
            {
                auto parts = juce::StringArray::fromTokens (s.replace ("–", "-"), "-", "");
                parts.trim(); parts.removeEmptyStrings();
                edit ([&] (Zone& z)
                {
                    int a = 0, b = 0;
                    if (parts.size() == 2) { a = juce::jlimit (0, 127, parts[0].getIntValue()); b = juce::jlimit (0, 127, parts[1].getIntValue()); }
                    if (in) { z.xinLo = a; z.xinHi = b; } else { z.xoutLo = parts.size() == 2 ? a : 127; z.xoutHi = parts.size() == 2 ? b : 127; }
                });
            };
        };
        range (fXin, true); range (fXout, false);
        fSel.onCommit = [this] (const juce::String& s)
        {
            auto parts = juce::StringArray::fromTokens (s.replace ("–", "-"), "-", "");
            parts.trim(); parts.removeEmptyStrings();
            if (parts.isEmpty()) return;
            const int a = juce::jlimit (0, 127, parts[0].getIntValue()), b = parts.size() > 1 ? juce::jlimit (0, 127, parts[1].getIntValue()) : a;
            edit ([&] (Zone& z) { z.selLo = juce::jmin (a, b); z.selHi = juce::jmax (a, b); });
        };

        wave.emptyText = "Select a zone";
        wave.missingTitle = "Sample not found";
        wave.markers = [this]
        {
            std::vector<WaveformView::Marker> m;
            auto z = current();
            if (! z || z->sample == nullptr) return m;
            const double len = z->sample->length();
            m.push_back ({ 0, z->offset / len, juce::Colours::white, true });
            m.push_back ({ 3, z->end < 0 ? 1.0 : (z->end + 1) / len, juce::Colours::white, false });
            if ((z->loop == LoopMode::continuous || z->loop == LoopMode::sustain) && ! z->reverse)
            {
                const double le = z->loopEnd < 0 ? len - 1 : z->loopEnd;
                m.push_back ({ 1, z->loopStart / len, Theme::accent, true });
                m.push_back ({ 2, (le + 1) / len, Theme::accent, false });
                if (z->loop == LoopMode::sustain && z->releaseLoop > 0)
                    m.push_back ({ 4, releaseLoopStartOf (*z) / len, juce::Colour (0xff7fd1ff), true });   // the release loop: from here to End
            }
            return m;
        };
        wave.brightRange = [this] { auto z = current(); if (! z || ! z->sample) return juce::Range<double> (0, 1);
                                    const double len = z->sample->length(); return juce::Range<double> (z->offset / len, z->end < 0 ? 1.0 : (z->end + 1) / len); };
        wave.loopRange = [this]
        {
            auto z = current();
            if (! z || ! z->sample || z->reverse || ! (z->loop == LoopMode::continuous || z->loop == LoopMode::sustain)) return juce::Range<double>();
            const double len = z->sample->length(), le = z->loopEnd < 0 ? len - 1 : z->loopEnd;
            return juce::Range<double> (z->loopStart / len, (le + 1) / len);
        };
        wave.loopLabel = [this]
        {
            auto z = current();
            if (! z) return juce::String();
            const juce::String rel = z->loop != LoopMode::sustain ? juce::String()
                                   : z->releaseLoop == 0 ? ", to end on release" : z->releaseLoop == 1 ? ", release loop" : ", back & forth release loop";
            return juce::String (z->pingPong ? "Back & forth loop" : "Loop") + rel
                   + (z->xfade > 0 ? "  |  " + juce::String (juce::roundToInt (z->xfade)) + " ms crossfade" : juce::String());
        };
        wave.loopFade = [this]
        {
            auto z = current();
            return ! z || ! z->sample ? 0.0 : z->xfade * 0.001 * z->sample->sampleRate / z->sample->length();
        };
        wave.playhead = [this] { return proc.keysPlayZone.load() == proc.selectedZone ? proc.keysPlayPos.load() : -1.0f; };
        wave.onDragStart = [this] { proc.beginZoneGesture(); };
        wave.onDragEnd = [this] { proc.endZoneGesture (true); refresh(); };
        wave.onMove = [this] (int id, double pos)
        {
            auto z = current();
            if (! z || ! z->sample) return;
            auto c = *z;
            const int len = c.sample->length();
            const int f = snap (c, juce::jlimit (0, len - 1, (int) std::round (pos * len)));
            if (id == 0) c.offset = juce::jmin (f, (c.end < 0 ? len - 1 : c.end) - 1);
            if (id == 3) c.end = f >= len - 1 ? -1 : juce::jmax (c.offset + 1, f - 1);
            if (id == 1) c.loopStart = juce::jmin (f, (c.loopEnd < 0 ? len - 1 : c.loopEnd) - 1);
            if (id == 2) c.loopEnd = juce::jmax (c.loopStart + 1, f - 1);
            if (id == 4) c.releaseLoopStart = juce::jlimit (c.offset, juce::jmax (c.offset, (c.end < 0 ? len - 1 : c.end) - 2), f);
            proc.setZone (proc.selectedZone, c, false);
            refreshInspector();
        };
        wave.canDrop = [this] (const juce::StringArray& f) { auto z = current(); return z && z->missing() && audioFilesIn (f).size() > 0; };
        wave.onDrop = [this] (const juce::StringArray& f) { proc.locate (proc.selectedZone, audioFilesIn (f)[0]); refresh(); };
        addAndMakeVisible (wave);

        for (auto* k : { &volume, &transpose, &detune, &vel, &bend, &attack, &decay, &sustain, &release, &cutoff, &reso }) addAndMakeVisible (k);
        addAndMakeVisible (ftype);
        addAndMakeVisible (peakLim);
        auto& s = proc.apvts;
        peakLim.attach (s, "peaklimit");
        volume.attach (s, "master"); transpose.attach (s, "k_transpose"); detune.attach (s, "k_detune"); vel.attach (s, "k_velsens");
        bend.attach (s, "k_bend"); selector.attach (s, "k_select"); attack.attach (s, "k_attack"); decay.attach (s, "k_decay"); sustain.attach (s, "k_sustain");
        release.attach (s, "k_release"); cutoff.attach (s, "k_cutoff"); reso.attach (s, "k_reso"); ftype.attach (s, "k_ftype");
    }

    std::optional<Zone> current() const
    {
        auto prog = proc.getProgram();
        if (proc.selectedZone < 0 || proc.selectedZone >= (int) prog->zones.size()) return std::nullopt;
        return prog->zones[(size_t) proc.selectedZone];
    }

    void refresh()
    {
        auto prog = proc.getProgram();
        if (proc.selectedZone >= (int) prog->zones.size()) proc.selectedZone = (int) prog->zones.size() - 1;
        if (proc.selectedZone < 0 && ! prog->zones.empty()) proc.selectedZone = 0;
        view.fit (prog->zones);
        undoB.setEnabled (proc.canUndo()); redoB.setEnabled (proc.canRedo());
        setAxis (proc.keysYAxis);
        showTab (proc.keysTab);
        if (selCc.getSelectedId() != proc.keysSelectorCc.load() + 2) selCc.setSelectedId (proc.keysSelectorCc.load() + 2, juce::dontSendNotification);
        refreshInspector();
        map.repaint(); keyboard.repaint();
    }

    void refreshInspector()
    {
        auto z = current();
        snapF.button.setToggleState (proc.keysSnap, juce::dontSendNotification);   // for the whole plugin, not the zone
        for (auto* c : std::initializer_list<juce::Component*> { &bRoot, &fLo, &fHi, &bLoVel, &bHiVel, &bTune, &bVol, &bPan, &fXin, &fXout, &bLs, &bLe, &bOfs, &bEnd, &bXf, &fSel, &susModes, &relModes, &oneShotF, &bRel, &bLoopDet, &bRelXf, &bRelDet, &revB, &dupB, &delB })
            c->setEnabled (z.has_value());
        if (! z)
        {
            zoneTitle.setText ("No zone selected", juce::dontSendNotification);
            wave.setSample (nullptr); wave.missingPath = {}; wave.repaint();
            return;
        }
        zoneTitle.setText (juce::File (z->path).getFileName() + (z->missing() ? "  (missing)" : ""), juce::dontSendNotification);
        zoneTitle.setColour (juce::Label::textColourId, z->missing() ? Theme::missing : Theme::text);
        bRoot.set (z->root); fLo.set (Notes::name (z->lokey)); fHi.set (Notes::name (z->hikey));
        bLoVel.set (z->lovel); bHiVel.set (z->hivel);
        bTune.set (z->tune); bVol.set (z->volume); bPan.set (z->pan);
        fXin.set (z->xinHi > z->xinLo ? juce::String (z->xinLo) + "-" + juce::String (z->xinHi) : juce::String());
        fXout.set (z->xoutHi > z->xoutLo ? juce::String (z->xoutLo) + "-" + juce::String (z->xoutHi) : juce::String());
//        fLs.set (juce::String (z->loopStart)); fLe.set (juce::String (z->loopEnd < 0 && z->sample ? z->sample->length() - 1 : z->loopEnd));
        {
            const int last = z->sample ? juce::jmax (1, z->sample->length() - 1) : 1;      // loop points: anywhere in the sample
            bOfs.slider.setRange (0, last, 1); bOfs.set (z->offset);
            bEnd.slider.setRange (0, last, 1); bEnd.set (z->end < 0 ? last : z->end);
            bLs.slider.setRange (0, last, 1); bLs.set (z->loopStart);
            bLe.slider.setRange (0, last, 1); bLe.set (z->loopEnd < 0 ? last : z->loopEnd);
        }

        bXf.set (z->xfade);
        revB.button.setToggleState (z->reverse, juce::dontSendNotification);
        fSel.set (juce::String (z->selLo) + "-" + juce::String (z->selHi));
        {
            const bool sus = z->loop == LoopMode::continuous || z->loop == LoopMode::sustain;
            susModes.select (sus ? (z->pingPong ? 2 : 1) : 0);
            relModes.select (z->loop == LoopMode::sustain ? z->releaseLoop + 1 : 0);
            relModes.setEnabled (sus);                                   // only with a sustain loop, like Ableton
            oneShotF.button.setToggleState (z->loop == LoopMode::oneShot, juce::dontSendNotification);
            const int last = z->sample ? juce::jmax (2, z->sample->length() - 1) : 2;
            bRel.slider.setRange (0, last, 1);
            bRel.set (releaseLoopStartOf (*z));
            bRel.setEnabled (z->loop == LoopMode::sustain && z->releaseLoop > 0);
            bLoopDet.set (z->loopDetune); bRelXf.set (z->releaseXfade); bRelDet.set (z->releaseDetune);
            bLoopDet.setEnabled (sus);                                              // the sustain loop's
            bRelDet.setEnabled (z->loop == LoopMode::sustain && z->releaseLoop > 0); // the release loop's
            bRelXf.setEnabled (z->loop == LoopMode::sustain && z->releaseLoop == 1); // forward only: back & forth has no seam
        }
        wave.setSample (z->sample);
        wave.missingPath = z->missing() ? z->path : juce::String();
        wave.repaint();
    }

    void tick()
    {
        keyboard.repaint();
        if (proc.keysPlayZone.load() >= 0 || wasPlaying) { wave.repaint(); wasPlaying = proc.keysPlayZone.load() >= 0; }
        if (proc.keysYAxis == 1 && proc.keysSelector() != shownSelector) { shownSelector = proc.keysSelector(); map.repaint(); }   // the Selector line
    }
    int shownSelector = -1;
    bool wasPlaying = false;

    void paint (juce::Graphics& g) override
    {
        // one section, its tabs in the heading line
        drawSection (g, zoneSec.isEmpty() ? (instSec.isEmpty() ? envSec : instSec) : zoneSec, {});
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced (16, 0);
        const bool shown = ! proc.keysMapHidden;
        map.setVisible (shown); keyboard.setVisible (shown);
        // the settings on top, then the bar, then the zone map and keyboard at the bottom
        if (shown)
        {
            keyboard.setBounds (a.removeFromBottom (70));
            map.setBounds (a.removeFromBottom (190));
            a.removeFromBottom (6);
        }
        auto bar = a.removeFromBottom (32);
        a.removeFromBottom (8);
        for (auto* b : { &delB, &dupB, &autoB, &redoB, &undoB }) { b->setBounds (bar.removeFromRight (b == &autoB ? 100 : 76)); bar.removeFromRight (6); }
        mapBtn.setButtonText (shown ? "Hide zone" : "Show zone");
        mapBtn.setBounds (bar.removeFromLeft (96));
        bar.removeFromLeft (10);
        velAxis.setBounds (bar.removeFromLeft (80));
        chainAxis.setBounds (bar.removeFromLeft (70));
        velAxis.setVisible (shown); chainAxis.setVisible (shown);
        hint.setBounds (bar);
        
        // Zone | Instrument | Envelope: one section at a time, full width, tabs in its heading line
        const int tab = proc.keysTab;
        // (the section boxes: Sample's is zoneSec; Pitch, Instrument and Envelope draw in the same place)
        zoneSec = tab == 0 ? a : juce::Rectangle<int>();
        instSec = tab == 1 || tab == 2 ? a : juce::Rectangle<int>();
        envSec  = tab == 3 ? a : juce::Rectangle<int>();
        for (auto* c : zoneParts()) c->setVisible (tab == 0);
        for (auto* c : instParts()) c->setVisible (tab == 2);
        for (auto* c : envParts())  c->setVisible (false);      // (the old Envelope knobs: now on Filter/Global)
        pitchPanel.setVisible (tab == 1);
        filterPanel.setVisible (tab == 3);
        auto sec = a.reduced (10, 6);
        {
            auto t = sec.removeFromTop (24);
            for (auto* b : { &tabZone, &tabPitch, &tabInst, &tabEnv }) b->setBounds (t.removeFromLeft (b == &tabZone || b == &tabPitch ? 76 : b == &tabEnv ? 110 : 96));
            t.removeFromLeft (16);
            nextZone.setBounds (t.removeFromRight (28).reduced (0, 1));
            t.removeFromRight (4);
            prevZone.setBounds (t.removeFromRight (28).reduced (0, 1));
            zoneTitle.setBounds (t);
            sec.removeFromTop (8);
        }
        auto z = sec;
        // One row of fields, left to right. Each takes one column, except tab buttons (a RadioField),
        // which take one per button; nullptr leaves a column empty.
        auto row = [&] (std::initializer_list<juce::Component*> cs)
        {
            auto columnsOf = [] (juce::Component* c) { auto* rf = dynamic_cast<RadioField*> (c); return rf != nullptr ? rf->columns() : 1; };
            int total = 0;
            for (auto* c : cs) total += columnsOf (c);
            auto r = z.removeFromTop (44);
            const int w = r.getWidth() / juce::jmax (1, total);
            for (auto* c : cs)
            {
                auto cell = r.removeFromLeft (w * columnsOf (c)).reduced (3, 0);
                if (c != nullptr) c->setBounds (cell);
            }
            z.removeFromTop (6);
        };
        wave.setBounds (z.removeFromTop (96).reduced (3, 0));
        row ({ &fLo, &fHi, &bLoVel, &bHiVel,  &fXin, &fXout, &fSel});
        row ({ &revB, nullptr, nullptr, nullptr, &bVol, &bOfs, &susModes, &bLs,  &bLe, &bXf, &bLoopDet });
        
        z.removeFromTop (6);
        
        row ({ &snapF, &bRoot, &bTune, &bPan, &bEnd, &relModes, &bRel, nullptr, &bRelXf, &bRelDet});     // Start and End join the loop points
        row ({ &oneShotF, nullptr, nullptr });     // loop modes, as in Ableton's Sampler: 3 + 1 + 2 empty = sixths
//        row ({  });                  // 4 + 1 + 1 empty
//        {
//            // the same playback settings as a drum pad: Start, End, Loop, Loop start, Loop end, Crossfade
//            auto r = z.removeFromTop (44);
//            const int w = r.getWidth() / 6;
//            //            for (auto* f : { &fOfs, &fEnd }) f->setBounds (r.removeFromLeft (w).reduced (3, 0));
//            //            auto c = r.removeFromLeft (w).reduced (3, 0);
//            //            loopLabel.setBounds (c.removeFromTop (16)); loopBox.setBounds (c.removeFromTop (26));
//            //            for (auto* f : { &fLs, &fLe, &fXf }) f->setBounds (r.removeFromLeft (w).reduced (3, 0));
//            //        }
//                        {
//            auto c = r.removeFromLeft (w).reduced (3, 0);
//            bLs.setBounds (c);
//        }
//        for (auto* b : { &bLe, &bXf }) b->setBounds (r.removeFromLeft (w).reduced (3, 0));
//    }
  
        
        
        pitchPanel.setBounds (sec);
        filterPanel.setBounds (sec);
        const auto knobRow = sec.removeFromTop (92);      // the Instrument and Envelope tabs: one row of knobs at the top
        auto ir = knobRow;
        for (auto* k : { &volume, &transpose, &detune, &vel, &bend, &selector }) k->setBounds (ir.removeFromLeft (76));
        {
            auto c = ir.removeFromLeft (100).reduced (4, 0);
            selCcLabel.setBounds (c.removeFromTop (18)); c.removeFromTop (4);
            selCc.setBounds (c.removeFromTop (26));
        }
        ir.removeFromLeft (8);
        peakLim.setBounds (ir.removeFromLeft (96).reduced (4, 0).removeFromTop (46));
        auto er = knobRow;
        for (auto* k : { &attack, &decay, &sustain, &release }) k->setBounds (er.removeFromLeft (66));
        ftype.setBounds (er.removeFromLeft (96).reduced (4, 0).removeFromTop (46));
        for (auto* k : { &cutoff, &reso }) k->setBounds (er.removeFromLeft (66));
    }

    ZoneMap& zoneMap() { return map; }
    KeyboardView& keys() { return keyboard; }

private:
    void edit (std::function<void (Zone&)> fn, bool recordUndo = true)
    {
        auto z = current();
        if (! z) return;
        auto c = *z;
        fn (c);
        proc.setZone (proc.selectedZone, c, recordUndo);
        refresh();
    }

    SamplerProcessor& proc;
    KeyView view;
    ZoneMap map;
    KeyboardView keyboard;
    juce::Label hint, zoneTitle;
    juce::TextButton undoB { "Undo" }, redoB { "Redo" }, autoB { "Auto-map" }, dupB { "Duplicate" }, delB { "Delete" };
public:
    juce::TextButton mapBtn { "Hide zone" }, velAxis { "Velocity" }, chainAxis { "Chain" };
    Knob selector { "Selector" };
    juce::ComboBox selCc;
    juce::Label selCcLabel;
    std::function<void()> onLayoutChange;          // the editor resizes when the map is hidden or shown
    static constexpr int mapHeight = 190 + 70 + 6;

    // the next / previous zone, by key then velocity (also how zones are picked with the map hidden)
    void stepZone (int dir)
    {
        auto prog = proc.getProgram();
        const auto& zs = prog->zones;
        if (zs.empty()) return;
        std::vector<int> order ((size_t) zs.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
        std::stable_sort (order.begin(), order.end(), [&zs] (int a, int b)
        {
            auto& x = zs[(size_t) a]; auto& y = zs[(size_t) b];
            return x.lokey != y.lokey ? x.lokey < y.lokey : x.lovel != y.lovel ? x.lovel < y.lovel : x.selLo < y.selLo;
        });
        auto it = std::find (order.begin(), order.end(), proc.selectedZone);
        int k = it == order.end() ? 0 : (int) (it - order.begin()) + dir;
        k = (k % (int) order.size() + (int) order.size()) % (int) order.size();
        proc.selectedZone = order[(size_t) k];
        refresh();
    }
    juce::TextButton prevZone { juce::CharPointer_UTF8 ("\xe2\x97\x80") }, nextZone { juce::CharPointer_UTF8 ("\xe2\x96\xb6") };

    void setAxis (int a)
    {
        proc.keysYAxis = a;
        velAxis.setToggleState (a == 0, juce::dontSendNotification);
        chainAxis.setToggleState (a == 1, juce::dontSendNotification);
        map.repaint();
    }
    void layoutChanged()
    {
        if (onLayoutChange) onLayoutChange();
        resized();
        repaint();
    }
private:
    BarSlider bRoot { "Root" };
    ToggleField snapF { "Snap" };
    Field fLo { "Low key" }, fHi { "High key" }, fXin { "Fade in vel" }, fXout { "Fade out vel" },
          fSel { "Chain" };
    BarSlider bOfs { "Start" }, bEnd { "End" }, bLoVel { "Low vel" }, bHiVel { "High vel" }, bTune { "Tune (ct)" }, bVol { "Volume (dB)" }, bPan { "Pan" },
              bLs { "Loop start" }, bLe { "Loop end" }, bXf { "Crossfade ms" };
    ToggleField revB { "Reverse" };
    RadioField susModes { "Sustain mode", { "Off", "Loop", "Back & forth" } };
    RadioField relModes { "Release mode", { "Off", "To end", "Loop", "Back & forth" } };
    ToggleField oneShotF { "One-shot" };
    BarSlider bRel { "Release loop" };
    // with Snap on, a frame moved to the nearest zero crossing (not the very first or last frame: those stay put)
    int snap (const Zone& z, int f) const
    {
        if (! proc.keysSnap || z.sample == nullptr) return f;
        const int last = z.sample->length() - 1;
        if (f <= 0 || f >= last) return f;
        return zeroCrossingNear (z.sample->buffer, f);
    }
    // where the release loop starts: as set, or halfway between Loop end and End
    static int releaseLoopStartOf (const Zone& z)
    {
        if (z.releaseLoopStart >= 0) return z.releaseLoopStart;
        const int last = z.sample ? z.sample->length() - 1 : 0;
        const int e = z.end < 0 ? last : z.end, le = z.loopEnd < 0 ? e : z.loopEnd;
        return (le + e) / 2;
    }
    WaveformView wave;
    Knob volume { "Volume" }, transpose { "Transpose", true }, detune { "Detune", true }, vel { "Vel > Vol" }, bend { "Bend Range" },
         attack { "Attack" }, decay { "Decay" }, sustain { "Sustain" }, release { "Release" }, cutoff { "Frequency" }, reso { "Resonance" };
    Choice ftype { "Filter", { "Off", "Low-pass", "High-pass", "Band-pass" } };
    juce::Rectangle<int> zoneSec, instSec, envSec;
    BarSlider bLoopDet { "Loop detune" }, bRelXf { "Release xfade" }, bRelDet { "Release detune" };
    juce::TextButton tabZone { "Sample" }, tabPitch { "Pitch" }, tabInst { "Instrument" }, tabEnv { "Filter/Global" };
    PitchEnvPanel pitchPanel { proc };
    FilterGlobalPanel filterPanel { proc };

    // what's on each tab
    std::vector<juce::Component*> zoneParts()
    {
        return { &zoneTitle, &prevZone, &nextZone, &wave, &fLo, &fHi, &fXin, &fXout, &fSel, &bRoot, &bLoVel, &bHiVel, &bTune, &bVol, &bPan,
                 &bOfs, &bEnd, &bLs, &bLe, &bXf, &bRel, &bLoopDet, &bRelXf, &bRelDet, &revB, &snapF, &oneShotF, &susModes, &relModes };
    }
    std::vector<juce::Component*> instParts() { return { &volume, &transpose, &detune, &vel, &bend, &selector, &selCcLabel, &selCc, &peakLim }; }
    Choice peakLim { "Peak limit", SamplerProcessor::peakLimitNames() };     // louder samples are turned down to this
    std::vector<juce::Component*> envParts()  { return { &attack, &decay, &sustain, &release, &ftype, &cutoff, &reso }; }

public:
    void showTab (int t)
    {
        proc.keysTab = juce::jlimit (0, 3, t);
        tabZone.setToggleState (proc.keysTab == 0, juce::dontSendNotification);
        tabPitch.setToggleState (proc.keysTab == 1, juce::dontSendNotification);
        tabInst.setToggleState (proc.keysTab == 2, juce::dontSendNotification);
        tabEnv.setToggleState (proc.keysTab == 3, juce::dontSendNotification);
        resized(); repaint();
    }
};
