// SPDX-License-Identifier: GPL-3.0-or-later
// The Effects: what turns a voice into a robot or a monster. See spec: Effects.
#pragma once

#include "dsp/biquad.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vc {

/// @brief The Effects of one Preset. A value type; every field off (0) by default, with its unit in its name.
struct EffectSettings {
    float robot = 0.f;        // 0..1: how far the pitch is held at the Target Pitch, without the speaker's melody
    float growl = 0.f;        // 0..1: a throaty rumble an octave below, with a fast flutter
    float drive = 0.f;        // 0..1: distortion
    float ringHz = 0.f;       // ring modulator's carrier, Hz; 0 is off
    float ringMix = 0.f;      // 0..1: how much of the ring-modulated sound is heard
    float metalHz = 0.f;      // metallic resonance, Hz; 0 is off
    float metal = 0.f;        // 0..1: how strongly it rings
    float crushBits = 0.f;    // bits kept, 2..16; 0 is off
    float crushRateHz = 0.f;  // sample rate kept, Hz; 0 is off
    float vocoder = 0.f;      // 0..1: how much of the voice is replaced by a buzzing carrier shaped like it
    float reverb = 0.f;       // 0..1: room around the voice, from small to cavernous

    bool operator==(const EffectSettings&) const = default;
};

/// @brief One Effect field and the name it has in Preset and settings files.
struct EffectField {
    const char* key;
    float EffectSettings::*member;
};

/// @brief Every Effect field with its file name, so readers and writers share one list.
inline constexpr std::array<EffectField, 11> kEffectFields{{
    {"robot", &EffectSettings::robot},
    {"growl", &EffectSettings::growl},
    {"drive", &EffectSettings::drive},
    {"ring_hz", &EffectSettings::ringHz},
    {"ring_mix", &EffectSettings::ringMix},
    {"metal_hz", &EffectSettings::metalHz},
    {"metal", &EffectSettings::metal},
    {"crush_bits", &EffectSettings::crushBits},
    {"crush_rate_hz", &EffectSettings::crushRateHz},
    {"vocoder", &EffectSettings::vocoder},
    {"reverb", &EffectSettings::reverb},
}};

/// @brief Return `e` with every field in its range; not-a-number becomes off.
EffectSettings clampEffects(EffectSettings e);

/// @brief Return whether any Effect is on.
bool anyEffect(const EffectSettings& e);

/// @brief Return `from` moved a fraction `k` (0..1) of the way to `to`, so a change of Preset glides.
/// The bit depth and sample rate kept jump, because a glide there would be heard as steps anyway.
EffectSettings glideEffects(const EffectSettings& from, const EffectSettings& to, float k);

inline constexpr std::size_t kVocoderBands = 16;

/// @brief Everything the Effects remember. Made once; changed in place by runEffects() because the audio
/// thread may not allocate (coding-style: audio exception).
struct EffectsState {
    float rate = 48000.f;
    double ringPhase = 0.0, carrierPhase = 0.0, flutterPhase = 0.0;
    uint32_t noise = 0x6C8E9CF5u;
    float flutter = 0.f;                     // the growl's slowly wandering flutter
    float crushHeld = 0.f, crushCount = 0.f;
    float crushLevel = 0.f;                  // the sound's recent peak, so bit crush works at any level
    float crushRelease = 0.9995f;            // how fast that peak falls each sample: about 40 ms at 48 kHz
    std::vector<float> comb;                 // the metallic resonator's delay line
    std::size_t combAt = 0;
    float combDamp = 0.f;
    std::array<BiquadCoeffs, kVocoderBands> bands{};
    std::array<BiquadState, kVocoderBands> voiceA{}, voiceB{}, carrierA{}, carrierB{};
    std::array<float, kVocoderBands> envelope{};
    std::array<std::vector<float>, 4> combs;  // the reverb's four parallel combs
    std::array<std::size_t, 4> combsAt{};
    std::array<float, 4> combsDamp{};
    std::array<std::vector<float>, 2> allpass;
    std::array<std::size_t, 2> allpassAt{};
};

/// @brief Return the Effects' state for sound at `rate` Hz.
EffectsState makeEffects(float rate);

/// @brief Run the Effects on one block, in place.
/// @param e          The Effects in use (clamped by the caller).
/// @param carrierHz  The pitch the vocoder's carrier buzzes at: the Target Pitch.
void runEffects(EffectsState& s, const EffectSettings& e, float carrierHz, std::span<float> block);

}  // namespace vc
