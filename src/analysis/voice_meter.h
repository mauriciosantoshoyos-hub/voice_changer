// SPDX-License-Identifier: GPL-3.0-or-later
// The Voice Difference meter: how different two voices sound, from 0 (the same) to 10 (a little girl
// against an old man). See spec: Voice Difference.
#pragma once

#include <span>
#include <vector>

namespace vc {

/// @brief The measurable traits of one voice in one recording. Made by profileVoice().
struct VoiceProfile {
    bool voiced = false;            // false when there is no sound at all: nothing to compare
    bool pitched = false;           // whether a pitch was found; a heavily effected voice can have none
    float pitchSemitones = 0.f;     // median pitch, in semitones above 100 Hz
    float spreadSemitones = 0.f;    // how far the pitch moves: the middle half of its range, in semitones
    float wobbleSemitones = 0.f;    // how much the pitch shakes faster than speech melody moves (tremor), RMS
    float clarityDb = 0.f;          // harmonics against noise between 1 and 5 kHz: breath and rasp lower it
    float tiltDbPerOctave = 0.f;    // how fast the spectrum falls from 150 Hz to 6 kHz: darker is steeper
    std::vector<float> shape;       // the spectral envelope (vocal tract) on a log-frequency grid, tilt removed
};

/// @brief How two voices differ, trait by trait, and the score they add up to.
struct VoiceDifference {
    float score = 0.f;              // 0 to 10
    float pitchSemitones = 0.f;     // second minus first
    float formantSemitones = 0.f;   // how far the second voice's Formants lie above the first's
    float clarityDb = 0.f;
    float tiltDbPerOctave = 0.f;
    float spreadSemitones = 0.f;
    float wobbleSemitones = 0.f;
};

/// @brief The steps of the log-frequency grid the spectral shape is measured on: 1/24 octave each.
inline constexpr float kShapeStepOctaves = 1.f / 24.f;
inline constexpr float kShapeLowHz = 150.f;
inline constexpr float kShapeHighHz = 6000.f;  // below the 7 kHz where Bluetooth headsets stop

/// @brief Measure the traits of the voice in `samples`.
///
/// Uses only the loud parts (within 40 dB of the loudest), so pauses and room noise count for nothing.
/// @param samples A mono recording of one person speaking; a few seconds or more works best.
/// @param rate    Its sample rate, in Hz.
VoiceProfile profileVoice(std::span<const float> samples, float rate);

/// @brief Compare two voices.
///
/// Each trait difference is divided by how much of it makes a clear difference to a listener, the
/// results are combined as a distance, and the distance is mapped onto 0..10 so that the same recording
/// scores 0, a young man against an old man about 5, and a little girl against an old man about 10.
/// Without a voice in either recording, the score is 0 and every trait 0.
VoiceDifference compareVoices(const VoiceProfile& first, const VoiceProfile& second);

/// @brief Return the score for a distance, for tests and the spec's table.
float scoreForDistance(float distance);

}  // namespace vc
