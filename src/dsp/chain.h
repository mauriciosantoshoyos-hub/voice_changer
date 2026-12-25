// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/biquad.h"
#include "dsp/input.h"
#include "dsp/pitch.h"
#include "dsp/shifter.h"
#include "dsp/spectral.h"
#include "dsp/voice.h"

#include <span>
#include <vector>

namespace vc {

/// @brief How the microphone is treated before the voice is changed. See spec: Microphone.
struct MicSettings {
    float gainDb = 0.f;     // Mic Gain: added to the microphone's level
    bool autoLevel = true;  // Auto Level: bring speech to an even level by itself
    float gateDb = -65.f;   // Gate threshold; kGateRange.min turns the Gate off
    FilterSettings filters; // the Input Filters: high-pass, EQ, de-esser, compressor, level, Limiter

    bool operator==(const MicSettings&) const = default;
};

/// @brief The allowed range of the Mic Gain, in dB.
inline constexpr Range kMicGainRange{-12.f, 30.f, 0.f};
/// @brief How far Auto Level may turn the microphone down and up, in dB.
inline constexpr float kAutoLevelMinDb = -12.f;
inline constexpr float kAutoLevelMaxDb = 18.f;
/// @brief The level of speech that Auto Level aims for, in dB below full scale. Low enough to leave
/// room for loud syllables, so the Limiter rarely has to work.
inline constexpr float kAutoLevelTargetDb = -24.f;
/// @brief The highest peak the Limiter lets through, as a factor (-1 dBFS).
inline constexpr float kLimiterCeiling = 0.89f;
/// @brief How far the Limiter looks ahead, in seconds: it turns down over this time instead of at once,
/// because a sudden step in gain is heard as a click.
inline constexpr float kLimiterLookaheadSeconds = 0.001f;
/// @brief The level from which the microphone counts as clipping.
inline constexpr float kClipLevel = 0.99f;

/// @brief Return `m` with every field inside its range. Not-a-number becomes the field's default.
MicSettings clampMic(MicSettings m);

/// @brief Which Shifter changes the voice. See spec: Shifter.
enum class VoiceEngine {
    Grains,    // pitch-synchronous grains: the most natural for speech; the default
    Spectral,  // a phase vocoder: smoother on breathy and noisy sound, a little more synthetic
};

/// @brief What the Voice Chain should do with the next block. Made by the panel, read by the audio thread.
struct ChainControl {
    VoiceSettings voice;
    MicSettings mic;
    VoiceEngine engine = VoiceEngine::Grains;
    OwnVoice own;           // the starting Own Pitch, and the fixed one when `learn` is off
    bool learn = true;      // whether to keep learning the speaker's Own Pitch while they talk
    int learnReset = 0;     // a change starts learning again from own.pitchHz
    bool bypass = false;    // Compare: the microphone after its gain, unchanged
    float knownPitchHz = -1.f;  // a Render's pitch for the Shifter's marks; -1 to detect live (see ShiftControl)
    float autoLevelStartDb = 0.f;  // where Auto Level starts: what it had reached last time, so it needn't climb again

    bool operator==(const ChainControl&) const = default;
};

/// @brief What the Voice Chain heard and did in the last block, for the panel.
struct ChainReport {
    float inputPeak = 0.f;     // the microphone as it came, 0..1
    bool clipped = false;      // the microphone itself reached full scale: only its own level can fix that
    float micPeak = 0.f;       // after the whole Microphone stage: what is recorded
    float autoGainDb = 0.f;    // what Auto Level adds now
    float limitingDb = 0.f;    // how much the Limiter turns down now; 0 when it rests
    float deEssDb = 0.f;       // how much the de-esser turned down at most in the block
    float compressorDb = 0.f;  // how much the compressor turned down at most in the block
    float outputPeak = 0.f;
    float heardPitchHz = 0.f;  // the speaker's pitch right now; 0 when not voiced
    float ownPitchHz = 0.f;    // the Own Pitch in use
    float gateGain = 1.f;      // 1 while the Gate is open
};

/// @brief Everything the Voice Chain remembers. Owned by the audio thread; made once, changed in place
/// because the audio thread may not allocate (coding-style: audio exception).
struct ChainState {
    float rate = 48000.f;
    FilterState filters;       // the Input Filters, the high-pass first
    float autoGainDb = 0.f, speechLevel = 0.f;
    bool autoValid = false;    // Auto Level has taken its starting value
    // The Limiter: the microphone sound, the gain each sample needs, and the gain after the release,
    // over the look-ahead. Rings of the same length.
    std::vector<float> limiterIn, limiterNeeded, limiterReleased;
    std::size_t limiterAt = 0;
    float limiterGain = 1.f;
    float gateLevel = 0.f, gateSmooth = 1.f, gateHold = 0.f;
    ShifterState shifter;       // runs always: it also hears the pitch
    SpectralState spectral;     // runs only while the Spectral engine is chosen
    std::vector<float> delay;   // makes the Spectral engine as late as the Grains one, so the latency never changes
    std::size_t delayAt = 0;
    ShiftControl smoothed;
    bool smoothedValid = false;
    BiquadState warmth, presence, air;
    // Knob moves glide over about 30 ms instead of jumping, which would click. Filter coefficients are
    // worked out again only while a tone setting is still moving.
    VoiceSettings tone;            // warmth, presence, air and level as they are now
    bool toneValid = false;
    BiquadCoeffs warmthCoeffs, presenceCoeffs, airCoeffs;
    float coeffsWarmth = 1e9f, coeffsPresence = 1e9f, coeffsAir = 1e9f;  // the values the coefficients are for
    float micGain = 1.f;           // Mic Gain as a factor, gliding
    float bypassMix = 0.f;         // 0 changed, 1 Compare; crossfades over 10 ms
    float learnedPitch = 120.f;
    PitchHistogram heardPitches{};  // what Learn My Pitch has heard lately
    int learnReset = 0;
    bool learnedValid = false;
    EffectsState effects;          // robot and monster Effects, after the tone
    std::vector<float> block, shifted, spectralOut;  // scratch for one block
};

/// @brief Return a Voice Chain for sound at `rate` Hz.
ChainState makeChain(float rate);

/// @brief Return how many samples the Voice Chain delays the sound by: the Limiter's look-ahead plus the Shifter.
int chainLatency(const ChainState& s);
/// @brief Return how many samples the Limiter's look-ahead delays the microphone by, Compare included.
int limiterLatency(const ChainState& s);

/// @brief Return how many dB Auto Level should add for speech at `levelDb`, its current setting being `currentDb`,
/// after `seconds` more of it. It rises slowly and falls faster, so a shout is tamed at once.
float autoLevelStep(float currentDb, float levelDb, float seconds);

/// @brief Run one block of microphone sound through the Voice Chain.
///
/// In order: high-pass, Mic Gain and Auto Level, Gate, EQ, de-esser, compressor, level, Limiter (the
/// Microphone stage), then the Shifter (with pitch detection), tone (warmth, presence, air), Effects,
/// output level and a soft limit. See spec: Voice Chain.
/// @param s       The chain's state, changed in place.
/// @param control What to do.
/// @param in      Mono microphone samples, at most kMaxBlock of them.
/// @param out     Room for as many samples; may be the same buffer as `in`.
/// @return What happened, for the panel.
ChainReport runChain(ChainState& s, const ChainControl& control, std::span<const float> in, std::span<float> out);

/// @brief Return the microphone sound of the last runChain() call after the Microphone stage: what is recorded.
/// @param n How many samples that call took.
std::span<const float> treatedInput(const ChainState& s, std::size_t n);

/// The most samples one runChain() call takes.
inline constexpr int kMaxBlock = 4096;

}  // namespace vc
