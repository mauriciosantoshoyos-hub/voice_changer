// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/engine.h"

#include "core/denormals.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// Meters fall by this factor per block, so the panel sees peaks between its frames.
float decayed(float old, float now) { return std::max(now, old * 0.9f); }

/// Room for the Changed Voice waiting to be heard: far more than the largest Cushion.
constexpr std::size_t kHeardQueueSize = 1u << 15;
/// Samples over which Listen fades when it pauses, starts again or skips ahead, so none of them clicks.
constexpr std::size_t kFadeSamples = 64;

/// Return the Cushion after a dropout: half as much again plus a block, at most `most` samples.
int grownCushion(int cushion, int frames, int most) { return std::min(most, cushion + cushion / 2 + frames); }

/// Return the Cushion after `clean` seconds without a dropout: 10% less every 30 s, never under one block.
int shrunkCushion(int cushion, int frames, double clean) {
    return clean >= 30.0 ? std::max(frames, cushion - cushion / 10) : cushion;
}

}  // namespace

void Engine::prepare(float rate, int blockFrames) {
    rate_ = rate;
    blockFrames_ = std::clamp(blockFrames, 16, kMaxBlock);
    chain_ = std::make_unique<ChainState>(makeChain(rate));
    in_.assign(kMaxBlock, 0.f);
    out_.assign(kMaxBlock, 0.f);
    input_.clear();
    primed_ = false;
    heardQueue_.assign(kHeardQueueSize, 0.f);
    heardRead_ = 0;
    heardCount_ = 0;
    cushion_ = blockFrames_;
    cleanSeconds_ = 0.0;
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
    m.micPeak = micPeak_.load();
    m.clips = clips_.load();
    m.autoGainDb = autoGain_.load();
    m.limitingDb = limiting_.load();
    m.deEssDb = deEss_.load();
    m.compressorDb = compressor_.load();
    m.heardPitchHz = heard_.load();
    m.ownPitchHz = own_.load();
    m.gateGain = gate_.load();
    m.dropouts = dropouts_.load();
    m.overruns = overruns_.load();
    // The Shifter, the Cushion, and about a buffer on the way in and one on the way out.
    const int cushion = cushion_.load();
    m.cushionMs = 1000.f * static_cast<float>(cushion) / rate_;
    m.latencyMs = 1000.f * static_cast<float>(latencySamples() + cushion + 2 * blockFrames_) / rate_;
    return m;
}

void Engine::pushInput(std::span<const float> mono) {
    for (const float x : mono) {
        if (!input_.push(x)) {  // the playback side stopped taking: the rest of this block is dropped
            overruns_.fetch_add(1, std::memory_order_relaxed);
            break;
        }
    }
}

void Engine::processBlock(std::span<const float> in, std::span<float> out) {
    for (ChainControl c; controls_.pop(c);) control_ = c;
    if (!chain_) {
        std::fill(out.begin(), out.end(), 0.f);
        return;
    }
    const ChainReport r = runChain(*chain_, control_, in, out);
    recorder_.capture(treatedInput(*chain_, in.size()));  // the microphone after its filters (spec: Recording)
    inputPeak_ = decayed(inputPeak_.load(std::memory_order_relaxed), r.inputPeak);
    outputPeak_ = decayed(outputPeak_.load(std::memory_order_relaxed), r.outputPeak);
    micPeak_ = decayed(micPeak_.load(std::memory_order_relaxed), r.micPeak);
    if (r.clipped) clips_.fetch_add(1, std::memory_order_relaxed);
    autoGain_ = r.autoGainDb;
    limiting_ = r.limitingDb;
    deEss_ = r.deEssDb;
    compressor_ = r.compressorDb;
    heard_ = r.heardPitchHz;
    own_ = r.ownPitchHz;
    gate_ = r.gateGain;
}

void Engine::processWaiting() {
    // Everything the microphone gave is run and recorded, however bursty it came: Recordings never lose sound.
    for (int have = input_.size(); have > 0; have = input_.size()) {
        const std::size_t n = static_cast<std::size_t>(std::min(have, kMaxBlock));
        for (std::size_t i = 0; i < n; ++i) input_.pop(in_[i]);
        processBlock(std::span<const float>(in_.data(), n), std::span<float>(out_.data(), n));
        for (std::size_t i = 0; i < n; ++i) {
            if (heardCount_ == heardQueue_.size()) {  // nothing is listening: the oldest goes
                heardRead_ = (heardRead_ + 1) % heardQueue_.size();
                --heardCount_;
            }
            heardQueue_[(heardRead_ + heardCount_) % heardQueue_.size()] = out_[i];
            ++heardCount_;
        }
    }
}

void Engine::takeHeard(std::span<float> out) {
    const std::size_t frames = out.size(), size = heardQueue_.size();
    const auto at = [&](std::size_t i) { return heardQueue_[(heardRead_ + i) % size]; };
    const std::size_t cushion = static_cast<std::size_t>(cushion_.load(std::memory_order_relaxed));
    std::fill(out.begin(), out.end(), 0.f);
    if (!primed_) {
        // Wait until the Cushion is full, then start with a short fade in.
        if (heardCount_ < cushion + frames + kFadeSamples) return;
        primed_ = true;
        for (std::size_t i = 0; i < frames; ++i) out[i] = at(i) * std::min(1.f, static_cast<float>(i) / static_cast<float>(kFadeSamples));
        heardRead_ = (heardRead_ + frames) % size;
        heardCount_ -= frames;
        return;
    }
    if (heardCount_ < frames + kFadeSamples) {
        // The microphone is late: play what there is, fading out over the reserve kept for just this,
        // and wait for a bigger Cushion.
        const std::size_t have = std::min(heardCount_, frames);
        for (std::size_t i = 0; i < have; ++i) {
            out[i] = at(i) * std::min(1.f, static_cast<float>(have - i) / static_cast<float>(kFadeSamples));
        }
        heardRead_ = (heardRead_ + heardCount_) % size;
        heardCount_ = 0;
        primed_ = false;
        dropouts_.fetch_add(1, std::memory_order_relaxed);
        cushion_ = grownCushion(static_cast<int>(cushion), static_cast<int>(frames), static_cast<int>(0.1f * rate_));
        cleanSeconds_ = 0.0;
        return;
    }
    // Two sound cards never run at exactly the same speed, and a burst can leave too much waiting.
    // Skip ahead to the Cushion, crossfading the jump, so the delay stays short without a click.
    const std::size_t keep = cushion + frames + kFadeSamples, most = 2 * keep;
    const std::size_t skip = heardCount_ > most && frames > kFadeSamples ? heardCount_ - keep : 0;
    for (std::size_t i = 0; i < frames; ++i) {
        const float w = skip > 0 ? std::min(1.f, static_cast<float>(i) / static_cast<float>(kFadeSamples)) : 1.f;
        out[i] = skip > 0 ? at(i) * (1.f - w) + at(i + skip) * w : at(i);
    }
    heardRead_ = (heardRead_ + frames + skip) % size;
    heardCount_ -= frames + skip;
    cleanSeconds_ += static_cast<double>(frames) / rate_;
    const int shrunk = shrunkCushion(static_cast<int>(cushion), blockFrames_, cleanSeconds_);
    if (shrunk != static_cast<int>(cushion)) {
        cushion_ = shrunk;
        cleanSeconds_ = 0.0;
    }
}

void Engine::render(float* stereo, int frames) {
    const ScopedNoDenormals noDenormals;  // decaying filters would otherwise slow to a crawl
    processWaiting();
    // While a Recording plays, the live voice keeps running (and recording) but isn't heard over it.
    const bool monitor = monitor_.load(std::memory_order_relaxed) && !player_.playing();
    // Ramp the listening level over the block, so turning Listen on or off, or its slider, never clicks.
    const float target = monitor ? monitorGain_.load(std::memory_order_relaxed) : 0.f;
    const float from = heardGain_;
    heardGain_ = target;
    for (int done = 0; done < frames;) {
        const int n = std::min(frames - done, kMaxBlock);
        const std::size_t size = static_cast<std::size_t>(n);
        takeHeard(std::span<float>(out_.data(), size));
        for (std::size_t i = 0; i < size; ++i) {
            const float t = static_cast<float>(static_cast<std::size_t>(done) + i + 1) / static_cast<float>(frames);
            const float y = out_[i] * (from + (target - from) * t);
            stereo[2 * (static_cast<std::size_t>(done) + i)] = y;
            stereo[2 * (static_cast<std::size_t>(done) + i) + 1] = y;
        }
        done += n;
    }
    player_.mix(stereo, frames, rate_);
}

void Engine::pump() {
    const ScopedNoDenormals noDenormals;
    for (int have = input_.size(); have > 0; have = input_.size()) {
        const int n = std::min(have, std::min(blockFrames_, kMaxBlock));
        const std::size_t size = static_cast<std::size_t>(n);
        for (std::size_t i = 0; i < size; ++i) input_.pop(in_[i]);
        processBlock(std::span<const float>(in_.data(), size), std::span<float>(out_.data(), size));
    }
}

}  // namespace vc
