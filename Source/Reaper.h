#pragma once

#include <juce_core/juce_core.h>

// REAPER's API, when the plugin runs inside REAPER as a VST3 (REAPER hands it over; see ReaperGlue.cpp).
struct ReaperApi
{
    std::function<void* (const char*)> lookup;   // a REAPER API function by name
    std::function<void* (int)> parent;           // 1: this plugin's track, 3: its project

    bool available() const { return lookup != nullptr && parent != nullptr && lookup ("InsertTrackAtIndex") != nullptr; }
    template <typename Fn> Fn fn (const char* name) const { return lookup != nullptr ? reinterpret_cast<Fn> (lookup (name)) : nullptr; }
};

// One of the plugin's extra outputs (1 = "Out 2" on channels 3/4, 2 = "Out 3" on 5/6, ...) and the track to make for it.
struct OutputTrack
{
    int output = 1;
    juce::String name;
};

// Makes a track for each output, right under the plugin's track, receiving that output (like Sitala).
// Outputs that already have a track (a send from this track on those channels) just get their name updated.
// One undo step. Returns a short report.
inline juce::String buildOutputTracks (const ReaperApi& api, std::vector<OutputTrack> outs)
{
    using T = void*;
    auto InsertTrackAtIndex = api.fn<void (*) (int, bool)> ("InsertTrackAtIndex");
    auto GetTrack           = api.fn<T (*) (T, int)> ("GetTrack");
    auto GetValue           = api.fn<double (*) (T, const char*)> ("GetMediaTrackInfo_Value");
    auto SetValue           = api.fn<bool (*) (T, const char*, double)> ("SetMediaTrackInfo_Value");
    auto TrackString        = api.fn<bool (*) (T, const char*, char*, bool)> ("GetSetMediaTrackInfo_String");
    auto CreateTrackSend    = api.fn<int (*) (T, T)> ("CreateTrackSend");
    auto GetTrackNumSends   = api.fn<int (*) (T, int)> ("GetTrackNumSends");
    auto GetSendValue       = api.fn<double (*) (T, int, int, const char*)> ("GetTrackSendInfo_Value");
    auto SetSendValue       = api.fn<bool (*) (T, int, int, const char*, double)> ("SetTrackSendInfo_Value");
    auto SendInfo           = api.fn<void* (*) (T, int, int, const char*, void*)> ("GetSetTrackSendInfo");
    auto UndoBegin          = api.fn<void (*) (T)> ("Undo_BeginBlock2");
    auto UndoEnd            = api.fn<void (*) (T, const char*, int)> ("Undo_EndBlock2");
    auto PreventUIRefresh   = api.fn<void (*) (int)> ("PreventUIRefresh");
    auto AdjustWindows      = api.fn<void (*) (bool)> ("TrackList_AdjustWindows");
    auto UpdateArrange      = api.fn<void (*)()> ("UpdateArrange");

    if (! api.available() || ! GetTrack || ! GetValue || ! SetValue || ! TrackString || ! CreateTrackSend || ! GetTrackNumSends
        || ! GetSendValue || ! SetSendValue || ! SendInfo)
        return "Only works in REAPER (VST3)";
    if (outs.empty()) return "No pads with samples";

    T track = api.parent (1), proj = api.parent (3);
    if (track == nullptr) return "Couldn't find this plugin's track";

    std::sort (outs.begin(), outs.end(), [] (auto& a, auto& b) { return a.output < b.output; });
    auto setName = [&] (T t, const juce::String& name)
    {
        juce::HeapBlock<char> buf ((size_t) name.getNumBytesAsUTF8() + 1, true);
        name.copyToUTF8 (buf.get(), name.getNumBytesAsUTF8() + 1);
        TrackString (t, "P_NAME", buf.get(), true);
    };

    if (UndoBegin) UndoBegin (proj);
    if (PreventUIRefresh) PreventUIRefresh (1);

    // enough channels on this track for every output
    const int need = juce::jmin (128, 2 * (outs.back().output + 1));
    if ((int) GetValue (track, "I_NCHAN") < need) SetValue (track, "I_NCHAN", need);

    // tracks this one already sends to: renamed, not made again; new ones go after them
    const int self = (int) GetValue (track, "IP_TRACKNUMBER") - 1;
    int insertAt = self + 1;
    std::map<int, T> existing;    // source channel -> track
    for (int i = 0; i < GetTrackNumSends (track, 0); ++i)
    {
        T dest = SendInfo (track, 0, i, "P_DESTTRACK", nullptr);
        if (dest == nullptr) continue;
        const int src = (int) GetSendValue (track, 0, i, "I_SRCCHAN");
        if (src < 2) continue;            // a send of the main output (to a reverb, say): not one of ours
        existing[src] = dest;
        SetSendValue (track, 0, i, "D_VOL", 1.0);   // at unity
        SetSendValue (track, 0, i, "D_PAN", 0.0);
        const int at = (int) GetValue (dest, "IP_TRACKNUMBER") - 1;
        if (at >= insertAt) insertAt = at + 1;
    }

    int made = 0, renamed = 0;
    std::vector<T> ours;          // every output track (made now or before), to colour and to keep in the folder
    for (auto& [ch, t] : existing) ours.push_back (t);
    std::vector<std::pair<int, T>> pending;    // (where, track) made now
    for (auto& o : outs)
    {
        const int ch = 2 * o.output;
        if (auto it = existing.find (ch); it != existing.end()) { setName (it->second, o.name); ++renamed; continue; }
        InsertTrackAtIndex (insertAt, true);
        T t = GetTrack (proj, insertAt);
        if (t == nullptr) break;
        ++insertAt;
        SetValue (t, "I_FOLDERDEPTH", 0);
        setName (t, o.name);
        const int send = CreateTrackSend (track, t);
        if (send >= 0)
        {
            SetSendValue (track, 0, send, "I_SRCCHAN", ch);       // this output's stereo pair
            SetSendValue (track, 0, send, "I_DSTCHAN", 0);        // onto the new track's 1/2
            SetSendValue (track, 0, send, "I_MIDIFLAGS", 31);     // audio only
            SetSendValue (track, 0, send, "D_VOL", 1.0);          // at unity (REAPER's default send level may be lower)
            SetSendValue (track, 0, send, "D_PAN", 0.0);
        }
        ours.push_back (t);
        ++made;
    }

    // The sampler's track becomes a folder holding them (from it to the last of them), in the folder's colour.
    // Folder depths along the tracks must add up to what they did, so any folder it's inside still ends where it did.
    {
        const int last = insertAt - 1;               // the last track of the block
        if (last > self)
        {
            auto isOurs = [&] (T t) { return std::find (ours.begin(), ours.end(), t) != ours.end(); };
            int sum = 0, others = 0;
            T lastOurs = nullptr;
            for (int i = self; i <= last; ++i)
            {
                T t = GetTrack (proj, i);
                if (t == nullptr) continue;
                const int d = (int) GetValue (t, "I_FOLDERDEPTH");
                sum += d;
                if (i != self && ! isOurs (t)) others += d;   // someone else's track in between: left as it is
                if (isOurs (t)) lastOurs = t;
            }
            if (lastOurs != nullptr)
            {
                for (T t : ours) SetValue (t, "I_FOLDERDEPTH", 0);
                SetValue (track, "I_FOLDERDEPTH", 1);
                // the last of them ends the folder (and whatever the block used to end)
                SetValue (lastOurs, "I_FOLDERDEPTH", sum - 1 - others);
            }
        }
        const double colour = GetValue (track, "I_CUSTOMCOLOR");
        if (colour != 0) for (T t : ours) SetValue (t, "I_CUSTOMCOLOR", colour);
    }

    if (AdjustWindows) AdjustWindows (false);
    if (UpdateArrange) UpdateArrange();
    if (PreventUIRefresh) PreventUIRefresh (-1);
    if (UndoEnd) UndoEnd (proj, "EDP Sampler: tracks for pad outputs", -1);

    juce::String r;
    if (made > 0) r << "Made " << made << " track" << (made == 1 ? "" : "s");
    if (renamed > 0) r << (r.isEmpty() ? "Updated " : ", updated ") << renamed;
    return r.isEmpty() ? juce::String ("Nothing to do") : r;
}
