// SPDX-License-Identifier: GPL-3.0-or-later
// The panel: one window that shows the Presets, the Voice Settings, listening and recording.
#pragma once

#include "core/prefs.h"
#include "dsp/chain.h"
#include "engine/engine.h"
#include "gui/theme.h"
#include "presets/preset.h"
#include "analysis/voice_meter.h"
#include "analysis/waveform.h"
#include "tape/takes.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct ImFont;

namespace vc {

/// @brief The fonts the panel draws with, all made for the current text size.
struct Fonts {
    float px = 16.f;  // height of normal text in pixels
    ImFont* bold = nullptr;
    ImFont* small = nullptr;
};

/// @brief What the program around the panel knows, read fresh for every frame.
struct HostInfo {
    std::vector<std::string> inputs, outputs;  // device names
    std::string audioStatus;                   // what runs, or why nothing does
    bool hasInput = false, hasOutput = false;
    EngineMeters meters;
    bool recording = false, finishing = false;
    bool playing = false;           // a Recording plays
    double playSeconds = 0.0;       // where it is
    double playLength = 0.0;        // how long the loaded file is
    float playbackPeak = 0.f;       // the playing Recording's level, after its volume
    bool rendering = false;         // a Render runs
    float renderProgress = 0.f;     // how much of it is done, 0..1
    std::string renderingWhat;      // what it makes, as the list will name it
    int renderDone = 0, renderTotal = 0;  // how many Renders of the batch are finished, of how many
    bool exporting = false;         // an Export for tuning is being written
    // The Voice Difference between the chosen Track and the one it is compared with; empty while measuring.
    std::optional<VoiceDifference> difference;
    double recordSeconds = 0.0;
    std::string recordingDir;
    // Waveform overviews of the listed files, by file; a file without one is still being read.
    std::map<std::string, std::shared_ptr<const WaveOverview>> waves;
};

/// @brief One line of the Recordings list: one playable file.
struct TrackRow {
    Track track;
    double seconds = 0.0;  // its length
};

/// @brief What the panel asks the program to do. The panel never does these itself.
struct PanelRequests {
    bool togglePlay = false;         // play the chosen Track from the cursor, or stop
    std::optional<double> seekTo;    // seconds, while playing
    bool rescanTakes = false;
    std::optional<Track> deleteTrack;
    std::vector<Track> deleteTracks;  // Delete selected: every ticked Track
    std::optional<Track> render;     // render this raw Track with the voice in use (see renderName())
    std::optional<Track> renderPicked;  // render this raw Track with every picked Preset
    std::string exportRecording;     // pack this Recording (its timestamp) into .zip files for tuning
    bool stopRender = false;
    bool toggleRecording = false;
    bool reloadPresets = false;
    bool refreshDevices = false;
    std::string openFolder;
};

/// @brief Everything the panel remembers. The program owns one and hands it to drawPanel() every frame.
struct PanelState {
    UiPrefs prefs;
    PresetList presets;
    bool bypass = false;
    int learnReset = 0;
    std::string message;
    double messageUntil = 0.0;  // ImGui time
    PanelRequests requests;
    // Dialogs
    bool askSettings = false, askSaveAs = false, askDelete = false;
    std::string saveName, saveDescription;
    PresetGroup saveGroup = PresetGroup::Other;
    std::string filter;
    // Playback. See spec: Playback.
    std::vector<TrackRow> tracks;
    std::string chosenTrack;            // the chosen Track's file
    std::string compareWith;            // the file the Voice Difference meter compares it with; empty: its raw file
    double cursorSeconds = 0.0;         // where Play starts
    bool askDeleteTrack = false;
    std::set<std::string> ticked;       // files whose checkbox is ticked, for Delete selected
    bool askDeleteTicked = false;
    // The clip light stays lit for a moment after the microphone clipped.
    int clipsSeen = 0;
    double clipLitUntil = 0.0;  // ImGui time
    // Dropouts are shown for a moment after they happen.
    int glitchesSeen = 0;
    double glitchShownUntil = 0.0;
};

/// @brief Return the Preset named `name`, or nullptr.
const Preset* findPreset(const PresetList& list, const std::string& name);

/// @brief Return whether `voice` differs from what `preset` saved. No Preset counts as edited.
bool isEdited(const VoiceSettings& voice, const Preset* preset);

/// @brief Return `voice` rounded as a Preset file stores it, so a saved Preset doesn't look edited.
VoiceSettings storedVoice(const VoiceSettings& voice);

/// @brief Return `p` with `preset` chosen: its name, and its Voice Settings in use.
UiPrefs withPreset(UiPrefs p, const Preset& preset);

/// @brief Return the Own Voice the panel's settings describe.
/// @param learnedPitchHz What the audio thread has learned so far, used while learning is on.
OwnVoice ownVoiceOf(const UiPrefs& p);

/// @brief Return the settings the audio thread should use now.
ChainControl chainControlOf(const PanelState& state);

/// @brief Return a shift as text, such as "+9.7 semitones".
std::string semitoneText(float ratio);

/// @brief Return the raw Track of the Recording that the chosen Track belongs to, or nullptr without one.
/// @param chosen The chosen Track's file.
const TrackRow* rawRowOf(const std::vector<TrackRow>& rows, const std::string& chosen);

/// @brief Return the file the Voice Difference meter compares the chosen Track with: the one picked in
/// the panel while it is still listed, else the raw file of the chosen Track's Recording; empty when there
/// is nothing to compare (no Track chosen, or the chosen one is that raw file).
std::string comparisonFile(const PanelState& state);

/// @brief Return the name a Render with the voice in use gets: the Preset's, with " (edited)" when its
/// knobs were moved. See spec: Render.
std::string renderName(const PanelState& state);

/// @brief Return the row of the Track whose file is `file`, or nullptr.
const TrackRow* findTrack(const std::vector<TrackRow>& rows, const std::string& file);

/// @brief Return a time in seconds as minutes and seconds, such as "1:05".
std::string clockText(double seconds);

/// @brief Return the Tracks grouped by Recording, in list order: each inner list is one Recording's files.
std::vector<std::vector<const TrackRow*>> recordingsOf(const std::vector<TrackRow>& rows);

/// @brief Return the Presets picked for Render picked that still exist, in list order.
std::vector<const Preset*> pickedPresets(const PanelState& state);

/// @brief Return the color that marks a Group: the same hue in both themes, darker in the light one.
ImVec4 groupInk(const Theme& theme, PresetGroup group);

/// @brief Draw the panel and change `state` by what the user did.
void drawPanel(PanelState& state, const HostInfo& host, const Theme& theme, const Fonts& fonts);

}  // namespace vc
