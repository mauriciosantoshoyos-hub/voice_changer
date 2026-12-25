// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/render_job.h"

#include <algorithm>

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace vc {
namespace {

/// Lower the calling thread's priority, so a long batch never slows the desktop. Best effort: if the
/// system refuses, the Render still runs.
void beNice() {
#ifdef __linux__
    // On Linux each thread has its own nice value.
    (void)setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);
#endif
}

}  // namespace

int renderWorkers(unsigned cores) { return std::clamp(static_cast<int>(cores) - 2, 1, 4); }

RenderJob::RenderJob(std::vector<RenderItem> items, std::string now, int bits, int workers)
    : items_(std::move(items)), progress_(new std::atomic<float>[items_.size()]), results_(items_.size()) {
    for (std::size_t i = 0; i < items_.size(); ++i) progress_[i] = 0.f;
    const int n = std::clamp(workers, 1, std::max(1, total()));
    for (int i = 0; i < n && !items_.empty(); ++i) threads_.emplace_back([this, now, bits] { work(now, bits); });
}

RenderJob::RenderJob(Track raw, RenderSettings settings, std::string now, int bits)
    : RenderJob(std::vector<RenderItem>{RenderItem{std::move(raw), std::move(settings)}}, std::move(now), bits, 1) {}

void RenderJob::work(const std::string& now, int bits) {
    beNice();
    for (int i = next_.fetch_add(1); i < total(); i = next_.fetch_add(1)) {
        const auto at = static_cast<std::size_t>(i);
        if (stop_.load()) {
            results_[at] = Result<std::filesystem::path>(Error{ErrorKind::Invalid, "stopped"});
        } else {
            results_[at] = renderTrack(items_[at].raw, items_[at].settings, now, bits, [this, at](float done) {
                progress_[at] = done;
                return !stop_.load();
            });
        }
        progress_[at] = 1.f;
        finished_.fetch_add(1, std::memory_order_release);
    }
}

float RenderJob::progress() const {
    if (items_.empty()) return 1.f;
    float sum = 0.f;
    for (std::size_t i = 0; i < items_.size(); ++i) sum += progress_[i].load();
    return sum / static_cast<float>(items_.size());
}

RenderJob::~RenderJob() {
    stop_ = true;
    for (std::thread& t : threads_)
        if (t.joinable()) t.join();
}

std::vector<Result<std::filesystem::path>> RenderJob::finish() {
    for (std::thread& t : threads_)
        if (t.joinable()) t.join();
    std::vector<Result<std::filesystem::path>> out;
    for (const auto& r : results_) out.push_back(r ? *r : Result<std::filesystem::path>(Error{ErrorKind::Invalid, "stopped"}));
    return out;
}

}  // namespace vc
