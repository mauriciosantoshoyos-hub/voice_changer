// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "tape/wav.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace vc {

/// @brief Plays one Recording on the output. See spec: Playback.
///
/// The main thread loads a whole file and hands it over by publishing a pointer; the audio thread
/// only reads it. A clip that was replaced is freed by the main thread once the audio thread has
/// shown it moved on, so the audio thread never frees memory. A plain stateful object (coding-style: shell).
class Player {
public:
    Player() = default;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    ~Player();

    // --- Main thread ---
    /// @brief Make `sound` the clip that plays, starting at `startSeconds`, and start playing it.
    void play(MonoSound sound, double startSeconds);
    /// @brief Stop and forget the clip.
    void stop();
    /// @brief Jump to `seconds` in the clip that plays.
    void seek(double seconds);
    bool playing() const { return playing_.load(); }
    /// @brief Set how loud the clip plays, as a factor. The audio thread glides to it over a block.
    void setVolume(float gain) { volume_ = gain; }
    /// @brief The loudest sample the clip gave lately, after the volume, for the panel's meter.
    float peak() const { return peak_.load(); }
    /// Where playback is, in seconds.
    double position() const;
    /// Length of the clip, in seconds; 0 without one.
    double length() const;
    /// @brief Free replaced clips that the audio thread is done with.
    /// @param audioStopped Set when no audio callback can run, so every replaced clip can go.
    void collect(bool audioStopped);

    // --- Audio thread ---
    /// @brief Add the clip's next `frames` frames to `stereo`, played at `outputRate` Hz.
    void mix(float* stereo, int frames, float outputRate);

private:
    /// Hand the current clip to the list of clips to free later.
    void retire();

    struct Retired {
        std::unique_ptr<MonoSound> clip;
        uint64_t freeAfter;  // free it once the audio thread has finished this many blocks
    };

    std::atomic<const MonoSound*> clip_{nullptr};
    std::atomic<bool> playing_{false};
    std::atomic<double> at_{0.0};          // position in the clip's own samples; written by the audio thread
    std::atomic<double> seekTo_{-1.0};     // a jump the main thread asked for, in seconds; -1 for none
    std::atomic<uint64_t> blocks_{0};      // blocks the audio thread has finished
    std::atomic<float> volume_{1.f};       // main thread's wish
    std::atomic<float> peak_{0.f};         // audio thread's meter
    float heardVolume_ = 1.f;              // audio thread: the volume the last block ended with
    std::unique_ptr<MonoSound> current_;   // main thread
    static_assert(std::atomic<double>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static_assert(std::atomic<const MonoSound*>::is_always_lock_free);
    std::vector<Retired> retired_;         // main thread
};

}  // namespace vc
