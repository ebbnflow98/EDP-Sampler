#include "PluginEditor.h"

using namespace juce;

SamplerEditor::SamplerEditor (SamplerProcessor& p)
    : AudioProcessorEditor (p), drumPage (p), keysPage (p),
      presets (library, p, [this] (const File& f) { loadPreset (f); }), proc (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);
    content.onPaint = [this] (Graphics& g)
    {
        g.fillAll (Theme::bg);
        g.setColour (Theme::text);
        g.setFont (Theme::font (17, true));
        g.drawText (proc.kind == SamplerProcessor::drum ? "EDP DRUM RACK" : "EDP SAMPLER", (presetsOpen ? presetsW : 0) + 20, 14, 200, 28, Justification::centredLeft);
        if (presetsOpen) { g.setColour (Theme::line); g.drawVerticalLine (presetsW - 2, 14.0f, (float) content.getHeight() - 14); }
    };
    content.onResize = [this] { layoutContent(); };
    scale = jlimit (0.6f, 2.0f, p.uiScale);
    content.addChildComponent (drumPage);
    content.addChildComponent (keysPage);
    drumPage.onStatus = [this] (const String& s) { say (s); };
    keysPage.onLayoutChange = [this] { setBaseSize (1160, proc.keysMapHidden ? keysHeight - KeysPage::mapHeight : keysHeight); };
    content.addChildComponent (presets);
    presets.onRenamed = [this] { refreshAll(); };
    presets.onClose = [this] { showPresets (false); };
    presets.onStatus = [this] (const String& m) { say (m); };

    presetsBtn.setClickingTogglesState (true);
    presetsBtn.setTooltip ("Your kits and instruments");
    presetsBtn.onClick = [this] { showPresets (presetsBtn.getToggleState()); };
    prevBtn.setButtonText (String::charToString (0x25C0));
    nextBtn.setButtonText (String::charToString (0x25B6));
    prevBtn.setTooltip ("Previous preset"); nextBtn.setTooltip ("Next preset");
    prevBtn.onClick = [this] { if (auto f = presets.step (-1); f != File()) loadPreset (f); };
    nextBtn.onClick = [this] { if (auto f = presets.step (1); f != File()) loadPreset (f); };
    for (auto* b : { &presetsBtn, &prevBtn, &nextBtn }) content.addAndMakeVisible (b);
    prevBtn.setConnectedEdges (Button::ConnectedOnRight);
    nextBtn.setConnectedEdges (Button::ConnectedOnLeft);

    for (auto* b : { &drumBtn, &keysBtn })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        content.addChildComponent (b);
        b->setVisible (! proc.fixedMode());       // EDP Sampler and EDP Drum Rack each have one mode
    }
    drumBtn.onClick = [this] { if (drumBtn.getToggleState()) { proc.setMode (SamplerProcessor::drum); showMode (SamplerProcessor::drum); } };
    keysBtn.onClick = [this] { if (keysBtn.getToggleState()) { proc.setMode (SamplerProcessor::keys); showMode (SamplerProcessor::keys); } };
    drumBtn.setTooltip ("Drum pads");
    keysBtn.setTooltip ("Multisampled instrument");

    for (auto* b : { &loadBtn, &saveBtn, &collectBtn, &clearBtn }) content.addAndMakeVisible (b);
    loadBtn.setTooltip ("Open an .sfz kit or instrument");
    saveBtn.setTooltip ("Save an .sfz (samples stay where they are)");
    collectBtn.setTooltip ("Copy the samples next to the .sfz, then save");
    clearBtn.setTooltip ("Remove every pad (Drum) or every zone (Keys)");

    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Open an SFZ " + String (proc.getMode() == SamplerProcessor::drum ? "kit" : "instrument"),
                                                 proc.getKitFile().getParentDirectory(), "*.sfz;*.txt");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [safe = SafePointer<SamplerEditor> (this)] (const FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile()) safe->loadPreset (fc.getResult());
        });
    };
    // right-click (or Ctrl-click) either: the default save folder
    auto saveOrMenu = [this] (TextButton& b, bool collect)
    {
        if (std::exchange (rightClick.popup, false) || ModifierKeys::getCurrentModifiers().isPopupMenu())
        {
            presets.saveFolderMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (&b),
                                                   [safe = SafePointer<SamplerEditor> (this)] (int r) { if (safe != nullptr && r > 0) safe->presets.saveFolderItem (r); });
            return;
        }
        chooseSave (collect);
    };
    saveBtn.addMouseListener (&rightClick, false);
    collectBtn.addMouseListener (&rightClick, false);
    saveBtn.onClick = [this, saveOrMenu] { saveOrMenu (saveBtn, false); };
    collectBtn.onClick = [this, saveOrMenu] { saveOrMenu (collectBtn, true); };
    clearBtn.onClick = [this] { proc.clearAll(); refreshAll(); };

    locateBtn.onClick = [this]
    {
        const bool d = proc.getMode() == SamplerProcessor::drum;
        auto prog = proc.getProgram();
        String path;
        int index = -1;
        if (d) { if (auto* l = prog->pads[(size_t) proc.selectedPad].firstMissing()) { index = proc.selectedPad; path = l->path; } }
        else if (proc.selectedZone >= 0 && proc.selectedZone < (int) prog->zones.size() && prog->zones[(size_t) proc.selectedZone].missing())
        { index = proc.selectedZone; path = prog->zones[(size_t) index].path; }
        if (index < 0)   // nothing missing selected: take the first missing one
        {
            if (d) { for (int i = 0; i < SamplerProcessor::numPads && index < 0; ++i) if (auto* l = prog->pads[(size_t) i].firstMissing()) { index = i; path = l->path; } }
            else for (int i = 0; i < (int) prog->zones.size() && index < 0; ++i) if (prog->zones[(size_t) i].missing()) { index = i; path = prog->zones[(size_t) i].path; }
        }
        if (index < 0) return;
        File start (path);
        auto dir = start.getParentDirectory();
        while (dir != File() && ! dir.isDirectory() && dir.getParentDirectory() != dir) dir = dir.getParentDirectory();
        chooser = std::make_unique<FileChooser> ("Locate " + start.getFileName(), dir.getChildFile (start.getFileName()), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [safe = SafePointer<SamplerEditor> (this), index] (const FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
            const int n = safe->proc.locate (index, fc.getResult());
            safe->say (n > 1 ? "Found " + String (n) + " samples in that folder." : n == 1 ? "Sample found." : "Could not read that file.");
            safe->refreshAll();
        });
    };
    searchBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Choose a folder to search for missing samples", proc.getKitFile().getParentDirectory());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [safe = SafePointer<SamplerEditor> (this)] (const FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().isDirectory()) return;
            const int n = safe->proc.searchFolder (fc.getResult());
            const int left = safe->proc.countMissing();
            safe->say ("Found " + String (n) + " in that folder." + (left > 0 ? " " + String (left) + " still missing." : String()));
            safe->refreshAll();
        });
    };
    content.addChildComponent (locateBtn);
    content.addChildComponent (searchBtn);

    kitName.setFont (Theme::font (15));
    kitName.setColour (Label::textColourId, Theme::dim);
    content.addAndMakeVisible (kitName);
    status.setFont (Theme::font (13));
    content.addAndMakeVisible (status);

    setWantsKeyboardFocus (true);
    setResizable (true, true);    // drag the corner: the whole plugin scales
    setBaseSize (1160, keysHeight);
    showMode (proc.getMode());
    // updates: the version under the title, and a button when GitHub has a newer release
    versionBtn.setButtonText ("v" + Updater::currentVersion());
    versionBtn.setColour (TextButton::buttonColourId, Colours::transparentBlack);
    versionBtn.setColour (TextButton::textColourOffId, Theme::dim);
    versionBtn.setTooltip ("Updates");
    versionBtn.onClick = [this]
    {
        PopupMenu m;
        m.addItem (1, "Check for updates now");
        m.addItem (2, "Check for updates on startup", true, Updater::checkOnStartup());
        m.addSeparator();
        m.addItem (3, "Open the releases page");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&versionBtn), [safe = SafePointer<SamplerEditor> (this)] (int r)
        {
            if (r == 1 && safe != nullptr) { safe->askedForUpdate = true; Updater::check (true); safe->say ("Checking for updates..."); }
            if (r == 2) Updater::setCheckOnStartup (! Updater::checkOnStartup());
            if (r == 3) URL (Updater::releasesPage()).launchInDefaultBrowser();
        });
    };
    content.addAndMakeVisible (versionBtn);
    updateBtn.setColour (TextButton::buttonColourId, Theme::accent);
    updateBtn.setColour (TextButton::textColourOffId, Theme::bg);
    updateBtn.onClick = [this]
    {
        const auto phase = Updater::state().phase.load();
        if (phase == Updater::State::failed) { URL (Updater::releasesPage()).launchInDefaultBrowser(); return; }
        if (phase != Updater::State::available) return;
        String v;
        { const ScopedLock sl (Updater::state().lock); v = Updater::state().latest.version; }
        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Update to " + v + "?",
                                      "Downloads EDP Sampler " + v + " from GitHub and installs it over this version.\nIt takes effect the next time you start REAPER.",
                                      "Install", "Cancel", this,
                                      ModalCallbackFunction::create ([] (int ok) { if (ok == 1) Updater::installLatest(); }));
    };
    content.addChildComponent (updateBtn);
    Updater::check (false);

    startTimerHz (30);
}

SamplerEditor::~SamplerEditor()
{
    stopTimer();
    saveBtn.removeMouseListener (&rightClick);
    collectBtn.removeMouseListener (&rightClick);
    setLookAndFeel (nullptr);
}

void SamplerEditor::chooseSave (bool collect)
{
    chooser = std::make_unique<FileChooser> (collect ? "Collect samples and save" : "Save as SFZ", defaultSaveFile(), "*.sfz");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [safe = SafePointer<SamplerEditor> (this), collect] (const FileChooser& fc)
    {
        auto result = fc.getResult();
        if (safe == nullptr || result == File()) return;
        // finish after the dialog has fully closed, not inside its callback
        MessageManager::callAsync ([safe, result, collect] { if (safe != nullptr) safe->saveTo (result, collect); });
    });
}

// Where the Save dialog starts: the folder of one of the samples (the selected pad's or zone's, else the first),
// or the kit's own folder when the samples already live inside it (after Collect and save).
// The name is the kit's own once it has one, else that sample's name.
File SamplerEditor::defaultSaveFile() const
{
    const bool d = proc.getMode() == SamplerProcessor::drum;
    const auto kit = proc.getKitFile();
    auto prog = proc.getProgram();

    File sample;
    auto consider = [&sample] (const String& path) { if (sample == File() && path.isNotEmpty() && File (path).existsAsFile()) sample = File (path); };
    if (d)
    {
        for (auto& l : prog->pads[(size_t) proc.selectedPad].layers) consider (l.path);
        for (auto& s : prog->pads) for (auto& l : s.layers) consider (l.path);
    }
    else
    {
        if (proc.selectedZone >= 0 && proc.selectedZone < (int) prog->zones.size()) consider (prog->zones[(size_t) proc.selectedZone].path);
        for (auto& z : prog->zones) consider (z.path);
    }

    const auto name = (kit != File() ? proc.getKitName()
                       : sample != File() ? sample.getFileNameWithoutExtension()
                       : String (d ? "Drum Kit" : "Instrument")) + ".sfz";
    File dir;
    if (auto chosen = library.saveFolder(); chosen != File()) dir = chosen;      // the default save folder, if you set one
    else if (sample != File()) dir = (kit != File() && sample.isAChildOf (kit.getParentDirectory())) ? kit.getParentDirectory() : sample.getParentDirectory();
    else if (kit != File()) dir = kit.getParentDirectory();
    else dir = File::getSpecialLocation (File::userMusicDirectory);
    return dir.getChildFile (name);
}

void SamplerEditor::saveTo (const File& file, bool collect)
{
    const auto msg = proc.saveSfz (file, collect);
    if (! msg.startsWith ("Could not")) library.addFile (proc.getKitFile(), (int) proc.getMode());
    say (msg);
    refreshAll();
    if (presets.isVisible()) presets.refresh();
}

void SamplerEditor::loadPreset (const File& f)
{
    const auto msg = proc.loadSfz (f);
    if (! msg.startsWith ("Could not")) library.addFile (f, (int) proc.getMode());
    say (msg);
    refreshAll();
    if (presets.isVisible()) presets.refresh();
}

void SamplerEditor::showPresets (bool show)
{
    presetsBtn.setToggleState (show, dontSendNotification);
    if (show) presets.refresh();
    presets.setVisible (show);
    if (show != presetsOpen)
    {
        // the window grows to the left: wider by the list, and moved left as much, so the pads stay put
        presetsOpen = show;
        setBaseSize (pageW, baseH);
        moveWindowBy (*this, roundToInt ((show ? -presetsW : presetsW) * scale));
    }
    presets.toFront (false);
    if (show && presets.search.isShowing()) presets.search.grabKeyboardFocus();
}

void SamplerEditor::showMode (SamplerProcessor::Mode m)
{
    drumBtn.setToggleState (m == SamplerProcessor::drum, dontSendNotification);
    keysBtn.setToggleState (m == SamplerProcessor::keys, dontSendNotification);
    setBaseSize (1160, m == SamplerProcessor::drum ? 640 : proc.keysMapHidden ? keysHeight - KeysPage::mapHeight : keysHeight);
    drumPage.setVisible (m == SamplerProcessor::drum);
    keysPage.setVisible (m == SamplerProcessor::keys);
    if (m == SamplerProcessor::drum) drumPage.select (proc.selectedPad);
    if (presets.isVisible()) presets.refresh();
    refreshAll();
}

void SamplerEditor::say (const String& msg)
{
    status.setText (msg, dontSendNotification);
    status.setColour (Label::textColourId, msg.startsWith ("Could not") ? Theme::missing : Theme::accent);
    statusUntil = Time::getMillisecondCounterHiRes() + 8000;
    resized();
}

void SamplerEditor::refreshAll()
{
    const bool d = proc.getMode() == SamplerProcessor::drum;
    auto name = proc.getKitName();
    kitName.setText (name.isNotEmpty() ? name : String (d ? "Untitled kit" : "Untitled instrument"), dontSendNotification);
    if (d) drumPage.refresh(); else keysPage.refresh();

    const int missing = proc.countMissing();
    const bool showMissing = missing > 0 && Time::getMillisecondCounterHiRes() > statusUntil;
    locateBtn.setVisible (missing > 0);
    searchBtn.setVisible (missing > 0);
    if (showMissing)
    {
        status.setText (String (missing) + " missing: " + proc.firstMissingName() + (missing > 1 ? ", ..." : ""), dontSendNotification);
        status.setColour (Label::textColourId, Theme::missing);
    }
    else if (Time::getMillisecondCounterHiRes() > statusUntil) status.setText ({}, dontSendNotification);
    resized();
    repaint();
}

void SamplerEditor::timerCallback()
{
    const int v = proc.version.load();
    if (v != lastVersion || (statusUntil > 0 && Time::getMillisecondCounterHiRes() > statusUntil))
    {
        if (Time::getMillisecondCounterHiRes() > statusUntil) statusUntil = 0;
        lastVersion = v;
        if ((proc.getMode() == SamplerProcessor::drum) != drumPage.isVisible()) showMode (proc.getMode());
        else refreshAll();
    }
    if (drumPage.isVisible()) drumPage.tick(); else keysPage.tick();
    syncUpdate();
    if (proc.isLearning())
        if (auto msg = proc.finishLearn(); msg.isNotEmpty()) { say (msg); drumPage.showMidiMap (drumPage.midiMap.isVisible()); }
}

bool SamplerEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (isSfzFile (File (f))) return true;
    return false;
}

void SamplerEditor::filesDropped (const StringArray& files, int, int)
{
    for (auto& f : files)
        if (isSfzFile (File (f))) { loadPreset (File (f)); return; }
}

bool SamplerEditor::keyPressed (const KeyPress& k)
{
    if (proc.getMode() == SamplerProcessor::keys && k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z')
    {
        if (k.getModifiers().isShiftDown()) proc.redo(); else proc.undo();
        keysPage.refresh();
        return true;
    }
    return false;
}

void SamplerEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
}

void SamplerEditor::setBaseSize (int w, int h)
{
    pageW = w;
    w += presetsOpen ? presetsW : 0;          // the preset list, when open, to the left of everything
    baseW = w; baseH = h;
    content.setSize (w, h);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) w / h);
        c->setSizeLimits (roundToInt (w * 0.6f), roundToInt (h * 0.6f), w * 2, h * 2);
    }
    settingSize = true;
    setSize (roundToInt (w * scale), roundToInt (h * scale));
    settingSize = false;
    resized();
}

void SamplerEditor::setScale (float s)
{
    scale = jlimit (0.6f, 2.0f, s);
    proc.uiScale = scale;
    setBaseSize (pageW, baseH);
}

void SamplerEditor::resized()
{
    // dragging the corner sets the scale; the content keeps its own size and is drawn scaled
    if (! settingSize && baseW > 0)
    {
        scale = jlimit (0.6f, 2.0f, (float) getWidth() / (float) baseW);
        proc.uiScale = scale;
    }
    content.setTransform (AffineTransform::scale (scale));
    content.setBounds (0, 0, baseW, baseH);
}

void SamplerEditor::layoutContent()
{
    // with the preset list open, it takes the left; everything else moves right by as much
    const auto all = content.getLocalBounds();
    const auto main = all.withTrimmedLeft (presetsOpen ? presetsW : 0);
    auto top = main.reduced (16, 0).removeFromTop (56).withTrimmedTop (14).withTrimmedBottom (12);
    top.removeFromLeft (proc.fixedMode() ? 150 : 130);
    if (! proc.fixedMode())
    {
        drumBtn.setBounds (top.removeFromLeft (70));
        keysBtn.setBounds (top.removeFromLeft (70));
    }
    drumBtn.setConnectedEdges (Button::ConnectedOnRight);
    keysBtn.setConnectedEdges (Button::ConnectedOnLeft);
    top.removeFromLeft (16);
    presetsBtn.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (6);
    prevBtn.setBounds (top.removeFromLeft (32));
    nextBtn.setBounds (top.removeFromLeft (32));
    top.removeFromLeft (12);
    clearBtn.setBounds (top.removeFromRight (70)); top.removeFromRight (6);
    collectBtn.setBounds (top.removeFromRight (150)); top.removeFromRight (6);
    saveBtn.setBounds (top.removeFromRight (84)); top.removeFromRight (6);
    loadBtn.setBounds (top.removeFromRight (84)); top.removeFromRight (12);
    if (updateBtn.isVisible()) { updateBtn.setBounds (top.removeFromRight (150)); top.removeFromRight (10); }
    versionBtn.setBounds (main.getX() + 16, 40, 70, 16);
    kitName.setBounds (top);

    auto line = main.reduced (16, 0).withTrimmedTop (56).removeFromTop (28);
    if (locateBtn.isVisible())
    {
        searchBtn.setBounds (line.removeFromRight (124).withSizeKeepingCentre (124, 26)); line.removeFromRight (6);
        locateBtn.setBounds (line.removeFromRight (90).withSizeKeepingCentre (90, 26)); line.removeFromRight (8);
    }
    status.setBounds (line);

    auto page = main.withTrimmedTop (92).withTrimmedBottom (14);
    drumPage.setBounds (page);
    keysPage.setBounds (page);
    presets.setBounds (all.withWidth (presetsW).withTrimmedLeft (8).withTrimmedRight (4).reduced (0, 14));
}

// The update button follows the shared update state (one check per run of REAPER, whichever window asked).
void SamplerEditor::syncUpdate()
{
    auto& st = Updater::state();
    const int phase = st.phase.load();
    String text, message;
    {
        const ScopedLock sl (st.lock);
        message = st.message;
        switch (phase)
        {
            case Updater::State::available:   text = "Update to v" + st.latest.version; break;
            case Updater::State::downloading: text = st.progress.load() < 0.999f ? "Downloading " + String (roundToInt (st.progress.load() * 100)) + "%" : String ("Installing..."); break;
            case Updater::State::installed:   text = "Restart REAPER"; break;
            case Updater::State::failed:      text = lastUpdatePhase == Updater::State::downloading || updateBtn.isVisible() ? "Update failed" : String(); break;
            default: break;
        }
    }
    const bool show = text.isNotEmpty();
    if (show != updateBtn.isVisible() || text != updateBtn.getButtonText())
    {
        updateBtn.setButtonText (text);
        updateBtn.setVisible (show);
        updateBtn.setEnabled (phase == Updater::State::available || phase == Updater::State::failed);
        updateBtn.setTooltip (phase == Updater::State::failed ? "Open the releases page" : phase == Updater::State::installed ? message : "Download and install it");
        layoutContent();
    }
    const bool worthSaying = phase == Updater::State::installed || askedForUpdate || lastUpdatePhase == Updater::State::downloading;
    if (message.isNotEmpty() && phase != lastUpdatePhase && phase != Updater::State::checking && worthSaying)
    {
        say (message);
        if (phase != Updater::State::downloading) askedForUpdate = false;
    }
    lastUpdateMessage = message;
    lastUpdatePhase = phase;
}
