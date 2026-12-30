#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#ifndef EDP_VERSION_STRING
 #define EDP_VERSION_STRING "0.0.0"
#endif
#ifndef EDP_GITHUB_REPO
 #define EDP_GITHUB_REPO "ebbnflow98/EDP-Sampler"
#endif

// Checks GitHub for a newer release, and installs it: downloads EDP-Sampler-macOS.zip and swaps the
// installed EDP Sampler.vst3 / .component for the new ones (they take effect the next time the host starts).
namespace Updater
{
    inline juce::String currentVersion() { return EDP_VERSION_STRING; }
    inline juce::String repo()           { return EDP_GITHUB_REPO; }
    inline juce::String releasesPage()   { return "https://github.com/" + repo() + "/releases"; }

    struct Release
    {
        juce::String version;     // "1.2.0" (from the tag "v1.2.0")
        juce::String pageUrl;     // the release's page
        juce::String zipUrl;      // EDP-Sampler-macOS.zip
    };

    // 1.10.0 > 1.9.2; "v" in front and anything after "-" (1.2.0-beta) are ignored. -1, 0 or 1.
    inline int compareVersions (juce::String a, juce::String b)
    {
        auto parts = [] (juce::String v)
        {
            v = v.trim().trimCharactersAtStart ("vV").upToFirstOccurrenceOf ("-", false, false);
            auto p = juce::StringArray::fromTokens (v, ".", "");
            while (p.size() < 3) p.add ("0");
            return p;
        };
        auto pa = parts (a), pb = parts (b);
        for (int i = 0; i < juce::jmax (pa.size(), pb.size()); ++i)
        {
            const int x = pa[i].getIntValue(), y = pb[i].getIntValue();
            if (x != y) return x < y ? -1 : 1;
        }
        return 0;
    }

    // GitHub's "latest release" answer -> what we need (nothing if it isn't usable).
    inline std::optional<Release> parseRelease (const juce::String& json)
    {
        const auto v = juce::JSON::parse (json);
        if (! v.isObject()) return std::nullopt;
        Release r;
        r.version = v["tag_name"].toString().trimCharactersAtStart ("vV");
        r.pageUrl = v["html_url"].toString();
        if (r.version.isEmpty() || (bool) v["draft"] || (bool) v["prerelease"]) return std::nullopt;
        if (auto* assets = v["assets"].getArray())
            for (auto& a : *assets)
                if (a["name"].toString().endsWithIgnoreCase ("-macOS.zip")) r.zipUrl = a["browser_download_url"].toString();
        return r;
    }

    // Asks GitHub (blocking: call from a background thread).
    inline std::optional<Release> fetchLatest (juce::String& error)
    {
        juce::URL url ("https://api.github.com/repos/" + repo() + "/releases/latest");
        int status = 0;
        auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                             .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: EDP-Sampler")
                                             .withConnectionTimeoutMs (10000)
                                             .withStatusCode (&status));
        if (in == nullptr) { error = "Couldn't reach GitHub"; return std::nullopt; }
        const auto body = in->readEntireStreamAsString();
        if (status == 404) { error = "No releases yet"; return std::nullopt; }
        if (status != 200) { error = "GitHub answered " + juce::String (status); return std::nullopt; }
        auto r = parseRelease (body);
        if (! r) error = "Couldn't read the release";
        return r;
    }

    // Downloads to a file (blocking), with progress 0..1.
    inline bool download (const juce::String& from, const juce::File& to, std::function<void (float)> progress, juce::String& error)
    {
        int status = 0;
        auto in = juce::URL (from).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                          .withExtraHeaders ("User-Agent: EDP-Sampler")
                                                          .withConnectionTimeoutMs (15000)
                                                          .withNumRedirectsToFollow (8)
                                                          .withStatusCode (&status));
        if (in == nullptr || (status != 0 && status != 200)) { error = "Download failed" + (status ? " (" + juce::String (status) + ")" : juce::String()); return false; }
        to.deleteFile();
        juce::FileOutputStream out (to);
        if (! out.openedOk()) { error = "Couldn't write " + to.getFullPathName(); return false; }
        const auto total = in->getTotalLength();
        juce::HeapBlock<char> buf (65536);
        juce::int64 got = 0;
        while (! in->isExhausted())
        {
            const int n = in->read (buf.get(), 65536);
            if (n <= 0) break;
            out.write (buf.get(), (size_t) n);
            got += n;
            if (progress && total > 0) progress ((float) got / (float) total);
        }
        out.flush();
        if (got == 0) { error = "Download was empty"; return false; }
        return true;
    }

    // Where a plugin bundle is installed now: where this copy runs from (VST3), else the first existing
    // one of /Library/... and ~/Library/..., else next to the other format's folder.
    inline juce::File installedBundle (const juce::String& name, const juce::String& folder, const juce::File& running)
    {
        if (running.getFileName() == name) return running;
        for (auto root : { juce::File ("/Library/Audio/Plug-Ins"),
                           juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Plug-Ins") })
            if (root.getChildFile (folder).getChildFile (name).exists()) return root.getChildFile (folder).getChildFile (name);
        return {};
    }

    // The bundle this code is running from (e.g. .../EDP Sampler.vst3), if any.
    inline juce::File runningBundle()
    {
        for (auto f = juce::File::getSpecialLocation (juce::File::currentExecutableFile); f != f.getParentDirectory(); f = f.getParentDirectory())
            if (f.hasFileExtension ("vst3;component;app")) return f;
        return {};
    }

    // Where each plugin in the download goes: over the installed copy (the running one first), else next to the
    // other installed plugins (a plugin that's new, like EDP Drum Rack after the split, goes with EDP Sampler),
    // else /Library/Audio/Plug-Ins.
    inline std::map<juce::String, juce::File> installTargets (const juce::File& running)
    {
        const juce::StringArray products { "EDP Sampler", "EDP Drum Rack" };
        const std::pair<const char*, const char*> formats[] { { ".vst3", "VST3" }, { ".component", "Components" } };
        juce::File root;       // the Plug-Ins folder already in use, if any
        for (auto& pr : products)
            for (auto& [ext, folder] : formats)
                if (auto f = installedBundle (pr + ext, folder, running); f != juce::File() && root == juce::File())
                    root = f.getParentDirectory().getParentDirectory();
        if (root == juce::File()) root = juce::File ("/Library/Audio/Plug-Ins");
        std::map<juce::String, juce::File> t;
        for (auto& pr : products)
            for (auto& [ext, folder] : formats)
            {
                auto f = installedBundle (pr + ext, folder, running);
                t[pr + ext] = f != juce::File() ? f : root.getChildFile (folder).getChildFile (pr + ext);
            }
        return t;
    }

    // Unzips (macOS: ditto, which keeps permissions and signatures), then swaps each bundle in place:
    // the new copy goes in next to the old one first, so a failure leaves the old one as it was.
    // `targets`: bundle name ("EDP Sampler.vst3") -> where it goes. Returns an empty string on success.
    inline juce::String install (const juce::File& zip, const std::map<juce::String, juce::File>& targets, juce::StringArray& installed)
    {
        auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("EDP Sampler update", "");
        work.createDirectory();
       #if JUCE_MAC
        juce::ChildProcess unzip;
        if (! unzip.start (juce::StringArray { "/usr/bin/ditto", "-x", "-k", zip.getFullPathName(), work.getFullPathName() }) || ! unzip.waitForProcessToFinish (60000)
            || unzip.getExitCode() != 0)
            return "Couldn't unpack the download";
       #else
        juce::ZipFile z (zip);
        if (z.getNumEntries() == 0 || z.uncompressTo (work).failed()) return "Couldn't unpack the download";
       #endif

        juce::String problems;
        for (auto& [name, target] : targets)
        {
            juce::File fresh;
            for (const auto& e : juce::RangedDirectoryIterator (work, true, name, juce::File::findDirectories))
                { fresh = e.getFile(); break; }
            if (fresh == juce::File() || target == juce::File()) continue;
            const auto dir = target.getParentDirectory();
            if (! dir.createDirectory() || ! dir.hasWriteAccess()) { problems << "No permission to write to " << dir.getFullPathName() << "\n"; continue; }
            const auto incoming = dir.getChildFile (name + ".new");
            incoming.deleteRecursively();
           #if JUCE_MAC
            juce::ChildProcess cp;
            const bool copied = cp.start (juce::StringArray { "/usr/bin/ditto", fresh.getFullPathName(), incoming.getFullPathName() })
                                && cp.waitForProcessToFinish (60000) && cp.getExitCode() == 0;
           #else
            const bool copied = fresh.copyDirectoryTo (incoming);
           #endif
            if (! copied) { incoming.deleteRecursively(); problems << "Couldn't copy " << name << "\n"; continue; }
            const auto old = work.getChildFile ("old " + name);
            if (target.exists() && ! target.moveFileTo (old)) { incoming.deleteRecursively(); problems << "Couldn't replace " << target.getFullPathName() << "\n"; continue; }
            if (! incoming.moveFileTo (target)) { old.moveFileTo (target); problems << "Couldn't install " << name << "\n"; continue; }
           #if JUCE_MAC
            juce::ChildProcess x;   // keep the executables executable, and nothing quarantined
            x.start (juce::StringArray { "/usr/bin/xattr", "-dr", "com.apple.quarantine", target.getFullPathName() });
            x.waitForProcessToFinish (5000);
            juce::ChildProcess c;
            c.start (juce::StringArray { "/bin/chmod", "-R", "u+rwX,go+rX", target.getFullPathName() });
            c.waitForProcessToFinish (5000);
           #endif
            installed.add (target.getFullPathName());
        }
        work.deleteRecursively();
        if (installed.isEmpty() && problems.isEmpty()) return "The download didn't contain the plugins";
        return problems.trim();
    }

    // Settings: check on startup (on by default), and when it last checked.
    // A fresh one each time (it's a small file), never kept: a PropertiesFile is a JUCE Timer, and one kept in a
    // static outlives JUCE's event system when the host removes the last copy of the plugin, which can crash the host.
    inline std::unique_ptr<juce::PropertiesFile> settings()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Updates"; o.filenameSuffix = ".settings";
        o.folderName = "EDP Sampler"; o.osxLibrarySubFolder = "Application Support";
        o.millisecondsBeforeSaving = 0;     // saved as soon as it's changed
        return std::make_unique<juce::PropertiesFile> (o);
    }
    inline bool checkOnStartup()          { return settings()->getBoolValue ("checkOnStartup", true); }
    inline void setCheckOnStartup (bool b) { settings()->setValue ("checkOnStartup", b); settings()->saveIfNeeded(); }

    // One shared check per run of the host, at most once a day unless asked for: every plugin window asks this.
    struct State
    {
        enum Phase { idle, checking, upToDate, available, downloading, installed, failed };
        std::atomic<int> phase { idle };
        std::atomic<float> progress { 0 };
        juce::CriticalSection lock;
        Release latest;
        juce::String message;
    };
    inline State& state() { static State s; return s; }

    inline void check (bool force)
    {
        auto& s = state();
        const int ph = s.phase.load();
        if (ph == State::checking || ph == State::downloading || ph == State::installed) return;
        if (! force)
        {
            if (ph != State::idle || ! checkOnStartup()) return;
            const auto last = juce::Time ((juce::int64) settings()->getValue ("lastCheck", "0").getLargeIntValue());
            if (juce::Time::getCurrentTime() - last < juce::RelativeTime::hours (20))
            {
                // checked recently: remember what it found
                const auto v = settings()->getValue ("latestVersion");
                if (v.isNotEmpty() && compareVersions (v, currentVersion()) > 0)
                {
                    const juce::ScopedLock sl (s.lock);
                    s.latest = { v, settings()->getValue ("latestPage"), settings()->getValue ("latestZip") };
                    s.phase = State::available;
                }
                else s.phase = State::upToDate;
                return;
            }
        }
        s.phase = State::checking;
        juce::Thread::launch ([]
        {
            auto& st = state();
            juce::String error;
            auto r = fetchLatest (error);
            juce::MessageManager::callAsync ([r, error]
            {
                auto& st2 = state();
                auto prefs = settings();
                prefs->setValue ("lastCheck", juce::String (juce::Time::getCurrentTime().toMilliseconds()));
                if (r)
                {
                    prefs->setValue ("latestVersion", r->version);
                    prefs->setValue ("latestPage", r->pageUrl);
                    prefs->setValue ("latestZip", r->zipUrl);
                }
                prefs->saveIfNeeded();
                const juce::ScopedLock sl (st2.lock);
                if (r && compareVersions (r->version, currentVersion()) > 0 && r->zipUrl.isNotEmpty()) { st2.latest = *r; st2.phase = State::available; }
                else if (r) { st2.phase = State::upToDate; st2.message = "Up to date (" + currentVersion() + ")"; }
                else { st2.phase = State::failed; st2.message = error; }
            });
            juce::ignoreUnused (st);
        });
    }

    // Downloads and installs the latest release in the background.
    inline void installLatest()
    {
        auto& s = state();
        if (s.phase.load() != State::available) return;
        Release r;
        { const juce::ScopedLock sl (s.lock); r = s.latest; }
        s.phase = State::downloading;
        s.progress = 0;
        const auto running = runningBundle();
        juce::Thread::launch ([r, running]
        {
            auto& st = state();
            juce::String error;
            auto zip = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("EDP-Sampler-" + r.version + "-macOS.zip");
            juce::StringArray done;
            if (download (r.zipUrl, zip, [] (float p) { state().progress = p; }, error))
            {
                error = install (zip, installTargets (running), done);
                zip.deleteFile();
            }
            juce::MessageManager::callAsync ([r, error, done]
            {
                auto& st2 = state();
                const juce::ScopedLock sl (st2.lock);
                if (! done.isEmpty())
                {
                    st2.phase = State::installed;
                    st2.message = "Installed " + r.version + ": restart REAPER to use it"
                                  + (error.isNotEmpty() ? " (" + error.upToFirstOccurrenceOf ("\n", false, false) + ")" : juce::String());
                }
                else { st2.phase = State::failed; st2.message = error.upToFirstOccurrenceOf ("\n", false, false); }
            });
            juce::ignoreUnused (st);
        });
    }
}
