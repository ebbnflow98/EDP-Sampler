#pragma once

#include "UI.h"
#include "PresetLibrary.h"
#include "NativeText.h"


// A row of tag buttons. Clicking one filters the presets to that tag (several: presets with all of them).
class TagBar : public juce::Component
{
public:
    std::function<void()> onChange;
    std::function<void (const juce::String&)> onRightClick;
    juce::StringArray tags, active;
    std::map<juce::String, juce::Colour> colours;
    juce::Colour colourOf (const juce::String& t) const
    {
        auto it = colours.find (t.toLowerCase());
        return it != colours.end() ? it->second : PresetLibrary::autoColour (t);
    }

    void setTags (const juce::StringArray& t)
    {
        tags = t;
        for (int i = active.size(); --i >= 0;) if (! tags.contains (active[i], true)) active.remove (i);
        layout();
        repaint();
    }

    int heightFor (int width)
    {
        const auto saved = getWidth();
        setSize (width, getHeight());
        layout();
        const int h = chips.empty() ? 0 : (int) chips.back().getBottom() + 2;
        setSize (saved, getHeight());
        return h;
    }

    void paint (juce::Graphics& g) override
    {
        g.setFont (Theme::font (12));
        for (int i = 0; i < tags.size() && i < (int) chips.size(); ++i)
        {
            const bool on = active.contains (tags[i], true);
            const auto col = colourOf (tags[i]);
            auto r = chips[(size_t) i];
            g.setColour (on ? col : col.withAlpha (0.14f));
            g.fillRoundedRectangle (r, r.getHeight() / 2);
            g.setColour (col.withAlpha (on ? 1.0f : 0.55f));
            g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() / 2, 1);
            g.setColour (on ? Theme::bg : col);
            g.drawText (tags[i], r, juce::Justification::centred);
        }
    }

    void resized() override { layout(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) chips.size(); ++i)
            if (chips[(size_t) i].contains (e.position))
            {
                if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick (tags[i]); return; }
                toggle (tags[i]);
                return;
            }
    }

    juce::Rectangle<int> chipBounds (const juce::String& t) const
    {
        for (int i = 0; i < tags.size() && i < (int) chips.size(); ++i)
            if (tags[i].equalsIgnoreCase (t)) return chips[(size_t) i].toNearestInt();
        return getLocalBounds();
    }

    void toggle (const juce::String& t)
    {
        const int k = active.indexOf (t, true);
        if (k >= 0) active.remove (k); else active.add (t);
        repaint();
        if (onChange) onChange();
    }

private:
    void layout()
    {
        chips.clear();
        juce::GlyphArrangement ga;
        const auto f = Theme::font (12);
        float x = 0, y = 0;
        for (auto& t : tags)
        {
            const float w = (float) juce::GlyphArrangement::getStringWidthInt (f, t) + 20;
            if (x > 0 && x + w > (float) getWidth()) { x = 0; y += 28; }
            chips.push_back ({ x, y, w, 24 });
            x += w + 6;
        }
    }
    std::vector<juce::Rectangle<float>> chips;
};

// A small "name this" box drawn over the plugin window, with a native text field (see NativeText.h).
class NamePrompt : public juce::Component
{
public:
    NamePrompt (const juce::String& titleText, const juce::String& initial, std::function<void (const juce::String&)> onDone)
        : done (std::move (onDone))
    {
        title.setText (titleText, juce::dontSendNotification);
        title.setFont (Theme::font (14, true));
        addAndMakeVisible (title);
        box.setText (initial);
        box.onReturn = [this] { ok(); };
        box.onTab = [this] (int dir) { if (onNext) onNext (box.getText(), dir); };
        addAndMakeVisible (box);
        okBtn.onClick = [this] { ok(); };
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (okBtn);
        addAndMakeVisible (cancelBtn);
        setWantsKeyboardFocus (true);
    }

    std::function<void()> onClosed;
    // Tab / Shift+Tab / Cmd+Return in the box (dir 1 or -1), with what's typed; unset: they do nothing
    std::function<void (const juce::String&, int dir)> onNext;
    bool allowEmpty = false;     // OK with an empty box still reports it
    NativeTextBox box;

    void setTitle (const juce::String& t) { title.setText (t, juce::dontSendNotification); }

    void ok()
    {
        const auto t = box.getText();
        if ((allowEmpty || t.trim().isNotEmpty()) && done) done (t);
        close();
    }
    void close()
    {
        setVisible (false);
        if (onClosed) juce::MessageManager::callAsync ([cb = onClosed] { cb(); });
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.45f));
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (card.toFloat(), 8);
        g.setColour (Theme::line);
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 8, 1);
        g.setColour (Theme::field);
        g.fillRect (box.getBounds().expanded (2));
        g.setColour (Theme::accent.withAlpha (0.8f));
        g.drawRect (box.getBounds().expanded (2), 1);
    }

    void resized() override
    {
        card = getLocalBounds().withSizeKeepingCentre (340, 132);
        auto r = card.reduced (16, 14);
        title.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        box.setBounds (r.removeFromTop (26).reduced (2));
        r.removeFromTop (14);
        auto b = r.removeFromTop (28);
        cancelBtn.setBounds (b.removeFromRight (80));
        b.removeFromRight (8);
        okBtn.setBounds (b.removeFromRight (80));
    }

    void mouseDown (const juce::MouseEvent& e) override { if (! card.contains (e.getPosition())) close(); }

private:
    std::function<void (const juce::String&)> done;
    juce::Label title;
    juce::TextButton okBtn { "OK" }, cancelBtn { "Cancel" };
    juce::Rectangle<int> card;
};

// Any colour for a tag: colour square, hue, RGB sliders and an editable hex code. Changes show as you drag.
class TagColourPicker : public juce::ColourSelector, private juce::ChangeListener
{
public:
    TagColourPicker (juce::Colour start, std::function<void (juce::Colour)> live, std::function<void (juce::Colour)> finished)
        : juce::ColourSelector (juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
                                | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace),
          onLive (std::move (live)), onFinished (std::move (finished)), first (start)
    {
        setCurrentColour (start, juce::dontSendNotification);
        setColour (juce::ColourSelector::backgroundColourId, Theme::panel);
        setColour (juce::ColourSelector::labelTextColourId, Theme::text);
        setSize (260, 300);
        addChangeListener (this);
    }
    ~TagColourPicker() override
    {
        removeChangeListener (this);
        if (getCurrentColour() != first && onFinished) onFinished (getCurrentColour());   // saved once, when it closes
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { if (onLive) onLive (getCurrentColour()); }
    std::function<void (juce::Colour)> onLive, onFinished;
    juce::Colour first;
};

// A red cross that closes a panel.
class CloseButton : public juce::Button
{
public:
    CloseButton() : juce::Button ("Close") { setTooltip ("Close"); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        if (over || down) { g.setColour (Theme::missing.withAlpha (down ? 0.35f : 0.2f)); g.fillEllipse (r); }
        auto c = r.reduced (r.getWidth() * 0.3f);
        g.setColour (Theme::missing);
        juce::Path p;
        p.startNewSubPath (c.getTopLeft()); p.lineTo (c.getBottomRight());
        p.startNewSubPath (c.getTopRight()); p.lineTo (c.getBottomLeft());
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

// The Presets panel: every .sfz in the library for the current mode, with search.
// Clicking a preset (or moving with the arrow keys) loads it.
class PresetPanel : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    std::function<void()> onRenamed;   // the editor updates the kit name when the loaded preset is renamed
    std::function<void()> onClose;
    std::function<void (const juce::String&)> onStatus;
    CloseButton closeBtn;

    PresetPanel (PresetLibrary& l, SamplerProcessor& p, std::function<void (const juce::File&)> loadFn)
        : lib (l), proc (p), onLoad (std::move (loadFn))
    {
        title.setFont (Theme::font (15, true));
        addAndMakeVisible (title);
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeBtn);
        for (auto* b : { &listViewBtn, &folderViewBtn })
        {
            addAndMakeVisible (b);
        }
        listViewBtn.setConnectedEdges (juce::Button::ConnectedOnRight);
        folderViewBtn.setConnectedEdges (juce::Button::ConnectedOnLeft);
        folderView = lib.getSetting ("view") == "folders";
        for (auto& c : juce::StringArray::fromLines (lib.getSetting ("closedFolders"))) if (c.isNotEmpty()) collapsed.insert (c);
        listViewBtn.setToggleState (! folderView, juce::dontSendNotification);
        folderViewBtn.setToggleState (folderView, juce::dontSendNotification);
        listViewBtn.onClick = [this] { setFolderView (false); };
        folderViewBtn.onClick = [this] { setFolderView (true); };
        search.setTextToShowWhenEmpty ("Search names and tags", Theme::dim);
        search.setFont (Theme::font (14));
        search.setIndents (8, 6);
        search.onTextChange = [this] { filter(); };
        search.onEscapeKey = [this] { search.clear(); filter(); };
        addAndMakeVisible (search);

        tagBar.onChange = [this] { filter(); };
        tagBar.onRightClick = [this] (const juce::String& t) { tagMenu (t); };
        tagView.setViewedComponent (&tagBar, false);      // up to three rows show; the rest scroll
        tagView.setScrollBarsShown (true, false);
        tagView.setScrollBarThickness (6);
        tagView.setSingleStepSizes (14, 14);
        addAndMakeVisible (tagView);

        list.setModel (this);
        list.setMultipleSelectionEnabled (true);     // Shift / Cmd-click to tag several at once
        list.setRowHeight (36);
        list.setColour (juce::ListBox::backgroundColourId, Theme::field);
        list.setOutlineThickness (0);
        addAndMakeVisible (list);

        empty.setFont (Theme::font (13));
        empty.setColour (juce::Label::textColourId, Theme::dim);
        empty.setJustificationType (juce::Justification::centred);
        empty.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (empty);

        allKinds.setButtonText ("Show both kinds");
        allKinds.setTooltip ("Kits and instruments together");
        allKinds.onClick = [this] { filter(); };
        addAndMakeVisible (allKinds);

        addFolderBtn.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Add a folder of presets", proc.getKitFile().getParentDirectory());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<PresetPanel> (this)] (const juce::FileChooser& fc)
            {
                if (safe != nullptr && fc.getResult().isDirectory()) safe->folderAdded (fc.getResult());
            });
        };
        foldersBtn.onClick = [this]
        {
            juce::PopupMenu m;
            auto fs = lib.folders();
            const int nMissing = lib.missingFiles().size();
            m.addItem (2, nMissing > 0 ? "Find " + juce::String (nMissing) + " missing preset" + (nMissing == 1 ? "" : "s") + " in a folder..."
                                       : juce::String ("No missing presets"), nMissing > 0);
            m.addSeparator();
            if (fs.isEmpty()) m.addItem (-1, "No folders yet: use Add folder...", false);
            juce::PopupMenu remove;
            for (int i = 0; i < fs.size(); ++i)
            {
                m.addItem (1000 + i, fs[i].getFullPathName() + (fs[i].isDirectory() ? juce::String() : "  (not found)"), true);
                remove.addItem (2000 + i, fs[i].getFileName());
            }
            if (! fs.isEmpty()) { m.addSeparator(); m.addSubMenu ("Remove folder", remove); m.addItem (1, "Rescan folders"); }
            m.addSeparator();
            m.addSubMenu ("Default save folder", saveFolderMenu());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&foldersBtn), [safe = juce::Component::SafePointer<PresetPanel> (this), fs] (int r)
            {
                if (safe == nullptr) return;
                if (r == 2) { safe->searchForMissing(); return; }
                if (r >= 3001 && r <= 3003) { safe->saveFolderItem (r); return; }
                if (r >= 2000) safe->lib.removeFolder (fs[r - 2000]);
                else if (r >= 1000) fs[r - 1000].revealToUser();
                safe->refresh();
            });
        };
        addAndMakeVisible (addFolderBtn);
        addAndMakeVisible (foldersBtn);
        addFolderBtn.setTooltip ("List every .sfz in a folder");
    }

    // Reads the library again and redraws (cheap enough to call when the panel opens or the mode changes).
    ~PresetPanel() override
    {
        cancelScan->store (true);
        pool.removeAllJobs (true, 4000);
    }

    // Default save folder: a menu (ids 3001-3003, for saveFolderItem) used here and by right-clicking Save
    juce::PopupMenu saveFolderMenu()
    {
        juce::PopupMenu m;
        const auto dir = lib.saveFolder();
        m.addSectionHeader ("Save starts in: " + (dir != juce::File() ? dir.getFileName() : juce::String ("the samples' folder")));
        m.addItem (3001, dir != juce::File() ? "Choose another folder..." : "Choose default save folder...");
        m.addItem (3002, "Start in the samples' folder", true, dir == juce::File());
        if (dir != juce::File()) m.addItem (3003, "Show in Finder");
        return m;
    }
    void saveFolderItem (int r)
    {
        if (r == 2 + 3000) { lib.setSaveFolder ({}); if (onStatus) onStatus ("Save starts in the samples' folder"); }
        if (r == 3 + 3000) lib.saveFolder().revealToUser();
        if (r != 1 + 3000) return;
        const auto start = lib.saveFolder() != juce::File() ? lib.saveFolder() : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Default folder for saving presets", start);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<PresetPanel> (this)] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (safe == nullptr || ! dir.isDirectory()) return;
            safe->setSaveFolder (dir);
        });
    }
    // Saves start here from now on; it's added to the list's folders (unless one already holds it), so what's saved there is listed.
    void setSaveFolder (const juce::File& dir)
    {
        lib.setSaveFolder (dir);
        bool listed = false;
        for (auto& f : lib.folders()) listed |= dir == f || dir.isAChildOf (f);
        if (! listed) lib.addFolder (dir);
        if (onStatus) onStatus ("Save starts in " + dir.getFileName());
        if (! listed && isVisible()) refresh();
    }

    // Rescans the library on a background thread (the plugin stays usable); `then` runs once the list is up to date.
    // A newer refresh replaces an older one that hasn't finished.
    void refresh (std::function<void()> then = {})
    {
        tagBar.colours = lib.tagColours();
        if (all.empty())
        {
            // show what the last scan found straight away; the new scan replaces it when it's done
            all = lib.cachedEntries();
            if (! all.empty()) { showingCache = true; scanning = true; filter(); }
        }
        const int gen = ++scanGen;
        ++scanCount;
        scanning = true;
        ++pending;
        updateTitle();
        pool.addJob ([snap = lib.snapshot(), gen, cancel = cancelScan, safe = juce::Component::SafePointer<PresetPanel> (this), then, cache = lib.cacheFile()]
        {
            std::vector<PresetLibrary::KindUpdate> kinds;
            auto found = PresetLibrary::scan (snap, kinds, cancel.get());
            if (cancel->load()) return;
            PresetLibrary::rememberEntries (cache, found);
            juce::MessageManager::callAsync ([safe, gen, found = std::move (found), kinds = std::move (kinds), then]() mutable
            {
                if (safe == nullptr) return;
                --safe->pending;
                if (gen != safe->scanGen) return;    // a newer scan is on its way
                safe->lib.storeKinds (kinds);
                safe->all = std::move (found);
                safe->scanning = false;
                if (std::exchange (safe->showingCache, false))
                {
                    // the list was already showing the remembered one: update it where it is
                    const int y = safe->list.getViewport()->getViewPositionY();
                    safe->filter (false);
                    safe->list.getViewport()->setViewPosition (0, y);
                }
                else safe->filter();
                safe->tagBar.repaint();
                safe->list.repaint();
                if (then) then();
            });
        });
    }

    // While the panel is open: the other plugin (or another instance) changed the library -> list it again
    void visibilityChanged() override
    {
        if (isShowing()) { lib.changedElsewhere(); startTimer (1000); }
        else stopTimer();
    }
    void timerCallback() override
    {
        if (isShowing() && ! isBusy() && lib.changedElsewhere()) refresh();
    }
    void checkForChanges() { if (! isBusy() && lib.changedElsewhere()) refresh(); }      // (for tests: no window on screen)

    bool isScanning() const { return scanning; }
    int scanCount = 0;        // (for tests)
    bool showingCache = false;    // the list shows the last scan's presets while a new scan runs
    juce::String titleText() const { return title.getText(); }
    bool isBusy() const { return pending > 0; }     // a scan or search whose result hasn't arrived yet

    // After tagging: the tags in the list come from the library again (no folder scan, so it's instant).
    void tagsChanged()
    {
        const auto tags = lib.tagsByPath();
        for (auto& e : all)
        {
            auto it = tags.find (e.file.getFullPathName());
            e.tags = it != tags.end() ? it->second : juce::StringArray();
        }
        tagBar.colours = lib.tagColours();
        filter();
        tagBar.repaint();
        list.repaint();
    }

    void updateTitle()
    {
        const bool d = proc.getMode() == SamplerProcessor::drum;
        title.setText (juce::String (d ? "Drum kits" : "Instruments") + (scanning ? "   (scanning...)" : ""), juce::dontSendNotification);
    }

    void filter (bool scrollToCurrent = true)
    {
        const bool d = proc.getMode() == SamplerProcessor::drum;
        updateTitle();
        const auto q = search.getText().trim();
        if (proc.getKitFile() != lastKit) { lastKit = proc.getKitFile(); keep.clear(); }   // loaded elsewhere: select that one
        shown.clear();
        juce::StringArray inUse;
        for (auto& e : all)
        {
            if (! allKinds.getToggleState() && e.kind != PresetLibrary::unknown && e.kind != (d ? PresetLibrary::drum : PresetLibrary::keys)) continue;
            for (auto& t : e.tags) if (! inUse.contains (t, true)) inUse.add (t);
            bool tagsOk = true;
            for (auto& t : tagBar.active) tagsOk &= e.hasTag (t);
            if (! tagsOk) continue;
            if (q.isNotEmpty() && ! e.name().containsIgnoreCase (q) && ! e.file.getParentDirectory().getFileName().containsIgnoreCase (q)
                && ! e.tags.joinIntoString (" ").containsIgnoreCase (q)) continue;
            shown.push_back (e);
        }
        inUse.sortNatural();
        if (inUse != tagBar.tags) { tagBar.setTags (inUse); resized(); }
        matches = shown;
        if (folderView) shown = folderRows (matches, q.isNotEmpty() || ! tagBar.active.isEmpty());
        if (list.getRowHeight() != (folderView ? 28 : 36)) list.setRowHeight (folderView ? 28 : 36);
        empty.setText (all.empty() ? "No presets yet" : shown.empty() ? "No matches" : juce::String(), juce::dontSendNotification);
        if (all.size() > 0 && tagBar.tags.isEmpty()) search.setTooltip ("Right-click a preset to tag it");
        list.updateContent();
        bool any = false;
        for (auto& e : shown) any |= ! e.isFolder && keep.count (e.file.getFullPathName()) > 0;
        if (any)
        {
            juce::SparseSet<int> rows;      // all at once: selecting rows one by one is slow with thousands
            for (int i = 0; i < (int) shown.size(); ++i)
                if (! shown[(size_t) i].isFolder && keep.count (shown[(size_t) i].file.getFullPathName())) rows.addRange ({ i, i + 1 });
            quiet = true;
            list.setSelectedRows (rows, juce::dontSendNotification);
            quiet = false;
        }
        else selectCurrent (scrollToCurrent);
        list.repaint();
    }

    // The presets selected in the list (several with Shift / Cmd-click).
    std::vector<PresetLibrary::Entry> selectedEntries() const
    {
        std::vector<PresetLibrary::Entry> out;
        const auto rows = list.getSelectedRows();
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i] >= 0 && rows[i] < (int) shown.size() && ! shown[(size_t) rows[i]].isFolder) out.push_back (shown[(size_t) rows[i]]);
        return out;
    }

    void selectAllShown()
    {
        juce::SparseSet<int> rows;
        for (int i = 0; i < (int) shown.size(); ++i) if (! shown[(size_t) i].isFolder) rows.addRange ({ i, i + 1 });
        quiet = true;
        list.setSelectedRows (rows, juce::dontSendNotification);
        quiet = false;
        rememberSelection();
    }

    void rememberSelection()
    {
        keep.clear();
        for (auto& e : selectedEntries()) keep.insert (e.file.getFullPathName());
    }

    // Adds a tag to these presets, or removes it if they all have it already.
    void toggleTagOn (const std::vector<PresetLibrary::Entry>& es, const juce::String& tag)
    {
        bool allHave = true;
        juce::Array<juce::File> files;
        for (auto& e : es) { allHave &= e.hasTag (tag); files.add (e.file); }
        lib.changeTags (files, tag, ! allHave);
        tagsChanged();
    }

    void selectCurrent (bool scroll = true)
    {
        const auto cur = proc.getKitFile();
        quiet = true;
        list.deselectAllRows();
        for (int i = 0; i < (int) shown.size(); ++i)
            if (! shown[(size_t) i].isFolder && shown[(size_t) i].file == cur) { list.selectRow (i, ! scroll); if (scroll) list.scrollToEnsureRowIsOnscreen (i); }
        quiet = false;
    }

    // Next / previous preset for the current mode (used by the arrows in the top bar).
    juce::File step (int dir)
    {
        keep.clear();
        if (all.empty()) all = lib.entries();
        std::vector<juce::File> files;
        const int want = proc.getMode() == SamplerProcessor::drum ? PresetLibrary::drum : PresetLibrary::keys;
        for (auto& e : all) if (e.exists && (e.kind == want || e.kind == PresetLibrary::unknown)) files.push_back (e.file);
        if (files.empty()) return {};
        int i = -1;
        for (int k = 0; k < (int) files.size(); ++k) if (files[(size_t) k] == proc.getKitFile()) i = k;
        i = i < 0 ? (dir > 0 ? 0 : (int) files.size() - 1) : (i + dir + (int) files.size()) % (int) files.size();
        return files[(size_t) i];
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (getLocalBounds().removeFromRight (6));
        g.setColour (Theme::panel);
        g.fillRect (getLocalBounds().withTrimmedRight (6));
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedRight (6).reduced (12, 10);
        auto head = r.removeFromTop (24);
        closeBtn.setBounds (head.removeFromRight (24).translated (4, 0));
        head.removeFromRight (8);
        folderViewBtn.setBounds (head.removeFromRight (62));
        listViewBtn.setBounds (head.removeFromRight (46));
        title.setBounds (head);
        r.removeFromTop (6);
        search.setBounds (r.removeFromTop (30));
        r.removeFromTop (8);
        const int maxH = maxTagRows * 28 - 4;
        int th = tagBar.heightFor (r.getWidth());
        const bool scrolls = th > maxH;
        if (scrolls) th = tagBar.heightFor (r.getWidth() - 10);    // leave room for the scroll bar
        const int visible = juce::jmin (th, maxH);
        tagView.setBounds (r.removeFromTop (visible));
        tagBar.setBounds (0, tagBar.getY(), scrolls ? r.getWidth() - 10 : r.getWidth(), th);
        if (th > 0) r.removeFromTop (8);
        auto bottom = r.removeFromBottom (30);
        addFolderBtn.setBounds (bottom.removeFromLeft (110));
        bottom.removeFromLeft (6);
        foldersBtn.setBounds (bottom.removeFromLeft (80));
        r.removeFromBottom (6);
        allKinds.setBounds (r.removeFromBottom (24));
        r.removeFromBottom (6);
        list.setBounds (r);
        empty.setBounds (r);
    }

    std::vector<PresetLibrary::Entry> shown, all, matches;   // shown: the rows (with folder rows in folder view); matches: the presets
    std::set<juce::String> keep;          // the selection, kept across refreshes
    juce::ThreadPool pool { 1 };          // folder scans and searches, off the UI thread
    std::shared_ptr<std::atomic<bool>> cancelScan = std::make_shared<std::atomic<bool>> (false);
    int scanGen = 0, pending = 0;
    bool scanning = false;
    juce::TextButton listViewBtn { "List" }, folderViewBtn { "Folders" };
    bool folderView = false;
    std::set<juce::String> collapsed;     // folder view: closed folders (full paths)
    juce::File lastKit;

    void setFolderView (bool f)
    {
        folderView = f;
        listViewBtn.setToggleState (! f, juce::dontSendNotification);
        folderViewBtn.setToggleState (f, juce::dontSendNotification);
        lib.setSetting ("view", f ? "folders" : "list");
        filter();
    }

    void toggleFolder (juce::File dir)
    {
        const auto k = dir.getFullPathName();
        if (! collapsed.erase (k)) collapsed.insert (k);
        saveCollapsed();
        const int y = list.getViewport()->getViewPositionY();    // the list stays where it is
        filter (false);
        list.getViewport()->setViewPosition (0, y);
    }

    void saveCollapsed()
    {
        juce::StringArray a;
        for (auto& c : collapsed) a.add (c);
        lib.setSetting ("closedFolders", a.joinIntoString ("\n"));
    }

    // Folder view rows: the folders that hold these presets, nested; a chain of folders with nothing else in it
    // is one row ("Pack/SFZ"), and the folders above everything are left out.
    std::vector<PresetLibrary::Entry> folderRows (const std::vector<PresetLibrary::Entry>& es, bool openAll) const
    {
        struct Node { juce::File dir; std::map<juce::String, std::unique_ptr<Node>> kids; std::vector<const PresetLibrary::Entry*> presets; };
        Node root;
        for (auto& e : es)
        {
            juce::Array<juce::File> chain;
            for (auto d = e.file.getParentDirectory();; d = d.getParentDirectory())
            {
                chain.insert (0, d);
                if (d.getParentDirectory() == d) break;
            }
            Node* n = &root;
            for (auto& d : chain)
            {
                auto& k = n->kids[d.getFullPathName()];
                if (k == nullptr) { k = std::make_unique<Node>(); k->dir = d; }
                n = k.get();
            }
            n->presets.push_back (&e);
        }
        const Node* top = &root;
        // leave out the folders above everything, but keep the last one that holds presets or several folders
        while (top->presets.empty() && top->kids.size() == 1)
        {
            const Node* kid = top->kids.begin()->second.get();
            if (! (kid->presets.empty() && kid->kids.size() == 1)) break;
            top = kid;
        }

        std::function<int (const Node*)> countOf = [&] (const Node* n)
        {
            int c = (int) n->presets.size();
            for (auto& [k, kid] : n->kids) c += countOf (kid.get());
            return c;
        };
        std::vector<PresetLibrary::Entry> rows;
        std::function<void (const Node*, int)> emit = [&] (const Node* n, int depth)
        {
            std::vector<const Node*> kids;
            for (auto& [k, kid] : n->kids) kids.push_back (kid.get());
            std::sort (kids.begin(), kids.end(), [] (const Node* a, const Node* b) { return a->dir.getFileName().compareNatural (b->dir.getFileName()) < 0; });
            for (auto* kid : kids)
            {
                const Node* c = kid;
                juce::String label = c->dir.getFileName();
                while (c->presets.empty() && c->kids.size() == 1) { c = c->kids.begin()->second.get(); label << "/" << c->dir.getFileName(); }
                PresetLibrary::Entry f;
                f.isFolder = true; f.file = c->dir; f.label = label; f.depth = depth; f.count = countOf (c);
                rows.push_back (f);
                if (openAll || ! collapsed.count (c->dir.getFullPathName())) emit (c, depth + 1);
            }
            auto ps = n->presets;
            std::sort (ps.begin(), ps.end(), [] (auto* a, auto* b) { return PresetLibrary::sortsBefore (*a, *b); });
            for (auto* p : ps) { auto e = *p; e.depth = depth; rows.push_back (e); }
        };
        emit (top, 0);
        return rows;
    }

    // The presets inside a folder (and its subfolders), among those shown.
    std::vector<PresetLibrary::Entry> presetsIn (const juce::File& dir) const
    {
        std::vector<PresetLibrary::Entry> out;
        for (auto& e : matches) if (e.file.isAChildOf (dir)) out.push_back (e);
        return out;
    }

    void selectFolder (juce::File dir)    // a copy: filter() rebuilds the rows it may come from
    {
        bool changed = false;
        for (auto it = collapsed.begin(); it != collapsed.end();)
            if (*it == dir.getFullPathName() || juce::File (*it).isAChildOf (dir)) { it = collapsed.erase (it); changed = true; } else ++it;
        if (changed) { saveCollapsed(); filter(); }
        juce::SparseSet<int> rows;
        for (int i = 0; i < (int) shown.size(); ++i)
            if (! shown[(size_t) i].isFolder && shown[(size_t) i].file.isAChildOf (dir)) rows.addRange ({ i, i + 1 });
        quiet = true;
        list.setSelectedRows (rows, juce::dontSendNotification);
        quiet = false;
        rememberSelection();
    }

    // Right-click on a folder row.
    void folderMenu (const PresetLibrary::Entry& folder)
    {
        const auto inside = presetsIn (folder.file);
        const auto all = lib.allTags();
        juce::PopupMenu m, tags;
        m.addSectionHeader (folder.label + "  (" + juce::String ((int) inside.size()) + ")");
        for (int i = 0; i < all.size(); ++i)
        {
            int have = 0;
            for (auto& t : inside) have += t.hasTag (all[i]) ? 1 : 0;
            tags.addItem (100 + i, all[i] + (have > 0 && have < (int) inside.size() ? "  (" + juce::String (have) + ")" : juce::String()),
                          true, have == (int) inside.size() && have > 0);
        }
        if (! all.isEmpty()) tags.addSeparator();
        tags.addItem (3, "New tag...");
        tags.addItem (4, "Remove all tags");
        m.addSubMenu ("Tags (all " + juce::String ((int) inside.size()) + ")", tags, ! inside.empty());
        m.addItem (1, "Select all in folder", ! inside.empty());
        {
            // kit or instrument for everything inside (ticked: what they all are)
            bool allKit = ! inside.empty(), allKeys = ! inside.empty(), anySet = false;
            for (auto& t : inside) { allKit &= t.kind == PresetLibrary::drum; allKeys &= t.kind == PresetLibrary::keys; anySet |= t.kindSet; }
            m.addSeparator();
            m.addItem (10, "Treat all as kits", ! inside.empty(), allKit);
            m.addItem (11, "Treat all as instruments", ! inside.empty(), allKeys);
            if (anySet) m.addItem (12, "Detect all automatically");
        }
        m.addSeparator();
        m.addItem (5, "Expand all");
        m.addItem (6, "Collapse all");
        m.addItem (7, "Show in Finder");
        m.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<PresetPanel> (this), folder, inside, all] (int r)
        {
            if (safe == nullptr) return;
            juce::Array<juce::File> files;
            for (auto& t : inside) files.add (t.file);
            if (r == 1) safe->selectFolder (folder.file);
            if (r == 3) safe->askForTag ("New tag for " + juce::String (files.size()) + " presets", {}, {}, [safe, files] (const juce::String& t)
                        { if (safe != nullptr) { safe->lib.changeTags (files, t, true); safe->tagsChanged(); } });
            if (r == 4) { safe->lib.changeTags (files, {}, false); safe->tagsChanged(); }
            if (r == 5) { safe->collapsed.clear(); safe->saveCollapsed(); safe->filter(); }
            if (r == 6)
            {
                for (auto& e : safe->folderRows (safe->matches, true)) if (e.isFolder) safe->collapsed.insert (e.file.getFullPathName());
                safe->saveCollapsed(); safe->filter();
            }
            if (r == 7) folder.file.revealToUser();
            if (r >= 10 && r <= 12) safe->treatAs (files, r == 10 ? PresetLibrary::drum : r == 11 ? PresetLibrary::keys : PresetLibrary::unknown);
            if (r >= 100 && r - 100 < all.size()) safe->toggleTagOn (inside, all[r - 100]);
        });
    }

    void open (int row)
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto e = shown[(size_t) row];
        if (e.isFolder) { toggleFolder (e.file); return; }
        if (! e.exists) { locate (e.file); return; }
        if (e.file != proc.getKitFile()) loadLater (e.file);
    }
    TagBar tagBar;
    juce::Viewport tagView;
    static constexpr int maxTagRows = 3;
    juce::TextEditor search;
    juce::ListBox list;
    juce::ToggleButton allKinds;

private:
    int getNumRows() override { return (int) shown.size(); }

public:
    // How a row's name and tags share `avail` pixels: the tags get what they need, up to about half
    // (more if the name is short); the name gets the rest, at least 70 px; tags that don't fit become "+N".
    struct RowLayout { int nameW = 0, shown = 0, hidden = 0; };
    static RowLayout layoutRow (const PresetLibrary::Entry& e, int avail, const juce::Font& nameFont)
    {
        RowLayout r;
        const int fullName = juce::GlyphArrangement::getStringWidthInt (nameFont, e.name()) + 4;
        if (e.tags.isEmpty()) { r.nameW = juce::jmax (0, juce::jmin (fullName, avail)); return r; }
        const auto tf = Theme::font (11);
        std::vector<int> tw;
        int total = 0;
        for (auto& t : e.tags) { tw.push_back (juce::GlyphArrangement::getStringWidthInt (tf, t) + 12 + 5); total += tw.back(); }
        const int forTags = juce::jmin (total, juce::jmax ((int) (avail * 0.55f), avail - fullName - 8));
        r.nameW = juce::jmax (juce::jmin (70, fullName), juce::jmin (fullName, avail - forTags - 8));
        int room = avail - r.nameW - 8, used = 0;
        for (size_t i = 0; i < tw.size(); ++i)
        {
            const bool last = i + 1 == tw.size();
            if (used + tw[i] + (last ? 0 : 31) > room && ! (last && used + tw[i] <= room)) break;
            used += tw[i];
            ++r.shown;
        }
        r.hidden = e.tags.size() - r.shown;
        return r;
    }

    juce::String getTooltipForRow (int row) override
    {
        if (row < 0 || row >= (int) shown.size()) return {};
        const auto& e = shown[(size_t) row];
        if (e.isFolder) return e.file.getFullPathName();
        return e.name() + (e.tags.isEmpty() ? juce::String() : "\n" + e.tags.joinIntoString (", "));
    }

private:
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        auto& e = shown[(size_t) row];
        if (e.isFolder)
        {
            g.setColour (selected ? Theme::accent.withAlpha (0.18f) : juce::Colour (0xff26262b));
            g.fillRect (0, 0, w, h);
            const int x = 8 + e.depth * 16;
            const bool open = ! collapsed.count (e.file.getFullPathName()) || search.getText().trim().isNotEmpty() || ! tagBar.active.isEmpty();
            juce::Path tri;
            const float cx = (float) x + 5, cy = (float) h / 2;
            if (open) tri.addTriangle (cx - 4, cy - 2, cx + 4, cy - 2, cx, cy + 3);
            else tri.addTriangle (cx - 2, cy - 4, cx - 2, cy + 4, cx + 3, cy);
            g.setColour (Theme::dim);
            g.fillPath (tri);
            // a folder icon (open when the folder is), so folders read differently from presets
            {
                const float fx = (float) x + 15, fy = (float) h / 2 - 6, fw = 16, fh = 12;
                const auto folderCol = juce::Colour (0xffd9a441);
                juce::Path back;
                back.startNewSubPath (fx, fy + 1);
                back.lineTo (fx + 5.5f, fy + 1); back.lineTo (fx + 7, fy + 2.5f); back.lineTo (fx + fw, fy + 2.5f);
                back.lineTo (fx + fw, fy + fh); back.lineTo (fx, fy + fh); back.closeSubPath();
                g.setColour (folderCol.withAlpha (0.55f)); g.fillPath (back);
                juce::Path front;
                if (open)
                {
                    front.startNewSubPath (fx + 2.5f, fy + 5); front.lineTo (fx + fw + 1.5f, fy + 5);
                    front.lineTo (fx + fw - 1, fy + fh); front.lineTo (fx, fy + fh); front.closeSubPath();
                }
                else front.addRectangle (fx, fy + 4, fw, fh - 4);
                g.setColour (folderCol); g.fillPath (front);
            }
            g.setColour (Theme::text);
            g.setFont (Theme::font (13, true));
            g.drawText (e.label, x + 38, 0, w - x - 80, h, juce::Justification::centredLeft);
            g.setColour (Theme::dim);
            g.setFont (Theme::font (11));
            g.drawText (juce::String (e.count), w - 50, 0, 40, h, juce::Justification::centredRight);
            g.setColour (juce::Colour (0xff222226));
            g.fillRect (0, h - 1, w, 1);
            return;
        }
        const int x0 = folderView ? 8 + e.depth * 16 + 15 : 10;
        const int y0 = folderView ? (h - 18) / 2 : 3;
        if (selected) { g.setColour (Theme::accent.withAlpha (0.25f)); g.fillRect (0, 0, w, h); }
        const bool other = e.kind != PresetLibrary::unknown && e.kind != (proc.getMode() == SamplerProcessor::drum ? PresetLibrary::drum : PresetLibrary::keys);
        g.setColour (! e.exists ? Theme::dim.withAlpha (0.6f) : selected ? Theme::accent : Theme::text);
        g.setFont (Theme::font (14, selected));
        // the name and its tags share the row: tags get up to about half of it, the name is shortened ("...") to fit
        const bool badge = other || ! e.exists;
        const auto lay = layoutRow (e, w - (badge ? 74 : 10) - x0, g.getCurrentFont());
        g.drawText (e.name(), x0, y0, lay.nameW, 18, juce::Justification::centredLeft, true);
        if (lay.shown > 0 || lay.hidden > 0)   // coloured tag pills after the name; "+N" for those that don't fit
        {
            const auto f = Theme::font (11);
            g.setFont (f);
            float x = (float) (x0 + lay.nameW + 8);
            for (int i = 0; i < lay.shown; ++i)
            {
                const auto& t = e.tags[i];
                const float tw = (float) juce::GlyphArrangement::getStringWidthInt (f, t) + 12;
                const auto col = tagBar.colourOf (t);
                juce::Rectangle<float> pill (x, (float) y0 + 2, tw, 15);
                g.setColour (col.withAlpha (0.18f)); g.fillRoundedRectangle (pill, 7.5f);
                g.setColour (col); g.drawText (t, pill, juce::Justification::centred);
                x += tw + 5;
            }
            if (lay.hidden > 0)
            {
                juce::Rectangle<float> pill (x, (float) y0 + 2, 26, 15);
                g.setColour (Theme::dim.withAlpha (0.25f)); g.fillRoundedRectangle (pill, 7.5f);
                g.setColour (Theme::text); g.drawText ("+" + juce::String (lay.hidden), pill, juce::Justification::centred);
            }
        }
        if (! folderView)
        {
            g.setColour (Theme::dim.withAlpha (e.exists ? 0.9f : 0.5f));
            g.setFont (Theme::font (11));
            g.drawText (e.exists ? e.file.getParentDirectory().getFullPathName() : "Double-click to locate: " + e.file.getFullPathName(),
                        x0, 20, w - 20, 14, juce::Justification::centredLeft);
        }
        if (other || ! e.exists)
        {
            g.setFont (Theme::font (10, true));
            g.setColour (e.exists ? Theme::dim : Theme::missing);
            g.drawText (! e.exists ? "MISSING" : e.kind == PresetLibrary::drum ? "KIT" : "KEYS", w - 70, y0, 60, 18, juce::Justification::centredRight);
        }
        g.setColour (juce::Colour (0xff222226));
        g.fillRect (0, h - 1, w, 1);
    }

    void selectedRowsChanged (int row) override
    {
        juce::ignoreUnused (row);
        if (! quiet) rememberSelection();     // selecting never loads: double-click or Return does
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { open (row); }
    void returnKeyPressed (int row) override { open (row); }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        auto entry = shown[(size_t) row];
        if (e.mods.isPopupMenu() && entry.isFolder) { folderMenu (entry); return; }
        if (e.mods.isPopupMenu())
        {
            // the selected presets if this one is among them, else just this one
            std::vector<PresetLibrary::Entry> targets;
            if (list.isRowSelected (row)) targets = selectedEntries();
            if (targets.empty()) targets = { entry };
            const bool many = targets.size() > 1;

            juce::PopupMenu m, tags;
            if (many) m.addSectionHeader (juce::String ((int) targets.size()) + " presets");
            const auto all = lib.allTags();
            for (int i = 0; i < all.size(); ++i)
            {
                int have = 0;
                for (auto& t : targets) have += t.hasTag (all[i]) ? 1 : 0;
                tags.addItem (100 + i, all[i] + (have > 0 && have < (int) targets.size() ? "  (" + juce::String (have) + ")" : juce::String()),
                              true, have == (int) targets.size());
            }
            if (! all.isEmpty()) tags.addSeparator();
            tags.addItem (3, "New tag...");
            bool anyTags = false;
            for (auto& t : targets) anyTags |= ! t.tags.isEmpty();
            tags.addItem (4, "Remove all tags", anyTags);
            if (! many && entry.exists) m.addItem (9, "Load", entry.file != proc.getKitFile());
            m.addSubMenu (many ? "Tags (all " + juce::String ((int) targets.size()) + ")" : juce::String ("Tags"), tags);
            m.addItem (8, "Select all shown", shown.size() > 1);
            {
                // kit or instrument, when the guess is wrong (ticked: what they all are)
                bool allKit = true, allKeys = true, anySet = false;
                for (auto& t : targets) { allKit &= t.kind == PresetLibrary::drum; allKeys &= t.kind == PresetLibrary::keys; anySet |= t.kindSet; }
                m.addSeparator();
                m.addItem (10, many ? "Treat all as kits" : "Treat as kit", true, allKit);
                m.addItem (11, many ? "Treat all as instruments" : "Treat as instrument", true, allKeys);
                if (anySet) m.addItem (12, many ? "Detect all automatically" : "Detect automatically");
            }
            m.addSeparator();
            if (! many && ! entry.exists)
            {
                m.addItem (6, "Locate...");
                m.addItem (7, "Find missing presets in a folder...");
                m.addSeparator();
            }
            bool removable = false;
            for (auto& t : targets) removable |= ! t.inFolder;
            if (! many)
            {
                m.addItem (5, "Rename...", entry.exists);
                m.addItem (1, "Show in Finder", entry.exists);
            }
            m.addItem (2, ! removable ? "Remove from list (in a watched folder)" : many ? "Remove from list" : "Remove from list", removable);
            m.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<PresetPanel> (this), entry, all, targets] (int r)
            {
                if (safe == nullptr) return;
                juce::Array<juce::File> files;
                for (auto& t : targets) files.add (t.file);
                if (r == 1) entry.file.revealToUser();
                if (r == 2) { for (auto& t : targets) if (! t.inFolder) safe->lib.removeFile (t.file); safe->refresh(); }
                if (r == 3) safe->askForTag (targets.size() > 1 ? "New tag for " + juce::String ((int) targets.size()) + " presets" : juce::String ("New tag"), {}, {},
                                             [safe, files] (const juce::String& t)
                            { if (safe != nullptr) { safe->lib.changeTags (files, t, true); safe->tagsChanged(); } });
                if (r == 4) { safe->lib.changeTags (files, {}, false); safe->tagsChanged(); }
                if (r == 5) safe->askForRename (entry);
                if (r == 6) safe->locate (entry.file);
                if (r == 7) safe->searchForMissing();
                if (r == 8) safe->selectAllShown();
                if (r == 9) { if (entry.exists) safe->loadLater (entry.file); else safe->locate (entry.file); }
                if (r >= 10 && r <= 12) safe->treatAs (files, r == 10 ? PresetLibrary::drum : r == 11 ? PresetLibrary::keys : PresetLibrary::unknown);
                if (r >= 100 && r - 100 < all.size()) safe->toggleTagOn (targets, all[r - 100]);
            });
            return;
        }
        const auto mods = e.mods;
        if (mods.isShiftDown() || mods.isCommandDown()) return;                                // picking several
        if (entry.isFolder && ! mods.isShiftDown() && ! mods.isCommandDown()) toggleFolder (entry.file);
    }

public:
    // Right-click > Treat as kit / instrument / Detect automatically
    void treatAs (const juce::Array<juce::File>& files, int kind)
    {
        lib.setKind (files, kind);
        const int n = files.size();
        const bool d = proc.getMode() == SamplerProcessor::drum;
        // the list changes straight away (no rescan): presets now of the other kind leave it
        std::set<juce::String> paths;
        for (auto& f : files) paths.insert (f.getFullPathName());
        for (auto& e : all)
            if (paths.count (e.file.getFullPathName()))
            {
                e.kindSet = kind != PresetLibrary::unknown;
                e.kind = kind != PresetLibrary::unknown ? kind : e.exists ? PresetLibrary::detectKind (e.file) : PresetLibrary::unknown;
            }
        PresetLibrary::rememberEntries (lib.cacheFile(), all);
        const int y = list.getViewport()->getViewPositionY();
        filter (false);
        list.getViewport()->setViewPosition (0, y);
        if (onStatus == nullptr) return;
        const auto what = n == 1 ? files[0].getFileNameWithoutExtension() : juce::String (n) + " presets";
        if (kind == PresetLibrary::unknown) { onStatus (what + ": detected automatically"); return; }
        const bool other = (kind == PresetLibrary::drum) != d && ! allKinds.getToggleState();
        onStatus (what + (kind == PresetLibrary::drum ? ": kit" : ": instrument")
                  + (other ? juce::String (d ? " (in EDP Sampler's list)" : " (in EDP Drum Rack's list)") : juce::String()));
    }

    // After Add folder: say what was found (in every subfolder), and show the other kind if that's all there is.
    void folderAdded (const juce::File& dir)
    {
        lib.addFolder (dir);
        refresh ([this, dir]
        {
            int kits = 0, instruments = 0, other = 0;
            for (auto& e : all)
                if (e.file.isAChildOf (dir))
                    (e.kind == PresetLibrary::drum ? kits : e.kind == PresetLibrary::keys ? instruments : other)++;
            const bool d = proc.getMode() == SamplerProcessor::drum;
            if ((d ? kits : instruments) == 0 && (d ? instruments : kits) > 0) { allKinds.setToggleState (true, juce::dontSendNotification); filter(); }
            auto count = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
            juce::StringArray parts;
            if (instruments > 0) parts.add (count (instruments, "instrument", "instruments"));
            if (kits > 0) parts.add (count (kits, "kit", "kits"));
            if (other > 0) parts.add (count (other, "other", "other"));
            if (onStatus) onStatus ("Added " + dir.getFileName() + ": " + (parts.isEmpty() ? juce::String ("no .sfz files") : parts.joinIntoString (", ")));
        });
    }

    // Point a missing preset at its file; other missing presets in that folder are found too.
    void locate (const juce::File& missing)
    {
        auto start = missing.getParentDirectory();
        while (! start.isDirectory() && start.getParentDirectory() != start) start = start.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Where is " + missing.getFileName() + "?", start, "*.sfz;*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<PresetPanel> (this), missing] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safe == nullptr || ! f.existsAsFile()) return;
            safe->relinked ({ { missing, f } }, f.getParentDirectory());
        });
    }

    // Choose a folder; every missing preset in it (or its subfolders) is found by name.
    void searchForMissing()
    {
        chooser = std::make_unique<juce::FileChooser> ("Find missing presets in a folder", proc.getKitFile().getParentDirectory());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<PresetPanel> (this)] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().isDirectory()) safe->relinked ({}, fc.getResult());
        });
    }

    // After locating: move the entries, look for the rest in `dir`, follow the loaded kit, report.
    void relinked (std::vector<std::pair<juce::File, juce::File>> moves, const juce::File& dir)
    {
        lib.relocateMany (moves);
        if (onStatus) onStatus ("Searching " + dir.getFileName() + "...");
        ++pending;
        pool.addJob ([missing = lib.missingFiles(), dir, cancel = cancelScan, safe = juce::Component::SafePointer<PresetPanel> (this), moves]
        {
            auto found = PresetLibrary::findMatches (missing, dir, cancel.get());
            if (cancel->load()) return;
            juce::MessageManager::callAsync ([safe, found, moves, dir]() mutable
            {
                if (safe == nullptr) return;
                --safe->pending;
                safe->lib.relocateMany (found);
                moves.insert (moves.end(), found.begin(), found.end());
                safe->finishRelink (moves, dir);
            });
        });
    }

    void finishRelink (const std::vector<std::pair<juce::File, juce::File>>& moves, const juce::File& dir)
    {
        for (auto& [from, to] : moves) proc.presetRenamed (from, to);
        const int left = lib.missingFiles().size();
        if (! moves.empty()) { keep.clear(); keep.insert (moves.front().second.getFullPathName()); }
        refresh ([this, moves, left, dir]
        {
            if (onRenamed) onRenamed();
            juce::String msg = moves.empty() ? juce::String ("No missing presets found in ") + dir.getFileName()
                                             : "Found " + juce::String ((int) moves.size()) + " missing preset" + (moves.size() == 1 ? "" : "s");
            if (left > 0) msg << " (" << left << " still missing)";
            if (onStatus) onStatus (msg);
        });
    }

private:
    // Right-click on a tag button: rename or delete it everywhere.
    void tagMenu (const juce::String& tag)
    {
        juce::PopupMenu m;
        m.addSectionHeader (tag);
        juce::PopupMenu colours;
        const auto current = tagBar.colourOf (tag);
        const auto& pal = PresetLibrary::palette();
        bool inPalette = false;
        for (int i = 0; i < (int) pal.size(); ++i)
        {
            const juce::Colour c (pal[(size_t) i].argb);
            colours.addColouredItem (300 + i, pal[(size_t) i].name, c, true, c == current);
            inPalette |= c == current;
        }
        colours.addSeparator();
        colours.addColouredItem (3, "Custom...", inPalette ? Theme::text : current, true, ! inPalette);
        m.addSubMenu ("Colour", colours);
        m.addItem (1, "Rename tag...");
        m.addItem (2, "Delete tag (from every preset)");
        m.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<PresetPanel> (this), tag] (int r)
        {
            if (safe == nullptr) return;
            if (r >= 300 && r - 300 < (int) PresetLibrary::palette().size())
            {
                safe->lib.setTagColour (tag, juce::Colour (PresetLibrary::palette()[(size_t) (r - 300)].argb));
                safe->tagsChanged();
            }
            if (r == 2) { safe->lib.renameTag (tag, {}); safe->tagsChanged(); }
            if (r == 3) safe->pickColour (tag);
            if (r == 1) safe->askForTag ("Rename tag", "New name for \"" + tag + "\":", tag, [safe, tag] (const juce::String& t)
                        { if (safe != nullptr && PresetLibrary::cleanTag (t).isNotEmpty()) { safe->lib.renameTag (tag, t); safe->tagsChanged(); } });
        });
    }

public:
    // The full colour picker for a tag, beside its button.
    void pickColour (const juce::String& tag)
    {
        auto* top = getParentComponent() != nullptr ? getParentComponent() : getTopLevelComponent();
        const auto key = tag.toLowerCase();
        auto sp = juce::Component::SafePointer<PresetPanel> (this);
        auto picker = std::make_unique<TagColourPicker> (tagBar.colourOf (tag),
            [sp, key] (juce::Colour c)   // live: just redraw
            {
                if (sp == nullptr) return;
                sp->tagBar.colours[key] = c;
                sp->tagBar.repaint(); sp->list.repaint();
            },
            [sp, tag] (juce::Colour c)   // closed: save
            {
                if (sp == nullptr) return;
                sp->lib.setTagColour (tag, c);
                juce::MessageManager::callAsync ([sp] { if (sp != nullptr) sp->tagsChanged(); });
            });
        colourPicker = picker.get();
        tagView.setViewPosition (0, juce::jmax (0, tagBar.chipBounds (tag).getY() - 2));
        juce::CallOutBox::launchAsynchronously (std::move (picker), top->getLocalArea (&tagBar, tagBar.chipBounds (tag)), top);
    }
    juce::Component::SafePointer<juce::Component> colourPicker;   // for tests

    // Rename a preset: the file on disk is renamed too, keeping its tags and its place in the list.
    // Uses the system's save panel: typing there works normally in every host (REAPER keeps the space bar
    // for play/stop in some plugin windows). The preset stays in its own folder, since its samples are found from there.
    void askForRename (const PresetLibrary::Entry& entry)
    {
        chooser = std::make_unique<juce::FileChooser> ("Rename \"" + entry.name() + "\"", entry.file.getSiblingFile (entry.name() + ".sfz"), "*.sfz");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<PresetPanel> (this), f = entry.file] (const juce::FileChooser& fc)
        {
            const auto target = fc.getResult();
            if (safe == nullptr || target == juce::File()) return;
            auto name = target.getFileName();
            for (auto ext : { ".sfz.txt", ".sfz", ".txt" })
                if (name.endsWithIgnoreCase (ext)) { name = name.dropLastCharacters ((int) strlen (ext)); break; }
            const bool otherFolder = target.getParentDirectory() != f.getParentDirectory();
            if (safe->renamePreset (f, name) && otherFolder)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Renamed in its own folder",
                    "To move it, load it and use Save...", {}, safe.getComponent());
        });
    }

    bool renamePreset (const juce::File& f, const juce::String& newName)
    {
        juce::File to;
        const auto err = lib.rename (f, newName, to);
        if (err.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't rename", err, {}, this);
            return false;
        }
        proc.presetRenamed (f, to);
        keep.clear();
        keep.insert (to.getFullPathName());
        refresh();
        if (onRenamed) onRenamed();
        return true;
    }

    // A small box asking for a tag name.
    void askForTag (const juce::String& title, const juce::String& message, const juce::String& initial, std::function<void (const juce::String&)> done)
    {
        askForName (title, message, initial, [done] (const juce::String& t) { if (PresetLibrary::cleanTag (t).isNotEmpty()) done (t); });
    }

    void askForName (const juce::String& title, const juce::String&, const juce::String& initial, std::function<void (const juce::String&)> done)
    {
        auto* top = getParentComponent() != nullptr ? getParentComponent() : getTopLevelComponent();   // scaled with the plugin
        prompt = std::make_unique<NamePrompt> (title, initial, std::move (done));
        prompt->onClosed = [safe = juce::Component::SafePointer<PresetPanel> (this)] { if (safe != nullptr) safe->prompt.reset(); };
        top->addAndMakeVisible (*prompt);
        prompt->setBounds (top->getLocalBounds());
        prompt->box.focus();
    }

    std::unique_ptr<NamePrompt> prompt;

private:
    // The list mustn't be rebuilt while it's still handling the click, so loading waits a moment.
    void loadLater (const juce::File& f)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PresetPanel> (this), f]
        {
            if (safe != nullptr && f != safe->proc.getKitFile()) safe->onLoad (f);
        });
    }

    PresetLibrary& lib;
    SamplerProcessor& proc;
    std::function<void (const juce::File&)> onLoad;
    juce::Label title, empty;
    juce::TextButton addFolderBtn { "Add folder..." }, foldersBtn { "Folders" };
    std::unique_ptr<juce::FileChooser> chooser;
    bool quiet = false;
};
