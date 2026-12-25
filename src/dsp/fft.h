// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <complex>
#include <cstddef>
#include <span>
#include <vector>

namespace vc {

using Complex = std::complex<float>;

/// @brief The fixed tables of a radix-2 FFT of one size. Made once, then only read.
struct FftPlan {
    std::size_t size = 0;
    std::vector<Complex> twiddles;     // e^(-2πik/size) for k < size/2
    std::vector<std::size_t> reverse;  // bit-reversed index of each position
};

/// @brief Return the plan for an FFT of `size` points.
/// @param size A power of two, at least 2.
FftPlan makeFftPlan(std::size_t size);

/// @brief Transform `data` in place: forward, or inverse when `inverse` is set.
///
/// The inverse is not scaled: forward then inverse multiplies by plan.size.
/// Works in place because it runs on the audio thread, where it may not allocate (coding-style: audio exception).
/// @param data Exactly plan.size values.
void fftInPlace(const FftPlan& plan, std::span<Complex> data, bool inverse);

}  // namespace vc
