// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/chain.h"
#include "dsp/voice.h"

#include <filesystem>
#include <set>
#include <string>

namespace vc {

/// @brief What the app remembers between launches. A value type: change a copy, then save it.
/// See spec: Settings and saved files.
struct UiPrefs {
    static constexpr int kFontMin = 8;
    static constexpr int kFontMax = 32;
    static constexpr int kFontDefault = 16;

    int fontSize = kFontDefault;
    bool dark = true;
    int windowWidth = 1180;
    int windowHeight = 760;
    std::string inputDevice;   // empty: the system's default microphone
    std::string outputDevice;  // empty: the system's default output
    int sampleRate = 48000;
    // 512 samples (about 11 ms): small buffers make PipeWire or PulseAudio run every program's sound that
    // often, which costs them all CPU and can make other programs stutter (spec: Sound devices).
    int bufferSize = 512;
    VoiceType voiceType = VoiceType::Lower;
    bool learnPitch = true;
    float ownPitchHz = 120.f;     // the learned Own Pitch, kept for the next start
    bool monitor = false;         // hear the Changed Voice; off at first, so speakers can't howl
    float monitorDb = 0.f;
    float playbackDb = 0.f;  // how loud Recordings play, in dB
    std::string recordingDir;     // empty: defaultRecordingDir()
    int recordingBits = 24;
    std::string presetName = "Everyday Man";  // the Preset last chosen
    VoiceSettings voice;          // the Voice Settings in use, edits included
    MicSettings mic;              // Mic Gain, Auto Level and the Gate
    VoiceEngine engine = VoiceEngine::Grains;
    bool seenHeadphoneHint = false;
    bool showGuide = true;        // the Guide beside the controls; shown at first
    bool showFilters = false;     // the Input Filters unfolded in the Microphone box
    float autoLevelDb = 0.f;      // what Auto Level had reached, so it starts there next time
    std::set<std::string> pickedVoices;  // Presets ticked in the list, for Render picked

    bool operator==(const UiPrefs&) const = default;
};

/// @brief Return `p` with every field inside its allowed range.
UiPrefs sanitizePrefs(UiPrefs p);
/// @brief Return `p` with the font `delta` points larger, within the limits.
UiPrefs withFontChange(UiPrefs p, int delta);

/// @brief Read preferences from JSON text. Missing or invalid fields get their default.
UiPrefs parseUiPrefs(const std::string& jsonText);
/// @brief Return the JSON text of `prefs`. parseUiPrefs() reads it back unchanged.
std::string dumpUiPrefs(const UiPrefs& prefs);

/// @brief Return the settings file: ui.json in configDir().
std::filesystem::path uiPrefsPath();
/// @brief Read the settings file, or return the defaults when there is none or it can't be read.
UiPrefs loadUiPrefs();
/// @brief Write the settings file. Returns false when that failed.
bool saveUiPrefs(const UiPrefs& prefs);

}  // namespace vc
