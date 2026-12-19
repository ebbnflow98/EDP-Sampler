#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// A one-line text box. On macOS it's a real Cocoa text field, because hosts such as REAPER only pass keys
// like the space bar through to native text fields. Elsewhere it's a juce::TextEditor.
class NativeTextBox : public juce::Component
{
public:
    NativeTextBox();
    ~NativeTextBox() override;

    juce::String getText() const;
    void setText (const juce::String&);
    void focus();                          // keyboard focus, with the text selected
    std::function<void()> onReturn;

    void resized() override;
    juce::TextEditor* fallbackEditor();    // the juce::TextEditor when not on macOS (for tests), else nullptr

private:
    void attemptFocus (int triesLeft);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
