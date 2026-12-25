// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/fft.h"

#include <cassert>
#include <cmath>
#include <numbers>
#include <utility>

namespace vc {

FftPlan makeFftPlan(std::size_t size) {
    assert(size >= 2 && (size & (size - 1)) == 0);
    FftPlan plan;
    plan.size = size;
    plan.twiddles.resize(size / 2);
    for (std::size_t k = 0; k < size / 2; ++k) {
        const double a = -2.0 * std::numbers::pi * static_cast<double>(k) / static_cast<double>(size);
        plan.twiddles[k] = Complex(static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)));
    }
    std::size_t bits = 0;
    while ((std::size_t{1} << bits) < size) ++bits;
    plan.reverse.resize(size);
    for (std::size_t i = 0; i < size; ++i) {
        std::size_t r = 0;
        for (std::size_t b = 0; b < bits; ++b) r |= ((i >> b) & 1u) << (bits - 1 - b);
        plan.reverse[i] = r;
    }
    return plan;
}

void fftInPlace(const FftPlan& plan, std::span<Complex> data, bool inverse) {
    const std::size_t n = plan.size;
    assert(data.size() == n);
    for (std::size_t i = 0; i < n; ++i)
        if (i < plan.reverse[i]) std::swap(data[i], data[plan.reverse[i]]);
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const std::size_t half = len / 2, stride = n / len;
        for (std::size_t start = 0; start < n; start += len) {
            for (std::size_t k = 0; k < half; ++k) {
                const Complex w = inverse ? std::conj(plan.twiddles[k * stride]) : plan.twiddles[k * stride];
                const Complex a = data[start + k], b = data[start + k + half] * w;
                data[start + k] = a + b;
                data[start + k + half] = a - b;
            }
        }
    }
}

}  // namespace vc
