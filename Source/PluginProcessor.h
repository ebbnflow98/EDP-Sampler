#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <deque>
#include "Model.h"
#include "Sfz.h"
#include "Voice.h"
#include "Reaper.h"

class SamplerProcessor : public juce::AudioProcessor,
                         private juce::Timer
{
public:
    enum Mode { drum = 0, keys = 1 };
    static constexpr int numPads = Program::numPads;   // 128: pad = MIDI note
    static constexpr int baseNote = 36;                 // C1 in Ableton naming: the default view
    static constexpr int numParamPads = 16;             // pads 36-51 are automatable parameters
    static constexpr int numPadValues = 25;             // settings per pad, in PadParams order
    static constexpr int selectorIdx = 17, scratchIdx = 18, positionIdx = 19, outputIdx = 20,
                         loopIdx = 21, loopStartIdx = 22, loopEndIdx = 23, xfadeIdx = 24;
    static constexpr int numOutputs = 64;               // Main + Out 2..64, stereo each: 128 channels, REAPER's most per track
    static constexpr int maxLayers = 64;
    static constexpr int maxVoices = 64;

    // kind: drum (EDP Drum Rack), keys (EDP Sampler), or -1 for both modes with a switch (tests)
    explicit SamplerProcessor (int kind = -1);
    const int kind;
    bool fixedMode() const { return kind >= 0; }
    ~SamplerProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                       { return true; }
    const juce::String getName() const override           { return JucePlugin_Name; }
    bool acceptsMidi() const override                     { return true; }
    bool producesMidi() const override                    { return false; }
    bool isMidiEffect() const override                    { return false; }
    double getTailLengthSeconds() const override          { return 0.0; }
    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override                 {}
    const juce::String getProgramName (int) override      { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //============================================================================== message thread API
    // ids of the automatable pads (index 0..15 = notes 36..51)
    static juce::String padParamID (int paramPad, const juce::String& name) { return "p" + juce::String (paramPad + 1) + "_" + name; }
    static const char* padValueName (int idx);
    bool isParamPad (int note) const { return kind != keys && note >= baseNote && note < baseNote + numParamPads; }
    int outputCount() const { return kind == keys ? 1 : numOutputs; }
    static juce::String oneOutputNote() { return "EDP Sampler has one output: for separate outputs, save the kit and load it into EDP Drum Rack"; }

    // any pad's settings (note 0..127, idx in PadParams order); pads 36-51 go through the DAW parameters
    float getPadValue (int note, int idx) const { return padPtrs[(size_t) note][(size_t) idx]->load(); }
    void setPadValue (int note, int idx, float value);
    void beginPadGesture (int note, int idx);
    void endPadGesture (int note, int idx);
    juce::RangedAudioParameter* padTemplate (int idx) const;   // range and text of a pad setting
    int drumView = baseNote;                                   // first note of the 4x4 view (multiple of 4)

    // MIDI mappings (Drum mode): a controller drives a pad setting between min and max
    static bool isMappable (int idx) { return idx >= 0 && idx < numPadValues && idx != 11 && idx != 14 && idx != 15 && idx != 16 && idx != scratchIdx && idx != outputIdx && idx != loopIdx; }
    bool loopPointsFromFile (int pad);           // the first sample's own loop (WAV), if it has one; true if set

    // multi-out: each pad goes to Main or one of 16 extra outputs
    int autoAssignOutputs();                     // every pad with a sample its own output, in note order; returns how many
    void allOutputsToMain();
    std::vector<OutputTrack> outputTracks() const; // the extra outputs in use, named after their pads
    ReaperApi reaper;                            // set when running in REAPER (VST3)
    bool inReaper() const { return reaper.available(); }
    // Peak limit: Off, or the loudest a sample may be at full velocity and 0 dB (louder ones are turned down to it)
    static juce::StringArray peakLimitNames() { return { "Off", "-1 dB", "-3 dB", "-6 dB", "-9 dB", "-12 dB" }; }
    static float peakLimitDb (int index) { static const float db[] = { 0, -1, -3, -6, -9, -12 }; return db[juce::jlimit (0, 5, index)]; }
    float peakLimitGain (const SampleData& s) const
    {
        const int i = peakLimit != nullptr ? juce::roundToInt (peakLimit->load()) : 0;
        if (i <= 0 || s.peak <= 0) return 1.0f;
        const float target = juce::Decibels::decibelsToGain (peakLimitDb (i));
        return s.peak > target ? target / s.peak : 1.0f;
    }
    // In REAPER, in Drum mode: the track's MIDI note names follow the pads' names (what the MIDI editor shows).
    // Checked twice a second; only names that changed are sent, and a name is only taken off if it's still ours.
    void syncReaperNoteNames();
    std::array<juce::String, 128> reaperNoteNames;   // what we last named each note
    juce::String makeReaperTracks();             // a track per output, receiving it (assigns outputs first if none are)
    juce::VST3ClientExtensions* getVST3ClientExtensions() override;   // ReaperGlue.cpp

    // where each pad's newest sounding voice is, 0..1 of the part that plays (-1: silent), for the waveform
    float padPlayhead (int pad) const { return pad >= 0 && pad < numPads ? playheads[(size_t) pad].load() : -1.0f; }
    std::vector<Mapping> getMappings() const { return getProgram()->mappings; }
    void addMapping (const Mapping&);                 // replaces one with the same pad, setting and source
    void setMapping (int index, const Mapping&);
    void removeMapping (int index);
    void removeMappingsFor (int pad, int param);
    void clearMappings();
    Mapping defaultMapping (int pad, int param, int source, int number, int channel) const;
    void startLearn (int pad, int param);
    void cancelLearn()                       { learnPad = -1; }
    bool isLearning (int pad = -1, int param = -1) const
    {
        return learnPad.load() >= 0 && (pad < 0 || (learnPad.load() == pad && learnParam.load() == param));
    }
    juce::String finishLearn();                       // message thread: makes the mapping once a controller moved; returns a status message
    float modPosition (int pad, int param) const      { return modShown[(size_t) pad][(size_t) param].load(); }   // 0..1, or -1 when not active
    juce::String padValueLabel (int idx) const;

    Mode getMode() const                    { return (Mode) mode.load(); }
    void setMode (Mode m);

    Program::Ptr getProgram() const;
    PadParams getPadParams (int note) const;
    KeysGlobals getKeysGlobals() const;

    // drum pads
    bool loadPad (int pad, const juce::File&);          // replaces everything on the pad with this one sample
    void clearPad (int pad);
    void setPadLabel (int pad, const juce::String& label);   // empty: back to the sample's name
    // layers of a pad (each change swaps in a new program)
    int addLayers (int pad, const juce::Array<juce::File>&);   // returns how many were added
    void setLayer (int pad, int index, const Layer&);
    void removeLayer (int pad, int index);
    void moveLayer (int pad, int from, int to);
    bool replaceLayerSample (int pad, int index, const juce::File&);
    void spreadLayers (int pad);
    void setPadCycle (int pad, int cycle);
    std::vector<int> playingLayers (int pad, int velocity = 127) const;   // which layers the Selector picks right now

    // keys zones (each call that changes zones records an undo step)
    int addKeysSamples (const juce::Array<juce::File>&);        // returns how many zones were added
    void setZone (int index, const Zone&, bool recordUndo = true);
    void setZones (std::vector<Zone>, bool recordUndo = true);
    void deleteZone (int index);
    void duplicateZone (int index);
    void autoMapZones();
    void beginZoneGesture();                // call before a drag; the whole drag becomes one undo step
    void endZoneGesture (bool changed);
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    // files for the current mode
    juce::String loadSfz (const juce::File&);                    // returns a status message
    juce::String saveSfz (const juce::File&, bool collect);      // "Could not..." on failure
    void clearAll();
    juce::File getKitFile() const          { return getMode() == drum ? drumFile : keysFile; }
    void presetRenamed (const juce::File& from, const juce::File& to)   // keeps the loaded kit pointing at a renamed file
    {
        if (drumFile == from) drumFile = to;
        if (keysFile == from) keysFile = to;
    }
    juce::String getKitName() const;

    // missing samples (current mode)
    int countMissing() const;
    juce::String firstMissingName() const;
    int locate (int index, const juce::File&);    // pad or zone index; also finds others in that folder
    int searchFolder (const juce::File& dir);

    static int rootFromName (const juce::String& fileName);     // -1 if none
    static int layerFromName (const juce::String& fileName);

private:
    // parameters this plugin doesn't show the host (the other plugin's): kept for their ranges and texts
    std::vector<std::unique_ptr<juce::AudioProcessorParameterGroup>> spareGroups;
    std::map<juce::String, juce::RangedAudioParameter*> spareParams;
    std::deque<std::atomic<float>> spareValues;
public:
    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;
    std::array<std::atomic<float>, numPads> padFlash {};
    std::array<std::atomic<bool>, 128> keyDown {};
    std::atomic<int> version { 0 };                // bumps when samples / zones / mode change
    int selectedPad = baseNote, selectedZone = 0;
    int drumTab = 0;
    int keysTab = 0;                // Keys page: 0 Sample, 1 Pitch, 2 Instrument, 3 Filter/Global
    // Keys: the instrument's Selector (chains), the zone map's vertical axis (0 velocity, 1 chain), map folded away
    std::atomic<int> keysSelectorCc { -1 }, keysCcValue { -1 };
    int keysYAxis = 0;
    bool keysSnap = false;          // Keys page: Start, End and loop points snap to zero crossings
    bool keysMapHidden = false;
    float uiScale = 1.0f;                // the plugin window's size (saved with the project)
    int keysSelector() const { const int c = keysCcValue.load(); return c >= 0 ? c : juce::roundToInt (kSelect->load()); }                     // the drum page's tab: 0 Sound, 1 Scratch / Output (while the plugin is open)
    juce::AudioFormatManager formatManager;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (int kind, std::vector<std::unique_ptr<juce::AudioProcessorParameterGroup>>& spare);
    juce::RangedAudioParameter* findParam (const juce::String& id) const;
    void timerCallback() override;

    SampleData::Ptr loadSample (const juce::File&);
    void swapProgram (Program::Ptr);
    void setParam (const juce::String& id, float value);
    void setPadParams (int note, const PadParams&);
    void applyKeysGlobals (const KeysGlobals&);
    int relinkIn (const juce::File& dir, bool recursive);
    LiveParams padLive (int pad) const;
    LiveParams keysLive() const;
    void handleMidi (const juce::MidiMessage&, const Program&, const std::array<LiveParams, numPads>&, const LiveParams&);
    Voice* freeVoice();

    std::atomic<int> mode { drum };
    int lastMode = -1;

    Program::Ptr program;
    mutable juce::SpinLock programLock;
    juce::ReferenceCountedArray<Program> programPool;        // old programs wait here, freed on the message thread
    std::map<juce::String, SampleData::Ptr> sampleCache;     // path -> sample, freed on the message thread

    std::vector<std::vector<Zone>> undoStack, redoStack;

    juce::File drumFile, keysFile;

    std::array<Voice, maxVoices> voices;
    std::array<juce::uint32, numPads> rrCount {};
    std::array<std::atomic<float>, numPads> playheads;
public:
    std::atomic<int> keysPlayZone { -1 };      // Keys: the newest voice's zone and where it is in the sample (0..1), for the waveform
    std::atomic<float> keysPlayPos { -1.0f };
private:
    std::unique_ptr<juce::VST3ClientExtensions> vst3Extensions;    // round robin position of each pad (audio thread)
    juce::Random rng;
    juce::uint64 voiceCounter = 0;
    bool pedal = false;
    double bend = 0;
    double currentRate = 44100;

    // every pad's settings: pads 36-51 point at their parameters, the others at padStore
    std::array<std::array<std::atomic<float>*, numPadValues>, numPads> padPtrs;
    std::array<std::array<std::atomic<float>, numPadValues>, numPads> padStore;

    // modulation from mappings (audio thread), in each setting's 0..1 range
    std::array<juce::NormalisableRange<float>, numPadValues> padRanges;      // unsnapped ranges
    std::array<std::array<float, numPadValues>, numPads> modTarget, modNow;  // < 0: not active
    std::array<std::array<std::atomic<float>, numPadValues>, numPads> modShown;
    std::atomic<int> modReset { 0 };
    int modResetSeen = 0;
    std::atomic<int> learnPad { -1 }, learnParam { 0 }, learnedSource { -1 }, learnedNumber { 0 }, learnedChannel { 0 };
    float padValue (int note, int idx) const;          // setting with any active mapping applied (audio thread)
    void applyMapping (const Mapping&, float value01);
    void handleController (int source, int number, int channel, float value01, const Program&);
    std::atomic<float>* peakLimit = nullptr;
    std::atomic<float> *master, *kTranspose, *kDetune, *kVelsens, *kAttack, *kDecay, *kSustain, *kRelease,
                       *kFtype, *kCutoff, *kReso, *kBend, *kSelect;
    std::vector<std::atomic<float>*> kPenv;      // the pitch envelope's parameters, in the order of pitchEnv()
    std::vector<std::atomic<float>*> kFenv;      // the filter envelope's, the same order
    std::map<juce::String, std::atomic<float>*> kGlob;   // the Filter/Global page's other settings, by ID
    int lastKeysNote = -1;                       // Glide: the note it glides from
public:
    static const std::vector<const char*>& keysExtraIds();    // saved with the instrument as edp_<ID>
    float gv (const char* id) const { auto it = kGlob.find (id); return it != kGlob.end() ? it->second->load() : 0.0f; }
    EnvParams filterEnv() const
    {
        EnvParams p;
        auto v = [this] (int i) { return kFenv[(size_t) i]->load(); };
        p.on = v (0) > 0.5f; p.amount = v (1);
        p.init = v (2) / 100; p.peak = v (3) / 100; p.sus = v (4) / 100; p.end = v (5) / 100;
        p.attMs = v (6); p.decMs = v (7); p.relMs = v (8);
        p.attSlope = v (9); p.decSlope = v (10); p.relSlope = v (11);
        p.loop = juce::roundToInt (v (12)); p.loopMs = v (13); p.timeVel = v (14);
        return p;
    }
    // the volume envelope, in gain: Initial and Peak in dB (-70: silent), Sustain the Keys Sustain (%), to silence on release
    EnvParams volumeEnv() const
    {
        EnvParams p;
        auto gain = [] (float db) { return db <= -69.95f ? 0.0f : juce::Decibels::decibelsToGain (db); };
        p.on = true; p.amount = 1;
        p.init = gain (gv ("k_a_init")); p.peak = gain (gv ("k_a_peak")); p.sus = kSustain->load() / 100; p.end = 0;
        p.attMs = kAttack->load(); p.decMs = kDecay->load(); p.relMs = kRelease->load();
        p.attSlope = gv ("k_a_aslope"); p.decSlope = gv ("k_a_dslope"); p.relSlope = gv ("k_a_rslope");
        p.loop = juce::roundToInt (gv ("k_a_loop")); p.loopMs = gv ("k_a_time"); p.timeVel = gv ("k_a_timevel");
        return p;
    }
    int activeVoices() const { int n = 0; for (auto& v : voices) if (v.active() && ! v.isChoking()) ++n; return n; }   // (for tests)
    static int voicesFor (int choice) { static const int v[] = { 1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 24, 32 }; return v[juce::jlimit (0, 11, choice)]; }
    PitchEnvParams pitchEnv() const
    {
        PitchEnvParams p;
        auto v = [this] (int i) { return kPenv[(size_t) i]->load(); };
        p.on = v (0) > 0.5f; p.amount = v (1);
        p.init = v (2) / 100; p.peak = v (3) / 100; p.sus = v (4) / 100; p.end = v (5) / 100;
        p.attMs = v (6); p.decMs = v (7); p.relMs = v (8);
        p.attSlope = v (9); p.decSlope = v (10); p.relSlope = v (11);
        p.loop = juce::roundToInt (v (12)); p.loopMs = v (13); p.timeVel = v (14);
        return p;
    }
private:
    float lastKSelect = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
};
