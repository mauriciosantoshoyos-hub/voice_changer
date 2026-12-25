// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace vc {

/// @brief The coefficients of a second-order filter, normalized so that a0 = 1.
struct BiquadCoeffs {
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
};

/// @brief What a biquad remembers between samples.
struct BiquadState {
    float z1 = 0.f, z2 = 0.f;
};

/// @brief Return a high-pass filter that removes rumble below `hz`.
/// @param rate Sample rate in Hz.
BiquadCoeffs highPass(float hz, float q, float rate);
/// @brief Return a low-pass filter that removes everything above `hz`.
BiquadCoeffs lowPass(float hz, float q, float rate);
/// @brief Return a band-pass filter around `hz` that passes the centre at 0 dB; higher `q` is narrower.
BiquadCoeffs bandPass(float hz, float q, float rate);
/// @brief Return a shelf that raises or lowers everything below `hz` by `db` decibels.
BiquadCoeffs lowShelf(float hz, float db, float rate);
/// @brief Return a shelf that raises or lowers everything above `hz` by `db` decibels.
BiquadCoeffs highShelf(float hz, float db, float rate);
/// @brief Return a bell that raises or lowers a band around `hz` by `db` decibels.
/// @param q Width of the bell: higher is narrower.
BiquadCoeffs peak(float hz, float db, float q, float rate);

/// @brief Return the filter's output for `x` and the state for the next sample.
struct BiquadStep {
    float y;
    BiquadState next;
};
BiquadStep biquadStep(const BiquadCoeffs& c, BiquadState s, float x);

/// @brief Return the filter's gain at `hz`, as a factor. For tests and the panel's curve.
float biquadGain(const BiquadCoeffs& c, float hz, float rate);

}  // namespace vc
