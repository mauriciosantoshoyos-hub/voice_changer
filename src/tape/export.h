// SPDX-License-Identifier: GPL-3.0-or-later
// Export for tuning: one Recording's raw file and Renders packed into .zip files small enough to upload.
// See spec: Export for tuning.
#pragma once

#include "core/error.h"
#include "tape/takes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vc {

/// @brief The most bytes one exported .zip may hold: under the 30 MB that a file upload allows.
inline constexpr std::size_t kExportLimitBytes = 28'000'000;

/// @brief One file inside a .zip.
struct ZipEntry {
    std::string name;
    std::vector<uint8_t> bytes;
};

/// @brief Return the CRC-32 of `bytes`, as .zip files use it.
uint32_t crc32(std::span<const uint8_t> bytes);

/// @brief Return a .zip file holding `entries` as they are (stored, not compressed), readable by any unzip tool.
std::vector<uint8_t> zipStored(const std::vector<ZipEntry>& entries);

/// @brief Return `samples` at half their rate, after a low-pass that removes what half the rate can't hold.
std::vector<float> halfRate(std::span<const float> samples);

/// @brief Split entries of the given sizes into parts of at most `limit` bytes each, keeping their order.
/// An entry larger than the limit gets a part of its own.
/// @return The indices of the entries in each part.
std::vector<std::vector<std::size_t>> splitParts(const std::vector<std::size_t>& sizes, std::size_t limit);

/// @brief Return the name of an export: "<now>-tuning-<Recording's stamp>.zip", with "-part2of3" before
/// ".zip" when it is in several parts.
std::string exportName(const std::string& now, const std::string& recording, std::size_t part, std::size_t parts);

/// @brief Write one Recording's Tracks, and each Render's settings file, into .zip files in `folder`.
///
/// Sound at 44.1 kHz or more is saved at half its rate in 16 bits, which keeps everything up to 11 kHz
/// that tuning needs and makes the files a quarter of the size. A `manifest.json` in the first part says
/// what each file is.
/// @param tracks   The Recording's Tracks.
/// @param describe Returns a line for the manifest about a Track's voice, such as its Group; may be empty.
/// @param now      The timestamp that starts the names.
/// @return The files written, or why none could be.
Result<std::vector<std::filesystem::path>> exportForTuning(const std::vector<Track>& tracks, const std::filesystem::path& folder,
                                                           const std::string& now,
                                                           const std::function<std::string(const Track&)>& describe);

}  // namespace vc
