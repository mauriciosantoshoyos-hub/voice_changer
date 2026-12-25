// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/error.h"
#include "dsp/voice.h"

#include <filesystem>
#include <string>
#include <vector>

namespace vc {

/// @brief Which list a Preset is shown in.
enum class PresetGroup { Male, Female, MaleMonster, FemaleMonster, MaleRobot, FemaleRobot, Other };

/// @brief Every group, in the order the Preset list shows them.
inline constexpr PresetGroup kAllGroups[] = {PresetGroup::Male,       PresetGroup::Female,      PresetGroup::MaleMonster,
                                             PresetGroup::FemaleMonster, PresetGroup::MaleRobot, PresetGroup::FemaleRobot,
                                             PresetGroup::Other};

/// @brief Where a Preset came from: shipped with the app (read-only) or saved by the user.
enum class PresetOrigin { Factory, User };

/// @brief A named Target Voice. A value type. See spec: Presets.
struct Preset {
    std::string name;
    PresetGroup group = PresetGroup::Other;
    std::string description;
    VoiceSettings voice;
    PresetOrigin origin = PresetOrigin::User;

    bool operator==(const Preset&) const = default;
};

/// @brief Return the word a Preset file uses for `group`: "male", "female", "male_monster", "female_monster",
/// "male_robot", "female_robot" or "other".
std::string groupName(PresetGroup group);

/// @brief Read a Preset from the text of a Preset file.
/// @param origin Recorded in the result; files don't say where they came from.
/// @return The Preset with every value in range, or an Error of kind Invalid that says what is wrong.
Result<Preset> parsePreset(const std::string& jsonText, PresetOrigin origin);

/// @brief Return the text of a Preset file for `preset`. parsePreset() reads it back unchanged.
std::string dumpPreset(const Preset& preset);

/// @brief The Presets that could be read, and a note for each file that couldn't.
struct PresetList {
    std::vector<Preset> presets;
    std::vector<Error> problems;
};

/// @brief Read every Preset file in the two folders. A User Preset hides a Factory Preset of the same name.
///
/// Sorted by group, then Factory before User, then by name.
/// @param factoryDir The read-only folder that came with the app; may be empty or missing.
/// @param userDir    The user's own folder; may be missing.
PresetList loadPresets(const std::filesystem::path& factoryDir, const std::filesystem::path& userDir);

/// @brief Return the file a User Preset named `name` is saved in.
std::filesystem::path presetPath(const std::filesystem::path& userDir, const std::string& name);

/// @brief Save `preset` as a User Preset, replacing one of the same name.
/// @return The file's path, or an Error of kind Invalid (no name) or Io.
Result<std::filesystem::path> savePreset(const std::filesystem::path& userDir, const Preset& preset);

/// @brief Delete the User Preset named `name`.
/// @return Its old path, or an Error of kind NotFound or Io.
Result<std::filesystem::path> deletePreset(const std::filesystem::path& userDir, const std::string& name);

/// @brief Return `name` with " 2", " 3"… added until no Preset in `presets` has it.
std::string uniqueName(const std::vector<Preset>& presets, const std::string& name);

}  // namespace vc
