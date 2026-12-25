// SPDX-License-Identifier: GPL-3.0-or-later
// Render: changing a saved raw Track afterwards, with the whole clip known in advance. See spec: Render.
#pragma once

#include "core/error.h"
#include "dsp/chain.h"
#include "tape/takes.h"
#include "tape/wav.h"

#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vc {

/// @brief The pitch of a whole clip, one reading every `stepSeconds`; 0 where there is no pitch.
struct PitchTrack {
    float stepSeconds = 0.005f;
    std::vector<float> hz;
};

/// @brief Find the pitch through a whole clip, using what comes after each moment as well as before.
///
/// Octave errors are corrected against the clip's own median and against the neighbours on both sides,
/// gaps of up to 10 ms in a voice are filled, and voiced bits shorter than 15 ms are dropped. A live
/// detector can do none of this, because it can't wait for what comes next.
/// @param samples The clip, mono.
/// @param rate    Its sample rate, in Hz.
PitchTrack analysePitch(std::span<const float> samples, float rate);

/// @brief Return the pitch at `seconds` in `track`, 0 outside it or where there is none.
float pitchAt(const PitchTrack& track, double seconds);

/// @brief Return the median of the voiced readings: the speaker's Own Pitch. 0 without any.
float medianPitch(const PitchTrack& track);

/// @brief Return the steady gain, in dB, that brings the clip's speech to Auto Level's target.
///
/// The speech level is the average power of the 50 ms stretches within 25 dB of the loud ones, so
/// pauses don't count. One gain for the whole clip, where Auto Level has to keep moving.
/// @return A gain within Mic Gain's range; 0 for a silent clip.
float clipGainDb(std::span<const float> samples, float rate);

/// @brief Everything a Render uses, saved next to the rendered file so it can be made again.
struct RenderSettings {
    std::string preset;         // the name the file gets; may be the name of an edited Preset
    VoiceSettings voice;
    VoiceEngine engine = VoiceEngine::Grains;
    float ownFormantScale = 1.f;  // from the Voice Type
    float gateDb = -90.f;         // the Gate, off unless asked: a Render hears no room it must hide
};

/// @brief What a Render worked out from the clip and used, for its settings file.
struct RenderReport {
    float ownPitchHz = 0.f;
    float gainDb = 0.f;
};

/// @brief Change `raw` with `settings`, as the live Voice Chain would but with the clip's pitch and level
/// worked out in advance. The result lines up with `raw` sample for sample.
/// @param progress Called now and then with how much is done, 0..1; returning false stops the Render.
/// @return The changed sound, or an Error of kind Invalid ("stopped") when `progress` stopped it.
Result<std::pair<MonoSound, RenderReport>> renderSound(const MonoSound& raw, const RenderSettings& settings,
                                                       const std::function<bool(float)>& progress);

/// @brief Return the file a Render of `raw` with `preset` is saved to: the raw file's timestamp, then
/// "-rendered-" and the Preset, or with " (<now>)" after the Preset when that file is already there.
/// @param exists Says whether a file is already there; passed in so this stays a pure function.
std::filesystem::path renderedFile(const Track& raw, const std::string& preset, const std::string& now,
                                   const std::function<bool(const std::filesystem::path&)>& exists);

/// @brief Return the settings file's text: the settings, what the Render worked out, and its source.
std::string renderSettingsText(const RenderSettings& settings, const RenderReport& report, const Track& raw,
                               const std::string& now);

/// @brief Render `raw` and save the result and its settings file in the raw file's folder.
/// @param now      The time of the Render as a file timestamp, used when the plain name is taken.
/// @param bits     The rendered file's sample format: 16, 24 or 32.
/// @return The rendered file, or an Error: the raw file can't be read, the Render was stopped, or the
/// file can't be written.
Result<std::filesystem::path> renderTrack(const Track& raw, const RenderSettings& settings, const std::string& now,
                                          int bits, const std::function<bool(float)>& progress);

}  // namespace vc
