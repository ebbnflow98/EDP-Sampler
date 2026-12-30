#pragma once

#include "DrumPage.h"
#include "KeysPage.h"
#include "PresetPanel.h"
#include "Updater.h"

class SamplerEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    explicit SamplerEditor (SamplerProcessor&);
    ~SamplerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setBaseSize (int w, int h);         // the size at 100%; the window is this times the scale
    float getScale() const { return scale; }
    void setScale (float);
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    bool keyPressed (const juce::KeyPress&) override;

    void showMode (SamplerProcessor::Mode);
    void loadPreset (const juce::File&);     // load an .sfz and add it to the preset list
    void saveTo (const juce::File&, bool collect);   // what Save... / Collect and save... do once a file is chosen
    juce::File defaultSaveFile() const;              // where the Save dialog starts
    void showPresets (bool);
    void say (const juce::String& msg);
    void refreshAll();

    // the pages and buttons are public so tests can drive them
    DrumPage drumPage;
    KeysPage keysPage;
    juce::TextButton drumBtn { "Drum" }, keysBtn { "Keys" }, loadBtn { "Load..." }, saveBtn { "Save..." },
                     collectBtn { "Collect and save..." }, clearBtn { "Clear" }, locateBtn { "Locate..." }, searchBtn { "Search folder..." };
    juce::Label kitName, status;
    mutable PresetLibrary library;     // (mutable: reading a setting reloads the file)
    struct RightClick : juce::MouseListener { bool popup = false; void mouseDown (const juce::MouseEvent& e) override { popup = e.mods.isPopupMenu(); } } rightClick;
    PresetPanel presets;
    juce::TextButton presetsBtn { "Presets" }, prevBtn, nextBtn;
    juce::TextButton versionBtn, updateBtn;     // the version (menu: check for updates...), and "Update to v..." when there's one
    void syncUpdate();

    // everything is inside this, drawn at the window's scale
    struct Content : juce::Component
    {
        std::function<void (juce::Graphics&)> onPaint;
        std::function<void()> onResize;
        void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
        void resized() override { if (onResize) onResize(); }
    };
    Content content;

private:
    void layoutContent();
    int baseW = 1160, baseH = keysHeight;
    int pageW = 1160;                         // the width at 100% without the preset list
    bool presetsOpen = false;
public:
    static constexpr int presetsW = 412;      // the preset list's width at 100% (with its margins)
private:
public:
    static constexpr int keysHeight = 810;     // the Sampler window at 100% (with the zone map; 640 for the Drum Rack)
private:
    float scale = 1.0f;
    bool settingSize = false;
    void timerCallback() override;
    void chooseSave (bool collect);

    SamplerProcessor& proc;
    SamplerLookAndFeel lnf;
    std::unique_ptr<juce::FileChooser> chooser;
    int lastVersion = -1;
    int lastUpdatePhase = -1;
    bool askedForUpdate = false;            // say "up to date" / problems only when asked, not on every startup
    juce::String lastUpdateMessage;
    double statusUntil = 0;
};
