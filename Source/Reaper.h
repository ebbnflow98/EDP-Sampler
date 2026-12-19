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
        existing[(int) GetSendValue (track, 0, i, "I_SRCCHAN")] = dest;
        const int at = (int) GetValue (dest, "IP_TRACKNUMBER") - 1;
        if (at >= insertAt) insertAt = at + 1;
    }

    // inside a folder, keep the new tracks in it: the folder now ends after them
    const double depth = GetValue (track, "I_FOLDERDEPTH");
    const bool lastInFolder = depth < 0 && insertAt == self + 1;

    int made = 0, renamed = 0;
    T last = nullptr;
    for (auto& o : outs)
    {
        const int ch = 2 * o.output;
        if (auto it = existing.find (ch); it != existing.end()) { setName (it->second, o.name); ++renamed; continue; }
        InsertTrackAtIndex (insertAt, true);
        T t = GetTrack (proj, insertAt);
        if (t == nullptr) break;
        ++insertAt;
        setName (t, o.name);
        const int send = CreateTrackSend (track, t);
        if (send >= 0)
        {
            SetSendValue (track, 0, send, "I_SRCCHAN", ch);       // this output's stereo pair
            SetSendValue (track, 0, send, "I_DSTCHAN", 0);        // onto the new track's 1/2
            SetSendValue (track, 0, send, "I_MIDIFLAGS", 31);     // audio only
        }
        last = t;
        ++made;
    }
    if (lastInFolder && last != nullptr)
    {
        SetValue (track, "I_FOLDERDEPTH", 0);
        SetValue (last, "I_FOLDERDEPTH", depth);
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
