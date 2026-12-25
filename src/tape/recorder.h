// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/error.h"
#include "core/ring_buffer.h"
#include "tape/wav.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>

namespace vc {

/// @brief The file one Recording makes: the microphone as it was. Changed versions come from Render.
/// See spec: Recording.
struct RecordingFiles {
    std::filesystem::path raw;
};

/// @brief Return the file name of a Recording that starts at `timestamp`.
/// @param timestamp From fileTimestamp(), such as "2026-12-25T140312".
RecordingFiles recordingFiles(const std::filesystem::path& folder, const std::string& timestamp);

/// @brief Records the microphone to a WAV file.
///
/// The audio thread hands blocks over through lock-free queues; a file thread of its own writes them,
/// so a slow disk never interrupts the sound. A plain stateful object at the edge (coding-style: shell).
class Recorder {
public:
    Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;
    ~Recorder();

    // --- For the main thread ---
    /// @brief Create the file and start recording into it.
    /// @param files Where to record; the file may not exist yet.
    /// @param rate  Sample rate in Hz.
    /// @param bits  16, 24 or 32.
    /// @return Nothing, or an Error of kind Exists or Io (then nothing records).
    std::optional<Error> start(const RecordingFiles& files, int rate, int bits);
    /// @brief Stop recording. The files are finished on the file thread a moment later.
    void stop();
    /// Whether a Recording is running or still being finished.
    bool busy() const { return wanted_.load() || open_.load(); }
    bool recording() const { return wanted_.load(); }
    /// How long the running Recording is, in seconds.
    double seconds() const;
    /// @brief Return the next thing the user should know, such as "Saved …" or a full disk.
    std::optional<std::string> takeMessage();
    /// @brief Wait until every recorded sample is on the disk and the files are finished. For tests and the end.
    void settle();

    // --- For the audio thread ---
    /// @brief Take one block of the microphone's sound.
    void capture(std::span<const float> raw);

private:
    void run();
    void drain();
    void finish();
    void tell(std::string message);

    RingBuffer<float, 1u << 19> raw_;  // ten seconds at 48 kHz, for disks that take a break
    std::atomic<bool> wanted_{false};  // main thread: record
    std::atomic<bool> open_{false};    // the files are open
    std::atomic<bool> ended_{false};   // audio thread: has seen the stop and sends nothing more
    std::atomic<bool> lost_{false};    // a queue was full and sound was dropped
    std::atomic<uint64_t> frames_{0};
    std::atomic<int> rate_{48000};
    // Audio thread only.
    bool capturing_ = false;

    mutable std::mutex mutex_;  // guards the rest; the audio thread never takes it
    std::condition_variable wake_;
    std::optional<WavWriter> rawFile_;
    RecordingFiles files_;
    std::chrono::steady_clock::time_point stopAsked_{};
    std::deque<std::string> messages_;
    bool quit_ = false;
    std::thread thread_;
};

}  // namespace vc
