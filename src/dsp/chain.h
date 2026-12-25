// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/biquad.h"
#include "dsp/shifter.h"
#include "dsp/voice.h"

#include <span>
#include <vector>

namespace vc {

/// @brief What the Voice Chain should do with the next block. Made by the panel, read by the audio thread.
struct ChainControl {
    VoiceSettings voice;
    OwnVoice own;           // the starting Own Pitch, and the fixed one when `learn` is off
    bool learn = true;      // whether to keep learning the speaker's Own Pitch while they talk
    int learnReset = 0;     // a change starts learning again from own.pitchHz
    bool bypass = false;    // pass the microphone through unchanged, to compare

    bool operator==(const ChainControl&) const = default;
};

/// @brief What the Voice Chain heard and did in the last block, for the panel.
struct ChainReport {
    float inputPeak = 0.f;     // 0..1+
    float outputPeak = 0.f;
    float heardPitchHz = 0.f;  // the speaker's pitch right now; 0 when not voiced
    float ownPitchHz = 0.f;    // the Own Pitch in use
    float gateGain = 1.f;      // 1 while the Gate is open
};

/// @brief Everything the Voice Chain remembers. Owned by the audio thread; made once, changed in place
/// because the audio thread may not allocate (coding-style: audio exception).
struct ChainState {
    float rate = 48000.f;
    BiquadCoeffs rumble;
    BiquadState rumbleState;
    float gateLevel = 0.f, gateSmooth = 1.f;
    ShifterState shifter;
    ShiftControl smoothed;
    bool smoothedValid = false;
    BiquadState warmth, presence, air;
    // Pitch detection works on a copy of the input at a quarter of the rate; it needs no more.
    int decimation = 4;
    int decimationPhase = 0;
    BiquadCoeffs antiAlias;
    BiquadState antiAlias1, antiAlias2;
    std::vector<float> pitchRing, pitchWindow, pitchScratch;
    std::size_t pitchAt = 0;
    int pitchFill = 0, sinceDetect = 0;
    float heardPitch = 0.f, learnedPitch = 120.f;
    int learnReset = 0;
    bool learnedValid = false;
    std::vector<float> block;  // scratch for one block
};

/// @brief Return a Voice Chain for sound at `rate` Hz.
ChainState makeChain(float rate);

/// @brief Return how many samples the Voice Chain delays the sound by.
int chainLatency(const ChainState& s);

/// @brief Run one block of microphone sound through the Voice Chain.
///
/// In order: rumble filter, Gate, pitch detection, Shifter, tone (warmth, presence, air), output level and
/// a soft limit. See spec: Voice Chain.
/// @param s       The chain's state, changed in place.
/// @param control What to do.
/// @param in      Mono microphone samples, at most kMaxBlock of them.
/// @param out     Room for as many samples; may be the same buffer as `in`.
/// @return What happened, for the panel.
ChainReport runChain(ChainState& s, const ChainControl& control, std::span<const float> in, std::span<float> out);

/// The most samples one runChain() call takes.
inline constexpr int kMaxBlock = 4096;

}  // namespace vc
