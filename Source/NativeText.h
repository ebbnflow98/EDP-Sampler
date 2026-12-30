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
    std::function<void (int dir)> onTab;   // Tab or Cmd+Return (1), Shift+Tab (-1); the text stays as typed

    void resized() override;
    juce::TextEditor* fallbackEditor();    // the juce::TextEditor when not on macOS (for tests), else nullptr

private:
    void attemptFocus (int triesLeft);
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Moves the window a component is in sideways by dx pixels (the host's window, for a plugin). Used so the
// window can grow to the left. macOS only; elsewhere it does nothing (the window grows to the right).
void moveWindowBy (juce::Component& c, int dx);
