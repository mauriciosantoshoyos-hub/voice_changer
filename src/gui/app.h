// SPDX-License-Identifier: GPL-3.0-or-later
// The panel: one window that shows the Presets, the Voice Settings, listening and recording.
#pragma once

#include "core/prefs.h"
#include "dsp/chain.h"
#include "engine/engine.h"
#include "gui/theme.h"
#include "presets/preset.h"
#include "tape/takes.h"

#include <optional>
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
    double recordSeconds = 0.0;
    std::string recordingDir;
};

/// @brief One line of the Recordings list.
struct TakeRow {
    Take take;
    double seconds = 0.0;  // length of its raw file, or of the changed one when the raw one is missing
};

/// @brief What the panel asks the program to do. The panel never does these itself.
struct PanelRequests {
    bool togglePlay = false;         // play the chosen Recording from the cursor, or stop
    bool switchSide = false;         // the side changed while playing: keep playing at the same place, from the other file
    std::optional<double> seekTo;    // seconds, while playing
    bool rescanTakes = false;
    std::optional<Take> deleteTake;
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
    std::vector<TakeRow> takes;
    std::string chosenTake;             // timestamp of the chosen Recording
    TakeSide side = TakeSide::Changed;  // which of its files plays
    double cursorSeconds = 0.0;         // where Play starts
    bool askDeleteTake = false;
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

/// @brief Return the row of the Recording with `timestamp`, or nullptr.
const TakeRow* findTake(const std::vector<TakeRow>& rows, const std::string& timestamp);

/// @brief Return a time in seconds as minutes and seconds, such as "1:05".
std::string clockText(double seconds);

/// @brief Draw the panel and change `state` by what the user did.
void drawPanel(PanelState& state, const HostInfo& host, const Theme& theme, const Fonts& fonts);

}  // namespace vc
