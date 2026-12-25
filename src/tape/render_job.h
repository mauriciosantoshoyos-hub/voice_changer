// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "tape/render.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace vc {

/// @brief One Render to make: a raw Track and the voice to change it with.
struct RenderItem {
    Track raw;
    RenderSettings settings;
};

/// @brief Return how many worker threads a batch of Renders uses on a computer with `cores` cores: all but
/// two, at least one and at most four, so the desktop, the live voice and other programs always have room.
int renderWorkers(unsigned cores);

/// @brief Renders running on worker threads at low priority, so the panel, the live voice and the rest of
/// the desktop never wait for them. One Render is a batch of one. See spec: Render, several voices.
///
/// A plain stateful object (coding-style: shell). The main thread starts it, reads progress(), and takes
/// the results with finish() once done() says so. Destroying it stops the Renders and waits.
class RenderJob {
public:
    /// @brief Start rendering every item. See renderTrack() for `now` and `bits`.
    /// @param workers How many threads to use; see renderWorkers().
    RenderJob(std::vector<RenderItem> items, std::string now, int bits, int workers);
    /// @brief Start one Render on one thread.
    RenderJob(Track raw, RenderSettings settings, std::string now, int bits);
    RenderJob(const RenderJob&) = delete;
    RenderJob& operator=(const RenderJob&) = delete;
    ~RenderJob();

    /// @brief How much of the whole batch is done, 0..1.
    float progress() const;
    /// @brief How many Renders have finished, failed or been stopped.
    int finished() const { return finished_.load(); }
    int total() const { return static_cast<int>(items_.size()); }
    /// @brief Whether every Render has finished, been stopped, or failed.
    bool done() const { return finished_.load(std::memory_order_acquire) == total(); }
    /// @brief Ask the Renders to stop soon. done() turns true once they have; started files aren't saved.
    void stop() { stop_ = true; }
    /// @brief Wait for the threads and return each Render's file or why there is none, in item order.
    std::vector<Result<std::filesystem::path>> finish();
    /// @brief What the batch renders, in order.
    const std::vector<RenderItem>& items() const { return items_; }

private:
    /// Take the next item and render it, until none is left or the batch is stopped. Runs on a worker.
    void work(const std::string& now, int bits);

    std::vector<RenderItem> items_;
    std::unique_ptr<std::atomic<float>[]> progress_;  // each item's, 0..1
    std::vector<std::optional<Result<std::filesystem::path>>> results_;  // each written by one worker before finished_
    std::atomic<int> next_{0}, finished_{0};
    std::atomic<bool> stop_{false};
    std::vector<std::thread> threads_;
};

}  // namespace vc
