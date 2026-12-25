// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysis/meter_cache.h"

#include "tape/wav.h"

#include <chrono>

namespace vc {

MeterCache::~MeterCache() {
    if (pending_.valid()) pending_.wait();
}

const VoiceProfile* MeterCache::profileOf(const std::filesystem::path& file) {
    const std::string key = file.string();
    if (pending_.valid() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        known_[pendingFile_] = pending_.get();
        pendingFile_.clear();
    }
    if (const auto it = known_.find(key); it != known_.end()) return &it->second;
    if (!pending_.valid()) {
        pendingFile_ = key;
        pending_ = std::async(std::launch::async, [file] {
            const Result<MonoSound> sound = readWav(file);
            if (!valueOf(sound)) return VoiceProfile{};  // unreadable: no voice, so no score
            return profileVoice(valueOf(sound)->samples, static_cast<float>(valueOf(sound)->sampleRate));
        });
    }
    return nullptr;
}

std::optional<VoiceDifference> MeterCache::difference(const std::filesystem::path& first, const std::filesystem::path& second) {
    const VoiceProfile* a = profileOf(first);
    const VoiceProfile* b = profileOf(second);
    if (!a || !b) return std::nullopt;
    return compareVoices(*a, *b);
}

void MeterCache::forget(const std::filesystem::path& file) { known_.erase(file.string()); }

}  // namespace vc
