// SPDX-License-Identifier: GPL-3.0-or-later
// The Spectral engine: a peak-locked phase vocoder, the app's first Shifter. See spec: Shifter.
#pragma once

#include "dsp/fft.h"
#include "dsp/shifter.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vc {

/// @brief Everything a running Spectral Shifter remembers. Owned by the audio thread.
///
/// The buffers are made once by makeSpectral() and then changed in place, because the audio thread
/// may not allocate (coding-style: audio exception). Only runSpectral() touches them.
struct SpectralState {
    std::size_t size = 2048;  // FFT length in samples
    std::size_t hop = 512;    // samples between frames
    float rate = 48000.f;
    FftPlan plan;
    std::vector<float> window;
    float outScale = 1.f;

    std::vector<float> inFifo, outFifo, outAccum;
    std::size_t rover = 0;

    std::vector<Complex> spectrum, work, out;
    std::vector<float> magnitude, phase, lastPhase, trueBin, logMagnitude, envelope;
    std::vector<int> peaks, prevPeaks;
    std::vector<float> peakPhase, prevPeakPhase;
    std::size_t prevPeakCount = 0;
    uint32_t noise = 0x9E3779B9u;
};

/// @brief Return a Spectral Shifter for sound at `rate` Hz, with every buffer made.
SpectralState makeSpectral(float rate);

/// @brief Return how many samples the Spectral Shifter delays the sound by.
int spectralLatency(const SpectralState& s);

/// @brief Change the pitch and Formants of `in` and write the result to `out`, which may be the same buffer.
///
/// Peak-locked phase vocoder (Laroche and Dolson, 1999): each spectral peak moves with its neighbors,
/// which keeps a voice clear instead of phasey. The spectral envelope is measured by the true-envelope
/// method and put back where `control.formantRatio` says, so pitch and Formants move independently.
/// @param s       The Spectral Shifter's state, changed in place.
/// @param control How to shift this block.
/// @param in      Mono samples.
/// @param out     Room for as many samples as `in` has.
void runSpectral(SpectralState& s, const ShiftControl& control, std::span<const float> in, std::span<float> out);

/// @brief Turn the log magnitudes in `logMagnitude` into a smooth spectral envelope, also in log units.
///
/// Repeats cepstral smoothing so the envelope rests on the harmonics instead of between them (true envelope).
/// Exposed for tests.
/// @param plan         An FFT plan of the spectrum's full size.
/// @param logMagnitude size / 2 + 1 natural-log magnitudes.
/// @param cutoff       Highest quefrency kept, in samples: smaller is smoother.
/// @param iterations   How many times to raise the envelope onto the peaks.
/// @param work         Scratch room for plan.size values.
/// @param smoothed     Receives size / 2 + 1 values.
void trueEnvelope(const FftPlan& plan, std::span<const float> logMagnitude, int cutoff, int iterations,
                  std::span<Complex> work, std::span<float> smoothed);

}  // namespace vc
