// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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

/// @brief Return the Own Pitch after hearing `heard`, moving the old one a little towards it.
///
/// Works in octaves, so a voice that rises and falls by the same interval leaves it where it was.
/// @param own      The Own Pitch so far, in Hz.
/// @param heard    A pitch that was just heard, in Hz.
/// @param seconds  How much time `heard` stands for.
/// @param settle   How many seconds of speech it takes to move most of the way to a new voice.
float followOwnPitch(float own, float heard, float seconds, float settle);

}  // namespace vc
