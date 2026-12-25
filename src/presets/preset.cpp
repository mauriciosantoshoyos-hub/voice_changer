// SPDX-License-Identifier: GPL-3.0-or-later
#include "presets/preset.h"

#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <map>
#include <system_error>
#include <tuple>

namespace vc {
namespace {
using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr int kVersion = 1;

float readFloat(const json& j, const char* key, float fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<float>() : fallback;
}

std::string readText(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

PresetGroup groupFrom(const std::string& word) {
    if (word == "male") return PresetGroup::Male;
    if (word == "female") return PresetGroup::Female;
    if (word == "male_monster") return PresetGroup::MaleMonster;
    if (word == "female_monster") return PresetGroup::FemaleMonster;
    if (word == "male_robot") return PresetGroup::MaleRobot;
    if (word == "female_robot") return PresetGroup::FemaleRobot;
    return PresetGroup::Other;
}

std::string trimmed(std::string s) {
    const auto space = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    while (!s.empty() && space(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t start = 0;
    while (start < s.size() && space(static_cast<unsigned char>(s[start]))) ++start;
    return s.substr(start);
}

}  // namespace

std::string groupName(PresetGroup group) {
    switch (group) {
        case PresetGroup::Male: return "male";
        case PresetGroup::Female: return "female";
        case PresetGroup::MaleMonster: return "male_monster";
        case PresetGroup::FemaleMonster: return "female_monster";
        case PresetGroup::MaleRobot: return "male_robot";
        case PresetGroup::FemaleRobot: return "female_robot";
        case PresetGroup::Other: return "other";
    }
    return "other";
}

Result<Preset> parsePreset(const std::string& jsonText, PresetOrigin origin) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return Error{ErrorKind::Invalid, "not a JSON object"};
    Preset p;
    p.name = trimmed(readText(j, "name"));
    if (p.name.empty()) return Error{ErrorKind::Invalid, "the preset has no name"};
    p.group = groupFrom(readText(j, "group"));
    p.description = readText(j, "description");
    const VoiceSettings d;
    p.voice.pitchHz = readFloat(j, "pitch_hz", d.pitchHz);
    p.voice.formantScale = readFloat(j, "formant_scale", d.formantScale);
    p.voice.breath = readFloat(j, "breath", d.breath);
    p.voice.tremor = readFloat(j, "tremor", d.tremor);
    p.voice.rasp = readFloat(j, "rasp", d.rasp);
    p.voice.warmthDb = readFloat(j, "warmth_db", d.warmthDb);
    p.voice.presenceDb = readFloat(j, "presence_db", d.presenceDb);
    p.voice.airDb = readFloat(j, "air_db", d.airDb);
    p.voice.outputDb = readFloat(j, "output_db", d.outputDb);
    for (const EffectField& f : kEffectFields) p.voice.fx.*f.member = readFloat(j, f.key, 0.f);
    p.voice = clampVoice(p.voice);
    p.origin = origin;
    return p;
}

std::string dumpPreset(const Preset& preset) {
    const VoiceSettings v = clampVoice(preset.voice);
    // Two decimals are finer than anyone can hear and keep the files easy to read and compare.
    const auto round2 = [](float x) { return std::round(x * 100.f) / 100.f; };
    json j = {{"version", kVersion},
                    {"name", preset.name},
                    {"group", groupName(preset.group)},
                    {"description", preset.description},
                    {"pitch_hz", round2(v.pitchHz)},
                    {"formant_scale", round2(v.formantScale)},
                    {"breath", round2(v.breath)},
                    {"tremor", round2(v.tremor)},
                    {"rasp", round2(v.rasp)},
                    {"warmth_db", round2(v.warmthDb)},
                    {"presence_db", round2(v.presenceDb)},
                    {"air_db", round2(v.airDb)},
                    {"output_db", round2(v.outputDb)}};
    // Effects only where they are on, so a human voice's file stays short.
    for (const EffectField& f : kEffectFields)
        if (v.fx.*f.member != 0.f) j[f.key] = round2(v.fx.*f.member);
    return j.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

PresetList loadPresets(const fs::path& factoryDir, const fs::path& userDir) {
    PresetList list;
    std::map<std::string, Preset> byName;
    const auto readFolder = [&](const fs::path& dir, PresetOrigin origin) {
        std::error_code ec;
        if (dir.empty() || !fs::is_directory(dir, ec)) return;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(dir, ec))
            if (entry.path().extension() == ".json") files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        for (const fs::path& file : files) {
            const auto text = readTextFile(file);
            if (!text) {
                list.problems.push_back({ErrorKind::Io, file.string()});
                continue;
            }
            const Result<Preset> r = parsePreset(*text, origin);
            if (const Error* e = errorOf(r)) {
                list.problems.push_back({e->kind, file.filename().string() + ": " + e->context});
                continue;
            }
            const Preset& p = *valueOf(r);
            byName.insert_or_assign(p.name, p);
        }
    };
    readFolder(factoryDir, PresetOrigin::Factory);
    readFolder(userDir, PresetOrigin::User);
    for (const auto& [name, preset] : byName) list.presets.push_back(preset);
    std::stable_sort(list.presets.begin(), list.presets.end(), [](const Preset& a, const Preset& b) {
        return std::tuple(static_cast<int>(a.group), static_cast<int>(a.origin)) <
               std::tuple(static_cast<int>(b.group), static_cast<int>(b.origin));
    });
    return list;
}

fs::path presetPath(const fs::path& userDir, const std::string& name) { return userDir / (safeFileName(name) + ".json"); }

Result<fs::path> savePreset(const fs::path& userDir, const Preset& preset) {
    Preset p = preset;
    p.name = trimmed(p.name);
    if (p.name.empty()) return Error{ErrorKind::Invalid, "a preset needs a name"};
    const fs::path path = presetPath(userDir, p.name);
    if (!writeTextFile(path, dumpPreset(p))) return Error{ErrorKind::Io, path.string()};
    return path;
}

Result<fs::path> deletePreset(const fs::path& userDir, const std::string& name) {
    const fs::path path = presetPath(userDir, name);
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return Error{ErrorKind::NotFound, name};
    if (!fs::remove(path, ec) || ec) return Error{ErrorKind::Io, path.string()};
    return path;
}

std::string uniqueName(const std::vector<Preset>& presets, const std::string& name) {
    const auto taken = [&](const std::string& n) {
        return std::any_of(presets.begin(), presets.end(), [&](const Preset& p) { return p.name == n; });
    };
    const std::string base = trimmed(name).empty() ? std::string("My voice") : trimmed(name);
    if (!taken(base)) return base;
    for (int i = 2;; ++i) {
        const std::string candidate = base + " " + std::to_string(i);
        if (!taken(candidate)) return candidate;
    }
}

}  // namespace vc
