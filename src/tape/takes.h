// SPDX-License-Identifier: GPL-3.0-or-later
// Finding the Recordings in the Recording Folder, for the Recordings list. See spec: Playback.
#pragma once

#include "core/error.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vc {

/// @brief Which of a Recording's two files.
enum class TakeSide { Raw, Changed };

/// @brief What a Recording's file name says about it.
struct TakeFile {
    std::string timestamp;  // "2026-12-25T140312"
    TakeSide side;
    std::string preset;     // empty for the raw file
};

/// @brief One Recording: up to two files that share a timestamp.
struct Take {
    std::string timestamp;
    std::filesystem::path raw, changed;  // empty when that file is missing
    std::string preset;

    bool operator==(const Take&) const = default;
};

/// @brief Read a Recording's file name, such as "2026-12-25T140312-changed-Narrator.wav".
/// @return Nothing for any other file.
std::optional<TakeFile> parseTakeFile(const std::string& fileName);

/// @brief Group files into Recordings, newest first. Files that aren't Recordings are left out.
std::vector<Take> groupTakes(const std::vector<std::filesystem::path>& files);

/// @brief Return the Recordings in `folder`, newest first. A missing folder has none.
std::vector<Take> scanTakes(const std::filesystem::path& folder);

/// @brief Return a timestamp as people read it: "2026-12-25T140312" becomes "2026-12-25 14:03:12".
std::string takeTitle(const std::string& timestamp);

/// @brief Return the file of `take` for `side`, or the other one when that one is missing.
std::filesystem::path takeFile(const Take& take, TakeSide side);

/// @brief Delete both files of a Recording.
/// @return How many files were deleted, or an Error of kind Io naming the one that couldn't be.
Result<int> deleteTake(const Take& take);

}  // namespace vc
