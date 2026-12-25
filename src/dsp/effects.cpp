// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/effects.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vc {
namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

float in(float v, float lo, float hi) { return std::isfinite(v) ? std::clamp(v, lo, hi) : 0.f; }
float follow(float from, float to, float k) { return from + (to - from) * k; }

float nextNoise(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return static_cast<float>(s >> 8) / 8388608.f - 1.f;
}

BiquadStep step(const BiquadCoeffs& c, BiquadState& s, float x) {
    const BiquadStep r = biquadStep(c, s, x);
    s = r.next;
    return r;
}

/// The vocoder: the voice's loudness in each band shapes the same band of a buzzing carrier at
/// `carrierHz`, so the words are kept but the voice becomes a machine's. A little noise in the carrier
/// lets consonants through.
float vocode(EffectsState& s, float x, float carrierHz) {
    s.carrierPhase += static_cast<double>(carrierHz) / s.rate;
    s.carrierPhase -= std::floor(s.carrierPhase);
    const float carrier = static_cast<float>(2.0 * s.carrierPhase - 1.0) + 0.15f * nextNoise(s.noise);
    const float attack = 1.f - std::exp(-1.f / (0.004f * s.rate)), release = 1.f - std::exp(-1.f / (0.025f * s.rate));
    float out = 0.f;
    for (std::size_t b = 0; b < kVocoderBands; ++b) {
        const float v = step(s.bands[b], s.voiceB[b], step(s.bands[b], s.voiceA[b], x).y).y;
        const float level = std::fabs(v);
        s.envelope[b] = follow(s.envelope[b], level, level > s.envelope[b] ? attack : release);
        out += step(s.bands[b], s.carrierB[b], step(s.bands[b], s.carrierA[b], carrier).y).y * s.envelope[b];
    }
    return 6.f * out;  // the bands' filters lose about that much level
}

/// A small Schroeder reverb: four combs in parallel, two allpasses in a row.
float reverberate(EffectsState& s, float x, float amount) {
    const float feedback = 0.7f + 0.27f * amount, damp = 0.3f;
    float sum = 0.f;
    for (std::size_t i = 0; i < s.combs.size(); ++i) {
        std::vector<float>& line = s.combs[i];
        const float y = line[s.combsAt[i]];
        s.combsDamp[i] = follow(y, s.combsDamp[i], damp);
        line[s.combsAt[i]] = x + s.combsDamp[i] * feedback;
        s.combsAt[i] = (s.combsAt[i] + 1) % line.size();
        sum += y;
    }
    float y = 0.25f * sum;
    for (std::size_t i = 0; i < s.allpass.size(); ++i) {
        std::vector<float>& line = s.allpass[i];
        const float delayed = line[s.allpassAt[i]];
        line[s.allpassAt[i]] = y + 0.5f * delayed;
        y = delayed - 0.5f * line[s.allpassAt[i]];
        s.allpassAt[i] = (s.allpassAt[i] + 1) % line.size();
    }
    return y;
}

}  // namespace

EffectSettings clampEffects(EffectSettings e) {
    e.robot = in(e.robot, 0.f, 1.f);
    e.growl = in(e.growl, 0.f, 1.f);
    e.drive = in(e.drive, 0.f, 1.f);
    e.ringHz = in(e.ringHz, 0.f, 2000.f);
    e.ringMix = in(e.ringMix, 0.f, 1.f);
    e.metalHz = e.metalHz > 0.f ? in(e.metalHz, 40.f, 2000.f) : 0.f;
    e.metal = in(e.metal, 0.f, 1.f);
    e.crushBits = e.crushBits > 0.f ? in(std::round(e.crushBits), 2.f, 16.f) : 0.f;
    e.crushRateHz = e.crushRateHz > 0.f ? in(e.crushRateHz, 500.f, 48000.f) : 0.f;
    e.vocoder = in(e.vocoder, 0.f, 1.f);
    e.reverb = in(e.reverb, 0.f, 1.f);
    return e;
}

bool anyEffect(const EffectSettings& e) { return !(clampEffects(e) == EffectSettings{}); }

EffectSettings glideEffects(const EffectSettings& from, const EffectSettings& to, float k) {
    EffectSettings e = to;
    const auto g = [k](float a, float b) { return follow(a, b, k); };
    // A frequency that is switched on starts at its new value: gliding up from 0 Hz would sweep.
    const auto hz = [k](float a, float b) { return a > 0.f && b > 0.f ? std::exp(follow(std::log(a), std::log(b), k)) : b; };
    e.robot = g(from.robot, to.robot);
    e.growl = g(from.growl, to.growl);
    e.drive = g(from.drive, to.drive);
    e.ringHz = hz(from.ringHz, to.ringHz);
    e.ringMix = g(from.ringMix, to.ringMix);
    e.metalHz = hz(from.metalHz, to.metalHz);
    e.metal = g(from.metal, to.metal);
    e.vocoder = g(from.vocoder, to.vocoder);
    e.reverb = g(from.reverb, to.reverb);
    return e;
}

EffectsState makeEffects(float rate) {
    EffectsState s;
    s.rate = rate;
    s.crushRelease = std::exp(-1.f / (0.04f * rate));
    s.comb.assign(static_cast<std::size_t>(rate / 40.f) + 2, 0.f);
    for (std::size_t b = 0; b < kVocoderBands; ++b) {
        const float hz = 120.f * std::pow(7000.f / 120.f, static_cast<float>(b) / static_cast<float>(kVocoderBands - 1));
        s.bands[b] = bandPass(std::min(hz, 0.45f * rate), 5.f, rate);
    }
    // Comb and allpass lengths from Freeverb, scaled to the rate; prime-ish, so their echoes don't line up.
    const std::array<float, 4> combMs{29.7f, 37.1f, 41.1f, 43.7f};
    const std::array<float, 2> allpassMs{5.0f, 1.7f};
    for (std::size_t i = 0; i < 4; ++i) s.combs[i].assign(static_cast<std::size_t>(combMs[i] * 0.001f * rate) + 1, 0.f);
    for (std::size_t i = 0; i < 2; ++i) s.allpass[i].assign(static_cast<std::size_t>(allpassMs[i] * 0.001f * rate) + 1, 0.f);
    return s;
}

void runEffects(EffectsState& s, const EffectSettings& e, float carrierHz, std::span<float> block) {
    if (!anyEffect(e)) return;
    const float drive = 1.f + 24.f * e.drive * e.drive;
    // Peaks of 0.3 come out at 0.3, so the level stays about the same while quieter sound is squashed up.
    const float driveOut = 0.3f / std::tanh(0.3f * drive);
    const std::size_t combDelay = e.metalHz > 0.f ? std::clamp<std::size_t>(static_cast<std::size_t>(s.rate / e.metalHz), 1, s.comb.size() - 1) : 0;
    const float combFeedback = 0.55f + 0.42f * e.metal;
    const float levels = e.crushBits > 0.f ? std::exp2(e.crushBits - 1.f) : 0.f;
    const float hold = e.crushRateHz > 0.f ? s.rate / e.crushRateHz : 0.f;
    for (float& sample : block) {
        float x = sample;
        if (e.vocoder > 0.f) x = follow(x, vocode(s, x, std::max(carrierHz, 40.f)), e.vocoder);
        if (e.growl > 0.f) {
            // A flutter at 25 to 45 Hz, wandering at random, as a throat rattles.
            s.flutter = std::clamp(s.flutter + 0.002f * nextNoise(s.noise), -1.f, 1.f);
            s.flutterPhase += (35.0 + 10.0 * s.flutter) / s.rate;
            s.flutterPhase -= std::floor(s.flutterPhase);
            x *= 1.f + 0.7f * e.growl * static_cast<float>(std::sin(kTwoPi * s.flutterPhase));
        }
        if (e.drive > 0.f) x = std::tanh(x * drive) * driveOut;
        if (e.ringHz > 0.f && e.ringMix > 0.f) {
            s.ringPhase += static_cast<double>(e.ringHz) / s.rate;
            s.ringPhase -= std::floor(s.ringPhase);
            x = follow(x, x * static_cast<float>(std::sin(kTwoPi * s.ringPhase)) * 1.4f, e.ringMix);
        }
        if (combDelay > 0 && e.metal > 0.f) {
            const std::size_t n = s.comb.size();
            const float delayed = s.comb[(s.combAt + n - combDelay) % n];
            s.combDamp = follow(delayed, s.combDamp, 0.2f);  // a little damping, so it rings like metal, not glass
            s.comb[s.combAt] = x + combFeedback * s.combDamp;
            s.combAt = (s.combAt + 1) % n;
            x = follow(x, 0.5f * (x + delayed), e.metal);
        }
        if (hold > 1.f) {
            s.crushCount += 1.f;
            if (s.crushCount >= hold) {
                s.crushCount -= hold;
                s.crushHeld = x;
            }
            x = s.crushHeld;
        }
        if (levels > 0.f) {
            // The steps are set against the sound's recent peak, not full scale. Against full scale, speech
            // at a normal level fell between the steps of 4 or 5 bits and came out as silence with bursts:
            // M heard it as cut off (Glitch Bot, Mainframe, 8-Bit Hero and the like).
            const float a = std::fabs(x);
            s.crushLevel = a > s.crushLevel ? a : s.crushLevel * s.crushRelease;
            const float top = std::max(s.crushLevel, 1e-4f);
            // Mid-rise steps, with no step at zero: the quiet ends of syllables become a coarse buzz instead
            // of dropping to silence, which at 3 bits still chopped words.
            x = top * (std::floor(x / top * levels) + 0.5f) / levels;
        }
        if (e.reverb > 0.f) x += 0.6f * e.reverb * reverberate(s, x, e.reverb);
        sample = x;
    }
}

}  // namespace vc
