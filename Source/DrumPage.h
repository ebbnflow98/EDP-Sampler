#pragma once

#include "UI.h"
#include "PresetPanel.h"      // (NamePrompt)

// One pad of the 4x4 view. Which MIDI note it shows changes as the view scrolls.
class PadComponent : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    PadComponent (SamplerProcessor& p, std::function<void (int)> sel) : proc (p), onSelect (std::move (sel)) {}

    void setNote (int n) { if (n != note) { note = n; flash = 0; repaint(); } }
    int getNote() const { return note; }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat().reduced (3);
        const auto& slot = proc.getProgram()->pads[(size_t) note];
        const bool missing = slot.missing();
        auto base = missing ? Colour (0xff40292c) : ! slot.empty() ? Theme::padLoaded : Theme::padEmpty;
        g.setColour (base.interpolatedWith (Theme::accent, flash * 0.7f));
        g.fillRoundedRectangle (r, 6);
        if (missing) { g.setColour (Theme::missing); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1); }
        if (selected || dragOver) { g.setColour (dragOver ? Theme::wave : Theme::accent); g.drawRoundedRectangle (r.reduced (1), 6, 2); }

        auto in = r.reduced (8, 6).toNearestInt();
        auto top = in.removeFromTop (14);
        g.setColour (Theme::dim); g.setFont (Theme::font (11));
        g.drawText (Notes::label (note), top, Justification::topLeft);
        if (proc.isParamPad (note)) { g.setColour (Theme::dim.withAlpha (0.5f)); g.drawText ("auto", top, Justification::topRight); }
        if (missing)
        {
            g.setColour (Theme::missing); g.setFont (Theme::font (11, true));
            g.drawText ("MISSING", in.removeFromBottom (14), Justification::centred);
            g.setFont (Theme::font (13));
            g.drawFittedText (File (slot.firstMissing()->path).getFileNameWithoutExtension(), in, Justification::centred, 3);
        }
        else
        {
            const bool has = ! slot.empty();
            if (slot.layers.size() > 1)
            {
                g.setColour (Theme::wave); g.setFont (Theme::font (11, true));
                g.drawText (String ((int) slot.layers.size()) + " LAYERS", in.removeFromBottom (14), Justification::centred);
            }
            g.setColour (has ? Theme::text : Theme::dim.withAlpha (0.6f));
            g.setFont (Theme::font (13, has));
            g.drawFittedText (has ? slot.displayName() : String ("Drop sample"), in, Justification::centred, 3);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        onSelect (note);
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            const bool has = ! proc.getProgram()->pads[(size_t) note].empty();
            const auto& slot = proc.getProgram()->pads[(size_t) note];
            m.addItem (4, "Rename pad...", has);
            if (slot.label.isNotEmpty()) m.addItem (5, "Use the sample's name");
            m.addSeparator();
            m.addItem (2, "Edit layers...", has);
            m.addItem (3, "Add layers...");
            m.addSeparator();
            m.addItem (1, "Clear pad", has);
            m.addSeparator();
            m.addItem (6, "Show note numbers", true, Notes::showNumbers());
            m.addItem (7, "Show note names", true, ! Notes::showNumbers());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                             [safe = juce::Component::SafePointer<PadComponent> (this), n = note] (int r)
                             {
                                 if (safe == nullptr) return;
                                 if (r == 1) safe->proc.clearPad (n);
                                 if ((r == 2 || r == 3) && safe->onLayers) safe->onLayers (n, r == 3);
                                 if (r == 4 && safe->onRename) safe->onRename (n);
                                 if (r == 5) { safe->proc.setPadLabel (n, {}); if (safe->onRenamed) safe->onRenamed(); }
                                 if ((r == 6 || r == 7) && safe->onNoteLabels) safe->onNoteLabels (r == 6);
                             });
            return;
        }
        playing = note;
        proc.keyboardState.noteOn (1, note, 1.0f);
    }
    void mouseUp (const juce::MouseEvent&) override { if (playing >= 0) proc.keyboardState.noteOff (1, playing, 0.0f); playing = -1; }

    bool isInterestedInFileDrag (const juce::StringArray& f) override
    {
        for (auto& s : f) if (isAudioFile (juce::File (s)) || juce::File (s).isDirectory()) return true;
        return false;
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        const bool wasMissing = proc.getProgram()->pads[(size_t) note].missing();
        auto audio = audioFilesIn (files);
        const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
        if (mods.isCommandDown() || mods.isAltDown()) proc.addLayers (note, audio);   // Cmd/Option: add as layers
        else if (wasMissing && audio.size() == 1) proc.locate (note, audio[0]);     // also finds the rest of the kit
        else
        {
            // several files fill this pad and the ones after it (up to the last MIDI note)
            int target = note;
            for (auto& f : audio) { if (target >= SamplerProcessor::numPads) break; if (proc.loadPad (target, f)) ++target; }
        }
        onSelect (note);
    }

    std::function<void (int note, bool addNow)> onLayers;     // open the Layers panel (and the file chooser)
    std::function<void (int note)> onRename;                  // "Rename pad..."
    std::function<void()> onRenamed;
    std::function<void (bool numbers)> onNoteLabels;

    void setSelected (bool s) { if (s != selected) { selected = s; repaint(); } }
    void tick (float hit)
    {
        const float before = flash;
        flash = juce::jmax (hit, flash * 0.82f);
        if (flash < 0.01f) flash = 0;
        if (flash != before) repaint();
    }

private:
    SamplerProcessor& proc;
    std::function<void (int)> onSelect;
    int note = 36, playing = -1;
    bool selected = false, dragOver = false;
    float flash = 0;
};

//==============================================================================
// All 128 pads at a glance (4 per row, note 0 at the bottom), with the visible 4x4 window marked.
// Click or drag to move the window; the mouse wheel on the pads scrolls it too.
// Turns mouse-wheel / trackpad movement into whole steps (one row of 4 pads each), so a trackpad's many small
// movements don't race through the banks: a step every `perStep` of movement.
struct WheelSteps
{
    float acc = 0;
    int operator() (const juce::MouseWheelDetails& w, float perStep = 0.3f)
    {
        if (w.deltaY == 0) return 0;
        if (! w.isSmooth) { acc = 0; return w.deltaY > 0 ? 1 : -1; }   // a mouse-wheel notch: one step
        if ((acc > 0) != (w.deltaY > 0)) acc = 0;              // a change of direction starts again
        acc += w.deltaY;
        const int steps = (int) (acc / perStep);
        acc -= (float) steps * perStep;
        return steps;
    }
};

class BankStrip : public juce::Component
{
public:
    BankStrip (SamplerProcessor& p, std::function<void (int)> setView) : proc (p), onView (std::move (setView)) {}

    static constexpr int rows = SamplerProcessor::numPads / 4;

    juce::Rectangle<float> cell (int note) const
    {
        const float cw = (float) getWidth() / 4, ch = (float) getHeight() / rows;
        return { (note % 4) * cw, (rows - 1 - note / 4) * ch, cw, ch };
    }
    int viewForY (float y) const
    {
        const int row = rows - 1 - (int) (y / ((float) getHeight() / rows));   // row under the mouse
        return juce::jlimit (0, SamplerProcessor::numPads - 16, ((row - 1) * 4));   // centre the window on it
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        g.setColour (Theme::field);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
        auto prog = proc.getProgram();
        for (int n = 0; n < SamplerProcessor::numPads; ++n)
        {
            auto c = cell (n).reduced (1.5f, 1);
            const auto& s = prog->pads[(size_t) n];
            Colour col = s.missing() ? Theme::missing.withAlpha (0.8f) : ! s.empty() ? Theme::wave.withAlpha (0.75f) : Colour (0xff2a2a2f);
            if (flashes[(size_t) n] > 0.01f) col = col.interpolatedWith (Theme::accent, flashes[(size_t) n]);
            if (n == proc.selectedPad) col = Theme::accent;
            g.setColour (col);
            g.fillRect (c);
        }
        // the visible window
        auto top = cell (proc.drumView + 12), bottom = cell (proc.drumView);
        auto win = Rectangle<float> (0, top.getY(), (float) getWidth(), bottom.getBottom() - top.getY()).reduced (0.5f);
        g.setColour (Theme::text);
        g.drawRect (win, 1.5f);
        // octave marks: every C on the left edge
        g.setColour (Theme::dim);
        g.setFont (Theme::font (9));
        for (int n = 0; n < SamplerProcessor::numPads; n += 12)
            g.fillRect (-0.0f, cell (n).getCentreY(), 2.0f, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override { onView (viewForY (e.position.y)); }
    void mouseDrag (const juce::MouseEvent& e) override { onView (viewForY (e.position.y)); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (int s = wheel (w)) onView (proc.drumView + 4 * s); }
    WheelSteps wheel;

    void tick()
    {
        bool any = false;
        for (int n = 0; n < SamplerProcessor::numPads; ++n)
        {
            auto& f = flashes[(size_t) n];
            const float hit = hits[(size_t) n]; hits[(size_t) n] = 0;
            const float nf = juce::jmax (hit, f * 0.8f);
            if (nf != f) any = true;
            f = nf < 0.01f ? 0 : nf;
        }
        if (any) repaint();
    }
    std::array<float, SamplerProcessor::numPads> hits {};

private:
    SamplerProcessor& proc;
    std::function<void (int)> onView;
    std::array<float, SamplerProcessor::numPads> flashes {};
};


//==============================================================================
// Every controller mapping in the kit, editable.
class MidiMapPanel : public juce::Component
{
public:
    MidiMapPanel (SamplerProcessor& p) : proc (p)
    {
        title.setText ("MIDI MAP", juce::dontSendNotification);
        title.setFont (Theme::font (12, true));
        title.setColour (juce::Label::textColourId, Theme::accent);
        addAndMakeVisible (title);
        title.setTooltip ("Right-click a pad knob to map a controller. Min/Max: the value at the controller's bottom/top.");
        hint.setFont (Theme::font (12));
        hint.setColour (juce::Label::textColourId, Theme::dim);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);
        for (auto* l : { &hPad, &hSet, &hSrc, &hCh, &hMin, &hMax })
        {
            l->setFont (Theme::font (11)); l->setColour (juce::Label::textColourId, Theme::dim); addAndMakeVisible (l);
        }
        hPad.setText ("Pad", juce::dontSendNotification); hSet.setText ("Setting", juce::dontSendNotification);
        hSrc.setText ("Controller", juce::dontSendNotification); hCh.setText ("Channel", juce::dontSendNotification);
        hMin.setText ("Min", juce::dontSendNotification); hMax.setText ("Max", juce::dontSendNotification);
        view.setViewedComponent (&content, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        none.setText ("No mappings yet.", juce::dontSendNotification);
        none.setFont (Theme::font (13)); none.setColour (juce::Label::textColourId, Theme::dim);
        none.setJustificationType (juce::Justification::centred);
        content.addAndMakeVisible (none);

        perPad.setTooltip ("Channel 1 bends the first pad shown, channel 2 the second...");
        perPad.onClick = [this]
        {
            int ch = 1;
            for (int n = proc.drumView; n < proc.drumView + 16 && ch <= 16; ++n)
            {
                if (! proc.getProgram()->pads[(size_t) n].hasSample()) continue;
                auto m = proc.defaultMapping (n, 2, Mapping::pitchBend, 0, ch++);
                const float base = proc.getPadValue (n, 2);
                m.min = juce::jmax (-48.0f, base - 12); m.max = juce::jmin (48.0f, base + 12);
                proc.addMapping (m);
            }
            rebuild();
        };
        clearAll.onClick = [this] { proc.clearMappings(); rebuild(); };
        done.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : { &perPad, &clearAll, &done }) addAndMakeVisible (b);
    }

    std::function<void()> onClose;

    void rebuild()
    {
        rows.clear();
        auto maps = proc.getMappings();
        for (int i = 0; i < (int) maps.size(); ++i)
            content.addAndMakeVisible (rows.add (new Row (*this, i, maps[(size_t) i])));
        none.setVisible (maps.empty());
        lastCount = (int) maps.size();
        layoutRows();
    }

    void refreshIfChanged() { if ((int) proc.getMappings().size() != lastCount) rebuild(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::bg.withAlpha (0.97f));
        g.fillRect (getLocalBounds());
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 8);
        title.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (32);
        done.setBounds (bottom.removeFromRight (70)); bottom.removeFromRight (6);
        clearAll.setBounds (bottom.removeFromRight (80));
        perPad.setBounds (bottom.removeFromLeft (190));
        r.removeFromBottom (8);
        auto head = r.removeFromTop (18);
        int x = head.getX();
        for (auto [l, w] : std::initializer_list<std::pair<juce::Label*, int>> { { &hPad, 46 }, { &hSet, 90 }, { &hSrc, 108 }, { &hCh, 64 }, { &hMin, 70 }, { &hMax, 70 } })
        { l->setBounds (x, head.getY(), w, 18); x += w + 6; }
        view.setBounds (r);
        layoutRows();
    }

private:
    struct Row : public juce::Component
    {
        Row (MidiMapPanel& o, int i, const Mapping& m) : owner (o), index (i), map (m)
        {
            pad.setText (Notes::label (m.pad), juce::dontSendNotification);
            setting.setText (owner.proc.padValueLabel (m.param), juce::dontSendNotification);
            for (auto* l : { &pad, &setting }) { l->setFont (Theme::font (13)); addAndMakeVisible (l); }
            src.addItem ("Pitch bend", 1000); src.addItem ("Aftertouch", 1001);
            for (int c = 0; c < 128; ++c) src.addItem ("CC " + juce::String (c), c + 1);
            src.setSelectedId (m.source == Mapping::pitchBend ? 1000 : m.source == Mapping::aftertouch ? 1001 : m.number + 1, juce::dontSendNotification);
            ch.addItem ("Any", 100);
            for (int c = 1; c <= 16; ++c) ch.addItem (juce::String (c), c);
            ch.setSelectedId (m.channel == 0 ? 100 : m.channel, juce::dontSendNotification);
            for (auto* e : { &lo, &hi }) { e->setFont (Theme::font (13)); e->setIndents (6, 4); e->setInputRestrictions (10, "-.0123456789"); addAndMakeVisible (e); }
            lo.setText (Sfz::num (m.min), false); hi.setText (Sfz::num (m.max), false);
            del.setButtonText ("Remove");
            auto commit = [this]
            {
                const int id = src.getSelectedId();
                map.source = id == 1000 ? Mapping::pitchBend : id == 1001 ? Mapping::aftertouch : Mapping::cc;
                if (id <= 128) map.number = id - 1;
                map.channel = ch.getSelectedId() == 100 ? 0 : ch.getSelectedId();
                map.min = lo.getText().getFloatValue(); map.max = hi.getText().getFloatValue();
                owner.proc.setMapping (index, map);
            };
            src.onChange = commit; ch.onChange = commit;
            lo.onReturnKey = commit; lo.onFocusLost = commit; hi.onReturnKey = commit; hi.onFocusLost = commit;
            del.onClick = [this]
            {
                juce::MessageManager::callAsync ([o = juce::Component::SafePointer<MidiMapPanel> (&owner), i = index]
                {
                    if (o != nullptr) { o->proc.removeMapping (i); o->rebuild(); }
                });
            };
            for (auto* c : std::initializer_list<juce::Component*> { &src, &ch, &del }) addAndMakeVisible (c);
        }
        void resized() override
        {
            int x = 0;
            for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> { { &pad, 46 }, { &setting, 90 }, { &src, 108 }, { &ch, 64 }, { &lo, 70 }, { &hi, 70 }, { &del, 70 } })
            { c->setBounds (x, 3, w, getHeight() - 6); x += w + 6; }
        }
        MidiMapPanel& owner;
        int index;
        Mapping map;
        juce::Label pad, setting;
        juce::ComboBox src, ch;
        juce::TextEditor lo, hi;
        juce::TextButton del;
    };

    void layoutRows()
    {
        const int w = juce::jmax (100, view.getWidth() - 10), h = 32;
        for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * h, w, h);
        content.setSize (w, juce::jmax (view.getHeight(), rows.size() * h));
        none.setBounds (0, 0, w, juce::jmax (40, view.getHeight()));
    }

    SamplerProcessor& proc;
    juce::Label title, hint, hPad, hSet, hSrc, hCh, hMin, hMax, none;
    juce::Viewport view;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    juce::TextButton perPad { "Pitch bend per pad" }, clearAll { "Clear all" }, done { "Done" };
    int lastCount = -1;
};

//==============================================================================
// A draggable range on a 0..127 (or 1..127) scale: drag the ends or the middle; double-click for the full range.
class RangeBar : public juce::Component
{
public:
    RangeBar (int minValue, int maxValue) : minV (minValue), maxV (maxValue) { lo = minV; hi = maxV; }

    int lo, hi;
    bool lit = false;
    std::function<int()> marker;                       // a line at this value (-1: none)
    std::function<void (int, int)> onChange;
    std::function<void()> onDragStart, onDragEnd;

    void set (int l, int h) { if (dragging) return; if (l != lo || h != hi) { lo = l; hi = h; repaint(); } }

    float xOf (int v) const { return (float) (v - minV) * (float) getWidth() / (float) (maxV - minV + 1); }
    int valueAt (float x) const { return juce::jlimit (minV, maxV, minV + (int) std::floor (x * (float) (maxV - minV + 1) / (float) juce::jmax (1, getWidth()))); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0, 3);
        g.setColour (Theme::field);
        g.fillRoundedRectangle (r, 3);
        auto band = juce::Rectangle<float> (xOf (lo), r.getY(), xOf (hi + 1) - xOf (lo), r.getHeight());
        g.setColour ((lit ? Theme::accent : Theme::wave).withAlpha (lit ? 0.75f : 0.4f));
        g.fillRoundedRectangle (band, 3);
        g.setColour (lit ? Theme::accent : Theme::wave);
        g.fillRect (band.getX(), band.getY(), 2.0f, band.getHeight());
        g.fillRect (band.getRight() - 2, band.getY(), 2.0f, band.getHeight());
        if (marker)
        {
            const int m = marker();
            if (m >= minV && m <= maxV)
            {
                const float x = (xOf (m) + xOf (m + 1)) / 2;
                g.setColour (Theme::text);
                g.fillRect (x - 0.75f, r.getY() - 2, 1.5f, r.getHeight() + 4);
            }
        }
        g.setColour (Theme::text);
        g.setFont (Theme::font (11, lit));
        g.drawText (lo == hi ? juce::String (lo) : juce::String (lo) + " - " + juce::String (hi), r, juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const float x = e.position.x, xl = xOf (lo), xh = xOf (hi + 1);
        grabValue = valueAt (x);
        grabLo = lo; grabHi = hi;
        if (std::abs (x - xl) <= 6 && std::abs (x - xl) <= std::abs (x - xh)) what = 1;
        else if (std::abs (x - xh) <= 6) what = 2;
        else if (x > xl && x < xh) what = 3;
        else { what = x < xl ? 1 : 2; }
        dragging = true;
        if (onDragStart) onDragStart();
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int v = valueAt (e.position.x);
        int l = lo, h = hi;
        if (what == 1) l = juce::jmin (v, hi);
        else if (what == 2) h = juce::jmax (v, lo);
        else if (what == 3)
        {
            const int d = juce::jlimit (minV - grabLo, maxV - grabHi, v - grabValue);
            l = grabLo + d; h = grabHi + d;
        }
        if (l != lo || h != hi) { lo = l; hi = h; repaint(); if (onChange) onChange (lo, hi); }
    }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; if (onDragEnd) onDragEnd(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { lo = minV; hi = maxV; repaint(); if (onChange) onChange (lo, hi); }

    bool dragging = false;

private:
    int minV, maxV, what = 0, grabValue = 0, grabLo = 0, grabHi = 0;
};

//==============================================================================
// The layers of the selected pad, and its Selector (like an Ableton Instrument Rack's chain list with the Chain Selector).
class LayerPanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit LayerPanel (SamplerProcessor& p) : proc (p)
    {
        title.setFont (Theme::font (12, true));
        title.setColour (juce::Label::textColourId, Theme::accent);
        addAndMakeVisible (title);
        hint.setFont (Theme::font (12));
        hint.setColour (juce::Label::textColourId, Theme::dim);
        hint.setJustificationType (juce::Justification::topLeft);
        title.setTooltip ("A layer plays when the Selector and velocity are inside its ranges. Drag a range's ends or middle.");
        addAndMakeVisible (selector);
        addAndMakeVisible (cycle);
        cycle.box.onChange = [this] { if (! syncing) proc.setPadCycle (pad, cycle.box.getSelectedItemIndex()); };
        for (auto* l : { &hName, &hSel, &hVel, &hVol, &hTune })
        {
            l->setFont (Theme::font (11)); l->setColour (juce::Label::textColourId, Theme::dim); addAndMakeVisible (l);
        }
        hName.setText ("Sample", juce::dontSendNotification); hSel.setText ("Selector range", juce::dontSendNotification);
        hVel.setText ("Velocity", juce::dontSendNotification); hVol.setText ("Volume", juce::dontSendNotification);
        hTune.setText ("Tune", juce::dontSendNotification);
        view.setViewedComponent (&content, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        none.setText ("Drop samples here", juce::dontSendNotification);
        none.setFont (Theme::font (13)); none.setColour (juce::Label::textColourId, Theme::dim);
        none.setJustificationType (juce::Justification::centred);
        content.addAndMakeVisible (none);

        add.onClick = [this] { chooseFiles(); };
        spreadBtn.setTooltip ("Equal Selector ranges for all layers");
        spreadBtn.onClick = [this] { proc.spreadLayers (pad); sync(); };
        done.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : { &add, &spreadBtn, &done }) addAndMakeVisible (b);
    }

    Knob selector { "Selector" };
    Choice cycle { "When several match", { "Play together", "Round robin", "Random" } };
    std::function<void()> onClose;
    std::function<void (int)> onShowLayer;    // the waveform shows this layer
    int shownLayer = 0;

    void setPad (int n) { if (n != pad) { pad = n; shownLayer = 0; rebuild(); } }

    void chooseFiles()
    {
        chooser = std::make_unique<juce::FileChooser> ("Add layers to " + Notes::label (pad), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [safe = juce::Component::SafePointer<LayerPanel> (this), n = pad] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  juce::Array<juce::File> files;
                                  for (auto& f : fc.getResults()) files.add (f);
                                  if (safe->proc.addLayers (n, files) > 0) safe->rebuild();
                              });
    }

    void rebuild()
    {
        rows.clear();
        auto prog = proc.getProgram();
        const auto& slot = prog->pads[(size_t) pad];
        for (int i = 0; i < (int) slot.layers.size(); ++i)
            content.addAndMakeVisible (rows.add (new Row (*this, i)));
        lastCount = (int) slot.layers.size();
        none.setVisible (slot.layers.empty());
        shownLayer = juce::jlimit (0, juce::jmax (0, lastCount - 1), shownLayer);
        layoutRows();
        sync();
    }

    // follow changes from elsewhere (and the Selector moving) without disturbing a drag
    void sync()
    {
        auto prog = proc.getProgram();
        const auto& slot = prog->pads[(size_t) pad];
        if ((int) slot.layers.size() != lastCount) { rebuild(); return; }
        syncing = true;
        title.setText ("LAYERS", juce::dontSendNotification);
        if (cycle.box.getSelectedItemIndex() != slot.cycle) cycle.box.setSelectedItemIndex (slot.cycle, juce::dontSendNotification);
        const auto playing = proc.playingLayers (pad);
        for (int i = 0; i < rows.size(); ++i)
        {
            auto& l = slot.layers[(size_t) i];
            const bool on = std::find (playing.begin(), playing.end(), i) != playing.end();
            rows[i]->update (l, on, i == shownLayer);
        }
        spreadBtn.setEnabled (slot.layers.size() > 1);
        syncing = false;
    }

    int selectorValue() const
    {
        const double m = proc.modPosition (pad, SamplerProcessor::selectorIdx);
        return juce::roundToInt (m >= 0 ? proc.padTemplate (SamplerProcessor::selectorIdx)->convertFrom0to1 ((float) m)
                                        : proc.getPadValue (pad, SamplerProcessor::selectorIdx));
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::bg.withAlpha (0.97f));
        g.fillRect (getLocalBounds());
        g.setColour (dropping ? Theme::panel.brighter (0.08f) : Theme::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
        if (dropping) { g.setColour (Theme::wave); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 6, 2); }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 8);
        auto top = r.removeFromTop (92);
        selector.setBounds (top.removeFromRight (76));
        top.removeFromRight (8);
        cycle.setBounds (top.removeFromRight (130).removeFromTop (46).withTrimmedTop (4));
        top.removeFromRight (8);
        title.setBounds (top.removeFromTop (18));
        auto bottom = r.removeFromBottom (32);
        done.setBounds (bottom.removeFromRight (70)); bottom.removeFromRight (6);
        spreadBtn.setBounds (bottom.removeFromRight (110));
        add.setBounds (bottom.removeFromLeft (120));
        r.removeFromBottom (8);
        auto head = r.removeFromTop (18);
        int x = head.getX();
        for (auto [l, w] : std::initializer_list<std::pair<juce::Label*, int>> { { &hName, nameW }, { &hSel, selW }, { &hVel, velW }, { &hVol, numW }, { &hTune, numW } })
        { l->setBounds (x, head.getY(), w, 18); x += w + 6; }
        view.setBounds (r);
        layoutRows();
    }

    bool isInterestedInFileDrag (const juce::StringArray& f) override { return audioFilesIn (f).size() > 0; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropping = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        dropping = false; repaint();
        if (proc.addLayers (pad, audioFilesIn (f)) > 0) rebuild();
    }

    static constexpr int nameW = 118, selW = 168, velW = 86, numW = 64;

private:
    struct Row : public juce::Component
    {
        Row (LayerPanel& o, int i) : owner (o), index (i)
        {
            name.setFont (Theme::font (13));
            name.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (name);
            sel.marker = [this] { return owner.selectorValue(); };
            for (auto* b : { &sel, &vel })
            {
                b->onDragStart = [this] { held = true; };
                b->onDragEnd = [this] { held = false; };
                addAndMakeVisible (b);
            }
            sel.onChange = [this] (int lo, int hi) { auto l = layer(); l.selLo = lo; l.selHi = hi; owner.proc.setLayer (owner.pad, index, l); };
            vel.onChange = [this] (int lo, int hi) { auto l = layer(); l.velLo = lo; l.velHi = hi; owner.proc.setLayer (owner.pad, index, l); };

            for (auto* s : { &vol, &tune })
            {
                s->setSliderStyle (juce::Slider::LinearBar);
                s->setColour (juce::Slider::trackColourId, Theme::wave.withAlpha (0.25f));
                s->setColour (juce::Slider::backgroundColourId, Theme::field);
                s->setColour (juce::Slider::textBoxTextColourId, Theme::text);
                s->onDragStart = [this] { held = true; };
                s->onDragEnd = [this] { held = false; };
                s->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 20);
                addAndMakeVisible (s);
            }
            vol.setRange (-60, 24, 0.1); vol.setSkewFactorFromMidPoint (0); vol.setDoubleClickReturnValue (true, 0);
            vol.textFromValueFunction = [] (double v) { return v <= -59.9 ? juce::String ("-inf") : (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
            tune.setRange (-48, 48, 0.01); tune.setDoubleClickReturnValue (true, 0);
            tune.setMouseDragSensitivity (600);
            tune.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2) + " st"; };
            tune.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-.0123456789").getDoubleValue(); };
            vol.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("-.0123456789").getDoubleValue(); };
            vol.updateText(); tune.updateText();
            vol.onValueChange = [this] { if (! owner.syncing) { auto l = layer(); l.volume = (float) vol.getValue(); owner.proc.setLayer (owner.pad, index, l); } };
            tune.onValueChange = [this] { if (! owner.syncing) { auto l = layer(); l.tune = (float) tune.getValue(); owner.proc.setLayer (owner.pad, index, l); } };

            del.setButtonText (juce::CharPointer_UTF8 ("\xc3\x97"));
            del.setTooltip ("Remove this layer");
            del.onClick = [this]
            {
                juce::MessageManager::callAsync ([o = juce::Component::SafePointer<LayerPanel> (&owner), pad = owner.pad, i = index]
                {
                    if (o != nullptr) { o->proc.removeLayer (pad, i); o->rebuild(); if (o->onShowLayer) o->onShowLayer (o->shownLayer); }
                });
            };
            addAndMakeVisible (del);
        }

        Layer layer() const
        {
            auto prog = owner.proc.getProgram();
            auto& ls = prog->pads[(size_t) owner.pad].layers;
            return index < (int) ls.size() ? ls[(size_t) index] : Layer();
        }

        void update (const Layer& l, bool playing, bool shown)
        {
            name.setText ((l.missing() ? "(missing) " : "") + l.name(), juce::dontSendNotification);
            name.setColour (juce::Label::textColourId, l.missing() ? Theme::missing : playing ? Theme::accent : Theme::text);
            name.setFont (Theme::font (13, playing));
            sel.lit = vel.lit = playing;
            if (! held)
            {
                sel.set (l.selLo, l.selHi); vel.set (l.velLo, l.velHi);
                vol.setValue (l.volume, juce::dontSendNotification); tune.setValue (l.tune, juce::dontSendNotification);
            }
            sel.repaint(); vel.repaint();
            if (shown != isShown) { isShown = shown; repaint(); }
        }

        void paint (juce::Graphics& g) override
        {
            if (isShown) { g.setColour (Theme::field.brighter (0.06f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0, 1), 4); }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.x >= nameW) return;
            owner.shownLayer = index;
            if (owner.onShowLayer) owner.onShowLayer (index);
            owner.sync();
        }

        void resized() override
        {
            int x = 0;
            const int h = getHeight();
            for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> { { &name, nameW }, { &sel, selW }, { &vel, velW }, { &vol, numW }, { &tune, numW } })
            { c->setBounds (x, c == &name ? 0 : 4, w, c == &name ? h : h - 8); x += w + 6; }
            del.setBounds (x, 5, 24, h - 10);
        }

        LayerPanel& owner;
        int index;
        bool held = false, isShown = false;
        juce::Label name;
        RangeBar sel { 0, 127 }, vel { 1, 127 };
        juce::Slider vol, tune;
        juce::TextButton del;
    };

    void layoutRows()
    {
        const int w = juce::jmax (100, view.getWidth() - 10), h = 32;
        for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * h, w, h);
        content.setSize (w, juce::jmax (view.getHeight(), rows.size() * h));
        none.setBounds (0, 0, w, juce::jmax (40, view.getHeight()));
    }

    SamplerProcessor& proc;
    int pad = -1, lastCount = -1;
    bool syncing = false, dropping = false;
    juce::Label title, hint, hName, hSel, hVel, hVol, hTune, none;
    juce::Viewport view;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    juce::TextButton add { "Add layers..." }, spreadBtn { "Spread evenly" }, done { "Done" };
    std::unique_ptr<juce::FileChooser> chooser;
};

//==============================================================================
// A knob / menu / toggle working on one setting of whichever pad is selected.
struct PadControl
{
    int idx;
    Knob* knob = nullptr;
    Choice* choice = nullptr;
    juce::ToggleButton* toggle = nullptr;
};

class DrumPage : public juce::Component
{
public:
    explicit DrumPage (SamplerProcessor& p) : proc (p), strip (p, [this] (int v) { setView (v); }), midiMap (p), layers (p)
    {
        midiMap.onClose = [this] { showMidiMap (false); };
        addChildComponent (midiMap);
        layers.onClose = [this] { showLayers (false); };
        layers.onShowLayer = [this] (int) { refresh(); };
        addChildComponent (layers);
        layersBtn.setClickingTogglesState (true);
        layersBtn.setTooltip ("Several samples on this pad, picked by Selector, velocity or in turn");
        layersBtn.onClick = [this] { showLayers (layersBtn.getToggleState()); };
        addAndMakeVisible (layersBtn);
        midiBtn.setClickingTogglesState (true);
        midiBtn.setTooltip ("Controller mappings");
        midiBtn.onClick = [this] { showMidiMap (midiBtn.getToggleState()); };
        addAndMakeVisible (midiBtn);
        for (int i = 0; i < 16; ++i)
        {
            auto* pc = pads.add (new PadComponent (proc, [this] (int n) { select (n); }));
            pc->onLayers = [this] (int n, bool addNow) { select (n); showLayers (true); if (addNow) layers.chooseFiles(); };
            pc->onRename = [this] (int n) { renamePad (n); };
            pc->onRenamed = [this] { syncControls(); };
            pc->onNoteLabels = [this] (bool numbers) { setNoteNumbers (numbers); };
            addAndMakeVisible (pc);
        }
        addAndMakeVisible (strip);
        viewLabel.setFont (Theme::font (11));
        viewLabel.setColour (juce::Label::textColourId, Theme::dim);
        viewLabel.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (viewLabel);
        viewLabel.addMouseListener (&viewLabelClick, false);      // clicking it switches between note names and numbers
        viewLabelClick.onClick = [this] { setNoteNumbers (! Notes::showNumbers()); };
        Notes::showNumbers() = PresetLibrary().getSetting ("noteNumbers") == "1";

        title.setFont (Theme::font (18, true));
        addAndMakeVisible (title);
        clear.onClick = [this] { proc.clearPad (proc.selectedPad); };
        addAndMakeVisible (clear);

        wave.emptyText = "Drop a sample";
        wave.missingTitle = "Sample not found";
        wave.markers = [this]
        {
            auto pp = proc.getPadParams (proc.selectedPad);
            std::vector<WaveformView::Marker> m { { 5, pp.start, Theme::accent, true }, { 6, pp.end, Theme::accent, false } };
            if (pp.scratch > 0) m.push_back ({ SamplerProcessor::positionIdx, toSample (pp, pp.position), juce::Colours::white, true });
            if (pp.loop > 0)
            {
                m.push_back ({ SamplerProcessor::loopStartIdx, pp.loopStart, Theme::wave, true });
                m.push_back ({ SamplerProcessor::loopEndIdx, pp.loopEnd, Theme::wave, false });
            }
            return m;
        };
        wave.loopRange = [this]
        {
            auto pp = proc.getPadParams (proc.selectedPad);
            if (pp.loop == 0 || pp.reverse) return juce::Range<double>();
            return juce::Range<double> (juce::jmin (pp.loopStart, pp.loopEnd), juce::jmax (pp.loopStart, pp.loopEnd));
        };
        wave.loopLabel = [this]
        {
            auto pp = proc.getPadParams (proc.selectedPad);
            return juce::String (pp.loop == 1 ? "Continuous loop" : "Sustain loop") + (pp.xfade > 0 ? "  |  " + juce::String (juce::roundToInt (pp.xfade)) + " ms crossfade" : juce::String());
        };
        wave.loopFade = [this]
        {
            auto pp = proc.getPadParams (proc.selectedPad);
            auto s = proc.getProgram()->pads[(size_t) proc.selectedPad].sample();
            return s == nullptr ? 0.0 : pp.xfade * 0.001 * s->sampleRate / s->length();
        };
        wave.grabMarker = [this] { return proc.getPadParams (proc.selectedPad).scratch > 0 ? SamplerProcessor::positionIdx : -1; };
        wave.playhead = [this]
        {
            const float ph = proc.padPlayhead (proc.selectedPad);
            return ph < 0 ? -1.0f : (float) toSample (proc.getPadParams (proc.selectedPad), ph);
        };
        wave.brightRange = [this] { auto pp = proc.getPadParams (proc.selectedPad); return juce::Range<double> (juce::jmin (pp.start, pp.end), juce::jmax (pp.start, pp.end)); };
        wave.onDragStart = [this] { for (int i : { 5, 6, SamplerProcessor::positionIdx, SamplerProcessor::loopStartIdx, SamplerProcessor::loopEndIdx }) proc.beginPadGesture (proc.selectedPad, i); };
        wave.onDragEnd = [this] { for (int i : { 5, 6, SamplerProcessor::positionIdx, SamplerProcessor::loopStartIdx, SamplerProcessor::loopEndIdx }) proc.endPadGesture (proc.selectedPad, i); };
        wave.onMove = [this] (int id, double pos)
        {
            if (id == SamplerProcessor::positionIdx) pos = fromSample (proc.getPadParams (proc.selectedPad), pos);   // the playhead: scratching with the mouse
            proc.setPadValue (proc.selectedPad, id, (float) pos);
        };
        wave.canDrop = [] (const juce::StringArray& f) { return audioFilesIn (f).size() > 0; };
        wave.onDrop = [this] (const juce::StringArray& f)
        {
            auto a = audioFilesIn (f);
            if (a.isEmpty()) return;
            const auto& slot = proc.getProgram()->pads[(size_t) proc.selectedPad];
            if (slot.missing()) proc.locate (proc.selectedPad, a[0]);
            else if (slot.layers.size() > 1) proc.replaceLayerSample (proc.selectedPad, layers.shownLayer, a[0]);   // keeps the other layers
            else proc.loadPad (proc.selectedPad, a[0]);
        };
        addAndMakeVisible (wave);

        for (auto* k : { &volume, &pan, &tune, &fine, &vel, &attack, &decay, &sustain, &release, &cutoff, &reso }) addAndMakeVisible (k);
        for (auto* c : { &mode, &choke, &ftype }) addAndMakeVisible (c);
        addAndMakeVisible (reverse);
        addAndMakeVisible (scratch);
        addAndMakeVisible (position);
        addAndMakeVisible (output);
        for (auto* b : { &autoOutBtn, &mainOutBtn, &reaperBtn }) addAndMakeVisible (b);
        autoOutBtn.setTooltip ("Each pad with a sample gets its own output");
        mainOutBtn.setTooltip ("Every pad on Main");
        reaperBtn.onClick = [this]
        {
            const auto r = proc.makeReaperTracks();
            syncControls();
            if (onStatus) onStatus (r);
        };
        autoOutBtn.onClick = [this]
        {
            if (proc.outputCount() <= 1) { if (onStatus) onStatus (SamplerProcessor::oneOutputNote()); return; }
            const int n = proc.autoAssignOutputs();
            syncControls();
            if (onStatus) onStatus (n == 0 ? juce::String ("No pads with samples") : juce::String (n) + " pads on their own outputs");
        };
        mainOutBtn.onClick = [this] { proc.allOutputsToMain(); syncControls(); };
        addChildComponent (mainVol); addChildComponent (peakLim);
        addChildComponent (oneOutLabel);
        oneOutLabel.setFont (Theme::font (13));
        oneOutLabel.setColour (juce::Label::textColourId, Theme::text.withAlpha (0.75f));
        oneOutLabel.setJustificationType (juce::Justification::topLeft);
        mainVol.attach (proc.apvts, "master");
        peakLim.attach (proc.apvts, "peaklimit");

        for (auto* b : { &soundTab, &loopTab, &moreTab, &outTab }) addAndMakeVisible (b);
        soundTab.setConnectedEdges (juce::Button::ConnectedOnRight);
        loopTab.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        moreTab.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        outTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
        soundTab.onClick = [this] { showTab (0); };
        loopTab.onClick = [this] { showTab (1); };
        moreTab.onClick = [this] { showTab (2); };
        outTab.onClick = [this] { showTab (3); };
        addAndMakeVisible (loopMode);
        for (auto* k : { &startK, &endK, &loopStartK, &loopEndK, &xfadeK }) addAndMakeVisible (k);
        loopMode.box.setTooltip ("Continuous: loops for as long as the note plays. Sustain: loops while held, then plays to the end.");
        showTab (proc.drumTab);
        scratch.box.setTooltip ("Jump: the playhead jumps to Position. Scrub: it follows Position (drag on the waveform).");

        // PadParams order: 0 volume 1 pan 2 tune 3 fine 4 velsens 7 attack 8 decay 9 sustain 10 release 11 ftype 12 cutoff 13 reso 14 mode 15 choke 16 reverse
        controls = { { 0, &volume }, { 1, &pan }, { 2, &tune }, { 3, &fine }, { 4, &vel }, { 7, &attack }, { 8, &decay }, { 9, &sustain },
                     { 10, &release }, { 12, &cutoff }, { 13, &reso }, { 11, nullptr, &ftype }, { 14, nullptr, &mode }, { 15, nullptr, &choke },
                     { 16, nullptr, nullptr, &reverse }, { SamplerProcessor::selectorIdx, &layers.selector },
                     { SamplerProcessor::scratchIdx, nullptr, &scratch }, { SamplerProcessor::positionIdx, &position },
                     { SamplerProcessor::outputIdx, nullptr, &output },
                     { SamplerProcessor::loopIdx, nullptr, &loopMode }, { 5, &startK }, { 6, &endK },
                     { SamplerProcessor::loopStartIdx, &loopStartK }, { SamplerProcessor::loopEndIdx, &loopEndK }, { SamplerProcessor::xfadeIdx, &xfadeK } };
        for (auto& c : controls) wire (c);
        setView (proc.drumView);
    }

    void setView (int first)
    {
        proc.drumView = juce::jlimit (0, SamplerProcessor::numPads - 16, (first / 4) * 4);
        for (int i = 0; i < pads.size(); ++i) { pads[i]->setNote (proc.drumView + i); pads[i]->setSelected (proc.drumView + i == proc.selectedPad); }
        viewLabel.setText (Notes::label (proc.drumView) + "\n" + Notes::label (proc.drumView + 15), juce::dontSendNotification);
        strip.repaint();
    }

public:
    // Pads, titles and menus show notes as names (C1) or MIDI numbers (36); remembered, for both plugins
    void setNoteNumbers (bool numbers)
    {
        Notes::showNumbers() = numbers;
        PresetLibrary().setSetting ("noteNumbers", numbers ? "1" : "0");
        setView (proc.drumView);
        refresh();
        for (auto* p : pads) p->repaint();
    }

    // Rename pad...: a name to show instead of the sample's (spaces and all; empty: the sample's name again).
    // Return or OK saves it; Tab or Cmd+Return saves it and moves on to the next pad with a sample (Shift+Tab: back).
    void renamePad (int n)
    {
        select (n);
        namingPad = n;
        const auto& slot = proc.getProgram()->pads[(size_t) n];
        if (namePrompt != nullptr && namePrompt->isVisible())
        {
            namePrompt->setTitle ("Name " + Notes::label (n));
            namePrompt->box.setText (slot.displayName());
            namePrompt->box.focus();
            return;
        }
        auto* top = getParentComponent() != nullptr ? getParentComponent() : this;    // scaled with the plugin
        auto save = [this] (const juce::String& t) { if (namingPad >= 0) { proc.setPadLabel (namingPad, t); syncControls(); } };
        namePrompt = std::make_unique<NamePrompt> ("Name " + Notes::label (n), slot.displayName(), save);
        namePrompt->allowEmpty = true;
        namePrompt->onNext = [this, save] (const juce::String& t, int dir)
        {
            save (t);
            renamePad (nextNamedPad (namingPad, dir));
        };
        namePrompt->onClosed = [safe = juce::Component::SafePointer<DrumPage> (this)] { if (safe != nullptr) { safe->namePrompt.reset(); safe->namingPad = -1; } };
        top->addAndMakeVisible (*namePrompt);
        namePrompt->setBounds (top->getLocalBounds());
        namePrompt->box.focus();
    }
    // The next pad (dir 1) or previous one (-1) that has a sample, wrapping round; this one if no other has.
    int nextNamedPad (int from, int dir) const
    {
        auto prog = proc.getProgram();
        for (int i = 1; i < SamplerProcessor::numPads; ++i)
        {
            const int n = ((from + dir * i) % SamplerProcessor::numPads + SamplerProcessor::numPads) % SamplerProcessor::numPads;
            if (! prog->pads[(size_t) n].empty()) return n;
        }
        return from;
    }
    std::unique_ptr<NamePrompt> namePrompt;
    int namingPad = -1;
    WheelSteps wheel;

    void select (int note)
    {
        proc.selectedPad = juce::jlimit (0, SamplerProcessor::numPads - 1, note);
        if (note < proc.drumView || note >= proc.drumView + 16) setView (note - 4);
        for (auto* p : pads) p->setSelected (p->getNote() == proc.selectedPad);
        layers.setPad (proc.selectedPad);
        syncControls();
        refresh();
    }

    void refresh()
    {
        auto prog = proc.getProgram();
        const auto& slot = prog->pads[(size_t) proc.selectedPad];
        layers.setPad (proc.selectedPad);
        const int li = juce::jlimit (0, juce::jmax (0, (int) slot.layers.size() - 1), layers.shownLayer);
        const Layer* shown = slot.empty() ? nullptr : &slot.layers[(size_t) li];
        wave.setSample (shown != nullptr ? shown->sample : nullptr);
        wave.missingPath = shown != nullptr && shown->missing() ? shown->path : juce::String();
        juce::String name = shown == nullptr ? juce::String ("Empty") : shown->name() + (shown->missing() ? "  (missing)" : "");
        if (slot.layers.size() > 1) name << "  (layer " << (li + 1) << " of " << (int) slot.layers.size() << ")";
        if (slot.label.isNotEmpty()) name = slot.label + "  (" + name + ")";      // its own name, then the sample's
        title.setText (Notes::label (proc.selectedPad) + "  -  " + name, juce::dontSendNotification);
        title.setColour (juce::Label::textColourId, shown != nullptr && shown->missing() ? Theme::missing : Theme::text);
        layersBtn.setButtonText (slot.layers.size() > 1 ? "Layers (" + juce::String ((int) slot.layers.size()) + ")" : juce::String ("Layers"));
        for (auto* p : pads) p->repaint();
        strip.repaint();
        wave.repaint();
    }

    std::function<void (const juce::String&)> onStatus;

    void showLayers (bool show)
    {
        if (show) showMidiMap (false);
        layersBtn.setToggleState (show, juce::dontSendNotification);
        if (show) { layers.setPad (proc.selectedPad); layers.rebuild(); }
        layers.setVisible (show);
        layers.toFront (false);
    }

    void showMidiMap (bool show)
    {
        if (show && layers.isVisible()) showLayers (false);
        midiBtn.setToggleState (show, juce::dontSendNotification);
        if (show) midiMap.rebuild();
        midiMap.setVisible (show);
        midiMap.toFront (false);
    }

    void tick()
    {
        for (int n = 0; n < SamplerProcessor::numPads; ++n)
        {
            const float hit = proc.padFlash[(size_t) n].exchange (0.0f);
            strip.hits[(size_t) n] = hit;
            if (n >= proc.drumView && n < proc.drumView + 16) pads[n - proc.drumView]->tick (hit);
        }
        strip.tick();
        syncControls();     // follow automation and changes from elsewhere
        if (midiMap.isVisible()) midiMap.refreshIfChanged();
        if (layers.isVisible()) layers.sync();
        if (proc.version.load() != seenVersion) { seenVersion = proc.version.load(); refresh(); }
        wave.repaint();
        {
            const auto pp = proc.getPadParams (proc.selectedPad);
            if (loopSeenPad == proc.selectedPad && loopSeen == 0 && pp.loop > 0 && pp.loopStart <= 0.0f && pp.loopEnd >= 1.0f)
                proc.loopPointsFromFile (proc.selectedPad);
            loopSeenPad = proc.selectedPad; loopSeen = pp.loop;
        }
        const bool r = proc.inReaper();
        if (reaperBtn.isEnabled() != r)
        {
            reaperBtn.setEnabled (r);
            reaperBtn.setTooltip (r ? "A track for each output, right under this one" : "Only in REAPER (VST3)");
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (gridArea.contains (e.getEventRelativeTo (this).getPosition()))
            if (int s = wheel (w)) setView (proc.drumView + 4 * s);
    }

    void paint (juce::Graphics& g) override
    {
        if (proc.drumTab == 0)
        {
            drawSection (g, sampleSec, "SAMPLE");
            drawSection (g, envSec, "ENVELOPE");
            drawSection (g, filterSec, "FILTER");
        }
        else if (proc.drumTab == 1) drawSection (g, loopSec, "LOOP");
        else if (proc.drumTab == 2) drawSection (g, scratchSec, "SCRATCH");
        else { drawSection (g, outputSec, "OUTPUT"); drawSection (g, mainSec, "MAIN"); }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16, 0);
        auto left = area.removeFromLeft (48);
        strip.setBounds (left.removeFromTop (464).withTrimmedRight (8));
        viewLabel.setBounds (left.removeFromTop (34).withTrimmedRight (8));
        auto grid = area.removeFromLeft (464);
        gridArea = grid;
        const int cell = juce::jmin (grid.getWidth(), grid.getHeight()) / 4;
        for (int i = 0; i < pads.size(); ++i)
            pads[i]->setBounds (grid.getX() + (i % 4) * cell, grid.getY() + (3 - i / 4) * cell, cell, cell);
        area.removeFromLeft (16);

        auto head = area.removeFromTop (30);
        clear.setBounds (head.removeFromRight (84));
        head.removeFromRight (6);
        midiBtn.setBounds (head.removeFromRight (84));
        head.removeFromRight (6);
        layersBtn.setBounds (head.removeFromRight (92));
        head.removeFromRight (6);
        title.setBounds (head);
        midiMap.setBounds (area.getX(), area.getY() + 8, area.getWidth(), getHeight() - area.getY() - 8);
        layers.setBounds (midiMap.getBounds());
        area.removeFromTop (8);
        wave.setBounds (area.removeFromTop (150));
        area.removeFromTop (10);
        {
            auto tabs = area.removeFromTop (28);
            soundTab.setBounds (tabs.removeFromLeft (100));
            loopTab.setBounds (tabs.removeFromLeft (90));
            moreTab.setBounds (tabs.removeFromLeft (100));
            outTab.setBounds (tabs.removeFromLeft (100));
        }
        area.removeFromTop (8);
        const auto tabArea = area;

        const int kw = 76, kh = 92;
        sampleSec = area.removeFromTop (kh + 30);
        {
            auto row = sampleSec.reduced (10, 6).withTrimmedTop (20);
            for (auto* k : { &volume, &pan, &tune, &fine, &vel }) k->setBounds (row.removeFromLeft (kw));
            row.removeFromLeft (8);
            auto col = row.removeFromLeft (96).reduced (4, 0);
            mode.setBounds (col.removeFromTop (46));
            col.removeFromTop (8);
            reverse.setBounds (col.removeFromTop (24));
            choke.setBounds (row.removeFromLeft (96).reduced (4, 0).removeFromTop (46));
        }
        area.removeFromTop (10);
        auto bottom = area.removeFromTop (kh + 30);
        envSec = bottom.removeFromLeft (4 * kw + 20);
        bottom.removeFromLeft (10);
        filterSec = bottom;
        {
            auto row = envSec.reduced (10, 6).withTrimmedTop (20);
            for (auto* k : { &attack, &decay, &sustain, &release }) k->setBounds (row.removeFromLeft (kw));
        }
        {
            auto row = filterSec.reduced (10, 6).withTrimmedTop (20);
            ftype.setBounds (row.removeFromLeft (100).reduced (4, 0).removeFromTop (46));
            cutoff.setBounds (row.removeFromLeft (kw));
            reso.setBounds (row.removeFromLeft (kw));
        }
        area = tabArea;     // the other tabs use the same space
        loopSec = area.removeFromTop (kh + 30).withWidth (100 + 5 * kw + 30);
        {
            auto row = loopSec.reduced (10, 6).withTrimmedTop (20);
            loopMode.setBounds (row.removeFromLeft (100).reduced (4, 0).removeFromTop (46));
            row.removeFromLeft (10);
            for (auto* k : { &startK, &endK, &loopStartK, &loopEndK, &xfadeK }) k->setBounds (row.removeFromLeft (kw));
        }
        area = tabArea;
        scratchSec = area.removeFromTop (kh + 30).withWidth (2 * kw + 120);
        {
            auto row = scratchSec.reduced (10, 6).withTrimmedTop (20);
            scratch.setBounds (row.removeFromLeft (100).reduced (4, 0).removeFromTop (46));
            row.removeFromLeft (10);
            position.setBounds (row.removeFromLeft (kw));
        }
        outputSec = tabArea.withHeight (scratchSec.getHeight()).withWidth (juce::jmin (tabArea.getWidth(), 300));
        {
            auto row = outputSec.reduced (10, 6).withTrimmedTop (20);
            output.setBounds (row.removeFromLeft (100).reduced (4, 0).removeFromTop (46));
            row.removeFromLeft (12);
            auto col = row.removeFromLeft (juce::jmin (150, row.getWidth()));
            for (auto* b : { &autoOutBtn, &mainOutBtn, &reaperBtn }) { b->setBounds (col.removeFromTop (26)); col.removeFromTop (5); }
        }
        oneOutLabel.setBounds (outputSec.reduced (10, 6).withTrimmedTop (22));
        mainSec = juce::Rectangle<int> (outputSec.getRight() + 10, outputSec.getY(), 2 * kw + 140, outputSec.getHeight());
        {
            auto row = mainSec.reduced (10, 6).withTrimmedTop (20);
            mainVol.setBounds (row.removeFromLeft (kw));
            row.removeFromLeft (10);
            peakLim.setBounds (row.removeFromLeft (110).reduced (4, 0).removeFromTop (46));
        }
    }

    WaveformView wave;
    BankStrip strip;
    juce::OwnedArray<PadComponent> pads;
    MidiMapPanel midiMap;
    LayerPanel layers;
    juce::TextButton midiBtn { "MIDI Map" }, layersBtn { "Layers" };
    int seenVersion = -1;

    // the right-click menu of a pad knob
    void knobMenu (int idx, Knob* k)
    {
        const int pad = proc.selectedPad;
        juce::PopupMenu m, bendM, atM, ccM;
        m.addSectionHeader (Notes::label (pad) + " " + proc.padValueLabel (idx));
        m.addItem (1, proc.isLearning (pad, idx) ? "Cancel MIDI Learn" : "MIDI Learn (then move a controller)");
        bendM.addItem (100, "Any channel");
        for (int c = 1; c <= 16; ++c) bendM.addItem (100 + c, "Channel " + juce::String (c));
        atM.addItem (200, "Any channel");
        for (int c = 1; c <= 16; ++c) atM.addItem (200 + c, "Channel " + juce::String (c));
        for (int g = 0; g < 4; ++g)
        {
            juce::PopupMenu sub;
            for (int c = g * 32; c < g * 32 + 32; ++c) sub.addItem (1000 + c, "CC " + juce::String (c));
            ccM.addSubMenu ("CC " + juce::String (g * 32) + "-" + juce::String (g * 32 + 31), sub);
        }
        m.addSubMenu ("Pitch bend", bendM);
        m.addSubMenu ("Aftertouch", atM);
        m.addSubMenu ("CC (any channel)", ccM);
        auto maps = proc.getMappings();
        bool any = false;
        for (int i = 0; i < (int) maps.size(); ++i)
            if (maps[(size_t) i].pad == pad && maps[(size_t) i].param == idx)
            {
                if (! any) m.addSeparator();
                any = true;
                m.addItem (5000 + i, "Remove " + maps[(size_t) i].sourceName());
            }
        m.addSeparator();
        m.addItem (2, "Open MIDI Map");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (k), [safe = juce::Component::SafePointer<DrumPage> (this), pad, idx] (int r)
        {
            if (safe != nullptr) safe->knobMenuResult (r, pad, idx);
        });
    }

    void knobMenuResult (int r, int pad, int idx)
    {
        {
            if (r == 1)
            {
                if (proc.isLearning (pad, idx)) { proc.cancelLearn(); if (onStatus) onStatus ("MIDI Learn off"); }
                else
                {
                    proc.startLearn (pad, idx);
                    if (onStatus) onStatus ("MIDI Learn: move a controller for " + Notes::label (pad) + " " + proc.padValueLabel (idx));
                }
            }
            else if (r == 2) showMidiMap (true);
            else if (r >= 5000) proc.removeMapping (r - 5000);
            else if (r >= 1000) proc.addMapping (proc.defaultMapping (pad, idx, Mapping::cc, r - 1000, 0));
            else if (r >= 200) proc.addMapping (proc.defaultMapping (pad, idx, Mapping::aftertouch, 0, r - 200));
            else if (r >= 100) proc.addMapping (proc.defaultMapping (pad, idx, Mapping::pitchBend, 0, r - 100));
            if (midiMap.isVisible()) midiMap.rebuild();
            syncControls();
        }
    }

private:
    // Knobs work in the parameter's 0..1 range, using pad C1's parameter for range and text,
    // so the same knob can show any of the 128 pads.
    void wire (PadControl& c)
    {
        auto* t = proc.padTemplate (c.idx);
        const int idx = c.idx;
        if (c.knob != nullptr)
        {
            auto& s = c.knob->slider;
            s.setRange (0.0, 1.0, 0.0);
            s.textFromValueFunction = [t] (double v) { return t->getText ((float) v, 0); };
            s.valueFromTextFunction = [t] (const juce::String& txt) { return (double) t->getValueForText (txt); };
            s.setDoubleClickReturnValue (true, t->getDefaultValue());
            s.updateText();
            s.onDragStart = [this, idx] { proc.beginPadGesture (proc.selectedPad, idx); };
            s.onDragEnd = [this, idx] { proc.endPadGesture (proc.selectedPad, idx); };
            s.onValueChange = [this, idx, t, &s] { if (! syncing) proc.setPadValue (proc.selectedPad, idx, t->convertFrom0to1 ((float) s.getValue())); };
            c.knob->onRightClick = [this, idx, k = c.knob] { knobMenu (idx, k); };
        }
        if (c.choice != nullptr)
            c.choice->box.onChange = [this, idx, box = &c.choice->box]
            {
                if (syncing) return;
                proc.beginPadGesture (proc.selectedPad, idx);
                proc.setPadValue (proc.selectedPad, idx, (float) box->getSelectedItemIndex());
                proc.endPadGesture (proc.selectedPad, idx);
            };
        if (c.toggle != nullptr)
            c.toggle->onClick = [this, idx, b = c.toggle]
            {
                proc.beginPadGesture (proc.selectedPad, idx);
                proc.setPadValue (proc.selectedPad, idx, b->getToggleState() ? 1.0f : 0.0f);
                proc.endPadGesture (proc.selectedPad, idx);
            };
    }

    void syncControls()
    {
        syncing = true;
        const auto maps = proc.getMappings();
        for (auto& c : controls)
        {
            const float v = proc.getPadValue (proc.selectedPad, c.idx);
            if (c.knob != nullptr && ! c.knob->slider.isMouseButtonDown())
                c.knob->slider.setValue (proc.padTemplate (c.idx)->convertTo0to1 (v), juce::dontSendNotification);
            if (c.knob != nullptr)
            {
                auto& props = c.knob->slider.getProperties();
                const double mod = proc.modPosition (proc.selectedPad, c.idx);
                const bool learn = proc.isLearning (proc.selectedPad, c.idx);
                if ((double) props.getWithDefault ("mod", -1.0) != mod || (bool) props["learn"] != learn)
                {
                    props.set ("mod", mod); props.set ("learn", learn);
                    c.knob->slider.repaint();
                }
                juce::StringArray src;
                for (auto& m : maps) if (m.pad == proc.selectedPad && m.param == c.idx) src.add (m.sourceName());
                c.knob->setMapped (src.joinIntoString (", "));
            }
            if (c.choice != nullptr && c.choice->box.getSelectedItemIndex() != juce::roundToInt (v))
                c.choice->box.setSelectedItemIndex (juce::roundToInt (v), juce::dontSendNotification);
            if (c.toggle != nullptr) c.toggle->setToggleState (v > 0.5f, juce::dontSendNotification);
        }
        syncing = false;
    }

    SamplerProcessor& proc;
public:     // (for tests)
    juce::Label title, viewLabel;
private:
    struct Click : juce::MouseListener { std::function<void()> onClick; void mouseUp (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu() && onClick) onClick(); } } viewLabelClick;
    juce::TextButton clear { "Clear pad" };
    Knob volume { "Volume" }, pan { "Pan", true }, tune { "Transpose", true }, fine { "Detune", true }, vel { "Vel > Vol" },
         attack { "Attack" }, decay { "Decay" }, sustain { "Sustain" }, release { "Release" }, cutoff { "Frequency" }, reso { "Resonance" };
    Choice mode { "Trigger", { "One-Shot", "Gate" } }, choke { "Choke", { "None", "1", "2", "3", "4", "5", "6", "7", "8" } },
           ftype { "Filter", { "Off", "Low-pass", "High-pass", "Band-pass" } };
    // Position (0..1 of start..end, reversed with Reverse) <-> a place in the whole sample
    static double toSample (const PadParams& pp, double p)
    {
        const double lo = juce::jmin (pp.start, pp.end), hi = juce::jmax (pp.start, pp.end);
        return pp.reverse ? hi - p * (hi - lo) : lo + p * (hi - lo);
    }
    static double fromSample (const PadParams& pp, double f)
    {
        const double lo = juce::jmin (pp.start, pp.end), hi = juce::jmax (pp.start, pp.end);
        if (hi - lo < 1.0e-6) return 0;
        return juce::jlimit (0.0, 1.0, pp.reverse ? (hi - f) / (hi - lo) : (f - lo) / (hi - lo));
    }

    juce::ToggleButton reverse { "Reverse" };
public:
    // Sound (sample, envelope, filter), Loop, Scratch, or Output
    void showTab (int t)
    {
        t = juce::jlimit (0, 3, t);
        proc.drumTab = t;
        soundTab.setToggleState (t == 0, juce::dontSendNotification);
        loopTab.setToggleState (t == 1, juce::dontSendNotification);
        moreTab.setToggleState (t == 2, juce::dontSendNotification);
        outTab.setToggleState (t == 3, juce::dontSendNotification);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &loopMode, &startK, &endK, &loopStartK, &loopEndK, &xfadeK })
            c->setVisible (t == 1);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &volume, &pan, &tune, &fine, &vel, &mode, &reverse, &choke,
                                                                             &attack, &decay, &sustain, &release, &ftype, &cutoff, &reso })
            c->setVisible (t == 0);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &scratch, &position })
            c->setVisible (t == 2);
        const bool oneOut = proc.outputCount() <= 1;     // EDP Sampler in Drum mode (a project from before the split)
        for (juce::Component* c : std::initializer_list<juce::Component*> { &output, &autoOutBtn, &mainOutBtn, &reaperBtn })
            c->setVisible (t == 3 && ! oneOut);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &mainVol, &peakLim })
            c->setVisible (t == 3);
        oneOutLabel.setVisible (t == 3 && oneOut);
        repaint();
    }
    juce::TextButton soundTab { "Sound" }, loopTab { "Loop" }, moreTab { "Scratch" }, outTab { "Output" };
    Choice loopMode { "Loop", { "No loop", "Continuous", "Sustain" } };
    Knob startK { "Start" }, endK { "End" }, loopStartK { "Loop start" }, loopEndK { "Loop end" }, xfadeK { "Crossfade" };
    Choice scratch { "Scratch", { "Off", "Jump", "Scrub" } };
    Knob position { "Position" };
    Choice output { "Output", [] { juce::StringArray s { "Main" }; for (int i = 2; i <= SamplerProcessor::numOutputs; ++i) s.add ("Out " + juce::String (i)); return s; }() };
    juce::TextButton autoOutBtn { "Auto-assign" }, mainOutBtn { "All to Main" }, reaperBtn { "REAPER tracks" };
    juce::Label oneOutLabel { {}, "EDP Sampler has one output, so every pad plays through it. For a separate output per pad "
                                  "(and REAPER tracks), save this kit and load it into EDP Drum Rack." };
    Knob mainVol { "Volume" };                                                   // the whole plugin's volume
    Choice peakLim { "Peak limit", SamplerProcessor::peakLimitNames() };     // louder samples are turned down to this
private:
    std::vector<PadControl> controls;
    juce::Rectangle<int> sampleSec, envSec, filterSec, loopSec, scratchSec, outputSec, mainSec, gridArea;
    int loopSeenPad = -1, loopSeen = 0;
    bool syncing = false;
};
