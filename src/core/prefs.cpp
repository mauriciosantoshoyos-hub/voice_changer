// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/prefs.h"

#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {
using json = nlohmann::json;

int readInt(const json& j, const char* key, int fallback) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return fallback;
    return static_cast<int>(std::clamp(it->get<double>(), -1.0e6, 1.0e6));
}
float readFloat(const json& j, const char* key, float fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<float>() : fallback;
}
bool readBool(const json& j, const char* key, bool fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
std::string readText(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

VoiceSettings readVoice(const json& j) {
    VoiceSettings v;
    if (!j.is_object()) return v;
    v.pitchHz = readFloat(j, "pitch_hz", v.pitchHz);
    v.formantScale = readFloat(j, "formant_scale", v.formantScale);
    v.breath = readFloat(j, "breath", v.breath);
    v.tremor = readFloat(j, "tremor", v.tremor);
    v.rasp = readFloat(j, "rasp", v.rasp);
    v.warmthDb = readFloat(j, "warmth_db", v.warmthDb);
    v.presenceDb = readFloat(j, "presence_db", v.presenceDb);
    v.airDb = readFloat(j, "air_db", v.airDb);
    v.outputDb = readFloat(j, "output_db", v.outputDb);
    for (const EffectField& f : kEffectFields) v.fx.*f.member = readFloat(j, f.key, v.fx.*f.member);
    return clampVoice(v);
}

json dumpVoice(const VoiceSettings& v) {
    json j = {{"pitch_hz", v.pitchHz},       {"formant_scale", v.formantScale}, {"breath", v.breath}, {"tremor", v.tremor}, {"rasp", v.rasp},
              {"warmth_db", v.warmthDb},     {"presence_db", v.presenceDb},     {"air_db", v.airDb},
              {"output_db", v.outputDb}};
    for (const EffectField& f : kEffectFields) j[f.key] = v.fx.*f.member;
    return j;
}

int nearestBits(int bits) {
    if (bits <= 16) return 16;
    return bits <= 24 ? 24 : 32;
}

}  // namespace

UiPrefs sanitizePrefs(UiPrefs p) {
    p.fontSize = std::clamp(p.fontSize, UiPrefs::kFontMin, UiPrefs::kFontMax);
    p.windowWidth = std::clamp(p.windowWidth, 640, 16384);
    p.windowHeight = std::clamp(p.windowHeight, 480, 16384);
    if (p.sampleRate != 44100 && p.sampleRate != 48000) p.sampleRate = 48000;
    int buffer = 64;
    while (buffer < p.bufferSize && buffer < 2048) buffer *= 2;
    p.bufferSize = buffer;
    p.ownPitchHz = std::isfinite(p.ownPitchHz) ? std::clamp(p.ownPitchHz, kPitchRange.min, kPitchRange.max) : 120.f;
    p.monitorDb = std::isfinite(p.monitorDb) ? std::clamp(p.monitorDb, -40.f, 6.f) : 0.f;
    p.playbackDb = std::isfinite(p.playbackDb) ? std::clamp(p.playbackDb, -40.f, 12.f) : 0.f;
    p.recordingBits = nearestBits(p.recordingBits);
    p.autoLevelDb = std::isfinite(p.autoLevelDb) ? std::clamp(p.autoLevelDb, kAutoLevelMinDb, kAutoLevelMaxDb) : 0.f;
    p.voice = clampVoice(p.voice);
    p.mic = clampMic(p.mic);
    return p;
}

UiPrefs withFontChange(UiPrefs p, int delta) {
    p.fontSize += delta;
    return sanitizePrefs(std::move(p));
}

UiPrefs parseUiPrefs(const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return {};
    const UiPrefs d;
    UiPrefs p;
    p.fontSize = readInt(j, "font_size", d.fontSize);
    p.dark = readText(j, "theme") != "light";
    p.windowWidth = readInt(j, "window_width", d.windowWidth);
    p.windowHeight = readInt(j, "window_height", d.windowHeight);
    p.inputDevice = readText(j, "input_device");
    p.outputDevice = readText(j, "output_device");
    p.sampleRate = readInt(j, "sample_rate", d.sampleRate);
    p.bufferSize = readInt(j, "buffer_size", d.bufferSize);
    // Files before version 2 had 256 as the default, which made the whole sound system run fast; move
    // them to the new default. A size chosen since then is kept.
    if (readInt(j, "version", 1) < 2 && p.bufferSize == 256) p.bufferSize = d.bufferSize;
    p.voiceType = readText(j, "own_voice") == "higher" ? VoiceType::Higher : VoiceType::Lower;
    p.learnPitch = readBool(j, "learn_pitch", d.learnPitch);
    p.ownPitchHz = readFloat(j, "own_pitch_hz", typicalVoice(p.voiceType).pitchHz);
    p.monitor = readBool(j, "monitor", d.monitor);
    p.monitorDb = readFloat(j, "monitor_db", d.monitorDb);
    p.playbackDb = readFloat(j, "playback_db", d.playbackDb);
    p.recordingDir = readText(j, "recording_dir");
    p.recordingBits = readInt(j, "recording_bits", d.recordingBits);
    p.presetName = j.contains("preset") ? readText(j, "preset") : d.presetName;
    if (const auto it = j.find("voice"); it != j.end()) p.voice = readVoice(*it);
    p.mic.gainDb = readFloat(j, "mic_gain_db", d.mic.gainDb);
    p.mic.autoLevel = readBool(j, "auto_level", d.mic.autoLevel);
    p.mic.gateDb = readFloat(j, "gate_db", d.mic.gateDb);
    if (const auto it = j.find("input_filters"); it != j.end() && it->is_object()) {
        for (const FilterNumber& n : kFilterNumbers) p.mic.filters.*n.member = readFloat(*it, n.key, d.mic.filters.*n.member);
        for (const FilterSwitch& s : kFilterSwitches) p.mic.filters.*s.member = readBool(*it, s.key, d.mic.filters.*s.member);
    }
    p.engine = readText(j, "voice_engine") == "spectral" ? VoiceEngine::Spectral : VoiceEngine::Grains;
    p.seenHeadphoneHint = readBool(j, "seen_headphone_hint", d.seenHeadphoneHint);
    p.showGuide = readBool(j, "show_guide", d.showGuide);
    p.showFilters = readBool(j, "show_filters", d.showFilters);
    p.autoLevelDb = readFloat(j, "auto_level_db", d.autoLevelDb);
    if (const auto it = j.find("picked_voices"); it != j.end() && it->is_array())
        for (const json& name : *it)
            if (name.is_string()) p.pickedVoices.insert(name.get<std::string>());
    return sanitizePrefs(std::move(p));
}

std::string dumpUiPrefs(const UiPrefs& prefs) {
    const UiPrefs p = sanitizePrefs(prefs);
    json filters = json::object();
    for (const FilterNumber& n : kFilterNumbers) filters[n.key] = p.mic.filters.*n.member;
    for (const FilterSwitch& s : kFilterSwitches) filters[s.key] = p.mic.filters.*s.member;
    const json j = {{"version", 2},
                    {"font_size", p.fontSize},
                    {"theme", p.dark ? "dark" : "light"},
                    {"window_width", p.windowWidth},
                    {"window_height", p.windowHeight},
                    {"input_device", p.inputDevice},
                    {"output_device", p.outputDevice},
                    {"sample_rate", p.sampleRate},
                    {"buffer_size", p.bufferSize},
                    {"own_voice", p.voiceType == VoiceType::Higher ? "higher" : "lower"},
                    {"learn_pitch", p.learnPitch},
                    {"own_pitch_hz", p.ownPitchHz},
                    {"monitor", p.monitor},
                    {"monitor_db", p.monitorDb},
                    {"playback_db", p.playbackDb},
                    {"recording_dir", p.recordingDir},
                    {"recording_bits", p.recordingBits},
                    {"preset", p.presetName},
                    {"voice", dumpVoice(p.voice)},
                    {"mic_gain_db", p.mic.gainDb},
                    {"auto_level", p.mic.autoLevel},
                    {"gate_db", p.mic.gateDb},
                    {"input_filters", filters},
                    {"voice_engine", p.engine == VoiceEngine::Spectral ? "spectral" : "grains"},
                    {"seen_headphone_hint", p.seenHeadphoneHint},
                    {"show_guide", p.showGuide},
                    {"show_filters", p.showFilters},
                    {"auto_level_db", p.autoLevelDb},
                    {"picked_voices", p.pickedVoices}};
    return j.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::filesystem::path uiPrefsPath() { return configDir() / "ui.json"; }

UiPrefs loadUiPrefs() {
    const auto text = readTextFile(uiPrefsPath());
    return text ? parseUiPrefs(*text) : UiPrefs{};
}

bool saveUiPrefs(const UiPrefs& prefs) { return writeTextFile(uiPrefsPath(), dumpUiPrefs(prefs)); }

}  // namespace vc
