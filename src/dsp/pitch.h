// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>

namespace vc {

/// @brief The lowest and highest pitch the app listens for, in Hz. Covers deep male to high female speech.
inline constexpr float kMinPitchHz = 60.f;
inline constexpr float kMaxPitchHz = 500.f;

/// @brief A pitch that was heard, and how sure the detector is of it.
struct PitchEstimate {
    float hz;
    float clarity;  // 0..1; 1 is a perfectly periodic sound
};

/// @brief Return the pitch of a stretch of sound, or nothing for silence, breath and consonants.
///
/// Uses YIN (de Cheveigné and Kawahara, 2002) with parabolic refinement.
/// @param samples At least 2 × rate / kMinPitchHz samples. More are ignored.
/// @param rate    Sample rate of `samples`, in Hz.
/// @param scratch Room for the difference function: at least rate / kMinPitchHz + 2 values. Overwritten,
///                so the audio thread needn't allocate (coding-style: audio exception).
std::optional<PitchEstimate> detectPitch(std::span<const float> samples, float rate, std::span<float> scratch);

/// @brief Return how many samples detectPitch() needs at `rate`.
int pitchWindow(float rate);

/// @brief The lowest pitch the Pitch Histogram holds, in Hz, and its steps: a quarter of a semitone each.
inline constexpr float kHistogramLowHz = 50.f;
inline constexpr float kHistogramStepSemitones = 0.25f;
inline constexpr std::size_t kHistogramBins = 180;  // 45 semitones: 50 to about 670 Hz

/// @brief How long each pitch was heard lately, by pitch: what Learn My Pitch takes the median of.
using PitchHistogram = std::array<float, kHistogramBins>;

/// @brief Return `h` with `heard` added for `seconds`, and everything older faded.
///
/// The median of the result is the Own Pitch. A median, unlike an average that follows each reading,
/// isn't pulled up by the high start of every phrase or by an octave error. See spec: Learn My Pitch.
/// @param heard   A pitch just heard, in Hz; 0 or out of range adds nothing (only the fading happens).
/// @param seconds How much time `heard` stands for.
/// @param memory  How many seconds a reading counts for before it has faded to about a third.
PitchHistogram withPitchReading(const PitchHistogram& h, float heard, float seconds, float memory);

/// @brief Return the median pitch in `h`, in Hz, or 0 while it holds less than `enough` seconds of voice.
float histogramMedianHz(const PitchHistogram& h, float enough);

}  // namespace vc
