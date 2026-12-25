// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/recorder.h"

#include "core/files.h"

#include <array>
#include <vector>

namespace vc {
namespace {

constexpr std::size_t kChunk = 4096;
/// After Stop, the files are finished even if the audio thread never confirms, for example because the
/// sound card went away.
constexpr std::chrono::milliseconds kStopTimeout{1500};

/// Move what waits in `ring` into `file`. Returns false when the file couldn't take it.
template <std::size_t N>
bool pour(RingBuffer<float, N>& ring, std::optional<WavWriter>& file) {
    std::array<float, kChunk> chunk{};
    bool ok = true;
    for (;;) {
        std::size_t n = 0;
        while (n < chunk.size() && ring.pop(chunk[n])) ++n;
        if (n == 0) return ok;
        if (file) ok = file->write(std::span<const float>(chunk.data(), n)) && ok;
    }
}

}  // namespace

RecordingFiles recordingFiles(const std::filesystem::path& folder, const std::string& timestamp, const std::string& presetName) {
    return {folder / (timestamp + "-raw.wav"), folder / (timestamp + "-changed-" + safeFileName(presetName) + ".wav")};
}

Recorder::Recorder() : thread_([this] { run(); }) {}

Recorder::~Recorder() {
    stop();
    settle();
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

std::optional<Error> Recorder::start(const RecordingFiles& files, int rate, int bits) {
    if (busy()) return Error{ErrorKind::Exists, "a recording is still running"};
    Result<WavWriter> raw = WavWriter::create(files.raw, 1, rate, bits);
    if (const Error* e = errorOf(raw)) return *e;
    Result<WavWriter> changed = WavWriter::create(files.changed, 1, rate, bits);
    if (const Error* e = errorOf(changed)) {
        std::get<WavWriter>(raw).close();
        std::error_code ec;
        std::filesystem::remove(files.raw, ec);
        return *e;
    }
    {
        const std::lock_guard lock(mutex_);
        rawFile_ = std::move(std::get<WavWriter>(raw));
        changedFile_ = std::move(std::get<WavWriter>(changed));
        files_ = files;
    }
    rate_ = rate;
    frames_ = 0;
    lost_ = false;
    ended_ = false;
    open_ = true;
    wanted_ = true;
    return std::nullopt;
}

void Recorder::stop() {
    if (!wanted_.exchange(false)) return;
    {
        const std::lock_guard lock(mutex_);
        stopAsked_ = std::chrono::steady_clock::now();
    }
    wake_.notify_all();
}

double Recorder::seconds() const { return static_cast<double>(frames_.load()) / static_cast<double>(rate_.load()); }

std::optional<std::string> Recorder::takeMessage() {
    const std::lock_guard lock(mutex_);
    if (messages_.empty()) return std::nullopt;
    std::string m = std::move(messages_.front());
    messages_.pop_front();
    return m;
}

void Recorder::settle() {
    while (open_.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

void Recorder::capture(std::span<const float> raw, std::span<const float> changed, int latency) {
    const bool wanted = wanted_.load(std::memory_order_acquire);
    if (wanted && !capturing_ && open_.load(std::memory_order_acquire) && !ended_.load()) {
        capturing_ = true;
        skip_ = latency;
    }
    if (!wanted && capturing_) {
        capturing_ = false;
        ended_.store(true, std::memory_order_release);
    }
    if (!capturing_) return;
    bool lost = false;
    for (const float x : raw) lost = !raw_.push(x) || lost;
    for (const float x : changed) {
        if (skip_ > 0) {
            --skip_;
            continue;
        }
        lost = !changed_.push(x) || lost;
    }
    if (lost) lost_.store(true);
    frames_.fetch_add(raw.size(), std::memory_order_relaxed);
}

void Recorder::tell(std::string message) { messages_.push_back(std::move(message)); }

void Recorder::drain() {
    const bool okRaw = pour(raw_, rawFile_);
    const bool okChanged = pour(changed_, changedFile_);
    if ((!okRaw || !okChanged) && wanted_.exchange(false)) {
        tell("The disk is full or the files can't be written. Recording stopped.");
        stopAsked_ = std::chrono::steady_clock::now();
    }
}

void Recorder::finish() {
    drain();
    const bool ok = (rawFile_ && rawFile_->close()) & (changedFile_ && changedFile_->close());
    if (!ok) {
        tell("The recording may be incomplete: " + files_.raw.parent_path().string());
    } else {
        tell("Saved " + files_.raw.filename().string() + " and " + files_.changed.filename().string());
    }
    if (lost_.load()) tell("The disk was too slow, and some sound was lost from the recording.");
    rawFile_.reset();
    changedFile_.reset();
    open_ = false;
}

void Recorder::run() {
    std::unique_lock lock(mutex_);
    auto lastUpdate = std::chrono::steady_clock::now();
    while (!quit_) {
        wake_.wait_for(lock, std::chrono::milliseconds(20));
        if (!open_.load()) continue;
        drain();
        const auto now = std::chrono::steady_clock::now();
        if (now - lastUpdate > std::chrono::seconds(1)) {
            // Keep the headers current, so a crash still leaves playable files.
            if (rawFile_) rawFile_->update();
            if (changedFile_) changedFile_->update();
            lastUpdate = now;
        }
        if (!wanted_.load() && (ended_.load() || now - stopAsked_ > kStopTimeout)) finish();
    }
}

}  // namespace vc
