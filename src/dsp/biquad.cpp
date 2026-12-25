// SPDX-License-Identifier: GPL-3.0-or-later
// Coefficients after Robert Bristow-Johnson's Audio EQ Cookbook.
#include "dsp/biquad.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace vc {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float omega(float hz, float rate) { return 2.f * kPi * std::clamp(hz, 1.f, 0.49f * rate) / rate; }

BiquadCoeffs normalized(float b0, float b1, float b2, float a0, float a1, float a2) {
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

}  // namespace

BiquadCoeffs highPass(float hz, float q, float rate) {
    const float w = omega(hz, rate), alpha = std::sin(w) / (2.f * q), c = std::cos(w);
    return normalized((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoeffs lowPass(float hz, float q, float rate) {
    const float w = omega(hz, rate), alpha = std::sin(w) / (2.f * q), c = std::cos(w);
    return normalized((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoeffs bandPass(float hz, float q, float rate) {
    const float w = omega(hz, rate), alpha = std::sin(w) / (2.f * q), c = std::cos(w);
    return normalized(alpha, 0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
}

BiquadCoeffs lowShelf(float hz, float db, float rate) {
    const float a = std::pow(10.f, db / 40.f), w = omega(hz, rate), c = std::cos(w);
    const float alpha = std::sin(w) / 2.f * std::sqrt(2.f), sq = 2.f * std::sqrt(a) * alpha;
    return normalized(a * ((a + 1) - (a - 1) * c + sq), 2 * a * ((a - 1) - (a + 1) * c), a * ((a + 1) - (a - 1) * c - sq),
                      (a + 1) + (a - 1) * c + sq, -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - sq);
}

BiquadCoeffs highShelf(float hz, float db, float rate) {
    const float a = std::pow(10.f, db / 40.f), w = omega(hz, rate), c = std::cos(w);
    const float alpha = std::sin(w) / 2.f * std::sqrt(2.f), sq = 2.f * std::sqrt(a) * alpha;
    return normalized(a * ((a + 1) + (a - 1) * c + sq), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - sq),
                      (a + 1) - (a - 1) * c + sq, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - sq);
}

BiquadCoeffs peak(float hz, float db, float q, float rate) {
    const float a = std::pow(10.f, db / 40.f), w = omega(hz, rate), alpha = std::sin(w) / (2.f * q), c = std::cos(w);
    return normalized(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
}

BiquadStep biquadStep(const BiquadCoeffs& c, BiquadState s, float x) {
    // Transposed direct form II: the best-behaved form in floating point.
    const float y = c.b0 * x + s.z1;
    return {y, {c.b1 * x - c.a1 * y + s.z2, c.b2 * x - c.a2 * y}};
}

float biquadGain(const BiquadCoeffs& c, float hz, float rate) {
    const std::complex<float> z = std::polar(1.f, -omega(hz, rate));
    const std::complex<float> num = c.b0 + c.b1 * z + c.b2 * z * z, den = 1.f + c.a1 * z + c.a2 * z * z;
    return std::abs(num / den);
}

}  // namespace vc
