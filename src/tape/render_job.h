// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "tape/render.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace vc {

/// @brief One Render running on its own thread, so the panel and the live voice never wait for it.
///
/// A plain stateful object (coding-style: shell). The main thread starts it, reads progress(), and
/// takes the result with finish() once done() says so. Destroying it stops the Render and waits.
class RenderJob {
public:
    /// @brief Start rendering `raw` with `settings`. See renderTrack() for the other parameters.
    RenderJob(Track raw, RenderSettings settings, std::string now, int bits);
    RenderJob(const RenderJob&) = delete;
    RenderJob& operator=(const RenderJob&) = delete;
    ~RenderJob();

    /// @brief How much is done, 0..1.
    float progress() const { return progress_.load(); }
    /// @brief Whether the Render has finished, been stopped, or failed.
    bool done() const { return done_.load(std::memory_order_acquire); }
    /// @brief Ask the Render to stop soon. done() turns true once it has.
    void stop() { stop_ = true; }
    /// @brief Wait for the thread and return the rendered file or why there is none.
    Result<std::filesystem::path> finish();
    const RenderSettings& settings() const { return settings_; }
    const Track& raw() const { return raw_; }

private:
    Track raw_;
    RenderSettings settings_;
    std::atomic<float> progress_{0.f};
    std::atomic<bool> stop_{false}, done_{false};
    std::optional<Result<std::filesystem::path>> result_;  // written by the thread before done_
    std::thread thread_;
};

}  // namespace vc
