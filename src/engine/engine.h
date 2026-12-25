// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/ring_buffer.h"
#include "dsp/chain.h"
#include "engine/player.h"
#include "tape/recorder.h"

#include <atomic>
#include <memory>
#include <span>
#include <vector>

namespace vc {

/// @brief What the panel shows about the running sound. Read from atomics, so it is never torn by much.
struct EngineMeters {
    float inputPeak = 0.f, outputPeak = 0.f;
    float micPeak = 0.f;       // after the whole Microphone stage: what is recorded
    int clips = 0;             // how many blocks the microphone itself clipped in, so far
    float autoGainDb = 0.f, limitingDb = 0.f;
    float deEssDb = 0.f, compressorDb = 0.f;  // how much the de-esser and compressor turn down now
    float heardPitchHz = 0.f, ownPitchHz = 0.f;
    float gateGain = 1.f;
    int dropouts = 0;   // how often the microphone was late, so Listen paused (an underrun)
    int overruns = 0;   // how often microphone sound was thrown away because nothing was taking it
    float latencyMs = 0.f;
    float cushionMs = 0.f;  // the Cushion: changed sound held back to ride out a late microphone
};

/// @brief The link between the microphone, the Voice Chain, the speakers and the Recorder.
///
/// Three threads use it: the capture callback calls pushInput(), the playback callback calls render(),
/// and the main thread calls the rest. They only meet in lock-free queues and atomics.
class Engine {
public:
    explicit Engine(Recorder& recorder) : recorder_(recorder) {}

    /// @brief Make a fresh Voice Chain for `rate` Hz. Only while no callback runs.
    /// @param blockFrames The playback buffer size, used for the latency shown.
    void prepare(float rate, int blockFrames);
    float sampleRate() const { return rate_; }
    /// @brief Return how many samples the Changed Voice is late, the Shifter's share only.
    int latencySamples() const;

    // --- Main thread ---
    /// @brief Hand the audio thread new settings. They take effect at its next block.
    void setControl(const ChainControl& control);
    /// @brief Hear the Changed Voice (or not), at `gain`, as a factor.
    void setMonitor(bool on, float gain);
    EngineMeters meters() const;
    /// @brief The Player whose Recording is mixed into the output. Listen is muted while it plays.
    Player& player() { return player_; }
    /// @brief Run the chain from the main thread on whatever the microphone delivered, for when there is
    /// no sound card to ask for blocks. Recording still works then; nothing is heard.
    void pump();

    // --- Capture thread ---
    /// @brief Take microphone samples.
    void pushInput(std::span<const float> mono);

    // --- Playback thread ---
    /// @brief Fill `stereo` (interleaved left and right) with the next `frames` frames.
    void render(float* stereo, int frames);

private:
    /// Run one block through the chain and the Recorder; `out` receives the Changed Voice.
    void processBlock(std::span<const float> in, std::span<float> out);
    /// Run everything the microphone has delivered and queue the result to be heard.
    void processWaiting();
    /// Fill `out` from the heard queue, starting, pausing and catching up smoothly. See spec: Real-time audio.
    void takeHeard(std::span<float> out);

    Recorder& recorder_;
    Player player_;
    float rate_ = 48000.f;
    int blockFrames_ = 512;
    std::unique_ptr<ChainState> chain_;
    RingBuffer<float, 1u << 15> input_;
    RingBuffer<ChainControl, 64> controls_;
    ChainControl control_;  // audio thread's copy
    bool primed_ = false;   // audio thread: the Cushion is full, so Listen plays
    std::vector<float> in_, out_;
    // Audio thread: the Changed Voice waiting to be heard, as a ring. Only the playback thread touches it.
    std::vector<float> heardQueue_;
    std::size_t heardRead_ = 0, heardCount_ = 0;
    std::atomic<int> cushion_{0};  // samples of the Cushion; grows after each dropout
    double cleanSeconds_ = 0.0;    // audio thread: time since the last dropout, to shrink the Cushion again

    std::atomic<bool> monitor_{false};
    std::atomic<float> monitorGain_{1.f};
    std::atomic<float> inputPeak_{0.f}, outputPeak_{0.f}, micPeak_{0.f}, heard_{0.f}, own_{0.f}, gate_{1.f};
    std::atomic<float> autoGain_{0.f}, limiting_{0.f}, deEss_{0.f}, compressor_{0.f};
    std::atomic<int> clips_{0};
    std::atomic<int> dropouts_{0}, overruns_{0};
    float heardGain_ = 0.f;  // audio thread: the listening level the last block ended with

    // The audio thread may only use atomics that never take a lock.
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
};

}  // namespace vc
