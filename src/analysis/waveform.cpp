// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysis/waveform.h"

#include "tape/wav.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace vc {

WaveOverview overviewOf(std::span<const float> samples, float rate, std::size_t slices) {
    WaveOverview w;
    w.seconds = rate > 0.f ? static_cast<double>(samples.size()) / static_cast<double>(rate) : 0.0;
    const std::size_t n = std::min(slices, samples.size());
    w.peaks.assign(n, 0.f);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t from = i * samples.size() / n, to = (i + 1) * samples.size() / n;
        float peak = 0.f;
        for (std::size_t j = from; j < to; ++j) peak = std::max(peak, std::fabs(samples[j]));
        w.peaks[i] = std::min(peak, 1.f);
        w.peak = std::max(w.peak, w.peaks[i]);
    }
    return w;
}

float peakBetween(const WaveOverview& w, double from, double to) {
    if (w.peaks.empty()) return 0.f;
    const double n = static_cast<double>(w.peaks.size());
    const std::size_t a = static_cast<std::size_t>(std::clamp(std::floor(from * n), 0.0, n - 1.0));
    const std::size_t b = static_cast<std::size_t>(std::clamp(std::ceil(to * n), static_cast<double>(a + 1), n));
    return *std::max_element(w.peaks.begin() + static_cast<long>(a), w.peaks.begin() + static_cast<long>(b));
}

WaveCache::~WaveCache() {
    if (pending_.valid()) pending_.wait();
}

std::shared_ptr<const WaveOverview> WaveCache::get(const std::filesystem::path& file) {
    const std::string key = file.string();
    if (pending_.valid() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        known_[pendingFile_] = std::make_shared<const WaveOverview>(pending_.get());
        pendingFile_.clear();
    }
    if (const auto it = known_.find(key); it != known_.end()) return it->second;
    if (!pending_.valid()) {
        pendingFile_ = key;
        pending_ = std::async(std::launch::async, [file] {
            const Result<MonoSound> sound = readWav(file);
            if (!valueOf(sound)) {
                WaveOverview none;
                none.readable = false;
                return none;
            }
            return overviewOf(valueOf(sound)->samples, static_cast<float>(valueOf(sound)->sampleRate));
        });
    }
    return nullptr;
}

void WaveCache::forget(const std::filesystem::path& file) { known_.erase(file.string()); }

}  // namespace vc
