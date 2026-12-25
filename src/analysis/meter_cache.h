// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "analysis/voice_meter.h"

#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>

namespace vc {

/// @brief The Voice Difference meter for the Recordings box: measures files on a worker thread, one at
/// a time, and remembers each file's traits, so choosing a Track never makes the panel wait.
///
/// A plain stateful object (coding-style: shell), used from the main thread only.
class MeterCache {
public:
    MeterCache() = default;
    MeterCache(const MeterCache&) = delete;
    MeterCache& operator=(const MeterCache&) = delete;
    ~MeterCache();

    /// @brief Return the difference from `first` to `second`, or nothing while either is still being
    /// measured (the measuring then starts or goes on). Call it every frame.
    std::optional<VoiceDifference> difference(const std::filesystem::path& first, const std::filesystem::path& second);
    /// @brief Forget a file, for example after it was deleted or rendered again.
    void forget(const std::filesystem::path& file);

private:
    /// Return the traits of `file` if known; otherwise start measuring it when nothing else is.
    const VoiceProfile* profileOf(const std::filesystem::path& file);

    std::map<std::string, VoiceProfile> known_;
    std::string pendingFile_;
    std::future<VoiceProfile> pending_;
};

}  // namespace vc
