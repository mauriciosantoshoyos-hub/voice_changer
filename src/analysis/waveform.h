// SPDX-License-Identifier: GPL-3.0-or-later
// Waveform overviews for the Recordings box. See spec: Playback, waveforms.
#pragma once

#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vc {

/// @brief A file's sound boiled down to the loudest sample in each of a fixed number of equal slices.
struct WaveOverview {
    std::vector<float> peaks;  // 0..1, one per slice, in order
    double seconds = 0.0;      // the sound's length
    float peak = 0.f;          // the loudest sample of all, 0..1
    bool readable = true;      // false when the file couldn't be read: nothing to draw

    bool operator==(const WaveOverview&) const = default;
};

/// @brief How many slices an overview has: enough for a waveform the width of a large window.
inline constexpr std::size_t kOverviewSlices = 1200;

/// @brief Return the overview of `samples`.
/// @param rate   Their sample rate in Hz, for the length.
/// @param slices How many slices to cut them into; fewer when there are fewer samples.
WaveOverview overviewOf(std::span<const float> samples, float rate, std::size_t slices = kOverviewSlices);

/// @brief Return the loudest peak of `w` between the fractions `from` and `to` of its length (0..1), for
/// drawing it at any width: a column covering several slices shows the loudest of them.
float peakBetween(const WaveOverview& w, double from, double to);

/// @brief Works out the overviews of files on a worker thread, one at a time, and keeps them, so the panel
/// never waits for a file to be read. A plain stateful object (coding-style: shell), for the main thread only.
class WaveCache {
public:
    WaveCache() = default;
    WaveCache(const WaveCache&) = delete;
    WaveCache& operator=(const WaveCache&) = delete;
    ~WaveCache();

    /// @brief Return the overview of `file`, or null while it is still being read (reading starts or goes on).
    std::shared_ptr<const WaveOverview> get(const std::filesystem::path& file);
    /// @brief Forget a file, for example after it was deleted.
    void forget(const std::filesystem::path& file);

private:
    std::map<std::string, std::shared_ptr<const WaveOverview>> known_;
    std::string pendingFile_;
    std::future<WaveOverview> pending_;
};

}  // namespace vc
