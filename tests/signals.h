// SPDX-License-Identifier: GPL-3.0-or-later
// Test sounds: a sine, and a sung vowel made like a voice is, from pulses shaped by Formants.
#pragma once

#include "dsp/biquad.h"
#include "dsp/fft.h"
#include "dsp/pitch.h"
#include "dsp/shifter.h"
#include "dsp/spectral.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace vc::test {

inline std::vector<float> sine(float hz, float rate, float seconds, float level = 0.5f) {
    std::vector<float> out(static_cast<std::size_t>(rate * seconds));
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = level * std::sin(2.f * std::numbers::pi_v<float> * hz * static_cast<float>(i) / rate);
    return out;
}

/// A vowel at pitch `f0`, with Formants at `formants` Hz. A slow 5 Hz vibrato of ±1% makes it voice-like.
inline std::vector<float> vowel(float f0, std::span<const float> formants, float rate, float seconds) {
    std::vector<float> out(static_cast<std::size_t>(rate * seconds));
    double phase = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        const double f = f0 * (1.0 + 0.01 * std::sin(2.0 * std::numbers::pi * 5.0 * t));
        phase += f / rate;
        // A glottal pulse: a smooth rise and a sharp close, once per period.
        const double p = phase - std::floor(phase);
        out[i] = static_cast<float>(p < 0.6 ? 0.5 - 0.5 * std::cos(std::numbers::pi * p / 0.6) : std::cos(std::numbers::pi * 0.5 * (p - 0.6) / 0.4));
    }
    // Differentiate (the lips' radiation) and shape with each Formant.
    float last = 0.f;
    for (float& x : out) {
        const float d = x - last;
        last = x;
        x = d;
    }
    for (const float hz : formants) {
        const BiquadCoeffs c = peak(hz, 24.f, 6.f, rate);
        BiquadState s;
        for (float& x : out) {
            const auto r = biquadStep(c, s, x);
            s = r.next;
            x = r.y;
        }
    }
    float top = 0.f;
    for (const float x : out) top = std::max(top, std::fabs(x));
    for (float& x : out) x *= 0.5f / top;
    return out;
}

/// The median pitch heard in `sound`, or 0.
inline float medianPitch(std::span<const float> sound, float rate) {
    const int window = pitchWindow(rate);
    std::vector<float> scratch(static_cast<std::size_t>(rate / kMinPitchHz) + 4);
    std::vector<float> found;
    for (std::size_t at = 0; at + static_cast<std::size_t>(window) <= sound.size(); at += 1024) {
        const auto p = detectPitch(sound.subspan(at, static_cast<std::size_t>(window)), rate, scratch);
        if (p) found.push_back(p->hz);
    }
    if (found.empty()) return 0.f;
    std::nth_element(found.begin(), found.begin() + static_cast<long>(found.size() / 2), found.end());
    return found[found.size() / 2];
}

/// The frequency of the strongest point of the spectral envelope between `low` and `high` Hz, averaged
/// over the middle of `sound`.
inline float envelopePeak(std::span<const float> sound, float rate, float low, float high, float ownPitch) {
    const std::size_t n = 2048, half = n / 2;
    const FftPlan plan = makeFftPlan(n);
    std::vector<Complex> buf(n), work(n);
    std::vector<float> logMag(half + 1), env(half + 1), sum(half + 1, 0.f);
    for (std::size_t at = sound.size() / 4; at + n < sound.size() * 3 / 4; at += n / 2) {
        for (std::size_t i = 0; i < n; ++i)
            buf[i] = Complex(sound[at + i] * (0.5f - 0.5f * std::cos(2.f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n))), 0.f);
        fftInPlace(plan, buf, false);
        for (std::size_t k = 0; k <= half; ++k) logMag[k] = std::log(std::abs(buf[k]) + 1e-9f);
        trueEnvelope(plan, logMag, static_cast<int>(0.5f * rate / ownPitch), 3, work, env);
        for (std::size_t k = 0; k <= half; ++k) sum[k] += env[k];
    }
    const float bin = rate / static_cast<float>(n);
    std::size_t best = static_cast<std::size_t>(low / bin);
    for (std::size_t k = best; k <= static_cast<std::size_t>(high / bin); ++k)
        if (sum[k] > sum[best]) best = k;
    return static_cast<float>(best) * bin;
}

inline float rms(std::span<const float> s) {
    double e = 0.0;
    for (const float x : s) e += static_cast<double>(x) * x;
    return s.empty() ? 0.f : static_cast<float>(std::sqrt(e / static_cast<double>(s.size())));
}

/// Run `in` through a Shifter in blocks of 256, and drop its latency so the output lines up.
/// `State`, `make`, `latencyOf` and `run` pick the engine.
template <typename State>
std::vector<float> runEngine(std::span<const float> in, float rate, const ShiftControl& c, State (*make)(float),
                             int (*latencyOf)(const State&),
                             void (*run)(State&, const ShiftControl&, std::span<const float>, std::span<float>)) {
    State s = make(rate);
    const std::size_t latency = static_cast<std::size_t>(latencyOf(s));
    std::vector<float> padded(in.begin(), in.end());
    padded.resize(in.size() + latency, 0.f);
    std::vector<float> out(padded.size());
    for (std::size_t at = 0; at < padded.size(); at += 256) {
        const std::size_t len = std::min<std::size_t>(256, padded.size() - at);
        run(s, c, std::span<const float>(padded.data() + at, len), std::span<float>(out.data() + at, len));
    }
    return {out.begin() + static_cast<long>(latency), out.end()};
}

/// The Grains engine: the Shifter.
inline std::vector<float> shifted(std::span<const float> in, float rate, const ShiftControl& c) {
    return runEngine<ShifterState>(in, rate, c, makeShifter, shifterLatency, runShifter);
}

/// The Spectral engine.
inline std::vector<float> spectralShifted(std::span<const float> in, float rate, const ShiftControl& c) {
    return runEngine<SpectralState>(in, rate, c, makeSpectral, spectralLatency, runSpectral);
}

}  // namespace vc::test

namespace vc::test {

/// The traits of a made-up speaker, for the Voice Difference meter's calibration.
struct Speaker {
    float pitchHz = 115.f;
    float rangeSemitones = 3.f;  // the pitch's rise and fall, either way
    float formantScale = 1.f;    // 1 is an average man
    float noiseDb = -30.f;       // breath noise against the voice; higher is breathier
    float tiltDb = 0.f;          // a shelf above 1 kHz: negative is darker
    unsigned seed = 1;
};

/// Four seconds of "speech": five vowels in turn, a pitch that rises and falls, breath noise, and tilt.
inline std::vector<float> speech(const Speaker& who, float rate) {
    const std::array<std::array<float, 3>, 5> vowels{{{730.f, 1090.f, 2440.f},   // a
                                                       {270.f, 2290.f, 3010.f},   // i
                                                       {300.f, 870.f, 2240.f},    // u
                                                       {530.f, 1840.f, 2480.f},   // e
                                                       {570.f, 840.f, 2410.f}}};  // o
    const std::size_t part = static_cast<std::size_t>(0.8f * rate);
    std::vector<float> out;
    uint32_t noise = 2463534242u * who.seed;
    double phase = 0.0;
    for (std::size_t v = 0; v < vowels.size(); ++v) {
        std::vector<float> seg(part);
        for (std::size_t i = 0; i < part; ++i) {
            const double t = static_cast<double>(out.size() + i) / rate;
            const double semis = who.rangeSemitones * std::sin(2.0 * std::numbers::pi * 0.6 * t + who.seed);
            phase += who.pitchHz * std::exp2(semis / 12.0) / rate;
            const double p = phase - std::floor(phase);
            seg[i] = static_cast<float>(p < 0.6 ? 0.5 - 0.5 * std::cos(std::numbers::pi * p / 0.6) : std::cos(std::numbers::pi * 0.5 * (p - 0.6) / 0.4));
        }
        float last = 0.f;
        double energy = 0.0;
        for (float& x : seg) {
            const float d = x - last;
            last = x;
            x = d;
            energy += static_cast<double>(d) * d;
        }
        // Breath noise at `noiseDb` against the pulses, before the throat shapes both.
        const float level = static_cast<float>(std::sqrt(energy / static_cast<double>(part))) * std::pow(10.f, who.noiseDb / 20.f) * 1.732f;
        for (float& x : seg) {
            noise ^= noise << 13;
            noise ^= noise >> 17;
            noise ^= noise << 5;
            x += level * (static_cast<float>(noise >> 8) / 8388608.f - 1.f);
        }
        for (const float hz : vowels[v]) {
            const BiquadCoeffs c = peak(hz * who.formantScale, 24.f, 6.f, rate);
            BiquadState s;
            for (float& x : seg) {
                const auto r = biquadStep(c, s, x);
                s = r.next;
                x = r.y;
            }
        }
        const BiquadCoeffs tilt = highShelf(1000.f, who.tiltDb, rate);
        BiquadState ts;
        for (std::size_t i = 0; i < part; ++i) {
            const auto r = biquadStep(tilt, ts, seg[i]);
            ts = r.next;
            const float env = std::min(1.f, std::min(static_cast<float>(i), static_cast<float>(part - i)) / (0.05f * rate));
            out.push_back(r.y * env);
        }
    }
    float top = 0.f;
    for (const float x : out) top = std::max(top, std::fabs(x));
    for (float& x : out) x *= 0.5f / top;
    return out;
}

}  // namespace vc::test
