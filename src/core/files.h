// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/error.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

namespace vc {

/// @brief Read a whole file, or return nothing if it can't be read.
std::optional<std::string> readTextFile(const std::filesystem::path& path);

/// @brief Replace `path` with `text`, creating its folder if needed.
///
/// The text goes to a temporary file first, so a crash or a full disk never leaves half a file behind.
/// @return False when anything failed. The old file is then still there.
bool writeTextFile(const std::filesystem::path& path, const std::string& text);

/// @brief Return the folder for settings: $VC_CONFIG_DIR, $XDG_CONFIG_HOME/voice_changer or ~/.config/voice_changer.
std::filesystem::path configDir();

/// @brief Return the folder for the user's own Presets: $XDG_DATA_HOME/voice_changer/presets or
/// ~/.local/share/voice_changer/presets.
std::filesystem::path userPresetDir();

/// @brief Return the folder with the Factory Presets, or an empty path when there is none.
///
/// Looks at $VC_PRESET_DIR, then ../share/voice_changer/presets next to the program (how it is installed),
/// then a presets folder one level up (running from a build folder).
std::filesystem::path factoryPresetDir();

/// @brief Return where Recordings go unless the user chose another folder: "Voice Changer" in the music folder.
std::filesystem::path defaultRecordingDir();

/// @brief Return the timestamp that starts every saved file's name, such as "2026-12-25T140312".
/// @param when  The moment to name, usually now.
/// @param local Whether to use the local time zone (the app does) or UTC (tests do, to be repeatable).
std::string fileTimestamp(std::chrono::system_clock::time_point when, bool local);

/// @brief Return `name` made safe as part of a file name: no slashes, control characters or leading dots.
/// @return "Untitled" when nothing is left.
std::string safeFileName(const std::string& name);

}  // namespace vc
