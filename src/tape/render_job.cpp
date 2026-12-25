// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/render_job.h"

namespace vc {

RenderJob::RenderJob(Track raw, RenderSettings settings, std::string now, int bits)
    : raw_(std::move(raw)), settings_(std::move(settings)) {
    thread_ = std::thread([this, now = std::move(now), bits] {
        result_ = renderTrack(raw_, settings_, now, bits, [this](float done) {
            progress_ = done;
            return !stop_.load();
        });
        progress_ = 1.f;
        done_.store(true, std::memory_order_release);
    });
}

RenderJob::~RenderJob() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

Result<std::filesystem::path> RenderJob::finish() {
    if (thread_.joinable()) thread_.join();
    return result_ ? *result_ : Result<std::filesystem::path>(Error{ErrorKind::Invalid, "stopped"});
}

}  // namespace vc
