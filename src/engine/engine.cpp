// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/engine.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// Meters fall by this factor per block, so the panel sees peaks between its frames.
float decayed(float old, float now) { return std::max(now, old * 0.9f); }

}  // namespace

void Engine::prepare(float rate, int blockFrames) {
    rate_ = rate;
    blockFrames_ = std::clamp(blockFrames, 16, kMaxBlock);
    chain_ = std::make_unique<ChainState>(makeChain(rate));
    in_.assign(kMaxBlock, 0.f);
    out_.assign(kMaxBlock, 0.f);
    input_.clear();
    primed_ = false;
}

int Engine::latencySamples() const { return chain_ ? chainLatency(*chain_) : 0; }

void Engine::setControl(const ChainControl& control) { controls_.push(control); }

void Engine::setMonitor(bool on, float gain) {
    monitor_ = on;
    monitorGain_ = gain;
}

EngineMeters Engine::meters() const {
    EngineMeters m;
    m.inputPeak = inputPeak_.load();
    m.outputPeak = outputPeak_.load();
    m.heardPitchHz = heard_.load();
    m.ownPitchHz = own_.load();
    m.gateGain = gate_.load();
    m.dropouts = dropouts_.load();
    // The Shifter, plus about two buffers on the way in and out.
    m.latencyMs = 1000.f * static_cast<float>(latencySamples() + 2 * blockFrames_) / rate_;
    return m;
}

void Engine::pushInput(std::span<const float> mono) {
    for (const float x : mono)
        if (!input_.push(x)) break;  // the playback side stopped taking; dropped
}

void Engine::processBlock(std::span<const float> in, std::span<float> out) {
    for (ChainControl c; controls_.pop(c);) control_ = c;
    if (!chain_) {
        std::fill(out.begin(), out.end(), 0.f);
        return;
    }
    const ChainReport r = runChain(*chain_, control_, in, out);
    recorder_.capture(in, out, chainLatency(*chain_));
    inputPeak_ = decayed(inputPeak_.load(std::memory_order_relaxed), r.inputPeak);
    outputPeak_ = decayed(outputPeak_.load(std::memory_order_relaxed), r.outputPeak);
    heard_ = r.heardPitchHz;
    own_ = r.ownPitchHz;
    gate_ = r.gateGain;
}

void Engine::render(float* stereo, int frames) {
    const int waiting = input_.size();
    // Two sound cards never run at exactly the same speed. Drop what piles up, so the delay stays short.
    const int most = 2 * frames + 1024;
    for (int extra = waiting - most; extra > 0; --extra) {
        float discard = 0.f;
        input_.pop(discard);
    }
    if (!primed_ && waiting >= frames) primed_ = true;
    // While a Recording plays, the live voice keeps running (and recording) but isn't heard over it.
    const bool monitor = monitor_.load(std::memory_order_relaxed) && !player_.playing();
    const float gain = monitorGain_.load(std::memory_order_relaxed);
    for (int done = 0; done < frames;) {
        const int n = std::min(frames - done, kMaxBlock);
        const std::size_t size = static_cast<std::size_t>(n);
        const int have = input_.size();
        if (!primed_ || have < n) {
            if (primed_) dropouts_.fetch_add(1, std::memory_order_relaxed);
            primed_ = false;
            std::fill(stereo + 2 * done, stereo + 2 * (done + n), 0.f);
            done += n;
            continue;
        }
        for (std::size_t i = 0; i < size; ++i) input_.pop(in_[i]);
        processBlock(std::span<const float>(in_.data(), size), std::span<float>(out_.data(), size));
        for (std::size_t i = 0; i < size; ++i) {
            const float y = monitor ? out_[i] * gain : 0.f;
            stereo[2 * (static_cast<std::size_t>(done) + i)] = y;
            stereo[2 * (static_cast<std::size_t>(done) + i) + 1] = y;
        }
        done += n;
    }
    player_.mix(stereo, frames, rate_);
}

void Engine::pump() {
    for (int have = input_.size(); have > 0; have = input_.size()) {
        const int n = std::min(have, std::min(blockFrames_, kMaxBlock));
        const std::size_t size = static_cast<std::size_t>(n);
        for (std::size_t i = 0; i < size; ++i) input_.pop(in_[i]);
        processBlock(std::span<const float>(in_.data(), size), std::span<float>(out_.data(), size));
    }
}

}  // namespace vc
