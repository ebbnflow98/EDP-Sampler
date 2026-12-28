#pragma once

#include "PluginProcessor.h"
#include <BinaryData.h>

namespace Theme
{
    const juce::Colour bg        { 0xff1b1b1d };
    const juce::Colour panel     { 0xff252528 };
    const juce::Colour field     { 0xff141416 };
    const juce::Colour padEmpty  { 0xff2e2e32 };
    const juce::Colour padLoaded { 0xff3a3a40 };
    const juce::Colour line      { 0xff444448 };
    const juce::Colour accent    { 0xffff9f1c };
    const juce::Colour wave      { 0xff7fd3ff };
    const juce::Colour text      { 0xffd8d8d8 };
    const juce::Colour dim       { 0xff8a8a90 };
    const juce::Colour missing   { 0xffff5a5a };

    inline juce::Colour zone (int i)
    {
        static const juce::uint32 c[] = { 0xff7fd3ff, 0xffffb454, 0xff9be07a, 0xffd59bff, 0xffff7f9e, 0xff6fe3d0, 0xfff2e36b, 0xff9fb0ff };
        return juce::Colour (c[(size_t) ((i % 8) + 8) % 8]);
    }
    // Inter (built in), regular and bold
    inline juce::Typeface::Ptr typeface (bool bold)
    {
        static juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize);
        static juce::Typeface::Ptr heavy   = juce::Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf, BinaryData::InterBold_ttfSize);
        return bold ? heavy : regular;
    }
    inline juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (typeface (bold)).withHeight (size));
    }
}

//==============================================================================
class SamplerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    // every font that doesn't name one (menus, buttons, labels, text boxes): Inter
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() || f.getTypefaceName() == "<Sans-Serif>")
            return Theme::typeface (f.isBold());
        return juce::LookAndFeel_V4::getTypefaceForFont (f);
    }

    SamplerLookAndFeel()
    {
        using namespace juce;
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Label::textColourId, Theme::text);
        setColour (ComboBox::backgroundColourId, Theme::padEmpty);
        setColour (ComboBox::outlineColourId, Theme::line);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (ComboBox::arrowColourId, Theme::accent);
        setColour (PopupMenu::backgroundColourId, Theme::panel);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.withAlpha (0.8f));
        setColour (TextButton::buttonColourId, Theme::padEmpty);
        setColour (TextButton::buttonOnColourId, Theme::accent);
        setColour (TextButton::textColourOffId, Theme::text);
        setColour (TextButton::textColourOnId, Theme::bg);
        setColour (ToggleButton::textColourId, Theme::text);
        setColour (ToggleButton::tickColourId, Theme::accent);
        setColour (TextEditor::backgroundColourId, Theme::field);
        setColour (TextEditor::outlineColourId, Theme::line);
        setColour (TextEditor::focusedOutlineColourId, Theme::accent);
        setColour (TextEditor::textColourId, Theme::text);
        setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (CaretComponent::caretColourId, Theme::accent);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (13); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return Theme::font (13); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        using namespace juce;
        auto b = Rectangle<int> (x, y, w, h).toFloat().reduced (4);
        const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f - 3, cx = b.getCentreX(), cy = b.getCentreY();
        const PathStrokeType st (3.0f, PathStrokeType::curved, PathStrokeType::rounded);
        Path track; track.addCentredArc (cx, cy, r, r, 0, a0, a1, true);
        g.setColour (Colour (0xff3c3c42)); g.strokePath (track, st);
        const float ang = a0 + pos * (a1 - a0);
        const float from = (bool) s.getProperties()["bipolar"] ? (a0 + a1) * 0.5f : a0;
        if (std::abs (ang - from) > 0.001f)
        {
            Path v; v.addCentredArc (cx, cy, r, r, 0, jmin (from, ang), jmax (from, ang), true);
            g.setColour (Theme::accent); g.strokePath (v, st);
        }
        if ((bool) s.getProperties()["learn"])
        {
            g.setColour (Theme::accent.withAlpha (0.35f));
            g.fillEllipse (Rectangle<float> (r * 2.3f, r * 2.3f).withCentre ({ cx, cy }));
        }
        g.setColour (Theme::panel.brighter (0.15f));
        g.fillEllipse (Rectangle<float> (r * 1.3f, r * 1.3f).withCentre ({ cx, cy }));
        const double mod = s.getProperties().getWithDefault ("mod", -1.0);
        if (mod >= 0)
        {
            // where a MIDI controller has the setting right now
            const float ma = a0 + (float) mod * (a1 - a0);
            g.setColour (Theme::wave);
            g.fillEllipse (Rectangle<float> (7, 7).withCentre (Point<float> (cx, cy).getPointOnCircumference (r, ma)));
        }
        g.setColour (Colours::white.withAlpha (0.9f));
        g.drawLine ({ Point<float> (cx, cy).getPointOnCircumference (r * 0.2f, ang), Point<float> (cx, cy).getPointOnCircumference (r * 0.62f, ang) }, 2.0f);
    }
};

//==============================================================================
// A labelled knob attached to a parameter (re-attachable to another one).
struct Knob : public juce::Component
{
    juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    std::function<void()> onRightClick;
    juce::String baseName;

    Knob (const juce::String& text, bool bipolar = false)
    {
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        slider.getProperties().set ("bipolar", bipolar);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        baseName = text;
        addAndMakeVisible (slider); addAndMakeVisible (label);
        slider.addMouseListener (this, false);
        label.addMouseListener (this, false);
    }
    ~Knob() override { slider.removeMouseListener (this); label.removeMouseListener (this); }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onRightClick) onRightClick(); }
    // shows which controllers drive this knob (empty = none)
    void setMapped (const juce::String& sources)
    {
        label.setColour (juce::Label::textColourId, sources.isEmpty() ? Theme::dim : Theme::wave);
        label.setTooltip (sources);
        slider.setTooltip (sources);     // which controllers drive it; nothing when none do
    }
    void attach (juce::AudioProcessorValueTreeState& s, const juce::String& id)
    {
        att.reset();
        auto* p = s.getParameter (id);
        if (p == nullptr) return;       // not this plugin's parameter (the Keys page's in EDP Drum Rack): page isn't shown
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    }
    void resized() override { auto r = getLocalBounds(); label.setBounds (r.removeFromTop (16)); slider.setBounds (r); }
};

struct Choice : public juce::Component
{
    juce::ComboBox box;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;

    Choice (const juce::String& text, const juce::StringArray& items)
    {
        box.addItemList (items, 1);
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        addAndMakeVisible (box); addAndMakeVisible (label);
    }
    void attach (juce::AudioProcessorValueTreeState& s, const juce::String& id)
    {
        att.reset();
        if (s.getParameter (id) != nullptr) att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, box);
    }
    void resized() override { auto r = getLocalBounds(); label.setBounds (r.removeFromTop (16)); r.removeFromTop (6); box.setBounds (r.removeFromTop (24)); }
};

// A labelled text box that commits on Return or when it loses focus.
struct Field : public juce::Component
{
    juce::Label label;
    juce::TextEditor ed;
    std::function<void (const juce::String&)> onCommit;

    Field (const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        ed.setFont (Theme::font (14));
        ed.setJustification (juce::Justification::centredLeft);
        ed.setIndents (6, 4);
        ed.onReturnKey = [this] { commit(); ed.giveAwayKeyboardFocus(); };
        ed.onFocusLost = [this] { commit(); };
        addAndMakeVisible (label); addAndMakeVisible (ed);
    }
    void commit() { if (onCommit) onCommit (ed.getText()); }
    void set (const juce::String& s) { if (! ed.hasKeyboardFocus (true)) ed.setText (s, false); }
    void resized() override { auto r = getLocalBounds(); label.setBounds (r.removeFromTop (16)); ed.setBounds (r.removeFromTop (26)); }
};

// An on/off switch drawn like a Field's text box: "Off", or "On" lit like an engaged tab button; click to switch
struct FieldToggle : public juce::Button
{
    FieldToggle() : juce::Button ({}) { setClickingTogglesState (true); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        // off: a field box with "Off"; on: filled like a lit tab button (RadioField), with "On"
        auto r = getLocalBounds();
        const bool on = getToggleState();
        auto& lf = getLookAndFeel();
        g.setColour (on ? lf.findColour (juce::TextButton::buttonOnColourId) : Theme::field);
        g.fillRect (r);
        g.setColour (on ? lf.findColour (juce::TextButton::buttonOnColourId) : (over || down) ? Theme::dim : Theme::line);
        g.drawRect (r, 1);
        g.setColour (on ? lf.findColour (juce::TextButton::textColourOnId) : Theme::text);
        g.setFont (Theme::font (14));
        g.drawText (on ? "On" : "Off", r, juce::Justification::centred);
        if (! isEnabled()) { g.setColour (Theme::panel.withAlpha (0.5f)); g.fillRect (r); }
    }
};

// An on/off switch with a label above it, the same height and look as a Field
struct ToggleField : public juce::Component
{
    juce::Label label;
    FieldToggle button;

    ToggleField (const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        addAndMakeVisible (label); addAndMakeVisible (button);
    }
    void resized() override { auto r = getLocalBounds(); label.setBounds (r.removeFromTop (16)); button.setBounds (r.removeFromTop (26)); }
};

// A choice of a few options as joined tab buttons (the one that's on is lit), with a label above, the same height as a Field.
// selected() is the index of the one that's on; onChange runs when the user picks another.
struct RadioField : public juce::Component
{
    juce::Label label;
    juce::OwnedArray<juce::TextButton> buttons;
    std::function<void (int)> onChange;
    int span = 0;       // how many columns it takes in a row of fields (0: one per button)
    int columns() const { return span > 0 ? span : buttons.size(); }

    RadioField (const juce::String& text, const juce::StringArray& options)
    {
        static int nextGroup = 9000;           // each RadioField its own group
        const int group = ++nextGroup;
        label.setText (text, juce::dontSendNotification);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        addAndMakeVisible (label);
        for (int i = 0; i < options.size(); ++i)
        {
            auto* b = buttons.add (new juce::TextButton (options[i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (group, juce::dontSendNotification);
            // joined into one strip: square inner edges
            b->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < options.size() - 1 ? juce::Button::ConnectedOnRight : 0));
            b->onClick = [this, i] { if (buttons[i]->getToggleState() && onChange) onChange (i); };
            addAndMakeVisible (b);
        }
    }
    void select (int index)
    {
        for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == index, juce::dontSendNotification);
    }
    int selected() const { for (int i = 0; i < buttons.size(); ++i) if (buttons[i]->getToggleState()) return i; return -1; }
    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (16));
        r = r.removeFromTop (26);
        const int w = r.getWidth() / juce::jmax (1, buttons.size());
        for (auto* b : buttons) b->setBounds (r.removeFromLeft (w));
    }
};

// A slider dragged at a steady rate, however fast the mouse moves: dragging up or right raises it,
// pixelsForFullRange pixels cover the whole range (hold Shift for 10x finer). The pointer is hidden while
// dragging and put back where it was clicked.
struct FineSlider : public juce::Slider
{
    using juce::Slider::Slider;
    double pixelsForFullRange = 500.0;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isEnabled() || e.mods.isPopupMenu()) { juce::Slider::mouseDown (e); return; }
        downScreen = e.getMouseDownScreenPosition().toFloat();
        lastScreen = downScreen;
        position = valueToProportionOfLength (getValue());
        dragging = true;
        e.source.enableUnboundedMouseMovement (true, false);   // hide the pointer; it can move as far as it likes
        startedDragging();
        if (onDragStart) onDragStart();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto now = e.getScreenPosition().toFloat();
        const auto d = now - lastScreen;                       // since the last move, so Shift can change midway
        lastScreen = now;
        const double px = (double) (d.x - d.y);                // right or up: more
        position = juce::jlimit (0.0, 1.0, position + px / (pixelsForFullRange * (e.mods.isShiftDown() ? 10.0 : 1.0)));
        setValue (proportionOfLengthToValue (position), juce::sendNotificationSync);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! dragging) { juce::Slider::mouseUp (e); return; }
        dragging = false;
        e.source.enableUnboundedMouseMovement (false);
        juce::MouseInputSource (e.source).setScreenPosition (downScreen);   // the pointer comes back to where you clicked
        stoppedDragging();
        if (onDragEnd) onDragEnd();
    }

private:
    juce::Point<float> downScreen, lastScreen;
    double position = 0;
    bool dragging = false;
};

// A value you drag (FineSlider), with the number inside it and a label above, like a Field
// (Keys page: Loop start, Loop end, Crossfade, Low/High vel, Tune, Volume, Pan)
struct BarSlider : public juce::Component
{
    juce::Label label;
    FineSlider slider { juce::Slider::LinearBarVertical, juce::Slider::TextBoxBelow };
    std::function<void (double, bool firstOfDrag)> onChange;   // firstOfDrag: one undo step per drag
    bool dragging = false, changedThisDrag = false;

    BarSlider (const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (Theme::font (12));
        label.setColour (juce::Label::textColourId, Theme::dim);
        slider.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);   // no fill: just the number
        slider.pixelsForFullRange = 500;                             // drag sensitivity (Shift: 10x finer)
        slider.onDragStart = [this] { dragging = true; changedThisDrag = false; };
        slider.onDragEnd = [this] { dragging = false; };
        slider.onValueChange = [this]
        {
            const bool first = ! (dragging && changedThisDrag);
            changedThisDrag = true;
            if (onChange) onChange (slider.getValue(), first);
        };
        addAndMakeVisible (label); addAndMakeVisible (slider);
    }
    void set (double v) { slider.setValue (v, juce::dontSendNotification); }
    void resized() override { auto r = getLocalBounds(); label.setBounds (r.removeFromTop (16)); slider.setBounds (r); }
};

inline void drawSection (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r.toFloat(), 6.0f);
    g.setColour (Theme::accent);
    g.setFont (Theme::font (11, true));
    g.drawText (title, r.reduced (10, 6), juce::Justification::topLeft);
}

//==============================================================================
// Waveform with draggable markers. Positions are fractions (0..1) of the sample.
class WaveformView : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    struct Marker { int id; double pos; juce::Colour colour; bool flagTop; };

    std::function<std::vector<Marker>()> markers;
    std::function<juce::Range<double>()> brightRange;     // the part that plays
    std::function<juce::Range<double>()> loopRange;       // shaded, empty if none
    std::function<void (int id, double pos)> onMove;
    std::function<void()> onDragStart, onDragEnd;
    std::function<void (const juce::StringArray&)> onDrop;
    std::function<bool (const juce::StringArray&)> canDrop;
    std::function<float()> playhead;          // where it's playing, 0..1 of the sample (-1: not playing)
    std::function<int()> grabMarker;          // a click away from the other markers takes this one (-1: none)
    std::function<juce::String()> loopLabel;  // shown over the loop ("Continuous loop" ...), empty: none
    std::function<double()> loopFade;         // the loop crossfade, as a fraction of the sample
    juce::String emptyText, missingTitle, missingPath;

    void setSample (SampleData::Ptr s)
    {
        if (s == sample) return;
        sample = s;
        rebuild();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::field);
        g.fillRoundedRectangle (r, 6.0f);
        if (sample == nullptr)
        {
            if (missingPath.isNotEmpty())
            {
                auto a = getLocalBounds().reduced (12);
                g.setColour (Theme::missing); g.setFont (Theme::font (15, true));
                g.drawText (missingTitle, a.removeFromTop (a.getHeight() / 2 - 2), Justification::centredBottom);
                g.setColour (Theme::dim); g.setFont (Theme::font (12));
                g.drawFittedText (missingPath, a.withTrimmedTop (6), Justification::centredTop, 3);
            }
            else
            {
                g.setColour (Theme::dim); g.setFont (Theme::font (14));
                g.drawText (emptyText, getLocalBounds(), Justification::centred);
            }
            return;
        }
        const float w = r.getWidth(), mid = r.getCentreY(), hh = r.getHeight() * 0.45f;
        const auto br = brightRange ? brightRange() : Range<double> (0, 1);
        const auto lr = loopRange ? loopRange() : Range<double>();
        if (! lr.isEmpty())
        {
            g.setColour (Theme::accent.withAlpha (0.12f));
            g.fillRect ((float) (lr.getStart() * w), 0.0f, (float) (lr.getLength() * w), r.getHeight());
        }
        for (int x = 0; x < (int) peaks.size(); ++x)
        {
            const double f = (x + 0.5) / w;
            g.setColour (f >= br.getStart() && f <= br.getEnd() ? Theme::wave : Theme::wave.withAlpha (0.25f));
            const float t = mid - peaks[(size_t) x].second * hh, b = mid - peaks[(size_t) x].first * hh;
            g.drawVerticalLine (x, t, jmax (t + 1, b));
        }
        if (markers)
            for (auto& m : markers())
            {
                const float x = (float) (m.pos * w);
                g.setColour (m.colour);
                g.fillRect (x - 1, 0.0f, 2.0f, r.getHeight());
                g.fillRect (m.flagTop ? Rectangle<float> (x, 0, 8, 8) : Rectangle<float> (x - 8, r.getHeight() - 8, 8, 8));
            }
        if (! lr.isEmpty())   // the loop: a band on top with its name, the crossfade as a ramp before its end
        {
            const float x0 = (float) (lr.getStart() * w), x1 = (float) (lr.getEnd() * w);
            const float fade = loopFade ? (float) juce::jlimit (0.0, lr.getLength(), loopFade()) * w : 0.0f;
            if (fade >= 1)
            {
                Path ramp;
                ramp.startNewSubPath (x1 - fade, r.getHeight());
                ramp.lineTo (x1, 14.0f);
                ramp.lineTo (x1, r.getHeight());
                ramp.closeSubPath();
                g.setColour (Theme::accent.withAlpha (0.16f)); g.fillPath (ramp);
                g.setColour (Theme::accent.withAlpha (0.6f));
                g.drawLine (x1 - fade, r.getHeight() - 1, x1, 14.0f, 1.0f);
                // ...and the audio before the loop start that it fades into
                g.setColour (Theme::accent.withAlpha (0.35f));
                g.drawLine (x0 - fade, 14.0f, x0, 14.0f, 1.0f);
            }
            g.setColour (Theme::accent.withAlpha (0.75f));
            g.fillRect (x0, 0.0f, jmax (2.0f, x1 - x0), 14.0f);
            const auto label = loopLabel ? loopLabel() : String();
            if (label.isNotEmpty() && x1 - x0 > 30)
            {
                g.setColour (Theme::bg); g.setFont (Theme::font (10, true));
                g.drawText (String (CharPointer_UTF8 ("\xe2\x86\xbb ")) + label, Rectangle<float> (x0 + 4, 0, x1 - x0 - 8, 14), Justification::centredLeft, true);
            }
        }
        if (playhead)
        {
            const float ph = playhead();
            if (ph >= 0) { g.setColour (Colours::white.withAlpha (0.85f)); g.fillRect ((float) (ph * w) - 0.5f, 0.0f, 1.0f, r.getHeight()); }
        }
        g.setColour (Theme::dim); g.setFont (Theme::font (11));
        g.drawText (String (sample->length() / sample->sampleRate, 2) + " s  |  " + String (sample->sampleRate / 1000.0, 1) + " kHz  |  "
                        + (sample->buffer.getNumChannels() > 1 ? "Stereo" : "Mono"),
                    getLocalBounds().reduced (8, 4), Justification::bottomRight);
    }

    void resized() override { rebuild(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = -1;
        if (sample == nullptr || ! markers) return;
        const double f = e.position.x / juce::jmax (1, getWidth());
        double best = 1e9;
        for (auto& m : markers()) if (std::abs (m.pos - f) < best) { best = std::abs (m.pos - f); dragging = m.id; }
        const int grab = grabMarker ? grabMarker() : -1;
        if (grab >= 0 && dragging != grab)
        {
            double otherPx = 1e9;
            for (auto& m : markers()) if (m.id != grab) otherPx = juce::jmin (otherPx, std::abs (m.pos - f) * getWidth());
            if (otherPx > 8) dragging = grab;
        }
        if (dragging >= 0) { if (onDragStart) onDragStart(); mouseDrag (e); }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0 || ! onMove) return;
        onMove (dragging, juce::jlimit (0.0, 1.0, (double) e.position.x / juce::jmax (1, getWidth())));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { if (dragging >= 0 && onDragEnd) onDragEnd(); dragging = -1; }

    bool isInterestedInFileDrag (const juce::StringArray& f) override { return canDrop && canDrop (f); }
    void filesDropped (const juce::StringArray& f, int, int) override { if (onDrop) onDrop (f); }

private:
    void rebuild()
    {
        peaks.clear();
        const int w = getWidth();
        if (sample == nullptr || w <= 0) return;
        const auto& buf = sample->buffer;
        const int len = buf.getNumSamples();
        peaks.resize ((size_t) w);
        for (int x = 0; x < w; ++x)
        {
            const int a = (int) ((juce::int64) x * len / w), b = juce::jmax (a + 1, (int) ((juce::int64) (x + 1) * len / w));
            float lo = 0, hi = 0;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                auto mm = juce::FloatVectorOperations::findMinAndMax (buf.getReadPointer (ch, a), juce::jmin (b, len) - a);
                lo = juce::jmin (lo, mm.getStart()); hi = juce::jmax (hi, mm.getEnd());
            }
            peaks[(size_t) x] = { lo, hi };
        }
    }

    SampleData::Ptr sample;
    std::vector<std::pair<float, float>> peaks;
    int dragging = -1;
};

// Audio files only: not Ableton's analysis files (kick.wav.asd), REAPER's peak files,
// or the hidden "._kick.wav" files macOS leaves on some drives and in zips.
inline bool isAudioFile (const juce::File& f)
{
    const auto name = f.getFileName();
    if (name.startsWith (".") || f.isHidden()) return false;
    if (f.hasFileExtension ("asd;reapeaks;pk;ds_store")) return false;
    return f.hasFileExtension ("wav;wave;aif;aiff;flac;ogg;mp3");
}
inline bool isSfzFile (const juce::File& f)
{
    return f.hasFileExtension ("sfz") || f.getFileName().endsWithIgnoreCase (".sfz.txt");
}
// Audio files among dropped paths, looking inside dropped folders too.
inline juce::Array<juce::File> audioFilesIn (const juce::StringArray& paths)
{
    juce::Array<juce::File> out;
    for (auto& p : paths)
    {
        juce::File f (p);
        if (f.isDirectory())
        {
            for (const auto& e : juce::RangedDirectoryIterator (f, true, "*", juce::File::findFiles))
                if (isAudioFile (e.getFile())) out.add (e.getFile());
        }
        else if (isAudioFile (f)) out.add (f);
    }
    out.sort();
    return out;
}
