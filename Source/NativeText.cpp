#include "NativeText.h"

#if ! JUCE_MAC   // macOS: NativeText.mm

struct NativeTextBox::Impl
{
    juce::TextEditor ed;
};

NativeTextBox::NativeTextBox() : impl (std::make_unique<Impl>())
{
    auto& e = impl->ed;
    e.setFont (juce::Font (juce::FontOptions (14.0f)));
    e.setIndents (6, 4);
    e.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff141416));
    e.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe0e0e0));
    e.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    e.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    e.onReturnKey = [this] { if (onReturn) onReturn(); };
    addAndMakeVisible (e);
}

NativeTextBox::~NativeTextBox() = default;
juce::String NativeTextBox::getText() const       { return impl->ed.getText(); }
void NativeTextBox::setText (const juce::String& t) { impl->ed.setText (t, false); }
void NativeTextBox::focus()                        { attemptFocus (0); }
void NativeTextBox::attemptFocus (int)             { if (impl->ed.isShowing()) impl->ed.grabKeyboardFocus(); impl->ed.selectAll(); }
void NativeTextBox::resized()                      { impl->ed.setBounds (getLocalBounds()); }
juce::TextEditor* NativeTextBox::fallbackEditor()  { return &impl->ed; }

void moveWindowBy (juce::Component&, int) {}

#endif
