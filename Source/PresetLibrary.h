#pragma once

#include "Sfz.h"
#include <juce_data_structures/juce_data_structures.h>

// The list of .sfz presets, shared by every copy of the plugin on this computer.
// Kept in ~/Library/Application Support/EDP Sampler/Library.settings (macOS).
// It holds files you loaded or saved, and folders whose .sfz files are listed too.
class PresetLibrary
{
public:
    enum Kind { unknown = -1, drum = 0, keys = 1 };

    struct Entry
    {
        juce::File file;
        int kind = unknown;
        bool kindSet = false;      // kit or instrument chosen by hand (Treat as...), not detected
        bool inFolder = false;     // found by scanning a folder (rather than added by load / save)
        bool exists = true;
        juce::StringArray tags;
        bool isFolder = false;     // folder view: a folder row (file = the folder)
        int depth = 0, count = 0;  // folder view: indent; presets inside a folder
        juce::String label;        // folder view: the folder's name (may be "A/B" for a chain)
        bool hasTag (const juce::String& t) const { for (auto& x : tags) if (x.equalsIgnoreCase (t)) return true; return false; }
        juce::String name() const
        {
            if (isFolder) return label;
            auto n = file.getFileName();
            for (auto ext : { ".sfz.txt", ".sfz", ".txt" })
                if (n.endsWithIgnoreCase (ext)) return n.dropLastCharacters ((int) strlen (ext));
            return n;
        }
    };

    static juce::File& settingsFileOverride() { static juce::File f; return f; }   // for tests

    PresetLibrary()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Library";
        o.filenameSuffix = ".settings";
        o.folderName = "EDP Sampler";
        o.osxLibrarySubFolder = "Application Support";
        o.commonToAllUsers = false;
        props = settingsFileOverride() != juce::File() ? std::make_unique<juce::PropertiesFile> (settingsFileOverride(), o)
                                                       : std::make_unique<juce::PropertiesFile> (o);
    }

    juce::File settingsFile() const { return props->getFile(); }

    //==========================================================================
    // The last scan, remembered (in memory, and in a file next to the library's for the next time the host starts),
    // so the list can be shown straight away while a new scan runs.
    juce::File cacheFile() const { return settingsFile().getSiblingFile ("PresetCache.txt"); }
    static juce::CriticalSection& cacheLock() { static juce::CriticalSection c; return c; }
    static std::map<juce::String, std::vector<Entry>>& memoryCache() { static std::map<juce::String, std::vector<Entry>> m; return m; }

    // What the last scan found (empty if there's never been one)
    std::vector<Entry> cachedEntries() const
    {
        const auto key = cacheFile().getFullPathName();
        {
            const juce::ScopedLock sl (cacheLock());
            if (auto it = memoryCache().find (key); it != memoryCache().end()) return it->second;
        }
        std::vector<Entry> out;
        juce::StringArray lines;
        cacheFile().readLines (lines);
        if (lines.isEmpty() || lines[0] != "EDP preset cache 1") return out;
        out.reserve ((size_t) lines.size());
        for (int i = 1; i < lines.size(); ++i)
        {
            // kind|kindSet|inFolder|exists|tag,tag|path   (the path is everything after the fifth |, so it may contain |)
            const auto& line = lines[i];
            juce::StringArray f;
            int from = 0;
            for (int n = 0; n < 5 && from >= 0; ++n)
            {
                const int bar = line.indexOfChar (from, '|');
                if (bar < 0) { from = -1; break; }
                f.add (line.substring (from, bar));
                from = bar + 1;
            }
            if (from < 0) continue;
            Entry e;
            e.kind = f[0].getIntValue(); e.kindSet = f[1] == "1"; e.inFolder = f[2] == "1"; e.exists = f[3] == "1";
            e.tags = juce::StringArray::fromTokens (f[4], ",", "");
            e.tags.removeEmptyStrings();
            const auto path = line.substring (from);
            if (! juce::File::isAbsolutePath (path)) continue;
            e.file = juce::File (path);
            if (juce::File::isAbsolutePath (e.file.getFullPathName())) out.push_back (std::move (e));
        }
        const juce::ScopedLock sl (cacheLock());
        memoryCache()[key] = out;
        return out;
    }

    // Remembers a scan (any thread): in memory, and written to the file
    static void rememberEntries (const juce::File& cache, const std::vector<Entry>& es)
    {
        {
            const juce::ScopedLock sl (cacheLock());
            memoryCache()[cache.getFullPathName()] = es;
        }
        juce::String text;
        text.preallocateBytes (es.size() * 96);
        text << "EDP preset cache 1\n";
        for (auto& e : es)
            text << e.kind << "|" << (e.kindSet ? "1" : "0") << "|" << (e.inFolder ? "1" : "0") << "|" << (e.exists ? "1" : "0") << "|"
                 << e.tags.joinIntoString (",") << "|" << e.file.getFullPathName() << "\n";
        cache.replaceWithText (text, false, false, "\n");
    }

    // Has the library been changed by someone else (EDP Sampler and EDP Drum Rack share it, and so do other
    // instances) since we last wrote or asked? The first call only takes note.
    bool changedElsewhere()
    {
        const auto t = props->getFile().getLastModificationTime();
        if (lastSeen == juce::Time()) { lastSeen = t; return false; }
        if (t == lastSeen) return false;
        lastSeen = t;
        return true;
    }

    // small panel settings (view mode, closed folders)
    juce::String getSetting (const juce::String& key, const juce::String& fallback = {}) { props->reload(); return props->getValue (key, fallback); }
    void setSetting (const juce::String& key, const juce::String& value)
    {
        props->reload(); props->setValue (key, value); props->saveIfNeeded();
        lastSeen = props->getFile().getLastModificationTime();
    }

    // Where Save... and Collect and save... start (both plugins); none: the samples' folder.
    juce::File saveFolder()
    {
        const auto p = getSetting ("saveFolder");
        return juce::File::isAbsolutePath (p) && juce::File (p).isDirectory() ? juce::File (p) : juce::File();
    }
    void setSaveFolder (const juce::File& dir) { setSetting ("saveFolder", dir == juce::File() ? juce::String() : dir.getFullPathName()); }

    // Files you load or save join the list.
    void addFile (const juce::File& f, int kind)
    {
        auto lib = load();
        auto path = f.getFullPathName();
        for (auto c : lib) if (c.hasType ("FILE") && c["path"].toString() == path) { c.setProperty ("kind", kind, nullptr); save (lib); return; }
        lib.appendChild (juce::ValueTree ("FILE", { { "path", path }, { "kind", kind } }), nullptr);
        save (lib);
    }

    void removeFile (const juce::File& f)
    {
        auto lib = load();
        for (int i = lib.getNumChildren(); --i >= 0;)
            if (lib.getChild (i).hasType ("FILE") && lib.getChild (i)["path"].toString() == f.getFullPathName()) lib.removeChild (i, nullptr);
        save (lib);
    }

    void addFolder (const juce::File& dir)
    {
        auto lib = load();
        for (auto c : lib) if (c.hasType ("FOLDER") && c["path"].toString() == dir.getFullPathName()) return;
        lib.appendChild (juce::ValueTree ("FOLDER", { { "path", dir.getFullPathName() } }), nullptr);
        save (lib);
    }

    // Takes a folder out of the library, with every preset in it (or in its subfolders) that was added on its
    // own or by loading it, unless another folder still in the library has it. Their tags and kit/instrument
    // choices are kept, so adding the folder again brings them back.
    void removeFolder (const juce::File& dir)
    {
        auto lib = load();
        for (int i = lib.getNumChildren(); --i >= 0;)
            if (lib.getChild (i).hasType ("FOLDER") && lib.getChild (i)["path"].toString() == dir.getFullPathName()) lib.removeChild (i, nullptr);
        juce::Array<juce::File> others;
        for (auto c : lib) if (c.hasType ("FOLDER")) others.add (juce::File (c["path"].toString()));
        auto inside = [] (const juce::File& f, const juce::File& d) { return f.isAChildOf (d); };
        for (int i = lib.getNumChildren(); --i >= 0;)
        {
            auto c = lib.getChild (i);
            if (! c.hasType ("FILE")) continue;
            const juce::File f (c["path"].toString());
            if (! inside (f, dir)) continue;
            bool kept = false;
            for (auto& o : others) kept |= inside (f, o);
            if (! kept) lib.removeChild (i, nullptr);
        }
        save (lib);
    }

    //==========================================================================
    // Tags: kept here, by file, so your .sfz files aren't changed.
    static juce::String cleanTag (juce::String t) { return t.removeCharacters (",\n\r\t").trim().substring (0, 40); }

    // Tags are also written into the preset itself, as a comment line at the top ("// edp_tags: Loud, 909"), so they
    // go with the file when it's moved, copied or shared. SFZ players skip comment lines. The library keeps a copy,
    // which is what's used for files that can't be written to.
    static constexpr const char* tagMarker = "// edp_tags:";

    // The tags in a preset's text; false if it has no tag line. (One pass over the text: presets can be big.)
    static bool readTagLine (const juce::String& text, juce::StringArray& out)
    {
        out.clear();
        if (! text.contains (tagMarker)) return false;
        const auto s = text.toStdString();
        const std::string marker (tagMarker);
        bool found = false;
        for (size_t pos = 0; pos < s.size();)
        {
            size_t end = s.find ('\n', pos);
            if (end == std::string::npos) end = s.size();
            size_t a = s.find_first_not_of (" \t", pos);
            if (a < end && s.compare (a, marker.size(), marker) == 0)
            {
                found = true;
                const auto rest = juce::String::fromUTF8 (s.data() + a + marker.size(), (int) (end - a - marker.size()));
                for (auto& t : juce::StringArray::fromTokens (rest, ",", ""))
                    if (auto c = cleanTag (t); c.isNotEmpty() && ! out.contains (c, true)) out.add (c);
            }
            pos = end + 1;
        }
        return found;
    }

    // The text with its tag line replaced (or taken out, with no tags). Line endings are kept as they are.
    static juce::String withTagLine (const juce::String& text, const juce::StringArray& tags)
    {
        juce::String out = text;
        if (text.contains (tagMarker))
        {
            const auto s = text.toStdString();
            const std::string marker (tagMarker);
            std::string kept;
            kept.reserve (s.size());
            for (size_t pos = 0; pos < s.size();)
            {
                size_t end = s.find ('\n', pos);
                const size_t next = end == std::string::npos ? s.size() : end + 1;
                if (end == std::string::npos) end = s.size();
                size_t a = s.find_first_not_of (" \t", pos);
                if (! (a < end && s.compare (a, marker.size(), marker) == 0)) kept.append (s, pos, next - pos);
                pos = next;
            }
            out = juce::String::fromUTF8 (kept.data(), (int) kept.size());
        }
        if (tags.isEmpty()) return out;
        const juce::String nl = text.contains ("\r\n") ? "\r\n" : "\n";
        return juce::String (tagMarker) + " " + tags.joinIntoString (", ") + nl + out;
    }

    // Writes the tags into the preset. False if it couldn't (missing or read-only); the library's copy still has them.
    static bool writeTagLine (const juce::File& f, const juce::StringArray& tags)
    {
        if (! f.existsAsFile()) return false;
        const auto text = f.loadFileAsString();
        juce::StringArray have;
        const bool had = readTagLine (text, have);
        if (had ? have.joinIntoString (",") == tags.joinIntoString (",") : tags.isEmpty()) return true;
        if (! f.hasWriteAccess()) return false;
        return f.replaceWithText (withTagLine (text, tags), false, false, nullptr);
    }

    // Writes a batch of presets' tags into their files (path -> tags). What's remembered about each file is
    // brought up to date with its new modification time, so the next scan doesn't read them all again.
    void writeTagLines (const std::map<juce::String, juce::StringArray>& changed)
    {
        std::map<juce::String, juce::String> newTimes;
        for (auto& [path, tags] : changed)
        {
            const juce::File f (path);
            const auto before = f.getLastModificationTime();
            if (writeTagLine (f, tags) && f.getLastModificationTime() != before)
                newTimes[path] = juce::String (f.getLastModificationTime().toMilliseconds());
        }
        if (newTimes.empty()) return;
        auto lib = load();
        for (auto c : lib)
            if (c.hasType ("KIND"))
                if (auto it = newTimes.find (c["path"].toString()); it != newTimes.end()) c.setProperty ("mt", it->second, nullptr);
        save (lib);
    }

    // Tag colours. Each tag gets one from this palette automatically (the same name always gets the same colour);
    // picking one by hand is remembered.
    struct Swatch { const char* name; juce::uint32 argb; };
    static const std::vector<Swatch>& palette()
    {
        static const std::vector<Swatch> p {
            { "Red", 0xffff6b6b }, { "Orange", 0xffffa94d }, { "Yellow", 0xffffd43b }, { "Green", 0xff69db7c },
            { "Teal", 0xff38d9a9 }, { "Blue", 0xff4dabf7 }, { "Indigo", 0xff748ffc }, { "Purple", 0xffb197fc },
            { "Pink", 0xfff783ac }, { "Grey", 0xffadb5bd } };
        return p;
    }

    static juce::Colour autoColour (const juce::String& tag)
    {
        juce::uint32 h = 2166136261u;
        for (auto c : tag.toLowerCase()) { h ^= (juce::uint32) c; h *= 16777619u; }
        return juce::Colour (palette()[h % (juce::uint32) (palette().size() - 1)].argb);   // grey is only by choice
    }

    // every tag's colour, for drawing (one read of the library)
    std::map<juce::String, juce::Colour> tagColours()
    {
        std::map<juce::String, juce::Colour> picked, out;   // lower-case tag -> colour
        auto lib = load();
        for (auto c : lib)
            if (c.hasType ("TAGCOLOUR")) picked[c["tag"].toString().toLowerCase()] = juce::Colour::fromString (c["colour"].toString());
        for (auto c : lib)
            if (c.hasType ("TAGS"))
                for (auto& t : juce::StringArray::fromTokens (c["tags"].toString(), ",", ""))
                {
                    const auto k = t.toLowerCase();
                    if (out.count (k)) continue;
                    auto it = picked.find (k);
                    out[k] = it != picked.end() ? it->second : autoColour (t);
                }
        return out;
    }

    juce::Colour tagColour (const juce::String& tag) { return colourIn (load(), tag); }

    void setTagColour (const juce::String& tag, juce::Colour c)
    {
        auto lib = load();
        removeColour (lib, tag);
        lib.appendChild (juce::ValueTree ("TAGCOLOUR", { { "tag", tag }, { "colour", c.toString() } }), nullptr);
        save (lib);
    }

    juce::StringArray tagsFor (const juce::File& f)
    {
        return tagsIn (load(), f.getFullPathName());
    }

    void setTags (const juce::File& f, juce::StringArray tags)
    {
        auto lib = load();
        juce::StringArray clean;
        for (auto& t : tags) { auto c = cleanTag (t); if (c.isNotEmpty() && ! clean.contains (c, true)) clean.add (c); }
        for (int i = lib.getNumChildren(); --i >= 0;)
            if (lib.getChild (i).hasType ("TAGS") && lib.getChild (i)["path"].toString() == f.getFullPathName()) lib.removeChild (i, nullptr);
        if (! clean.isEmpty())
            lib.appendChild (juce::ValueTree ("TAGS", { { "path", f.getFullPathName() }, { "tags", clean.joinIntoString (",") } }), nullptr);
        save (lib);
        writeTagLines ({ { f.getFullPathName(), clean } });
    }

    // Adds (or removes) a tag on many presets at once; with an empty tag and add == false, removes all their tags.
    void changeTags (const juce::Array<juce::File>& files, const juce::String& tag, bool add)
    {
        const auto t = cleanTag (tag);
        auto lib = load();
        std::map<juce::String, juce::ValueTree> nodes;
        std::map<juce::String, juce::StringArray> changed;
        for (auto c : lib) if (c.hasType ("TAGS")) nodes[c["path"].toString()] = c;
        for (auto& f : files)
        {
            const auto path = f.getFullPathName();
            auto it = nodes.find (path);
            auto tags = it != nodes.end() ? juce::StringArray::fromTokens (it->second["tags"].toString(), ",", "") : juce::StringArray();
            if (t.isEmpty() && ! add) tags.clear();
            else if (add) tags.addIfNotAlreadyThere (t, true);
            else tags.removeString (t, true);
            if (it != nodes.end())
            {
                if (tags.isEmpty()) { lib.removeChild (it->second, nullptr); nodes.erase (it); }
                else it->second.setProperty ("tags", tags.joinIntoString (","), nullptr);
            }
            else if (! tags.isEmpty())
            {
                juce::ValueTree n ("TAGS", { { "path", path }, { "tags", tags.joinIntoString (",") } });
                lib.appendChild (n, nullptr);
                nodes[path] = n;
            }
            changed[path] = tags;
        }
        save (lib);
        writeTagLines (changed);
    }

    void toggleTag (const juce::File& f, const juce::String& tag)
    {
        auto t = tagsFor (f);
        const int i = t.indexOf (tag, true);
        if (i >= 0) t.remove (i); else t.add (tag);
        setTags (f, t);
    }

    // every tag in use, sorted
    juce::StringArray allTags()
    {
        juce::StringArray out;
        for (auto c : load())
            if (c.hasType ("TAGS"))
                for (auto& t : juce::StringArray::fromTokens (c["tags"].toString(), ",", ""))
                    if (! out.contains (t, true)) out.add (t);
        out.sortNatural();
        return out;
    }

    // rename (or with an empty name, remove) a tag on every preset
    void renameTag (const juce::String& from, const juce::String& to)
    {
        auto lib = load();
        const auto clean = cleanTag (to);
        for (auto c : lib)   // a hand-picked colour goes with the new name, and is dropped with a deleted tag
            if (c.hasType ("TAGCOLOUR") && c["tag"].toString().equalsIgnoreCase (from))
            {
                if (clean.isEmpty()) { lib.removeChild (c, nullptr); break; }
                removeColour (lib, clean);
                c.setProperty ("tag", clean, nullptr);
                break;
            }
        std::map<juce::String, juce::StringArray> changed;
        for (int i = lib.getNumChildren(); --i >= 0;)
        {
            auto c = lib.getChild (i);
            if (! c.hasType ("TAGS")) continue;
            auto t = juce::StringArray::fromTokens (c["tags"].toString(), ",", "");
            if (! t.contains (from, true)) continue;
            juce::StringArray next;
            for (auto& x : t)
            {
                auto y = x.equalsIgnoreCase (from) ? clean : x;
                if (y.isNotEmpty() && ! next.contains (y, true)) next.add (y);
            }
            changed[c["path"].toString()] = next;
            if (next.isEmpty()) lib.removeChild (i, nullptr);
            else c.setProperty ("tags", next.joinIntoString (","), nullptr);
        }
        save (lib);
        writeTagLines (changed);
    }

    juce::Array<juce::File> folders()
    {
        juce::Array<juce::File> out;
        for (auto c : load()) if (c.hasType ("FOLDER")) out.add (juce::File (c["path"].toString()));
        return out;
    }

    // Everything in the library, sorted by name. Folders are scanned each time.
    // Preset names sort without numbers, punctuation and spaces at the start ("01. Kick", "_Kick" and "(808) Kick" all go under K).
    static juce::String sortKey (const juce::String& name)
    {
        auto p = name.getCharPointer();
        while (! p.isEmpty() && ! juce::CharacterFunctions::isLetter (*p)) ++p;
        return p.isEmpty() ? name : juce::String (p);
    }
    static bool sortsBefore (const Entry& a, const Entry& b)
    {
        int c = sortKey (a.name()).compareNatural (sortKey (b.name()));
        if (c == 0) c = a.name().compareNatural (b.name());
        return c != 0 ? c < 0 : a.file.getFullPathName() < b.file.getFullPathName();
    }

    // A copy of the library, for scanning on another thread.
    juce::ValueTree snapshot() { return load(); }

    // A kit-or-instrument result worked out during a scan, to remember (by file and modification time).
    // Also the tags found in its tag line, if it has one (they replace the library's copy).
    struct KindUpdate { juce::String path, mt; int kind = unknown; bool hasTagLine = false; juce::StringArray tags; };

    // Every preset: listed files and the .sfz files in watched folders (all subfolders), with kinds and tags.
    // Only touches its arguments, so it can run on a background thread; `cancel` stops it early.
    static std::vector<Entry> scan (const juce::ValueTree& lib, std::vector<KindUpdate>& kindUpdates, const std::atomic<bool>* cancel = nullptr)
    {
        std::map<juce::String, std::pair<juce::String, int>> kinds;   // path -> (mtime, kind)
        std::set<juce::String> tagsRead;                              // files whose tag line has been read at that mtime
        std::map<juce::String, int> setKinds;                         // path -> kind chosen by hand
        std::map<juce::String, juce::StringArray> tags;
        for (auto c : lib)
        {
            if (c.hasType ("KIND") && (int) c.getProperty ("v", 1) == detectVersion)
            {
                kinds[c["path"].toString()] = { c["mt"].toString(), (int) c["kind"] };
                if ((bool) c.getProperty ("t", false)) tagsRead.insert (c["path"].toString());
            }
            else if (c.hasType ("SETKIND")) setKinds[c["path"].toString()] = (int) c["kind"];
            else if (c.hasType ("TAGS")) tags[c["path"].toString()] = juce::StringArray::fromTokens (c["tags"].toString(), ",", "");
        }
        auto kindOf = [&] (const juce::File& f)
        {
            const auto path = f.getFullPathName();
            const auto mt = juce::String (f.getLastModificationTime().toMilliseconds());
            auto known = kinds.find (path);
            const bool same = known != kinds.end() && known->second.first == mt;
            if (same && tagsRead.count (path)) return known->second.second;
            // new or changed since it was last read: work out its kind (unless only its tags haven't been read yet,
            // as after updating to tags in files, which is quick), and read its tags
            const auto text = f.loadFileAsString();
            const int k = same ? known->second.second : detectKindIn (text, f);
            KindUpdate u { path, mt, k };
            tagsRead.insert (path);
            u.hasTagLine = readTagLine (text, u.tags);
            if (u.hasTagLine)
            {
                if (u.tags.isEmpty()) tags.erase (path); else tags[path] = u.tags;
            }
            else if (auto t = tags.find (path); t != tags.end() && ! t->second.isEmpty() && f.hasWriteAccess()
                     && f.replaceWithText (withTagLine (text, t->second), false, false, nullptr))
            {
                u.mt = juce::String (f.getLastModificationTime().toMilliseconds());   // tagged before tags went in files: write them in now
            }
            kinds[path] = { u.mt, k };
            kindUpdates.push_back (u);
            return k;
        };
        auto stop = [cancel] { return cancel != nullptr && cancel->load(); };

        std::map<juce::String, Entry> byPath;
        for (auto c : lib)
            if (c.hasType ("FILE"))
            {
                if (stop()) return {};
                Entry e;
                e.file = juce::File (c["path"].toString());
                e.kind = c.getProperty ("kind", (int) unknown);
                e.exists = e.file.existsAsFile();
                if (e.exists) { const int k = kindOf (e.file); if (e.kind == unknown) e.kind = k; }
                byPath[e.file.getFullPathName()] = e;
            }

        for (auto c : lib)
        {
            if (! c.hasType ("FOLDER")) continue;
            juce::File dir (c["path"].toString());
            if (! dir.isDirectory()) continue;
            int seen = 0, files = 0;
            // every subfolder, however deep; any capitalisation (.sfz, .SFZ, .sfz.txt)
            for (const auto& it : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
            {
                if ((++files & 255) == 0 && stop()) return {};
                auto f = it.getFile();
                const auto n = f.getFileName();
                if (n.startsWith (".") || ! (n.endsWithIgnoreCase (".sfz") || n.endsWithIgnoreCase (".sfz.txt"))) continue;
                if (stop()) return {};          // reading presets can be slow: stop promptly when the window closes
                if (++seen > 20000) break;
                auto& e = byPath[f.getFullPathName()];
                if (e.file == juce::File()) { e.file = f; e.inFolder = true; }
                e.exists = true;
                const int k = kindOf (f);
                if (e.kind == unknown) e.kind = k;
            }
        }

        std::vector<Entry> out;
        out.reserve (byPath.size());
        for (auto& [p, e] : byPath)
        {
            if (auto it = tags.find (p); it != tags.end()) e.tags = it->second;
            if (auto it = setKinds.find (p); it != setKinds.end()) { e.kind = it->second; e.kindSet = true; }
            out.push_back (e);
        }
        std::sort (out.begin(), out.end(), sortsBefore);
        return out;
    }

    // Treat these presets as kits (drum) or instruments (keys) whatever their contents say; unknown = detect again.
    void setKind (const juce::Array<juce::File>& files, int kind)
    {
        auto lib = load();
        std::set<juce::String> paths;
        for (auto& f : files) paths.insert (f.getFullPathName());
        for (int i = lib.getNumChildren(); --i >= 0;)
        {
            auto c = lib.getChild (i);
            if (! paths.count (c["path"].toString())) continue;
            if (c.hasType ("SETKIND")) lib.removeChild (i, nullptr);
            else if (c.hasType ("FILE")) c.removeProperty ("kind", nullptr);   // what it was last loaded as doesn't count either
        }
        if (kind != unknown)
            for (auto& p : paths) lib.appendChild (juce::ValueTree ("SETKIND", { { "path", p }, { "kind", kind } }), nullptr);
        save (lib);
    }

    // Remembers what a scan worked out (one save).
    void storeKinds (const std::vector<KindUpdate>& updates)
    {
        if (updates.empty()) return;
        auto lib = load();
        std::map<juce::String, juce::ValueTree> nodes;
        for (auto c : lib) if (c.hasType ("KIND")) nodes[c["path"].toString()] = c;
        for (auto& u : updates)
        {
            if (u.hasTagLine)   // the file's tags are the ones that count
            {
                for (int i = lib.getNumChildren(); --i >= 0;)
                    if (lib.getChild (i).hasType ("TAGS") && lib.getChild (i)["path"].toString() == u.path) lib.removeChild (i, nullptr);
                if (! u.tags.isEmpty()) lib.appendChild (juce::ValueTree ("TAGS", { { "path", u.path }, { "tags", u.tags.joinIntoString (",") } }), nullptr);
            }
            auto it = nodes.find (u.path);
            if (it != nodes.end()) { it->second.setProperty ("mt", u.mt, nullptr); it->second.setProperty ("kind", u.kind, nullptr); it->second.setProperty ("v", detectVersion, nullptr); it->second.setProperty ("t", true, nullptr); }
            else
            {
                juce::ValueTree k ("KIND", { { "path", u.path }, { "mt", u.mt }, { "kind", u.kind }, { "v", detectVersion }, { "t", true } });
                lib.appendChild (k, nullptr);
                nodes[u.path] = k;
            }
        }
        save (lib);
    }

    // The same, all at once on this thread.
    std::vector<Entry> entries()
    {
        std::vector<KindUpdate> updates;
        auto out = scan (load(), updates);
        storeKinds (updates);
        return out;
    }

    // Every preset's tags (one read), for updating a list after tagging without scanning folders again.
    std::map<juce::String, juce::StringArray> tagsByPath()
    {
        std::map<juce::String, juce::StringArray> out;
        for (auto c : load()) if (c.hasType ("TAGS")) out[c["path"].toString()] = juce::StringArray::fromTokens (c["tags"].toString(), ",", "");
        return out;
    }

    // Is this .sfz a drum kit (one sample per key) or a keys instrument? Files EDP saved say which; others are judged
    // by most of their samples, so a kit with a looped pad or a pad over a few keys is still a kit.
    static constexpr int detectVersion = 2;     // bump when detectKind changes, so remembered answers are worked out again
    static int detectKind (const juce::File& f) { return detectKindIn (f.loadFileAsString(), f); }
    static int detectKindIn (juce::String text, const juce::File& f)
    {
        text = withTagLine (text, {});   // a tag can't make it look like a kit or an instrument
        if (text.contains ("(Drum mode)")) return drum;
        if (text.contains ("(Keys mode)")) return keys;
        auto parsed = Sfz::parseText (text, f.getParentDirectory());
        if (parsed.regions.empty()) return unknown;
        std::set<int> notes;
        int ranged = 0, looped = 0;
        const int n = (int) parsed.regions.size();
        for (auto& r : parsed.regions)
        {
            const int lo = r.key ("lokey", 0), hi = r.key ("hikey", 127);
            if (lo != hi) ++ranged;
            if (r.has ("loop_start") || r.str ("loop_mode").startsWith ("loop_")) ++looped;
            notes.insert (lo);
        }
        if (ranged * 2 > n || looped * 2 > n) return keys;       // mostly key ranges, or mostly looped: an instrument
        // one sample per key: a kit, unless it's a chromatic run of pitched notes (a sampled piano, say)
        return notes.size() >= 24 && *notes.rbegin() - *notes.begin() + 1 == (int) notes.size() ? keys : drum;
    }

    // The extension a preset keeps when it's renamed (".sfz" or ".sfz.txt").
    static juce::String extensionOf (const juce::File& f)
    {
        auto n = f.getFileName();
        for (auto ext : { ".sfz.txt", ".sfz", ".txt" })
            if (n.endsWithIgnoreCase (ext)) return n.getLastCharacters ((int) strlen (ext));
        return f.getFileExtension();
    }

    // Renames a preset file on disk and moves its list entry, tags and cached kind to the new name.
    // Returns an empty string on success, otherwise a reason it couldn't be done.
    juce::String rename (const juce::File& from, const juce::String& newName, juce::File& renamedTo)
    {
        auto base = juce::File::createLegalFileName (newName.trim());
        for (auto ext : { ".sfz.txt", ".sfz" })   // someone typing "Kit.sfz" means "Kit"
            if (base.endsWithIgnoreCase (ext)) base = base.dropLastCharacters ((int) strlen (ext)).trim();
        if (base.isEmpty() || base.startsWith (".")) return "That name can't be used.";
        if (! from.existsAsFile()) return "The file isn't there any more.";
        const auto to = from.getSiblingFile (base + extensionOf (from));
        if (to.getFullPathName() == from.getFullPathName()) { renamedTo = from; return {}; }
        const bool caseOnly = to.getFullPathName().equalsIgnoreCase (from.getFullPathName());
        if (! caseOnly && to.exists()) return "There's already a file called \"" + to.getFileName() + "\" in that folder.";
        if (caseOnly)   // macOS ignores case, so go through a temporary name
        {
            auto tmp = from.getNonexistentSibling (false).getSiblingFile (from.getFileName() + ".renaming");
            if (! from.moveFileTo (tmp) || ! tmp.moveFileTo (to)) return "The file couldn't be renamed.";
        }
        else if (! from.moveFileTo (to)) return "The file couldn't be renamed (is it read-only?).";

        relocate (from, to);
        renamedTo = to;
        return {};
    }

    // A preset was moved (or found somewhere else): its list entry, tags and cached kind follow it.
    // If the new place is already listed, the two entries become one and their tags are combined.
    void relocate (const juce::File& from, const juce::File& to) { relocateMany ({ { from, to } }); }

    void relocateMany (const std::vector<std::pair<juce::File, juce::File>>& moves)
    {
        if (moves.empty()) return;
        auto lib = load();
        for (auto& [from, to] : moves) relocateIn (lib, from.getFullPathName(), to.getFullPathName());
        save (lib);
        std::map<juce::String, juce::StringArray> changed;     // the found file gets the tags too
        for (auto& [from, to] : moves) changed[to.getFullPathName()] = tagsIn (lib, to.getFullPathName());
        writeTagLines (changed);
    }

    // Presets in the list whose files are gone.
    juce::Array<juce::File> missingFiles()
    {
        juce::Array<juce::File> out;
        for (auto c : load())
            if (c.hasType ("FILE") && ! juce::File (c["path"].toString()).existsAsFile()) out.add (juce::File (c["path"].toString()));
        return out;
    }

    // Looks through a folder (and its subfolders) for missing presets, by file name, and relinks the ones it finds.
    // With several files of the same name, the one in a folder with the same name as before wins.
    // Returns the old -> new files.
    std::vector<std::pair<juce::File, juce::File>> findMissingIn (const juce::File& dir)
    {
        auto found = findMatches (missingFiles(), dir);
        relocateMany (found);
        return found;
    }

    // The search part of findMissingIn, which only reads the disk (safe on a background thread).
    static std::vector<std::pair<juce::File, juce::File>> findMatches (const juce::Array<juce::File>& missing, const juce::File& dir,
                                                                       const std::atomic<bool>* cancel = nullptr)
    {
        std::vector<std::pair<juce::File, juce::File>> found;
        if (missing.isEmpty() || ! dir.isDirectory()) return found;
        std::multimap<juce::String, juce::File> byName;
        int seen = 0;
        for (const auto& e : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
        {
            if (++seen > 100000 || ((seen & 255) == 0 && cancel != nullptr && cancel->load())) break;
            const auto f = e.getFile();
            const auto n = f.getFileName().toLowerCase();
            if (n.endsWith (".sfz") || n.endsWith (".sfz.txt")) byName.emplace (n, f);
        }
        for (auto& m : missing)
        {
            auto range = byName.equal_range (m.getFileName().toLowerCase());
            juce::File best;
            for (auto it = range.first; it != range.second; ++it)
                if (best == juce::File() || it->second.getParentDirectory().getFileName().equalsIgnoreCase (m.getParentDirectory().getFileName())) best = it->second;
            if (best != juce::File()) found.push_back ({ m, best });
        }
        return found;
    }

private:
    static void relocateIn (juce::ValueTree& lib, const juce::String& a, const juce::String& b)
    {
        if (a == b) return;
        auto tags = tagsIn (lib, b);
        tags.addArray (tagsIn (lib, a));
        tags.removeDuplicates (true);
        bool hasFile = false;
        for (auto c : lib) if (c.hasType ("FILE") && c["path"].toString() == b) hasFile = true;
        for (int i = lib.getNumChildren(); --i >= 0;)
        {
            auto c = lib.getChild (i);
            const auto p = c["path"].toString();
            if (c.hasType ("TAGS") && (p == a || p == b)) lib.removeChild (i, nullptr);
            else if (c.hasType ("KIND") && p == a) lib.removeChild (i, nullptr);
            else if (c.hasType ("SETKIND") && p == a) c.setProperty ("path", b, nullptr);
            else if (c.hasType ("FILE") && p == a) { if (hasFile) lib.removeChild (i, nullptr); else c.setProperty ("path", b, nullptr); }
        }
        if (! tags.isEmpty()) lib.appendChild (juce::ValueTree ("TAGS", { { "path", b }, { "tags", tags.joinIntoString (",") } }), nullptr);
    }

    static juce::Colour colourIn (const juce::ValueTree& lib, const juce::String& tag)
    {
        for (auto c : lib)
            if (c.hasType ("TAGCOLOUR") && c["tag"].toString().equalsIgnoreCase (tag))
                return juce::Colour::fromString (c["colour"].toString());
        return autoColour (tag);
    }

    static void removeColour (juce::ValueTree& lib, const juce::String& tag)
    {
        for (int i = lib.getNumChildren(); --i >= 0;)
            if (lib.getChild (i).hasType ("TAGCOLOUR") && lib.getChild (i)["tag"].toString().equalsIgnoreCase (tag)) lib.removeChild (i, nullptr);
    }

    static juce::StringArray tagsIn (const juce::ValueTree& lib, const juce::String& path)
    {
        for (auto c : lib)
            if (c.hasType ("TAGS") && c["path"].toString() == path)
                return juce::StringArray::fromTokens (c["tags"].toString(), ",", "");
        return {};
    }

    juce::ValueTree load()
    {
        props->reload();
        if (auto xml = props->getXmlValue ("library")) return juce::ValueTree::fromXml (*xml);
        return juce::ValueTree ("LIBRARY");
    }

    void save (const juce::ValueTree& lib)
    {
        if (auto xml = lib.createXml()) props->setValue ("library", xml.get());
        props->saveIfNeeded();
        lastSeen = props->getFile().getLastModificationTime();      // our own change
    }
    juce::Time lastSeen;

    std::unique_ptr<juce::PropertiesFile> props;
};
