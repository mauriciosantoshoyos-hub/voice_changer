// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/pitch.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// The dip a period must reach to count. 0.15 is what YIN's authors found best for speech.
constexpr float kThreshold = 0.15f;

}  // namespace

int pitchWindow(float rate) { return 2 * (static_cast<int>(rate / kMinPitchHz) + 1) + 1; }

std::optional<PitchEstimate> detectPitch(std::span<const float> samples, float rate, std::span<float> scratch) {
    const int maxLag = static_cast<int>(rate / kMinPitchHz) + 1;
    const int minLag = std::max(2, static_cast<int>(rate / kMaxPitchHz));
    const int width = maxLag;  // the integration window
    if (static_cast<int>(samples.size()) < width + maxLag + 1 || static_cast<int>(scratch.size()) < maxLag + 1)
        return std::nullopt;
    float energy = 0.f;
    for (int i = 0; i < width; ++i) energy += samples[static_cast<std::size_t>(i)] * samples[static_cast<std::size_t>(i)];
    if (energy / static_cast<float>(width) < 1e-7f) return std::nullopt;  // about -70 dB: silence

    // Cumulative mean normalized difference.
    float* d = scratch.data();
    d[0] = 1.f;
    float running = 0.f;
    for (int lag = 1; lag <= maxLag; ++lag) {
        float sum = 0.f;
        for (int i = 0; i < width; ++i) {
            const float diff = samples[static_cast<std::size_t>(i)] - samples[static_cast<std::size_t>(i + lag)];
            sum += diff * diff;
        }
        running += sum;
        d[lag] = running > 0.f ? sum * static_cast<float>(lag) / running : 1.f;
    }
    int found = -1;
    for (int lag = minLag; lag < maxLag; ++lag) {
        if (d[lag] < kThreshold) {
            while (lag + 1 < maxLag && d[lag + 1] < d[lag]) ++lag;
            found = lag;
            break;
        }
    }
    if (found < 0) return std::nullopt;
    const float a = d[found - 1], b = d[found], c = d[found + 1];
    const float bend = a - 2.f * b + c;
    const float shift = bend > 0.f ? std::clamp(0.5f * (a - c) / bend, -0.5f, 0.5f) : 0.f;
    const float hz = rate / (static_cast<float>(found) + shift);
    if (hz < kMinPitchHz || hz > kMaxPitchHz) return std::nullopt;
    return PitchEstimate{hz, std::clamp(1.f - b, 0.f, 1.f)};
}

PitchHistogram withPitchReading(const PitchHistogram& h, float heard, float seconds, float memory) {
    PitchHistogram out;
    const float keep = memory > 0.f ? std::exp(-seconds / memory) : 0.f;
    for (std::size_t i = 0; i < h.size(); ++i) out[i] = h[i] * keep;
    if (!(heard > 0.f) || !(seconds > 0.f)) return out;
    const float bin = 12.f * std::log2(heard / kHistogramLowHz) / kHistogramStepSemitones;
    if (bin < 0.f || bin >= static_cast<float>(kHistogramBins)) return out;
    out[static_cast<std::size_t>(bin)] += seconds;
    return out;
}

float histogramMedianHz(const PitchHistogram& h, float enough) {
    float total = 0.f;
    for (const float w : h) total += w;
    if (!(total >= enough) || total <= 0.f) return 0.f;
    float below = 0.f;
    for (std::size_t i = 0; i < h.size(); ++i) {
        if (below + h[i] >= 0.5f * total) {
            // Where in this bin the middle falls, so the result moves smoothly rather than a bin at a time.
            const float within = h[i] > 0.f ? (0.5f * total - below) / h[i] : 0.5f;
            const float semitones = (static_cast<float>(i) + within) * kHistogramStepSemitones;
            return kHistogramLowHz * std::exp2(semitones / 12.f);
        }
        below += h[i];
    }
    return 0.f;
}

}  // namespace vc
