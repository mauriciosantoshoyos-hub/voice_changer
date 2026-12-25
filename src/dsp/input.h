// SPDX-License-Identifier: GPL-3.0-or-later
// The Input Filters: the usual voice-recording chain on the microphone, before it is recorded and changed.
// See spec: Input Filters.
#pragma once

#include "dsp/biquad.h"

#include <array>

namespace vc {

/// @brief The Input Filters' settings. A value type; each stage has its own switch, and units are in the names.
/// The defaults suit speech: a clean low end, gentle de-essing and compression, a safety limiter.
struct FilterSettings {
    bool highPassOn = true;
    float highPassHz = 80.f;       // removes rumble and breath pops below this
    bool eqOn = true;
    float lowDb = 0.f;             // shelf below 120 Hz: body
    float midHz = 2500.f;          // centre of the middle bell
    float midDb = 0.f;             // the middle bell: clarity or boxiness
    float highDb = 0.f;            // shelf above 8 kHz: air
    bool deEssOn = true;
    float deEssHz = 6500.f;        // where the "s" sounds are
    float deEssThresholdDb = -30.f;  // "s" sounds louder than this are turned down, at most 12 dB
    bool compressorOn = true;
    float thresholdDb = -20.f;     // peaks louder than this are turned down
    float ratio = 3.f;             // how much: 3 means 3 dB over becomes 1 dB over
    float attackMs = 10.f;         // how fast it turns down
    float releaseMs = 120.f;       // how fast it lets go
    float makeupDb = 6.f;          // gain after it, to make up for what it took
    float outputDb = 0.f;          // the Input Filters' own level, before the Limiter
    bool limiterOn = true;         // keeps peaks under -1 dBFS

    bool operator==(const FilterSettings&) const = default;
};

/// @brief The range and default of a FilterSettings number.
struct FilterRange {
    float min, max;
};
inline constexpr FilterRange kHighPassRange{20.f, 300.f};
inline constexpr FilterRange kEqRange{-12.f, 12.f};
inline constexpr FilterRange kMidHzRange{300.f, 8000.f};
inline constexpr FilterRange kDeEssHzRange{3000.f, 12000.f};
inline constexpr FilterRange kDeEssThresholdRange{-60.f, 0.f};
inline constexpr FilterRange kThresholdRange{-60.f, 0.f};
inline constexpr FilterRange kRatioRange{1.f, 20.f};
inline constexpr FilterRange kAttackRange{0.5f, 100.f};
inline constexpr FilterRange kReleaseRange{20.f, 1000.f};
inline constexpr FilterRange kMakeupRange{0.f, 24.f};
inline constexpr FilterRange kFilterOutputRange{-24.f, 12.f};

/// @brief One number field and its name in the settings file, so the reader and writer share one list.
struct FilterNumber {
    const char* key;
    float FilterSettings::*member;
    FilterRange range;
};
/// @brief One switch and its name in the settings file.
struct FilterSwitch {
    const char* key;
    bool FilterSettings::*member;
};

inline constexpr std::array<FilterNumber, 13> kFilterNumbers{{
    {"high_pass_hz", &FilterSettings::highPassHz, kHighPassRange},
    {"eq_low_db", &FilterSettings::lowDb, kEqRange},
    {"eq_mid_hz", &FilterSettings::midHz, kMidHzRange},
    {"eq_mid_db", &FilterSettings::midDb, kEqRange},
    {"eq_high_db", &FilterSettings::highDb, kEqRange},
    {"de_ess_hz", &FilterSettings::deEssHz, kDeEssHzRange},
    {"de_ess_threshold_db", &FilterSettings::deEssThresholdDb, kDeEssThresholdRange},
    {"compressor_threshold_db", &FilterSettings::thresholdDb, kThresholdRange},
    {"compressor_ratio", &FilterSettings::ratio, kRatioRange},
    {"compressor_attack_ms", &FilterSettings::attackMs, kAttackRange},
    {"compressor_release_ms", &FilterSettings::releaseMs, kReleaseRange},
    {"compressor_makeup_db", &FilterSettings::makeupDb, kMakeupRange},
    {"filters_output_db", &FilterSettings::outputDb, kFilterOutputRange},
}};
inline constexpr std::array<FilterSwitch, 5> kFilterSwitches{{
    {"high_pass_on", &FilterSettings::highPassOn},
    {"eq_on", &FilterSettings::eqOn},
    {"de_ess_on", &FilterSettings::deEssOn},
    {"compressor_on", &FilterSettings::compressorOn},
    {"limiter_on", &FilterSettings::limiterOn},
}};

/// @brief Return `f` with every number in its range; not-a-number becomes the default.
FilterSettings clampFilters(FilterSettings f);

/// @brief Return the Input Filters with every stage off, the Limiter included: sound passes unchanged.
FilterSettings filtersOff();

/// @brief Return the gain change, in dB (0 or less), that the compressor wants for a peak at `levelDb`.
/// A soft knee 6 dB wide, so it starts turning down gradually.
float compressorCurve(float levelDb, float thresholdDb, float ratio);

/// @brief What the Input Filters remember. Changed in place on the audio thread (coding-style: audio exception).
struct FilterState {
    float rate = 48000.f;
    FilterSettings now;            // the numbers as they are now, gliding towards the settings
    bool nowValid = false;
    float highPassMix = 1.f, eqMix = 1.f;  // 1 on, 0 off; they glide so a switch doesn't click
    BiquadCoeffs highPass, low, mid, high, band;
    BiquadState highPassState, lowState, midState, highState, bandState;
    std::array<float, 5> coeffsFor{-1.f, -99.f, -1.f, -99.f, -99.f};  // the values the coefficients were made for
    float deEssLevelDb = -120.f, deEssGain = 1.f;
    float compressorDb = 0.f;      // the compressor's smoothed gain change, 0 or less
};

/// @brief Return fresh Input Filters for sound at `rate` Hz.
FilterState makeFilters(float rate);

/// @brief Move the gliding settings towards `target` for a block of `seconds`, and refresh the filters.
void prepareFilters(FilterState& s, const FilterSettings& target, float seconds);

/// @brief Run one sample through the high-pass. Kept apart because it comes before the gain.
float highPassSample(FilterState& s, const FilterSettings& target, float x);

/// @brief How much the de-esser and compressor turned down on one sample, in dB, 0 or more.
struct FilterWork {
    float deEssDb = 0.f, compressorDb = 0.f;
};

/// @brief Run one sample through the EQ, de-esser, compressor and output level.
/// @param target The settings in use: only its switches are read here; the numbers come from `s.now`.
/// @param work   Raised to the most each stage turned down so far in the block.
float filterSample(FilterState& s, const FilterSettings& target, float x, FilterWork& work);

}  // namespace vc
