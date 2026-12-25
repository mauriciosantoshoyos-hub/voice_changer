// SPDX-License-Identifier: GPL-3.0-or-later
// Finding the Tracks in the Recording Folder, for the Recordings list. See spec: Playback.
#pragma once

#include "core/error.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vc {

/// @brief What kind of file a Track is.
enum class TrackKind {
    Raw,       // the microphone as it was: "<stamp>-raw.wav"
    Live,      // changed while recording: "<stamp>-changed-<Preset>.wav"
    Rendered,  // changed afterwards from the raw file: "<stamp>-rendered-<Preset>.wav"
};

/// @brief One playable file of a Recording, as its name describes it.
struct Track {
    std::filesystem::path file;
    std::string timestamp;   // the Recording's: "2026-12-25T140312"
    TrackKind kind = TrackKind::Raw;
    std::string preset;      // empty for the raw file
    std::string renderedAt;  // a later Render of the same Preset: when it was made; empty otherwise

    bool operator==(const Track&) const = default;
};

/// @brief Read a Track's file name, such as "2026-12-25T140312-changed-Narrator.wav" or
/// "2026-12-25T140312-rendered-Narrator (2026-12-25T160102).wav".
/// @param file The file; only its name is read.
/// @return Nothing for a file that isn't a Track.
std::optional<Track> parseTrack(const std::filesystem::path& file);

/// @brief Return the Tracks among `files`, newest Recording first; within one, the raw file, then the live
/// one, then the Renders, oldest first. Files that aren't Tracks are left out.
std::vector<Track> sortTracks(const std::vector<std::filesystem::path>& files);

/// @brief Return the Tracks in `folder`, sorted as sortTracks(). A missing folder has none.
std::vector<Track> scanTracks(const std::filesystem::path& folder);

/// @brief Return a timestamp as people read it: "2026-12-25T140312" becomes "2026-12-25 14:03:12".
std::string takeTitle(const std::string& timestamp);

/// @brief Return how the Recordings list names a Track: "Raw", "Live: Narrator", "Render: Narrator".
std::string trackLabel(const Track& track);

/// @brief Return the file a Render's settings are saved in, next to it: the same name with ".json".
std::filesystem::path renderSettingsFile(const std::filesystem::path& rendered);

/// @brief Delete a Track's file, and a Render's settings file with it.
/// @return An Error of kind Io naming the file that couldn't be deleted, or nothing.
std::optional<Error> deleteTrack(const Track& track);

}  // namespace vc
