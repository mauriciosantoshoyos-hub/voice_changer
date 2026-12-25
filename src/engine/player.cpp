// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/player.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// A smooth curve through the four samples around `i` (Catmull-Rom). When the rates match, t is 0 and this
/// is exactly s[i]; when they don't, it keeps the high end cleaner than a straight line between two samples.
float cubicAt(const std::vector<float>& s, std::size_t i, float t) {
    const float a = s[i > 0 ? i - 1 : i], b = s[i], c = s[i + 1], d = s[i + 2 < s.size() ? i + 2 : i + 1];
    const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
}

}  // namespace

Player::~Player() { stop(); }

void Player::retire() {
    clip_.store(nullptr, std::memory_order_release);
    // A block that was running when the clip was swapped may still read it. The block after that one
    // started with the new pointer, so once two more blocks have finished nobody holds the old clip.
    if (current_) retired_.push_back({std::move(current_), blocks_.load(std::memory_order_acquire) + 2});
}

void Player::play(MonoSound sound, double startSeconds) {
    playing_ = false;
    retire();
    current_ = std::make_unique<MonoSound>(std::move(sound));
    const double rate = current_->sampleRate;
    const double start = std::clamp(startSeconds, 0.0, static_cast<double>(current_->samples.size()) / rate);
    at_ = start * rate;
    seekTo_ = -1.0;
    clip_.store(current_.get(), std::memory_order_release);
    playing_ = true;
}

void Player::stop() {
    playing_ = false;
    retire();
}

void Player::seek(double seconds) { seekTo_ = std::max(0.0, seconds); }

double Player::position() const {
    return current_ ? at_.load() / current_->sampleRate : 0.0;
}

double Player::length() const {
    return current_ ? static_cast<double>(current_->samples.size()) / current_->sampleRate : 0.0;
}

void Player::collect(bool audioStopped) {
    const uint64_t done = blocks_.load(std::memory_order_acquire);
    std::erase_if(retired_, [&](const Retired& r) { return audioStopped || done >= r.freeAfter; });
}

void Player::mix(float* stereo, int frames, float outputRate) {
    const MonoSound* c = clip_.load(std::memory_order_acquire);
    if (c && playing_.load(std::memory_order_relaxed) && !c->samples.empty()) {
        const std::vector<float>& s = c->samples;
        const double step = static_cast<double>(c->sampleRate) / outputRate;
        const double jump = seekTo_.exchange(-1.0);
        double at = jump >= 0.0 ? jump * c->sampleRate : at_.load(std::memory_order_relaxed);
        // Ramp the volume over the block, so moving its slider never clicks.
        const float from = heardVolume_, to = volume_.load(std::memory_order_relaxed);
        heardVolume_ = to;
        float peak = 0.f;
        for (int i = 0; i < frames; ++i) {
            const std::size_t whole = static_cast<std::size_t>(at);
            if (whole + 1 >= s.size()) {
                playing_.store(false);
                at = static_cast<double>(s.size());
                break;
            }
            const float gain = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(frames);
            const float y = gain * cubicAt(s, whole, static_cast<float>(at - static_cast<double>(whole)));
            peak = std::max(peak, std::fabs(y));
            stereo[2 * i] += y;
            stereo[2 * i + 1] += y;
            at += step;
        }
        at_.store(at, std::memory_order_relaxed);
        peak_.store(std::max(peak, 0.9f * peak_.load(std::memory_order_relaxed)), std::memory_order_relaxed);
    } else {
        peak_.store(0.9f * peak_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
    blocks_.fetch_add(1, std::memory_order_release);
}

}  // namespace vc
