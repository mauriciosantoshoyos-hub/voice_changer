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

float followOwnPitch(float own, float heard, float seconds, float settle) {
    if (!(heard > 0.f) || !(own > 0.f) || !(settle > 0.f)) return own;
    const float k = 1.f - std::exp(-seconds / settle);
    // A single wild reading (an octave error) moves it by at most half a semitone.
    const float step = std::clamp(std::log2(heard / own), -1.f, 1.f) * k;
    const float limited = std::clamp(step, -1.f / 24.f, 1.f / 24.f);
    return std::clamp(own * std::exp2(limited), kMinPitchHz, kMaxPitchHz);
}

}  // namespace vc
