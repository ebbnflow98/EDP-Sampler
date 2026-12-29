#pragma once

#include "Model.h"

// Sound settings of one drum pad (mirrors the plugin parameters).
struct PadParams
{
    float volume = 0, pan = 0, tune = 0, fine = 0, velsens = 0.5f, start = 0, end = 1;
    float attack = 0, decay = 600, sustain = 1, release = 50;
    int ftype = 0; float cutoff = 20000, q = 0.707f;
    int mode = 0;          // 0 one-shot, 1 gate
    int choke = 0;         // 0 none, 1..8
    bool reverse = false;
    float select = 0;      // chain selector, 0..127
    int scratch = 0;       // 0 off, 1 jump, 2 scrub
    float position = 0;    // scratch playhead, 0..1 of start..end
    int output = 0;        // 0 Main, 1.. extra outputs (SFZ "output")
    int loop = 0;          // 0 no loop, 1 continuous, 2 sustain
    float loopStart = 0, loopEnd = 1;   // 0..1 of the sample, like start / end
    float xfade = 0;       // loop crossfade, ms
};

// Instrument-wide settings in Keys mode that an .sfz can carry.
struct KeysGlobals
{
    float attack = 2, decay = 600, sustain = 100, release = 300;   // ms, %, ms
    int ftype = 0; float cutoff = 20000, q = 0.707f;
    float velsens = 100;                                             // %
    float select = 0;                                                // the instrument's Selector
    int selectorCc = -1;                                             // the CC that moves it (-1: none)
    bool hasSelect = false;
    // which ones the file actually set
    bool hasAttack = false, hasDecay = false, hasSustain = false, hasRelease = false, hasFilter = false, hasVel = false;
    PitchEnvParams penv;                                              // the pitch envelope (default: off)
    // the Filter/Global page and the rest (parameter ID -> value): saved as edp_<ID>; not in the file -> its default
    std::map<juce::String, float> settings;
};

namespace Sfz
{
    //==========================================================================
    // SFZ note value: number or name, SFZ convention c4 = 60.
    inline int note (const juce::String& v)
    {
        auto n = Notes::parse (v, 4);
        return n < 0 ? 60 : n;
    }

    struct Region
    {
        juce::StringPairArray op;   // effective opcodes (global < master < group < region)
        juce::File sample;
        juce::String samplePathAsWritten;

        bool has (const char* k) const          { return op.containsKey (k); }
        juce::String str (const char* k, const juce::String& d = {}) const { return has (k) ? op[k] : d; }
        double num (const char* k, double d) const { return has (k) ? op[k].getDoubleValue() : d; }
        int key (const char* k, int d) const     { return has (k) ? note (op[k]) : d; }
    };

    struct Parsed
    {
        std::vector<Region> regions;
        int ignored = 0;    // regions without a sample or triggered on release
        int foundNearby = 0;     // samples that weren't where the file said, found nearby
    };

    inline bool isIdent (juce::juce_wchar c) { return juce::CharacterFunctions::isLetterOrDigit (c) || c == '_'; }

    inline Parsed parseText (juce::String text, const juce::File& baseDir)
    {
        Parsed out;
        // block comments may span lines
        for (int a; (a = text.indexOf ("/*")) >= 0;)
        {
            const int b = text.indexOf (a + 2, "*/");
            text = text.substring (0, a) + " " + (b < 0 ? juce::String() : text.substring (b + 2));
        }

        juce::StringPairArray levels[4];   // global, master, group, region
        int level = -1;                    // -2 control, -1 ignored header
        bool open = false;
        juce::String defaultPath;

        auto finish = [&]
        {
            open = false;
            Region r;
            for (auto& l : levels) for (auto& k : l.getAllKeys()) r.op.set (k, l[k]);
            if (! r.has ("sample") || (r.has ("trigger") && r.op["trigger"] != "attack")) { ++out.ignored; return; }
            auto p = (defaultPath + r.op["sample"]).replace ("\\", "/");
            r.samplePathAsWritten = p;
            r.sample = juce::File::isAbsolutePath (p) ? juce::File (p) : baseDir.getChildFile (p);
            out.regions.push_back (r);
        };

        for (auto line : juce::StringArray::fromLines (text))
        {
            const int cmt = line.indexOf ("//");
            if (cmt >= 0) line = line.substring (0, cmt);

            // tokens: <header> or name= (a name only starts after a space, a header, or the line start)
            struct Tok { bool header; juce::String name; int start, end; };
            std::vector<Tok> toks;
            const int n = line.length();
            for (int i = 0; i < n;)
            {
                const auto c = line[i];
                if (c == '<')
                {
                    const int j = line.indexOf (i, ">");
                    if (j < 0) break;
                    toks.push_back ({ true, line.substring (i + 1, j).trim(), i, j + 1 });
                    i = j + 1;
                    continue;
                }
                const bool boundary = i == 0 || juce::CharacterFunctions::isWhitespace (line[i - 1]) || line[i - 1] == '>';
                if (boundary && isIdent (c))
                {
                    int j = i;
                    while (j < n && isIdent (line[j])) ++j;
                    if (j < n && line[j] == '=')
                    {
                        toks.push_back ({ false, line.substring (i, j), i, j + 1 });
                        i = j + 1;
                        continue;
                    }
                    i = j;
                    continue;
                }
                ++i;
            }

            for (size_t t = 0; t < toks.size(); ++t)
            {
                auto& tk = toks[t];
                if (tk.header)
                {
                    if (open) finish();
                    const auto& h = tk.name;
                    if (h == "control") level = -2;
                    else if (h == "global" || h == "master" || h == "group" || h == "region")
                    {
                        const int idx = h == "global" ? 0 : h == "master" ? 1 : h == "group" ? 2 : 3;
                        for (int k = idx; k < 4; ++k) levels[k].clear();
                        level = idx;
                        open = idx == 3;
                    }
                    else level = -1;
                    continue;
                }
                const int next = t + 1 < toks.size() ? toks[t + 1].start : n;
                auto val = line.substring (tk.end, next);
                // file paths, and names (SFZ v2's *_label opcodes) can have spaces: up to the next opcode
                const bool isFile = tk.name == "sample" || tk.name == "default_path" || tk.name.endsWith ("_label");
                val = isFile ? val.trim() : val.trim().upToFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf ("\t", false, false);

                if (tk.name == "default_path") { defaultPath = val.replace ("\\", "/"); continue; }
                if (level < 0) continue;
                if (tk.name == "key")
                {
                    levels[level].set ("lokey", val); levels[level].set ("hikey", val); levels[level].set ("pitch_keycenter", val);
                }
                else if (tk.name == "loopmode")  levels[level].set ("loop_mode", val);
                else if (tk.name == "loopstart") levels[level].set ("loop_start", val);
                else if (tk.name == "loopend")   levels[level].set ("loop_end", val);
                else if (tk.name == "filtype")   levels[level].set ("fil_type", val);
                else if (tk.name == "pitch")     levels[level].set ("tune", val);
                else levels[level].set (tk.name, val);
            }
        }
        if (open) finish();
        return out;
    }

    //==========================================================================
    // When a sample isn't where the file says (the .sfz was moved, or the pack's folders differ from what its
    // ../../ paths expect), look nearby: the same path from each folder above the .sfz, dropping leading folders
    // of the path, and then any audio file with that name in the folders around it.
    struct NameIndex
    {
        std::map<juce::String, juce::File> files;   // lower-case name -> file
        bool built = false;

        void build (const juce::File& sfzDir)
        {
            built = true;
            auto top = sfzDir;
            const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
            for (int up = 0; up < 3; ++up)          // up to three folders above the .sfz, never the home folder or a disk
            {
                auto parent = top.getParentDirectory();
                if (parent == top || parent == home || parent.isRoot() || parent.getParentDirectory().isRoot()
                    || parent.getFullPathName() == "/Volumes" || parent.getFullPathName() == "/Users") break;
                top = parent;
            }
            int seen = 0;
            for (const auto& e : juce::RangedDirectoryIterator (top, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
            {
                if (++seen > 50000) break;
                const auto f = e.getFile();
                const auto n = f.getFileName().toLowerCase();
                if (n.startsWith (".") || ! f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) continue;
                files.emplace (n, f);
            }
        }
    };

    inline juce::File findNearby (const juce::String& written, const juce::File& sfzDir, NameIndex& index)
    {
        juce::StringArray segs;
        for (auto& t : juce::StringArray::fromTokens (written.replace ("\\", "/"), "/", ""))
            if (t.isNotEmpty() && t != "." && t != ".." && ! (t.length() == 2 && t[1] == ':')) segs.add (t);   // also drops "C:"
        if (segs.isEmpty()) return {};

        auto dir = sfzDir;
        for (int up = 0; up <= 6; ++up)
        {
            for (int first = 0; first < segs.size(); ++first)
            {
                juce::StringArray tail;
                for (int i = first; i < segs.size(); ++i) tail.add (segs[i]);
                const auto f = dir.getChildFile (tail.joinIntoString ("/"));
                if (f.existsAsFile()) return f;
            }
            const auto parent = dir.getParentDirectory();
            if (parent == dir) break;
            dir = parent;
        }

        if (! index.built) index.build (sfzDir);
        if (auto it = index.files.find (segs[segs.size() - 1].toLowerCase()); it != index.files.end()) return it->second;
        return {};
    }

    inline Parsed parseFile (const juce::File& f, bool searchNearby = true)
    {
        auto p = parseText (f.loadFileAsString(), f.getParentDirectory());
        if (! searchNearby) return p;
        NameIndex index;
        std::map<juce::String, juce::File> done;
        for (auto& r : p.regions)
        {
            if (r.sample.existsAsFile()) continue;
            const auto key = r.samplePathAsWritten;
            if (! done.count (key)) done[key] = findNearby (key, f.getParentDirectory(), index);
            if (done[key] != juce::File()) { r.sample = done[key]; ++p.foundNearby; }
        }
        return p;
    }

    inline int filterType (const juce::String& t)
    {
        if (t.startsWith ("lpf")) return 1;
        if (t.startsWith ("hpf")) return 2;
        if (t.startsWith ("bpf") || t.startsWith ("brf")) return 3;
        return 0;
    }

    inline LoopMode loopMode (const Region& r)
    {
        const auto m = r.str ("loop_mode");
        if (m == "one_shot") return LoopMode::oneShot;
        if (m == "loop_continuous") return LoopMode::continuous;
        if (m == "loop_sustain") return LoopMode::sustain;
        if (m == "no_loop") return LoopMode::none;
        return (r.has ("loop_start") || r.has ("loop_end")) ? LoopMode::continuous : LoopMode::none;
    }

    inline float qFromDb (double db)  { return (float) juce::jlimit (0.5, 10.0, 0.707 * std::pow (10.0, db / 20.0)); }
    inline double dbFromQ (double q)  { return 20.0 * std::log10 (q / 0.707); }

    //==========================================================================
    // Keys mode: regions become zones.
    inline std::vector<Zone> toZones (const Parsed& p, KeysGlobals& g)
    {
        std::vector<Zone> zs;
        for (auto& r : p.regions)
        {
            Zone z;
            z.path = r.sample.getFullPathName();
            z.lokey = r.key ("lokey", 0); z.hikey = r.key ("hikey", 127); z.root = r.key ("pitch_keycenter", 60);
            if (z.hikey < z.lokey) std::swap (z.lokey, z.hikey);
            z.lovel = (int) r.num ("lovel", 0); z.hivel = (int) r.num ("hivel", 127);
            z.layer = z.lovel;
            z.tune = (float) (r.num ("tune", 0) + r.num ("transpose", 0) * 100);
            const double amp = r.num ("amplitude", 100);
            z.volume = (float) (r.num ("volume", 0) + (amp > 0 ? 20 * std::log10 (amp / 100) : -100));
            z.pan = (float) juce::jlimit (-100.0, 100.0, r.num ("pan", 0));
            z.offset = (int) r.num ("offset", 0); z.end = (int) r.num ("end", -1);
            z.loop = loopMode (r);
            z.loopStart = (int) r.num ("loop_start", 0); z.loopEnd = (int) r.num ("loop_end", -1);
            z.xfade = (float) juce::jlimit (0.0, 2000.0, r.num ("loop_crossfade", 0) * 1000);
            z.reverse = r.str ("direction") == "reverse";
            z.pingPong = r.str ("loop_type") == "alternate";                      // SFZ v2 / ARIA: back and forth
            {
                const auto rl = r.str ("edp_release_loop");                         // ours: the release loop (Ableton-style)
                z.releaseLoop = rl == "forward" ? 1 : rl == "alternate" ? 2 : 0;
                z.releaseLoopStart = (int) r.num ("edp_release_loop_start", -1);
                z.releaseXfade = (float) juce::jlimit (0.0, 2000.0, r.num ("edp_release_loop_crossfade", 0) * 1000);
                z.loopDetune = (float) juce::jlimit (-50.0, 50.0, r.num ("edp_loop_tune", 0));
                z.releaseDetune = (float) juce::jlimit (-50.0, 50.0, r.num ("edp_release_loop_tune", 0));
            }
            // chains: a range on the CC that switches them (locc / hicc)
            for (auto& k : r.op.getAllKeys())
                if (k.startsWithIgnoreCase ("locc") && k.length() > 4 && k.substring (4).containsOnly ("0123456789"))
                {
                    const int cc = juce::jlimit (0, 127, k.substring (4).getIntValue());
                    z.selLo = juce::jlimit (0, 127, (int) r.num (k.toRawUTF8(), 0));
                    z.selHi = juce::jlimit (z.selLo, 127, (int) r.num (("hicc" + juce::String (cc)).toRawUTF8(), 127));
                    if (! r.has ("edp_kselcc") && g.selectorCc < 0) g.selectorCc = cc;
                    break;
                }
            if (r.has ("edp_ksel") && ! g.hasSelect) { g.select = (float) juce::jlimit (0.0, 127.0, r.num ("edp_ksel", 0)); g.hasSelect = true; }
            if (r.has ("edp_kselcc")) g.selectorCc = juce::jlimit (-1, 127, (int) r.num ("edp_kselcc", -1));
            if (r.has ("xfin_hivel")) { z.xinLo = (int) r.num ("xfin_lovel", 0); z.xinHi = (int) r.num ("xfin_hivel", 0); }
            if (r.has ("xfout_lovel")) { z.xoutLo = (int) r.num ("xfout_lovel", 127); z.xoutHi = (int) r.num ("xfout_hivel", 127); }
            z.keytrack = (float) r.num ("pitch_keytrack", 100);
            z.veltrack = (float) r.num ("amp_veltrack", 100);
            zs.push_back (z);
        }
        if (! p.regions.empty())
        {
            auto& r = p.regions.front();
            if ((g.hasAttack = r.has ("ampeg_attack")))   g.attack = (float) r.num ("ampeg_attack", 0) * 1000;
            if ((g.hasDecay = r.has ("ampeg_decay")))     g.decay = (float) r.num ("ampeg_decay", 0) * 1000;
            if ((g.hasSustain = r.has ("ampeg_sustain"))) g.sustain = (float) r.num ("ampeg_sustain", 100);
            if ((g.hasRelease = r.has ("ampeg_release"))) g.release = (float) r.num ("ampeg_release", 0) * 1000;
            // our other settings, exactly (edp_k_*)
            for (auto& k : r.op.getAllKeys())
                if (k.startsWith ("edp_k_")) g.settings[k.substring (4)] = (float) r.num (k.toRawUTF8(), 0);
            // else what other players wrote: SFZ's filter envelope, start level, pan, filter key and velocity tracking
            auto setIfNone = [&] (const char* id, float v) { if (! g.settings.count (id)) g.settings[id] = v; };
            if (r.has ("fileg_depth") && ! g.settings.count ("k_fe_on"))
            {
                setIfNone ("k_fe_on", 1); setIfNone ("k_fe_amount", (float) juce::jlimit (-72.0, 72.0, r.num ("fileg_depth", 0) / 100));
                setIfNone ("k_fe_init", (float) r.num ("fileg_start", 0)); setIfNone ("k_fe_peak", 100); setIfNone ("k_fe_sus", (float) r.num ("fileg_sustain", 0));
                setIfNone ("k_fe_att", (float) r.num ("fileg_attack", 0) * 1000); setIfNone ("k_fe_dec", (float) r.num ("fileg_decay", 0) * 1000);
                setIfNone ("k_fe_rel", (float) r.num ("fileg_release", 0) * 1000); setIfNone ("k_fe_dslope", 0); setIfNone ("k_fe_rslope", 0);
            }
            if (r.has ("ampeg_start")) { const double st = r.num ("ampeg_start", 0); setIfNone ("k_a_init", st <= 0 ? -70.0f : (float) juce::Decibels::gainToDecibels (st / 100.0)); }
            if (r.has ("pan")) setIfNone ("k_pan", (float) r.num ("pan", 0));
            if (r.has ("fil_keytrack")) setIfNone ("k_f_key", (float) juce::jlimit (0.0, 100.0, r.num ("fil_keytrack", 0)));
            if (r.has ("fil_veltrack")) setIfNone ("k_f_vel", (float) juce::jlimit (0.0, 100.0, r.num ("fil_veltrack", 0) / 48.0));
            if (r.str ("fil_type").contains ("_4p")) setIfNone ("k_f_slope", 1);
            // the pitch envelope: ours exactly (edp_penv_*), else SFZ's pitcheg_* (start, attack to full, decay, sustain, release to 0)
            {
                auto& pe = g.penv;
                if (r.has ("edp_penv_amount"))
                {
                    pe.on = r.num ("edp_penv_on", 1) > 0.5; pe.amount = (float) r.num ("edp_penv_amount", 0);
                    pe.init = (float) r.num ("edp_penv_initial", 0) / 100; pe.peak = (float) r.num ("edp_penv_peak", 100) / 100;
                    pe.sus = (float) r.num ("edp_penv_sustain", 0) / 100; pe.end = (float) r.num ("edp_penv_end", 0) / 100;
                    pe.attMs = (float) r.num ("edp_penv_attack", 0) * 1000; pe.decMs = (float) r.num ("edp_penv_decay", 0.6) * 1000; pe.relMs = (float) r.num ("edp_penv_release", 0.05) * 1000;
                    pe.attSlope = (float) r.num ("edp_penv_attack_slope", 0); pe.decSlope = (float) r.num ("edp_penv_decay_slope", 0.6); pe.relSlope = (float) r.num ("edp_penv_release_slope", 0.6);
                    const auto lm = r.str ("edp_penv_loop");
                    pe.loop = lm == "trigger" ? 1 : lm == "loop" ? 2 : 0;
                    pe.loopMs = (float) r.num ("edp_penv_time", 0.1) * 1000; pe.timeVel = (float) r.num ("edp_penv_timevel", 0);
                }
                else if (r.has ("pitcheg_depth"))
                {
                    pe.on = true; pe.amount = (float) r.num ("pitcheg_depth", 0) / 100;
                    pe.init = (float) r.num ("pitcheg_start", 0) / 100; pe.peak = 1; pe.sus = (float) r.num ("pitcheg_sustain", 0) / 100; pe.end = 0;
                    pe.attMs = (float) r.num ("pitcheg_attack", 0) * 1000; pe.decMs = (float) r.num ("pitcheg_decay", 0) * 1000; pe.relMs = (float) r.num ("pitcheg_release", 0) * 1000;
                    pe.decSlope = pe.relSlope = 0;
                }
            }
            if ((g.hasFilter = (r.has ("fil_type") || r.has ("cutoff"))))
            {
                g.ftype = r.has ("fil_type") ? filterType (r.op["fil_type"]) : 1;
                if (r.str ("fil_type").startsWith ("brf")) g.ftype = 4;      // notch (Keys has one)
                g.cutoff = (float) r.num ("cutoff", 20000);
                g.q = qFromDb (r.num ("resonance", 0));
            }
        }
        return zs;
    }

    inline juce::String num (double v)
    {
        auto s = juce::String (v, 6);
        if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return s == "-0" ? juce::String ("0") : s;
    }

    //==========================================================================
    // Drum mode: one region per pad; a pad is a MIDI note (0-127).
    struct DrumRegion
    {
        PadParams pp;
        int offset = 0, end = -1;
        int loopStart = -1, loopEnd = -1;      // frames of the first layer, -1 = not given
        double group = 0, offBy = 0;
        std::vector<Mapping> maps;
        std::vector<Layer> layers;      // paths and ranges (samples not loaded)
        int cycle = PadSlot::together;
        juce::String label;             // the pad's name (region_label), if it has one
    };

    constexpr int numSettings = 25;   // PadParams values (settingNames order)

    // Mapping <-> "edp_map1=tune:cc20:0:-12:12" (setting : source : channel (0 = any) : min : max)
    inline const char* const* settingNames()
    {
        static const char* n[] = { "volume", "pan", "tune", "fine", "velsens", "start", "end", "attack", "decay",
                                   "sustain", "release", "ftype", "cutoff", "reso", "mode", "choke", "reverse", "select", "scratch", "position", "output", "loop", "loopstart", "loopend", "xfade" };
        return n;
    }
    inline juce::String mappingText (const Mapping& m)
    {
        const juce::String src = m.source == Mapping::pitchBend ? "bend" : m.source == Mapping::aftertouch ? "at" : "cc" + juce::String (m.number);
        return juce::String (settingNames()[m.param]) + ":" + src + ":" + juce::String (m.channel) + ":" + num (m.min) + ":" + num (m.max);
    }
    inline std::optional<Mapping> parseMapping (const juce::String& v, int pad)
    {
        auto t = juce::StringArray::fromTokens (v, ":", "");
        if (t.size() != 5) return std::nullopt;
        Mapping m;
        m.pad = pad;
        m.param = -1;
        for (int i = 0; i < numSettings; ++i) if (t[0] == settingNames()[i]) m.param = i;
        if (m.param < 0 || m.param == 11 || (m.param >= 14 && m.param <= 16) || m.param == 18 || m.param == 20 || m.param == 21) return std::nullopt;
        if (t[1] == "bend") { m.source = Mapping::pitchBend; m.number = 0; }
        else if (t[1] == "at") { m.source = Mapping::aftertouch; m.number = 0; }
        else if (t[1].startsWith ("cc") && t[1].substring (2).containsOnly ("0123456789")) { m.source = Mapping::cc; m.number = juce::jlimit (0, 127, t[1].substring (2).getIntValue()); }
        else return std::nullopt;
        m.channel = juce::jlimit (0, 16, t[2].getIntValue());
        m.min = t[3].getFloatValue(); m.max = t[4].getFloatValue();
        return m;
    }

    // The cents a region plays at on its own key (transpose, tune, key tracking).
    inline double regionCents (const Region& r, int k)
    {
        const int root = r.key ("pitch_keycenter", 60);
        return (r.num ("transpose", 0) + (k - root) * r.num ("pitch_keytrack", 100) / 100) * 100 + r.num ("tune", 0);
    }
    inline double regionDb (const Region& r)
    {
        const double amp = r.num ("amplitude", 100);
        return r.num ("volume", 0) + (amp > 0 ? 20 * std::log10 (amp / 100) : -100);
    }

    // The CC a region's locc/hicc ranges use (-1 if none): the layer selector.
    inline int selectorCc (const Region& r)
    {
        for (auto& k : r.op.getAllKeys())
            if ((k.startsWithIgnoreCase ("locc") || k.startsWithIgnoreCase ("hicc")) && k.substring (4).containsOnly ("0123456789") && k.length() > 4)
                return juce::jlimit (0, 127, k.substring (4).getIntValue());
        return -1;
    }

    // Drum mode: a pad is a MIDI note (0-127). Every region on a note becomes a layer of that pad;
    // the pad's own settings come from its first region.
    inline std::array<std::optional<DrumRegion>, Program::numPads> toPads (const Parsed& p, int& skipped)
    {
        std::array<std::optional<DrumRegion>, Program::numPads> out;
        std::array<double, Program::numPads> padDb {}, padCents {};
        std::array<bool, Program::numPads> rr {}, rnd {};
        skipped = 0;
        for (auto& r : p.regions)
        {
            const int lo = r.key ("lokey", 0), hi = r.key ("hikey", 127), root = r.key ("pitch_keycenter", 60);
            const int k = lo == hi ? lo : root;
            const int pad = k;
            if (pad < 0 || pad >= Program::numPads) { ++skipped; continue; }

            Layer layer;
            layer.path = r.sample.getFullPathName();
            layer.velLo = juce::jlimit (1, 127, (int) r.num ("lovel", 1));
            layer.velHi = juce::jlimit (layer.velLo, 127, (int) r.num ("hivel", 127));
            const int cc = selectorCc (r);
            if (cc >= 0)
            {
                layer.selLo = juce::jlimit (0, 127, (int) r.num (("locc" + juce::String (cc)).toRawUTF8(), 0));
                layer.selHi = juce::jlimit (layer.selLo, 127, (int) r.num (("hicc" + juce::String (cc)).toRawUTF8(), 127));
            }
            if (r.has ("seq_position") && r.num ("seq_length", 1) > 1) rr[(size_t) pad] = true;
            if (r.has ("lorand") || r.has ("hirand")) rnd[(size_t) pad] = true;

            if (out[(size_t) pad].has_value())   // another layer of a pad we already have
            {
                auto& d = *out[(size_t) pad];
                if (d.layers.size() >= 64) { ++skipped; continue; }
                if (d.label.isEmpty()) d.label = PadSlot::cleanLabel (r.str ("region_label"));
                layer.volume = r.has ("edp_lvol") ? (float) r.num ("edp_lvol", 0) : (float) juce::jlimit (-60.0, 24.0, regionDb (r) - padDb[(size_t) pad]);
                layer.tune = r.has ("edp_ltune") ? (float) r.num ("edp_ltune", 0) : (float) juce::jlimit (-48.0, 48.0, (regionCents (r, k) - padCents[(size_t) pad]) / 100);
                d.layers.push_back (layer);
                continue;
            }

            DrumRegion d;
            auto& pp = d.pp;
            layer.volume = (float) r.num ("edp_lvol", 0);
            layer.tune = (float) r.num ("edp_ltune", 0);
            padDb[(size_t) pad] = regionDb (r) - layer.volume;
            padCents[(size_t) pad] = regionCents (r, k) - layer.tune * 100;
            pp.volume = (float) juce::jlimit (-60.0, 12.0, padDb[(size_t) pad]);
            pp.pan = (float) juce::jlimit (-1.0, 1.0, r.num ("pan", 0) / 100);
            const double cents = padCents[(size_t) pad];
            const double st = std::floor (cents / 100 + 0.5);
            pp.tune = (float) juce::jlimit (-48.0, 48.0, st);
            pp.fine = (float) juce::jlimit (-50.0, 50.0, std::floor (cents - st * 100 + 0.5));
            pp.velsens = (float) juce::jlimit (0.0, 1.0, r.num ("amp_veltrack", 100) / 100);
            pp.attack = (float) juce::jlimit (0.0, 2000.0, r.num ("ampeg_attack", 0) * 1000);
            pp.decay = r.has ("ampeg_decay") ? (float) juce::jlimit (1.0, 10000.0, r.num ("ampeg_decay", 0) * 1000) : 600.0f;
            pp.sustain = (float) juce::jlimit (0.0, 1.0, r.num ("ampeg_sustain", 100) / 100);
            pp.release = (float) juce::jlimit (1.0, 5000.0, r.num ("ampeg_release", 0.001) * 1000);
            pp.ftype = r.has ("fil_type") ? filterType (r.op["fil_type"]) : r.has ("cutoff") ? 1 : 0;
            pp.cutoff = (float) juce::jlimit (20.0, 20000.0, r.num ("cutoff", 20000));
            pp.q = qFromDb (r.num ("resonance", 0));
            pp.mode = r.str ("loop_mode") == "one_shot" ? 0 : 1;
            const auto lm0 = r.str ("loop_mode");
            pp.loop = lm0 == "loop_continuous" ? 1 : lm0 == "loop_sustain" ? 2 : 0;
            if (pp.loop > 0 && r.str ("edp_trigger") == "one_shot") pp.mode = 0;   // what Trigger was before the loop was switched on
            pp.xfade = (float) juce::jlimit (0.0, 2000.0, r.num ("loop_crossfade", 0) * 1000);
            pp.reverse = r.str ("direction") == "reverse";
            pp.select = (float) juce::jlimit (0.0, 127.0, r.num ("edp_sel", 0));
            pp.scratch = r.str ("edp_scratch") == "scrub" ? 2 : r.str ("edp_scratch") == "jump" ? 1 : 0;
            pp.position = (float) juce::jlimit (0.0, 1.0, r.num ("edp_pos", 0));
            pp.output = juce::jlimit (0, 16, (int) r.num ("output", 0));
            d.offset = (int) r.num ("offset", 0); d.end = (int) r.num ("end", -1);
            if (r.has ("loop_start")) d.loopStart = (int) r.num ("loop_start", 0);
            if (r.has ("loop_end")) d.loopEnd = (int) r.num ("loop_end", -1);
            d.group = r.num ("group", 0); d.offBy = r.num ("off_by", 0);
            d.label = PadSlot::cleanLabel (r.str ("region_label"));         // SFZ v2: a name for the region; ours: the pad's
            d.layers.push_back (layer);
            const auto lm = r.str ("edp_layers");
            if (lm == "round_robin") d.cycle = PadSlot::roundRobin;
            else if (lm == "random") d.cycle = PadSlot::random;

            // controller mappings: this plugin's own, or else the standard SFZ ones
            auto keys = r.op.getAllKeys();
            keys.sort (true);
            for (auto& k : keys)
                if (k.startsWithIgnoreCase ("edp_map"))
                    if (auto m = parseMapping (r.op[k], pad)) d.maps.push_back (*m);
            const bool ours = r.has ("edp_sel") || ! d.maps.empty();
            if (! ours)
            {
                const float tuneNow = pp.tune + pp.fine / 100;
                auto addCc = [&] (int param, const juce::String& prefix, std::function<std::pair<float, float> (double)> range)
                {
                    for (auto& k : keys)
                        if (k.startsWithIgnoreCase (prefix) && k.substring (prefix.length()).containsOnly ("0123456789"))
                        {
                            Mapping m; m.pad = pad; m.param = param; m.source = Mapping::cc;
                            m.number = juce::jlimit (0, 127, k.substring (prefix.length()).getIntValue());
                            std::tie (m.min, m.max) = range (r.op[k].getDoubleValue());
                            d.maps.push_back (m);
                        }
                };
                addCc (2, "pitch_oncc", [&] (double c) { return std::make_pair (tuneNow, tuneNow + (float) c / 100); });
                addCc (0, "volume_oncc", [&] (double db) { return std::make_pair (pp.volume, (float) juce::jlimit (-60.0, 12.0, pp.volume + db)); });
                addCc (1, "pan_oncc", [&] (double v) { return std::make_pair (pp.pan, (float) juce::jlimit (-1.0, 1.0, pp.pan + v / 100)); });
                addCc (12, "cutoff_oncc", [&] (double c) { return std::make_pair (pp.cutoff, (float) juce::jlimit (20.0, 20000.0, pp.cutoff * std::pow (2.0, c / 1200))); });
                if (r.has ("bend_up") || r.has ("bend_down"))
                {
                    Mapping m; m.pad = pad; m.param = 2; m.source = Mapping::pitchBend;
                    m.min = tuneNow + (float) r.num ("bend_down", -200) / 100; m.max = tuneNow + (float) r.num ("bend_up", 200) / 100;
                    d.maps.push_back (m);
                }
                if (cc >= 0)   // the file switches layers with a controller: that controller drives the Selector
                {
                    Mapping m; m.pad = pad; m.param = 17; m.source = Mapping::cc; m.number = cc; m.min = 0; m.max = 127;
                    d.maps.push_back (m);
                }
                if (! d.maps.empty() && pp.ftype == 0) for (auto& m : d.maps) if (m.param == 12) pp.ftype = 1;
            }
            out[(size_t) pad] = d;
        }
        for (size_t i = 0; i < out.size(); ++i)   // other players' round robin / random layers
            if (out[i] && out[i]->cycle == PadSlot::together && out[i]->layers.size() > 1)
                out[i]->cycle = rr[i] ? PadSlot::roundRobin : rnd[i] ? PadSlot::random : PadSlot::together;

        // choke: pads whose group is switched off by some region's off_by share a choke group
        int rank = 0;
        for (size_t i = 0; i < out.size(); ++i)
        {
            if (! out[i] || out[i]->group == 0 || out[i]->pp.choke != 0) continue;
            const double g = out[i]->group;
            bool cut = false;
            for (auto& o : out) if (o && o->offBy == g) cut = true;
            if (! cut || rank >= 8) continue;
            ++rank;
            for (auto& o : out) if (o && o->group == g) o->pp.choke = rank;
        }
        return out;
    }

    //==========================================================================

    // How a sample is written in an .sfz saved in `dir`: relative, with forward slashes.
    inline juce::String refFor (const juce::String& path, const juce::File& dir)
    {
        return juce::File (path).getRelativePathFrom (dir).replace ("\\", "/");
    }

    using PathMap = std::function<juce::String (const juce::String& path)>;

    inline juce::String writeDrum (const juce::String& name, const Program& prog, const std::array<PadParams, Program::numPads>& params,
                                   const juce::File& dir, const PathMap& mapPath)
    {
        juce::StringArray L;
        L.add ("// " + name);
        L.add ("// Drum kit saved by EDP Drum Rack (Drum mode). Each pad is a MIDI note; a pad with several layers has one region per layer.");
        L.add ("// Sample paths are relative to this file.");
        L.add ("// Layers: locc/hicc = the layer's Selector range (on the CC that drives the pad's Selector, CC 102 if none), lovel/hivel = velocity.");
        L.add ("// edp_* opcodes are read only by EDP Drum Rack: edp_mapN = a MIDI controller mapping (setting:source:channel:min:max),");
        L.add ("// edp_sel = the pad's Selector, edp_layers = how matching layers play, edp_lvol / edp_ltune = a layer's own volume / tune,");
        L.add ("// edp_scratch / edp_pos = the pad's Scratch mode and Position. region_label = the pad's name.");
        L.add ("");
        for (int p = 0; p < Program::numPads; ++p)
        {
            auto& slot = prog.pads[(size_t) p];
            if (slot.empty()) continue;
            auto& P = params[(size_t) p];
            const int n = (int) slot.layers.size();
            int cc = 102;
            for (auto& m : prog.mappings) if (m.pad == p && m.param == 17 && m.source == Mapping::cc) { cc = m.number; break; }

            // round robin / random: layers with the same ranges take turns (seq_position) or share the dice (lorand/hirand)
            std::vector<int> groupIndex ((size_t) n, 0), groupSize ((size_t) n, 1);
            for (int i = 0; i < n; ++i)
            {
                auto& a = slot.layers[(size_t) i];
                int idx = 0, size = 0;
                for (int j = 0; j < n; ++j)
                {
                    auto& b = slot.layers[(size_t) j];
                    if (a.selLo == b.selLo && a.selHi == b.selHi && a.velLo == b.velLo && a.velHi == b.velHi) { if (j < i) ++idx; ++size; }
                }
                groupIndex[(size_t) i] = idx; groupSize[(size_t) i] = size;
            }

            if (n > 1) L.add ("// " + Notes::name (p) + ": " + juce::String (n) + " layers");
            for (int li = 0; li < n; ++li)
            {
                auto& layer = slot.layers[(size_t) li];
                juce::StringArray o;
                o.add ("<region> sample=" + refFor (mapPath (layer.path), dir));
                o.add ("key=" + juce::String (p));
                if (slot.label.isNotEmpty()) o.add ("region_label=" + PadSlot::cleanLabel (slot.label));
                if (P.volume <= -59.9f) o.add ("volume=-144");
                else if (P.volume + layer.volume != 0) o.add ("volume=" + num (P.volume + layer.volume));
                if (P.pan != 0) o.add ("pan=" + num (P.pan * 100));
                const double cents = (P.tune + layer.tune) * 100.0 + P.fine;
                const double st = cents >= 0 ? std::floor (cents / 100 + 1e-9) : -std::floor (-cents / 100 + 1e-9);
                if (st != 0) o.add ("transpose=" + num (st));
                if (cents - st * 100 != 0) o.add ("tune=" + num (std::floor ((cents - st * 100) * 100 + 0.5) / 100));
                o.add ("amp_veltrack=" + num (P.velsens * 100));
                const int len = layer.sample != nullptr ? layer.sample->length() : 0;
                const float a = juce::jmin (P.start, P.end), b = juce::jmax (P.start, P.end);
                if (len > 1)
                {
                    if (a > 0) o.add ("offset=" + juce::String ((int) std::floor (a * len + 0.5)));
                    if (b < 1) o.add ("end=" + juce::String (juce::jmax (0, (int) std::floor (b * len + 0.5) - 1)));
                }
                o.add ("ampeg_attack=" + num (P.attack / 1000));
                o.add ("ampeg_decay=" + num (P.decay / 1000));
                o.add ("ampeg_sustain=" + num (P.sustain * 100));
                o.add ("ampeg_release=" + num (P.release / 1000));
                if (P.ftype > 0)
                {
                    o.add (juce::String ("fil_type=") + (P.ftype == 1 ? "lpf_2p" : P.ftype == 2 ? "hpf_2p" : "bpf_2p"));
                    o.add ("cutoff=" + num (P.cutoff));
                    o.add ("resonance=" + num (dbFromQ (P.q)));
                }
                if (P.loop > 0 && len > 1)
                {
                    o.add (P.loop == 1 ? "loop_mode=loop_continuous" : "loop_mode=loop_sustain");
                    const int ls = (int) std::floor (juce::jmin (P.loopStart, P.loopEnd) * len + 0.5);
                    const int le = juce::jmax (ls + 1, (int) std::floor (juce::jmax (P.loopStart, P.loopEnd) * len + 0.5) - 1);
                    o.add ("loop_start=" + juce::String (ls) + " loop_end=" + juce::String (juce::jmin (len - 1, le)));
                    if (P.xfade > 0) o.add ("loop_crossfade=" + num (P.xfade / 1000));
                    if (P.mode == 0) o.add ("edp_trigger=one_shot");
                }
                else o.add (P.mode == 0 ? "loop_mode=one_shot" : "loop_mode=no_loop");
                if (P.reverse) o.add ("direction=reverse");
                if (P.choke > 0) o.add ("group=" + juce::String (P.choke) + " off_by=" + juce::String (P.choke));

                // layer ranges
                if (layer.velLo > 1 || layer.velHi < 127) o.add ("lovel=" + juce::String (layer.velLo) + " hivel=" + juce::String (layer.velHi));
                if (n > 1 || layer.selLo > 0 || layer.selHi < 127)
                    o.add ("locc" + juce::String (cc) + "=" + juce::String (layer.selLo) + " hicc" + juce::String (cc) + "=" + juce::String (layer.selHi));
                const int gs = groupSize[(size_t) li], gi = groupIndex[(size_t) li];
                if (slot.cycle == PadSlot::roundRobin && gs > 1) o.add ("seq_length=" + juce::String (gs) + " seq_position=" + juce::String (gi + 1));
                if (slot.cycle == PadSlot::random && gs > 1) o.add ("lorand=" + num ((double) gi / gs) + " hirand=" + num ((double) (gi + 1) / gs));

                // this plugin's own
                o.add ("edp_sel=" + num (P.select));
                if (P.scratch > 0) o.add (P.scratch == 2 ? "edp_scratch=scrub" : "edp_scratch=jump");
                if (P.position > 0) o.add ("edp_pos=" + num (P.position));
                if (P.output > 0) o.add ("output=" + juce::String (P.output));
                if (layer.volume != 0) o.add ("edp_lvol=" + num (layer.volume));
                if (layer.tune != 0) o.add ("edp_ltune=" + num (layer.tune));
                if (li == 0)
                {
                    if (slot.cycle != PadSlot::together) o.add (slot.cycle == PadSlot::roundRobin ? "edp_layers=round_robin" : "edp_layers=random");
                    int k = 0;
                    for (auto& m : prog.mappings)
                        if (m.pad == p) o.add ("edp_map" + juce::String (++k) + "=" + mappingText (m));
                }
                L.add (o.joinIntoString (" "));
            }
        }
        return L.joinIntoString ("\n") + "\n";
    }

    inline juce::String writeKeys (const juce::String& name, const Program& prog, const KeysGlobals& g,
                                   const juce::File& dir, const PathMap& mapPath)
    {
        juce::StringArray L;
        L.add ("// " + name);
        L.add ("// Instrument saved by EDP Sampler (Keys mode). Sample paths are relative to this file.");
        L.add ("<global>");
        juce::StringArray gl { "ampeg_attack=" + num (g.attack / 1000), "ampeg_decay=" + num (g.decay / 1000),
                               "ampeg_sustain=" + num (g.sustain), "ampeg_release=" + num (g.release / 1000) };
        if (g.ftype > 0)
        {
            const bool four = g.settings.count ("k_f_slope") && g.settings.at ("k_f_slope") > 0.5f;
            gl.add (juce::String ("fil_type=") + (g.ftype == 1 ? (four ? "lpf_4p" : "lpf_2p") : g.ftype == 2 ? (four ? "hpf_4p" : "hpf_2p") : g.ftype == 3 ? "bpf_2p" : "brf_2p"));
            gl.add ("cutoff=" + num (g.cutoff));
            gl.add ("resonance=" + num (dbFromQ (g.q)));
        }
        if (g.penv.on && g.penv.amount != 0)
        {
            // the pitch envelope: SFZ's pitcheg_* for other players (they have no Peak or End level, so the
            // depth is the peak), and ours exactly
            const auto& p = g.penv;
            if (std::abs (p.peak) > 0.001f)
            {
                gl.add ("pitcheg_depth=" + num (p.amount * p.peak * 100));
                gl.add ("pitcheg_start=" + num (p.init / p.peak * 100));
                gl.add ("pitcheg_sustain=" + num (juce::jlimit (0.0f, 100.0f, p.sus / p.peak * 100)));
            }
            gl.add ("pitcheg_attack=" + num (p.attMs / 1000)); gl.add ("pitcheg_decay=" + num (p.decMs / 1000)); gl.add ("pitcheg_release=" + num (p.relMs / 1000));
        }
        {
            const auto& p = g.penv;
            if (p.on || p.amount != 0)
            {
                gl.add (juce::String ("edp_penv_on=") + (p.on ? "1" : "0")); gl.add ("edp_penv_amount=" + num (p.amount));
                gl.add ("edp_penv_initial=" + num (p.init * 100)); gl.add ("edp_penv_peak=" + num (p.peak * 100));
                gl.add ("edp_penv_sustain=" + num (p.sus * 100)); gl.add ("edp_penv_end=" + num (p.end * 100));
                gl.add ("edp_penv_attack=" + num (p.attMs / 1000)); gl.add ("edp_penv_decay=" + num (p.decMs / 1000)); gl.add ("edp_penv_release=" + num (p.relMs / 1000));
                gl.add ("edp_penv_attack_slope=" + num (p.attSlope)); gl.add ("edp_penv_decay_slope=" + num (p.decSlope)); gl.add ("edp_penv_release_slope=" + num (p.relSlope));
                gl.add (juce::String ("edp_penv_loop=") + (p.loop == 1 ? "trigger" : p.loop == 2 ? "loop" : "none"));
                gl.add ("edp_penv_time=" + num (p.loopMs / 1000)); gl.add ("edp_penv_timevel=" + num (p.timeVel));
            }
        }
        {
            // the Filter/Global settings: SFZ's own opcodes where there's one (for other players), and ours exactly
            auto s = [&] (const char* id, float d) { auto it = g.settings.find (id); return it != g.settings.end() ? it->second : d; };
            if (s ("k_fe_on", 0) > 0.5f && s ("k_fe_amount", 0) != 0 && g.ftype > 0)
            {
                const float pk = s ("k_fe_peak", 100);
                if (std::abs (pk) > 0.1f)
                {
                    gl.add ("fileg_depth=" + num (s ("k_fe_amount", 0) * pk));
                    gl.add ("fileg_start=" + num (s ("k_fe_init", 0) / pk * 100));
                    gl.add ("fileg_sustain=" + num (juce::jlimit (0.0f, 100.0f, s ("k_fe_sus", 0) / pk * 100)));
                }
                gl.add ("fileg_attack=" + num (s ("k_fe_att", 0) / 1000)); gl.add ("fileg_decay=" + num (s ("k_fe_dec", 600) / 1000));
                gl.add ("fileg_release=" + num (s ("k_fe_rel", 50) / 1000));
            }
            if (s ("k_a_init", -70) > -69.95f) gl.add ("ampeg_start=" + num (juce::Decibels::decibelsToGain (s ("k_a_init", -70)) * 100));
            if (s ("k_pan", 0) != 0) gl.add ("pan=" + num (s ("k_pan", 0)));
            if (s ("k_f_key", 0) != 0) gl.add ("fil_keytrack=" + num (s ("k_f_key", 0)));
            if (s ("k_f_vel", 0) != 0) gl.add ("fil_veltrack=" + num (s ("k_f_vel", 0) * 48));
            for (auto& [id, v] : g.settings) gl.add ("edp_" + id + "=" + num (v));
        }
        gl.add ("edp_ksel=" + num (g.select));
        gl.add ("edp_kselcc=" + juce::String (g.selectorCc));
        L.add (gl.joinIntoString (" "));
        const int selCc = g.selectorCc >= 0 ? g.selectorCc : 102;

        auto zs = prog.zones;
        std::stable_sort (zs.begin(), zs.end(), [] (const Zone& a, const Zone& b) { return a.lokey != b.lokey ? a.lokey < b.lokey : a.lovel < b.lovel; });
        for (auto& z : zs)
        {
            juce::StringArray o;
            o.add ("<region> sample=" + refFor (mapPath (z.path), dir));
            o.add ("lokey=" + juce::String (z.lokey)); o.add ("hikey=" + juce::String (z.hikey));
            o.add ("pitch_keycenter=" + juce::String (z.root));
            o.add ("lovel=" + juce::String (z.lovel)); o.add ("hivel=" + juce::String (z.hivel));
            if (z.tune != 0) o.add ("tune=" + num (z.tune));
            if (z.volume != 0) o.add ("volume=" + num (z.volume));
            if (z.pan != 0) o.add ("pan=" + num (z.pan));
            if (z.offset > 0) o.add ("offset=" + juce::String (z.offset));
            if (z.end >= 0) o.add ("end=" + juce::String (z.end));
            if (z.keytrack != 100) o.add ("pitch_keytrack=" + num (z.keytrack));
            if (z.veltrack != 100) o.add ("amp_veltrack=" + num (z.veltrack));
            if (z.selLo > 0 || z.selHi < 127)
                o.add ("locc" + juce::String (selCc) + "=" + juce::String (z.selLo) + " hicc" + juce::String (selCc) + "=" + juce::String (z.selHi));
            switch (z.loop)
            {
                case LoopMode::continuous:
                case LoopMode::sustain:
                    o.add (z.loop == LoopMode::continuous ? "loop_mode=loop_continuous" : "loop_mode=loop_sustain");
                    o.add ("loop_start=" + juce::String (z.loopStart));
                    if (z.loopEnd >= 0) o.add ("loop_end=" + juce::String (z.loopEnd));
                    if (z.xfade > 0) o.add ("loop_crossfade=" + num (z.xfade / 1000));
                    if (z.pingPong) o.add ("loop_type=alternate");
                    if (z.loopDetune != 0) o.add ("edp_loop_tune=" + num (z.loopDetune));
                    if (z.loop == LoopMode::sustain && z.releaseLoop > 0)
                    {
                        o.add (juce::String ("edp_release_loop=") + (z.releaseLoop == 2 ? "alternate" : "forward"));
                        if (z.releaseLoopStart >= 0) o.add ("edp_release_loop_start=" + juce::String (z.releaseLoopStart));
                        if (z.releaseXfade > 0) o.add ("edp_release_loop_crossfade=" + num (z.releaseXfade / 1000));
                        if (z.releaseDetune != 0) o.add ("edp_release_loop_tune=" + num (z.releaseDetune));
                    }
                    break;
                case LoopMode::oneShot: o.add ("loop_mode=one_shot"); break;
                case LoopMode::none:    o.add ("loop_mode=no_loop"); break;
            }
            if (z.reverse) o.add ("direction=reverse");
            if (z.xinHi > z.xinLo) { o.add ("xfin_lovel=" + juce::String (z.xinLo)); o.add ("xfin_hivel=" + juce::String (z.xinHi)); }
            if (z.xoutHi > z.xoutLo) { o.add ("xfout_lovel=" + juce::String (z.xoutLo)); o.add ("xfout_hivel=" + juce::String (z.xoutHi)); }
            L.add (o.joinIntoString (" "));
        }
        return L.joinIntoString ("\n") + "\n";
    }

    //==========================================================================
    // Copies each sample once into `folder`; a different file with the same name gets " 2", " 3"...
    struct Collected
    {
        std::map<juce::String, juce::String> newPath;   // old path -> new path
        int copied = 0, missing = 0;
        juce::String error;
    };

    inline Collected collect (const juce::StringArray& paths, const juce::File& folder)
    {
        Collected c;
        if (! folder.createDirectory()) { c.error = "couldn't create " + folder.getFullPathName(); return c; }
        std::map<juce::String, juce::String> taken;   // lower-case file name -> source
        for (auto& src : paths)
        {
            if (src.isEmpty() || c.newPath.count (src)) continue;
            const juce::File f (src);
            if (! f.existsAsFile()) { c.newPath[src] = src; ++c.missing; continue; }
            if (f.getParentDirectory() == folder)
            {
                c.newPath[src] = src; taken[f.getFileName().toLowerCase()] = src; continue;
            }
            juce::File dest;
            for (int n = 1; n < 1000; ++n)
            {
                const auto fname = n == 1 ? f.getFileName() : f.getFileNameWithoutExtension() + " " + juce::String (n) + f.getFileExtension();
                dest = folder.getChildFile (fname);
                auto it = taken.find (fname.toLowerCase());
                if (it != taken.end() && it->second == src) break;
                if (it == taken.end() && (! dest.exists() || dest.hasIdenticalContentTo (f))) break;
            }
            if (! (dest.existsAsFile() && dest.hasIdenticalContentTo (f)))
            {
                if (! f.copyFileTo (dest)) { c.error = "couldn't copy " + f.getFileName(); return c; }
                ++c.copied;
            }
            taken[dest.getFileName().toLowerCase()] = src;
            c.newPath[src] = dest.getFullPathName();
        }
        return c;
    }
}
