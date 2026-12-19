# EDP Sampler

DISCLAIMER: THIS IS 100% VIBECODED WITH CLAUDE. DO WITH THAT INFORMATION WHAT YOU WILL :)

A sampler plugin (VST3 / AU / Standalone, built with JUCE 8) with two modes:

- **Drum**: up to 128 pads, one per MIDI note, like Ableton's Drum Rack. You see 16 at a time; the strip on the left shows all 128 (blue = sample, red = missing, orange = selected) and moves the view when you click or drag it. The mouse wheel over the pads scrolls too. Each pad has its own sample, volume, pan, tuning, velocity amount, start/end markers, envelope, filter, one-shot or gate, choke group and reverse. The 16 pads on C1-D#2 (MIDI 36-51, marked "auto") are DAW parameters you can automate; the settings of all other pads are saved with the project but aren't automatable.
- **Keys**: a multisampled instrument. Samples are mapped to key ranges and velocity ranges, like the Zone editor in Ableton's Sampler. Each zone has a root note, tuning, volume, pan, start offset, loop (Loop, or Hold loop: loops only while the key is held) and velocity crossfades. Instrument-wide volume, transpose, detune, velocity, bend range, envelope and filter can be automated. Sustain pedal and pitch bend work.

Kits and instruments are saved as **SFZ** files, a plain-text format many samplers read.

## Using it

- **Switch modes** with Drum / Keys at the top. Each mode keeps its own kit or instrument.
- **Drum**: drag audio files (or a folder) onto pads; dropping several fills the following pads, up to the last note. Click a pad to hear it. Right-click a pad to clear it.
- **Tabs (Drum)**: under the waveform, **Sound** has a pad's Sample, Envelope and Filter settings; **Loop** has its playback points and looping; **Scratch / Output** has Scratch and Output.
- **Window size**: drag the plugin's bottom-right corner to scale the whole interface (60% to 200%); it keeps its shape, and the size is saved with the project.
- **Loop indicator**: when a pad or zone loops, its waveform shows a band over the loop with its kind and crossfade ("Continuous loop | 50 ms crossfade"), and the crossfade as a ramp before the loop end. The white line shows where it's playing (Drum and Keys).
- **Keys: chains and the map**: like a drum pad's Selector, Keys mode has an instrument-wide **Selector** (0-127, in INSTRUMENT; automatable as "Keys Selector"), and every zone a **Chain** range: a zone plays when the note, the velocity and the Selector are all inside its ranges. **Selector CC** picks a MIDI controller that moves it (until the knob or automation moves again). **Velocity | Chain** under the map switches its vertical axis: drag zones' velocity ranges or their chain ranges (a white line shows the Selector). The zone map and keyboard sit at the bottom of the Keys page, under its settings. **Hide map** folds them away (the window shrinks; remembered with the project); the arrows next to the zone's name step through the zones. Chains are saved in .sfz files with `locc`/`hicc` on the Selector's CC (CC 102 if none), so other players switch them too.
- **Start, End, loops and crossfades (Drum and Keys alike)**: Start and End; Loop: **No loop**, **Continuous** (loops for as long as the note plays, release included) or **Sustain** (loops while the note is held, then plays on to End); Loop start and Loop end; and a loop **Crossfade** (ms) that blends the end of the loop into the audio just before its start, so loops that don't line up don't click (it needs that much audio before the loop start, and is at most the loop's length). Drum pads: knobs on the Loop tab, automatable on pads C1-D#2, and markers on the waveform (blue: the loop; switching a loop on uses the WAV's own loop points if it has them); with a loop on, releasing the note ends it even on One-Shot pads; loops play forwards only (not with Reverse). Keys zones: fields under the zone's waveform (in samples) and markers. Saved in .sfz files with the standard `offset`, `end`, `loop_mode`, `loop_start`, `loop_end` and `loop_crossfade`.
- **Outputs (Drum)**: the plugin has 17 stereo outputs (Main, Out 2 ... Out 17). Each pad's **Output** picks one; **Auto-assign** gives every pad with a sample its own, in note order; **All to Main** puts them back. **REAPER tracks** (REAPER, VST3 only), like Sitala: assigns outputs if none are, then makes a track for each output right under the sampler's track, named after its pad(s), receiving that output (audio only), and gives the sampler's track the channels it needs. It's one undo step; pressing it again renames those tracks instead of making new ones; inside a folder, the new tracks stay in it. Pads on an output the host doesn't provide play through Main. Saved in .sfz files with the standard `output` opcode.
- **Scratch (Drum)**: each pad has a **Scratch** mode and a **Position** (0-100% of the part between Start and End; with Reverse on, 0% is the end). **Jump**: notes start at Position, and whenever Position changes the playhead jumps there (with a 3 ms crossfade) and keeps playing normally, for stutters and cue jumps. **Scrub**: the playhead follows Position like a hand on a record: moving it forward or back plays the sound at that speed (backwards plays reversed, faster is higher), holding it still is silent, and the note lasts while it's held (even on One-Shot pads). Automate Position (pads C1-D#2: "Pad C1 Position", "Pad C1 Scratch") or map a MIDI controller to it (right-click the knob); with Scratch on, drag on the waveform to scratch with the mouse. The white line on the waveform shows where the pad is playing. Saved in .sfz files as `edp_scratch` / `edp_pos`.
- **Layers and the Selector (Drum)**: a pad can hold several samples (up to 64 layers), like the chains of an Ableton Instrument Rack. Open **Layers** above the pad settings (or right-click a pad > **Add layers...**, or hold Cmd/Option while dropping files on a pad). Each pad has its own **Selector** (0-127): a layer plays when the Selector is inside the layer's range and the note's velocity is inside its velocity range. Drag the ends of a range or its middle; double-click for the full range. **Spread evenly** gives every layer an equal, separate part of the Selector. **When several match** chooses between playing them together, round robin and random. Each layer also has its own volume and tune, added to the pad's. The Selector is automatable on pads C1-D#2 ("Pad C1 Selector" etc.) and can be mapped to a MIDI controller like any pad knob (right-click it). The pad's other settings (envelope, filter, start/end...) apply to all its layers. Dropping a file on the waveform replaces only the layer shown there; dropping it on the pad replaces the whole pad. Layers are saved in .sfz files with standard opcodes (`locc`/`hiccN` on the CC that drives the Selector, CC 102 if none; `lovel`/`hivel`; `seq_length`/`seq_position` or `lorand`/`hirand`), so other SFZ players switch them too, and layered kits from elsewhere load with their layers.
- **MIDI mappings (Drum)**: right-click any pad knob to map a MIDI controller to it: **MIDI Learn** (then move a knob or wheel, or play a clip with CC / pitch bend), or pick **Pitch bend**, **Aftertouch** or a **CC** and a channel from the menu. MIDI clips can then drive pad settings, such as Transpose, Volume, Start or Frequency, on any of the 128 pads. Each mapping has a Min (the value at the controller's lowest position) and a Max (at its highest); edit them, the controller and the channel in **MIDI Map**. Changes reach notes that are already playing and are smoothed (~15 ms). A mapped knob's name turns blue and a blue dot shows where the controller has it; the knob itself keeps the pad's own value, which comes back if the mapping is removed. **Pitch bend per pad** maps pitch bend on channel 1 to the first pad shown, channel 2 to the second, and so on, so each pad can be bent on its own channel. Mappings are saved with the project and in kit files as `edp_mapN=` opcodes (other SFZ players ignore them). Kits from elsewhere that use the standard `pitch_onccN`, `volume_onccN`, `pan_onccN`, `cutoff_onccN` and `bend_up` / `bend_down` opcodes get matching mappings.
- **Keys**: drag samples (or a whole folder) onto the zone map. Root notes come from file names (`C3`, `F#2`, `Bb1`, or a MIDI number like `060`) and from root and loop data stored inside WAV files. Velocity layers come from words like `v1`/`v2`, `pp`/`mf`/`ff` or `soft`/`hard`. Key ranges are spread halfway between neighbouring roots.
  - Edit on the map: drag a zone to move it, drag its sides to change the key range, drag the top or bottom to change velocity, press Delete to remove it.
  - Or type values in the Zone panel. Note names use Ableton's convention (C3 = middle C) and you can type `F#2` or `54`.
  - Drag the markers on the waveform: white = start offset, orange = loop start and end.
  - Undo / Redo (or Cmd/Ctrl+Z, Shift+Cmd/Ctrl+Z), Auto-map, Duplicate, Delete.
- **Load...** or drag an `.sfz` (or `.sfz.txt`) anywhere on the window to open a kit (Drum) or an instrument (Keys).
- **Save...** writes an `.sfz` that points to your samples where they already are (paths relative to the `.sfz`). Nothing is copied.
- **Collect and save...** first copies every sample into a `<Name> Samples` folder next to the `.sfz`, then points the plugin at the copies. Each file is copied once, a different file with the same name gets ` 2`, and collecting again into the same place reuses what's there.
- **Presets**: the Presets button opens a list of your kits (Drum mode) or instruments (Keys mode). Every `.sfz` you load or save is added automatically, and **Add folder...** lists every `.sfz` (any capitalisation, `.sfz.txt` too) in a folder and all its subfolders at any depth, including files you add there later; it says how many kits and instruments it found, and if the folder only has the other kind it turns on "Show both kinds". Clicking (or the up/down keys) only selects a preset, so you can select and tag without loading; double-click or press Return to load it (or right-click > Load). Search by name, and step through them with the arrows next to the Presets button (those load). **List / Folders** at the top switches to a folder view: your presets in their folders, nested, with how many each holds; click a folder to open or close it (it's remembered), and right-click it to tag everything inside at once or select it all. Folders above all your presets are left out, and a chain of folders with nothing else in it shows as one row ("Pack/SFZ"). Right-click for Show in Finder or Remove from list. Files that were moved or deleted stay listed, marked missing. "Show both kinds" also lists instruments in Drum mode and kits in Keys mode. **Tags**: right-click a preset > Tags to tick existing tags or add a new one. To tag many at once, select several (Shift-click for a range, Cmd-click to add or remove one, or right-click > Select all shown, which works with a search or tag filter) and right-click > Tags: a tag they all have is removed from all of them, otherwise it's added to all of them; the number next to a tag shows how many of the selected presets have it. The tag buttons under the search box filter the list (pick several to see presets with all of them), and the search box matches tags too. Right-click a tag button to change its colour (one of ten, or Custom... for any colour), rename it, or delete it everywhere. Each tag gets its own colour automatically; one you pick by hand is remembered. Tag names can contain spaces (on macOS the name box is a native text field, since REAPER keeps the space bar from plugin text boxes). Tags are kept in the library, not written into your .sfz files. **Missing presets** (moved or deleted files) are marked MISSING: click one, or right-click > Locate..., to point it at its file; any other missing presets in that folder and its subfolders are found too, keeping their tags. Folders > Find missing presets in a folder... searches a folder for all of them. The red cross in the corner closes the panel. **Renaming**: right-click a preset > Rename... opens the system's save panel (so spaces can be typed in any host) and renames the .sfz file itself (in the same folder), keeping its tags and its place in the list; if it's the kit that's loaded, the plugin follows the new name. Samples aren't touched, so the kit still finds them. The list is shared by every copy of the plugin: it's kept in `~/Library/Application Support/EDP Sampler/Library.settings`.
- **Samples not where an .sfz says**: when a kit or instrument's paths don't lead to its samples (the .sfz was moved, or a pack's `..\..\` paths expect a different folder layout), the plugin looks nearby on its own: the same path from each folder above the .sfz, and then audio files with the same name in the folders around it. The status line says how many it found this way; saving the kit writes the paths that work.
- **Missing samples** (moved or renamed): the pad or zone turns red and keeps all its settings. Drop the file on it, or use **Locate...** (then every other missing sample in that folder is found too) or **Search folder...** (looks through a folder and its subfolders).

In SFZ files, MIDI 36 is called `c2` (SFZ naming puts middle C at c4); the plugin shows it as C1 (Ableton naming). The mapping is the same, only the names differ. Drum kits can use any note 0-127; if several regions share a note, the first one is used.

What's read from SFZ files: `<control>` `<global>` `<master>` `<group>` `<region>` with inheritance, `sample`, `default_path`, `key`, `lokey`, `hikey`, `pitch_keycenter`, `lovel`, `hivel`, `tune`, `transpose`, `volume`, `amplitude`, `pan`, `offset`, `end`, `loop_mode`, `loop_start`, `loop_end`, `xfin_*`/`xfout_*`, `pitch_keytrack`, `amp_veltrack`, `ampeg_attack/decay/sustain/release`, `fil_type`, `cutoff`, `resonance`, `direction`, `group`/`off_by` (choke), `trigger`. Other opcodes are ignored; release-triggered regions are skipped.

## Install

Download `EDP-Sampler-macOS.zip` from the [latest release](https://github.com/ebbnflow98/EDP-Sampler/releases/latest), unzip it, and copy `EDP Sampler.vst3` to `/Library/Audio/Plug-Ins/VST3` and `EDP Sampler.component` to `/Library/Audio/Plug-Ins/Components`. Files downloaded with a browser are quarantined by macOS, and the builds aren't signed by Apple, so run this once in Terminal:

```bash
xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/"EDP Sampler.vst3" /Library/Audio/Plug-Ins/Components/"EDP Sampler.component"
```

## Updates

When the plugin's window opens, it checks this repository for a newer release (at most once a day, in the background). If there is one, an **Update to v...** button appears in the top bar: it downloads the release and installs it over the installed VST3 and AU, which takes effect the next time you start REAPER. Click the version under the title for **Check for updates now**, **Check for updates on startup** (on/off) and the releases page. Installing needs permission to write to the plug-in folders: if `/Library/Audio/Plug-Ins/...` belongs to root, run `sudo chown -R "$USER" /Library/Audio/Plug-Ins/VST3 /Library/Audio/Plug-Ins/Components` once.

## Publish a new version

Change the version in `CMakeLists.txt` (`set(EDP_VERSION "1.0.1" ...)`), commit and push to `main`. `.github/workflows/build-macos.yml` builds a universal VST3 and AU (Apple Silicon + Intel) on GitHub's Mac machines and, since that version has no release yet, publishes release `v1.0.1` with `EDP-Sampler-macOS.zip`, which the update checker finds. Pushes that keep the same version only run a test build. You can also start it from the **Actions** tab (**Build and release** > **Run workflow**), or push a tag `v1.0.1`.

## Build on macOS

You need Apple's command-line tools (`xcode-select --install`) and CMake (`brew install cmake`). In this folder:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target EdpSampler_VST3 -j8
```

The first configure downloads JUCE. The plugin is copied to `/Library/Audio/Plug-Ins/VST3/EDP Sampler.vst3` automatically (the AU to `/Library/Audio/Plug-Ins/Components`). If the copy step says "Permission denied", copy it with `sudo cp -R "build/EdpSampler_artefacts/Release/VST3/EDP Sampler.vst3" /Library/Audio/Plug-Ins/VST3/`. Use `--target EdpSampler_AU` for the Audio Unit, or `EdpSampler_Standalone` for an app. Add `-DEDP_VERSION=1.2.3` to the first line to build a particular version number (it's what the update checker compares).

## License

EDP Sampler is free software under the GNU Affero General Public License v3 (or later), the licence under which JUCE can be used for free in open-source projects. See `LICENSE`.

## Code

```
Source/Model.h            samples, zones, pads, note names
Source/Sfz.h              SFZ reading and writing, Collect
Source/Voice.h            one playing note: interpolation, loops, envelope, filter, choke
Source/PluginProcessor.*  parameters, MIDI, modes, files, missing samples, auto-map, undo
Source/UI.h               look and feel, knobs, fields, waveform
Source/Updater.h          update check and install from GitHub releases
Source/ReaperGlue.cpp     REAPER's API (making tracks for outputs)
Source/NativeText.*       native macOS text fields
Source/DrumPage.h         pad grid and pad controls
Source/KeysPage.h         zone map, keyboard, zone panel, instrument controls
Source/PresetLibrary.h    the shared preset list (files and watched folders)
Source/PresetPanel.h      the Presets panel
Source/PluginEditor.*     top bar, status line, file dialogs
```
