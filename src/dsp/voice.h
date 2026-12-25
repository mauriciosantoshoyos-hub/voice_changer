// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/effects.h"
#include "dsp/shifter.h"

namespace vc {

/// @brief The sound of one Preset: the Target Voice and the touches that make it believable.
///
/// A value type. Every field has its unit in its name. See spec: Presets.
struct VoiceSettings {
    float pitchHz = 120.f;     // Target Pitch: the usual speaking pitch of the voice to sound like
    float formantScale = 1.f;  // Formant Scale: 1 is an average adult man, about 1.14 an average adult woman
    float breath = 0.f;        // 0..1: breath noise along the voice
    float tremor = 0.f;        // 0..1: a slow, uneven wobble in pitch and loudness, as in an old voice
    float rasp = 0.f;          // 0..1: roughness: every vibration a little uneven in timing and strength
    float warmthDb = 0.f;      // shelf below 200 Hz: chest and body
    float presenceDb = 0.f;    // bell at 3 kHz: how forward and clear the voice is
    float airDb = 0.f;         // shelf above 6 kHz: sparkle and sibilance
    float outputDb = 0.f;      // level after everything else
    EffectSettings fx;         // robot and monster Effects; all off for a human voice

    bool operator==(const VoiceSettings&) const = default;
};

/// @brief The allowed range and default of each VoiceSettings field. See spec: Presets.
struct Range {
    float min, max, fallback;
};
inline constexpr Range kPitchRange{60.f, 400.f, 120.f};
inline constexpr Range kFormantRange{0.6f, 1.6f, 1.f};
inline constexpr Range kBreathRange{0.f, 1.f, 0.f};
inline constexpr Range kTremorRange{0.f, 1.f, 0.f};
inline constexpr Range kRaspRange{0.f, 1.f, 0.f};
inline constexpr Range kToneRange{-12.f, 12.f, 0.f};
inline constexpr Range kGateRange{-90.f, -20.f, -65.f};  // the Gate's threshold, a microphone setting
inline constexpr Range kOutputRange{-24.f, 12.f, 0.f};

/// @brief Return `v` with every field inside its range. Not-a-number becomes the field's default.
VoiceSettings clampVoice(VoiceSettings v);

/// @brief Who is speaking into the microphone: their usual pitch and their own Formant Scale.
struct OwnVoice {
    float pitchHz = 120.f;
    float formantScale = 1.f;

    bool operator==(const OwnVoice&) const = default;
};

/// @brief The two kinds of speaker the app starts from before it has learned a voice.
enum class VoiceType { Lower, Higher };

/// @brief Return the typical OwnVoice of a VoiceType: 120 Hz and 1.0, or 210 Hz and 1.14.
OwnVoice typicalVoice(VoiceType type);

/// @brief Return how far to shift pitch and Formants to turn `own` into `target`.
///
/// Ratios, not absolute values, so the speaker's own rise and fall of pitch is kept: that intonation
/// is much of what makes the changed voice sound like a person. Clamped to an octave either way.
ShiftControl controlFor(const VoiceSettings& target, const OwnVoice& own);

/// @brief Return `x` unchanged while it is quiet, and bent smoothly towards ±1 as it gets loud.
float softClip(float x);

/// @brief Return how much the Gate lets through, as a factor, for an input whose level is `levelDb`.
///
/// Below the threshold it turns the sound down by 2 dB for each dB under (40 dB at most), so room noise fades
/// instead of being switched off with a click.
float gateGain(float levelDb, float thresholdDb);

/// @brief Return `db` decibels as a factor.
float dbToGain(float db);
/// @brief Return a factor as decibels, with a floor of -120.
float gainToDb(float gain);

}  // namespace vc
