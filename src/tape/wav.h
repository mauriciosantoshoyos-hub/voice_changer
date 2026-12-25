// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/error.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vc {

/// @brief The sample formats a Recording can be saved in.
inline constexpr int kAllowedBits[] = {16, 24, 32};

/// @brief Return the 44-byte header of a WAV file.
/// @param dataBytes How many bytes of samples follow it.
/// @param bits      16 or 24 for whole numbers, 32 for floating point.
std::vector<uint8_t> wavHeader(uint32_t dataBytes, int channels, int sampleRate, int bits);

/// @brief Turn samples into the bytes a WAV file stores.
/// @param bits    16, 24 or 32.
/// @param random  State of the dither noise that hides the steps of 16 bits; carried from block to block.
/// @param clipped Set when a sample was too loud to store as a whole number.
std::vector<uint8_t> wavBytes(std::span<const float> samples, int bits, uint32_t& random, bool& clipped);

struct FileCloser {
    void operator()(std::FILE* f) const { std::fclose(f); }
};

/// @brief Writes a WAV file while it is recorded. Its header is kept up to date, so the file can be
/// played even after a crash.
class WavWriter {
public:
    /// @brief Create the file. Never writes over an existing file.
    /// @return The writer, or an Error of kind Exists or Io.
    static Result<WavWriter> create(const std::filesystem::path& path, int channels, int sampleRate, int bits);
    /// @brief Add interleaved samples. Returns false when the disk is full or the file reached 4 GB.
    bool write(std::span<const float> samples);
    /// @brief Bring the header up to date. Returns false when that failed.
    bool update();
    /// @brief Finish the file. Returns false when not everything could be written.
    bool close();
    uint64_t frames() const { return bytes_ / static_cast<uint64_t>(channels_ * bits_ / 8); }
    bool clipped() const { return clipped_; }

private:
    std::unique_ptr<std::FILE, FileCloser> file_;
    int channels_ = 1, rate_ = 48000, bits_ = 24;
    uint64_t bytes_ = 0;
    uint32_t random_ = 0x2545F491u;
    bool clipped_ = false;
};

/// @brief A whole sound file, mixed down to mono.
struct MonoSound {
    int sampleRate = 48000;
    std::vector<float> samples;
};

/// @brief How long a WAV file is, read from its header alone.
struct WavInfo {
    int sampleRate = 48000;
    uint64_t frames = 0;
    double seconds() const { return static_cast<double>(frames) / sampleRate; }
};

/// @brief Read a WAV file's rate and length without reading its sound.
/// @return The facts, or an Error of kind NotFound or Invalid.
Result<WavInfo> readWavInfo(const std::filesystem::path& path);

/// @brief Read a 16, 24 or 32-bit WAV file with any number of channels, mixed down to mono.
/// @return The sound, or an Error of kind NotFound or Invalid.
Result<MonoSound> readWav(const std::filesystem::path& path);

}  // namespace vc
