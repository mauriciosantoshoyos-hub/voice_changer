// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/spectral.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vc {
namespace {

constexpr float kTwoPi = 2.f * std::numbers::pi_v<float>;
constexpr int kEnvelopeIterations = 3;
/// Envelope correction never raises a bin by more than this factor (20 dB), so quiet valleys
/// don't turn into hiss.
constexpr float kMaxCorrection = 10.f;

float wrap(float a) { return a - kTwoPi * std::round(a / kTwoPi); }

/// Return the value of `v` at a fractional index, holding the last value beyond the end.
float at(std::span<const float> v, float index) {
    const float i = std::clamp(index, 0.f, static_cast<float>(v.size() - 1));
    const std::size_t lo = static_cast<std::size_t>(i);
    const std::size_t hi = std::min(lo + 1, v.size() - 1);
    const float t = i - static_cast<float>(lo);
    return v[lo] + (v[hi] - v[lo]) * t;
}

float nextNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state >> 8) / 16777216.f;
}

/// Smooth one log spectrum by keeping only its low quefrencies.
void cepstralSmooth(const FftPlan& plan, std::span<const float> logMag, int cutoff, std::span<Complex> work,
                    std::span<float> out) {
    const std::size_t n = plan.size, half = n / 2;
    for (std::size_t k = 0; k <= half; ++k) work[k] = Complex(logMag[k], 0.f);
    for (std::size_t k = half + 1; k < n; ++k) work[k] = Complex(logMag[n - k], 0.f);
    fftInPlace(plan, work, true);
    const std::size_t keep = static_cast<std::size_t>(std::clamp(cutoff, 2, static_cast<int>(half) - 1));
    for (std::size_t q = 0; q < n; ++q) {
        const std::size_t d = std::min(q, n - q);
        // A half-cosine taper instead of a hard cut, which would ring across the spectrum.
        const float w = d >= keep ? 0.f : 0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * static_cast<float>(d) / static_cast<float>(keep));
        work[q] *= w / static_cast<float>(n);
    }
    fftInPlace(plan, work, false);
    for (std::size_t k = 0; k <= half; ++k) out[k] = work[k].real();
}

/// Find the spectral peaks of `mag`, in rising order. Returns how many there are.
std::size_t findPeaks(std::span<const float> mag, std::span<int> peaks) {
    const std::size_t top = mag.size() - 1;
    const float loudest = *std::max_element(mag.begin(), mag.end());
    const float floor = loudest * 1e-4f;  // -80 dB under the loudest: below that, nothing is a peak
    std::size_t count = 0;
    for (std::size_t k = 2; k + 2 <= top && count < peaks.size(); ++k) {
        const float m = mag[k];
        if (m > floor && m > mag[k - 1] && m >= mag[k + 1] && m > mag[k - 2] && m >= mag[k + 2])
            peaks[count++] = static_cast<int>(k);
    }
    return count;
}

/// Return the output phase a peak at `bin` had in the frame before, if it was there.
bool previousPhase(const SpectralState& s, std::size_t prevCount, int bin, std::size_t& cursor, float& phase) {
    while (cursor + 1 < prevCount && std::abs(s.prevPeaks[cursor + 1] - bin) <= std::abs(s.prevPeaks[cursor] - bin)) ++cursor;
    if (cursor >= prevCount || std::abs(s.prevPeaks[cursor] - bin) > 2) return false;
    phase = s.prevPeakPhase[cursor];
    return true;
}

/// Analyse the frame in s.spectrum: magnitudes, phases, true frequencies and the envelope.
void analyse(SpectralState& s, const ShiftControl& c) {
    const std::size_t half = s.size / 2;
    const float expected = kTwoPi * static_cast<float>(s.hop) / static_cast<float>(s.size);
    for (std::size_t k = 0; k <= half; ++k) {
        s.magnitude[k] = std::abs(s.spectrum[k]);
        s.phase[k] = std::arg(s.spectrum[k]);
        const float delta = wrap(s.phase[k] - s.lastPhase[k] - static_cast<float>(k) * expected);
        s.trueBin[k] = static_cast<float>(k) + delta / expected;
        s.lastPhase[k] = s.phase[k];
        s.logMagnitude[k] = std::log(s.magnitude[k] + 1e-9f);
    }
    // Keep quefrencies below half the speaker's period: the envelope then can't follow single harmonics.
    const int cutoff = static_cast<int>(0.5f * s.rate / std::clamp(c.ownPitchHz, 60.f, 500.f));
    trueEnvelope(s.plan, s.logMagnitude, cutoff, kEnvelopeIterations, s.work, s.envelope);
    for (std::size_t k = 0; k <= half; ++k) s.envelope[k] = std::exp(s.envelope[k]);
}

/// Build the shifted spectrum in s.out from the analysis.
void synthesise(SpectralState& s, const ShiftControl& c, std::size_t peakCount, std::size_t prevCount) {
    const std::size_t half = s.size / 2;
    const float ratio = c.pitchRatio, formant = c.formantRatio;
    const float expected = kTwoPi * static_cast<float>(s.hop) / static_cast<float>(s.size);
    std::fill(s.out.begin(), s.out.end(), Complex(0.f, 0.f));
    const std::span<const float> env(s.envelope.data(), half + 1);
    std::size_t cursor = 0;
    std::size_t regionStart = 0;
    for (std::size_t p = 0; p < peakCount; ++p) {
        const int kp = s.peaks[p];
        std::size_t regionEnd = half;  // the lowest bin between this peak and the next one
        if (p + 1 < peakCount) {
            regionEnd = static_cast<std::size_t>(kp);
            for (int k = kp; k < s.peaks[p + 1]; ++k)
                if (s.magnitude[static_cast<std::size_t>(k)] < s.magnitude[regionEnd]) regionEnd = static_cast<std::size_t>(k);
        }
        const float freq = s.trueBin[static_cast<std::size_t>(kp)];
        const int shift = static_cast<int>(std::lround(freq * ratio - freq));
        float phase = 0.f;
        const float advance = expected * freq * ratio;
        s.peakPhase[p] = previousPhase(s, prevCount, kp, cursor, phase) ? wrap(phase + advance) : s.phase[static_cast<std::size_t>(kp)];
        const Complex rotate = std::polar(1.f, s.peakPhase[p] - s.phase[static_cast<std::size_t>(kp)]);
        for (std::size_t k = regionStart; k <= regionEnd && k <= half; ++k) {
            const long dest = static_cast<long>(k) + shift;
            if (dest < 1 || dest > static_cast<long>(half)) continue;
            const float wanted = at(env, static_cast<float>(dest) / formant);
            const float gain = std::min(wanted / (env[k] + 1e-12f), kMaxCorrection);
            s.out[static_cast<std::size_t>(dest)] += s.spectrum[k] * rotate * gain;
        }
        regionStart = regionEnd + 1;
    }
    if (c.breath > 0.f) {
        const float binHz = s.rate / static_cast<float>(s.size);
        for (std::size_t k = 1; k < half; ++k) {
            const float hz = static_cast<float>(k) * binHz;
            // Breath lives above the first Formant: fade it in from 700 Hz to 2 kHz.
            const float fade = std::clamp((hz - 700.f) / 1300.f, 0.f, 1.f);
            if (fade <= 0.f) continue;
            const float level = 0.35f * c.breath * fade * at(env, static_cast<float>(k) / formant);
            s.out[k] += std::polar(level, kTwoPi * nextNoise(s.noise));
        }
    }
    for (std::size_t k = 1; k < half; ++k) s.out[s.size - k] = std::conj(s.out[k]);
    s.out[0] = Complex(0.f, 0.f);
    s.out[half] = Complex(s.out[half].real(), 0.f);
}

/// Turn the frame waiting in s.inFifo into sound in s.outAccum.
void processFrame(SpectralState& s, const ShiftControl& c) {
    const std::size_t n = s.size;
    float energy = 0.f;
    for (std::size_t i = 0; i < n; ++i) {
        s.spectrum[i] = Complex(s.inFifo[i] * s.window[i], 0.f);
        energy += s.inFifo[i] * s.inFifo[i];
    }
    std::size_t peakCount = 0;
    const std::size_t prevCount = s.prevPeakCount;
    if (energy / static_cast<float>(n) > 1e-10f) {  // about -100 dB; quieter frames are left silent
        fftInPlace(s.plan, s.spectrum, false);
        analyse(s, c);
        peakCount = findPeaks(std::span<const float>(s.magnitude.data(), n / 2 + 1), s.peaks);
        synthesise(s, c, peakCount, prevCount);
        fftInPlace(s.plan, s.out, true);
        for (std::size_t i = 0; i < n; ++i) s.outAccum[i] += s.out[i].real() * s.window[i] * s.outScale;
    }
    s.prevPeakCount = peakCount;
    std::copy_n(s.peaks.begin(), peakCount, s.prevPeaks.begin());
    std::copy_n(s.peakPhase.begin(), peakCount, s.prevPeakPhase.begin());
}

}  // namespace

SpectralState makeSpectral(float rate) {
    SpectralState s;
    s.rate = rate;
    // 2048 samples at 44.1 or 48 kHz resolve the harmonics of a deep voice; at other rates keep ~43 ms.
    s.size = rate > 70000.f ? 4096 : rate < 30000.f ? 1024 : 2048;
    s.hop = s.size / 4;
    s.plan = makeFftPlan(s.size);
    s.window.resize(s.size);
    for (std::size_t i = 0; i < s.size; ++i)
        s.window[i] = 0.5f - 0.5f * std::cos(kTwoPi * static_cast<float>(i) / static_cast<float>(s.size));
    float overlap = 0.f;  // what the analysis and synthesis windows add up to at any one sample
    for (std::size_t i = 0; i < s.size; i += s.hop) overlap += s.window[i] * s.window[i];
    s.outScale = 1.f / (overlap * static_cast<float>(s.size));
    s.inFifo.assign(s.size, 0.f);
    s.outFifo.assign(s.size, 0.f);
    s.outAccum.assign(2 * s.size, 0.f);
    s.rover = s.size - s.hop;
    s.spectrum.assign(s.size, {});
    s.work.assign(s.size, {});
    s.out.assign(s.size, {});
    const std::size_t bins = s.size / 2 + 1;
    for (auto* v : {&s.magnitude, &s.phase, &s.lastPhase, &s.trueBin, &s.logMagnitude, &s.envelope})
        v->assign(bins, 0.f);
    s.peaks.assign(bins / 2, 0);
    s.prevPeaks.assign(bins / 2, 0);
    s.peakPhase.assign(bins / 2, 0.f);
    s.prevPeakPhase.assign(bins / 2, 0.f);
    return s;
}

int spectralLatency(const SpectralState& s) { return static_cast<int>(s.size - s.hop); }

void runSpectral(SpectralState& s, const ShiftControl& control, std::span<const float> in, std::span<float> out) {
    ShiftControl c = control;
    c.pitchRatio = std::clamp(c.pitchRatio, 0.5f, 2.f);
    c.formantRatio = std::clamp(c.formantRatio, 0.6f, 1.6f);
    c.breath = std::clamp(c.breath, 0.f, 1.f);
    const std::size_t latency = s.size - s.hop;
    for (std::size_t i = 0; i < in.size(); ++i) {
        s.inFifo[s.rover] = in[i];
        out[i] = s.outFifo[s.rover - latency];
        if (++s.rover < s.size) continue;
        s.rover = latency;
        processFrame(s, c);
        std::copy_n(s.outAccum.begin(), s.hop, s.outFifo.begin());
        std::copy(s.outAccum.begin() + static_cast<long>(s.hop), s.outAccum.end(), s.outAccum.begin());
        std::fill(s.outAccum.end() - static_cast<long>(s.hop), s.outAccum.end(), 0.f);
        std::copy(s.inFifo.begin() + static_cast<long>(s.hop), s.inFifo.end(), s.inFifo.begin());
    }
}

void trueEnvelope(const FftPlan& plan, std::span<const float> logMagnitude, int cutoff, int iterations,
                  std::span<Complex> work, std::span<float> smoothed) {
    const std::size_t bins = plan.size / 2 + 1;
    cepstralSmooth(plan, logMagnitude, cutoff, work, smoothed);
    // Lift the envelope onto every peak it runs under, then smooth again. cepstralSmooth reads all of its
    // input before it writes, so it may smooth `smoothed` into itself and no second buffer is needed.
    for (int i = 0; i < iterations; ++i) {
        for (std::size_t k = 0; k < bins; ++k) smoothed[k] = std::max(smoothed[k], logMagnitude[k]);
        cepstralSmooth(plan, std::span<const float>(smoothed.data(), bins), cutoff, work, smoothed);
    }
}

}  // namespace vc
