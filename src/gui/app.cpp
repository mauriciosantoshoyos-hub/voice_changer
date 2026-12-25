// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/app.h"

#include "core/files.h"
#include "gui/guide.h"
#include "gui/widgets.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <utility>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vc {
namespace {

using ui::Style;

std::string format(const char* pattern, double value) {
    char text[64];
    std::snprintf(text, sizeof text, pattern, value);
    return text;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

/// A text field for a std::string. Returns true when it changed.
bool inputText(const char* id, std::string& text, float width, const char* placeholder = "") {
    std::array<char, 256> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%s", text.c_str());
    ImGui::SetNextItemWidth(width);
    if (!ImGui::InputTextWithHint(id, placeholder, buffer.data(), buffer.size())) return false;
    text = buffer.data();
    return true;
}

void say(PanelState& state, std::string message) {
    state.message = std::move(message);
    state.messageUntil = ImGui::GetTime() + 8.0;
}

// --- The knobs of the Voice Settings. See spec: Presets. ---

std::string hzText(float v) { return format("%.0f Hz", v); }
std::string dbText(float v) { return format("%+.1f dB", v); }

const ui::KnobSpec kPitchKnob{"pitch", "Pitch", kPitchRange.min, kPitchRange.max, kPitchRange.fallback, true, hzText,
                              "The usual speaking pitch of the voice to sound like. Men mostly speak between 85 and 155 Hz, "
                              "women between 165 and 255 Hz. Your own rise and fall is kept."};
const ui::KnobSpec kFormantKnob{"formant", "Voice size", kFormantRange.min, kFormantRange.max, kFormantRange.fallback, false,
                                [](float v) { return format("%.2f\u00D7", v); },
                                "The Formant Scale: how big the throat and mouth of the voice are. 1.00 is an average man, "
                                "about 1.14 an average woman. Higher sounds smaller and younger, lower sounds bigger."};
const ui::KnobSpec kBreathKnob{"breath", "Breath", kBreathRange.min, kBreathRange.max, kBreathRange.fallback, false,
                               [](float v) { return format("%.0f%%", 100.0 * v); },
                               "Breath noise that follows the voice. A little makes a voice softer and more human."};
const ui::KnobSpec kTremorKnob{"tremor", "Tremor", kTremorRange.min, kTremorRange.max, kTremorRange.fallback, false,
                               [](float v) { return format("%.0f%%", 100.0 * v); },
                               "A slow, uneven wobble in pitch and loudness, as in an old or shaky voice. A little goes a "
                               "long way."};
const ui::KnobSpec kRaspKnob{"rasp", "Rasp", kRaspRange.min, kRaspRange.max, kRaspRange.fallback, false,
                             [](float v) { return format("%.0f%%", 100.0 * v); },
                             "Roughness: each vibration of the voice a little uneven, as in a gravelly, tired or old "
                             "voice."};
const ui::KnobSpec kWarmthKnob{"warmth", "Warmth", kToneRange.min, kToneRange.max, 0.f, false, dbText,
                               "More or less body below 200 Hz."};
const ui::KnobSpec kPresenceKnob{"presence", "Presence", kToneRange.min, kToneRange.max, 0.f, false, dbText,
                                 "More or less clarity around 3 kHz: how forward the voice sounds."};
const ui::KnobSpec kAirKnob{"air", "Air", kToneRange.min, kToneRange.max, 0.f, false, dbText,
                            "More or less sparkle above 6 kHz."};
const ui::KnobSpec kGateKnob{"gate", "Gate", kGateRange.min, kGateRange.max, kGateRange.fallback, false,
                             [](float v) { return v <= kGateRange.min ? std::string("Off") : format("%.0f dB", v); },
                             "Turns down sound quieter than this, such as a fan or the room, so it isn't changed into noise. "
                             "Raise it if the background hisses; lower it if quiet words are lost."};
const ui::KnobSpec kOutputKnob{"output", "Level", kOutputRange.min, kOutputRange.max, kOutputRange.fallback, false, dbText,
                               "The level of the Changed Voice, for listening and for the recording."};

std::string percentText(float v) { return format("%.0f%%", 100.0 * v); }
std::string hzOrOff(float v) { return v <= 0.f ? std::string("Off") : format("%.0f Hz", v); }

// The Effects, for robot and monster voices. See spec: Effects.
const ui::KnobSpec kRobotKnob{"robot", "Robot", 0.f, 1.f, 0.f, false, percentText,
                              "Holds the pitch at the Target Pitch instead of following your melody: at 100% a flat, "
                              "machine-like voice."};
const ui::KnobSpec kVocoderKnob{"vocoder", "Vocoder", 0.f, 1.f, 0.f, false, percentText,
                                "Replaces the voice with a buzz at the Target Pitch, shaped by your words: the classic "
                                "robot."};
const ui::KnobSpec kRingHzKnob{"ringhz", "Ring Hz", 0.f, 2000.f, 0.f, false, hzOrOff,
                               "The ring modulator's tone. Low values wobble, high values sound metallic and alien."};
const ui::KnobSpec kRingMixKnob{"ringmix", "Ring", 0.f, 1.f, 0.f, false, percentText, "How much ring modulation is heard."};
const ui::KnobSpec kMetalHzKnob{"metalhz", "Metal Hz", 0.f, 2000.f, 0.f, false, hzOrOff,
                                "The note a metallic resonance rings at, as if the voice came through a pipe or a can."};
const ui::KnobSpec kMetalKnob{"metal", "Metal", 0.f, 1.f, 0.f, false, percentText, "How strongly the metal rings."};
const ui::KnobSpec kCrushBitsKnob{"bits", "Bits", 0.f, 16.f, 0.f, false,
                                  [](float v) { return v < 1.f ? std::string("Off") : format("%.0f bits", std::max(2.0, std::round(static_cast<double>(v)))); },
                                  "Fewer bits make a grainy, old-computer sound."};
const ui::KnobSpec kCrushRateKnob{"crush", "Crush", 0.f, 24000.f, 0.f, false, hzOrOff,
                                  "A lower sample rate makes a harsh, buzzy, lo-fi sound."};
const ui::KnobSpec kGrowlKnob{"growl", "Growl", 0.f, 1.f, 0.f, false, percentText,
                              "A throaty rumble an octave down, with a rattling flutter: a beast."};
const ui::KnobSpec kDriveKnob{"drive", "Drive", 0.f, 1.f, 0.f, false, percentText, "Distortion: from a rough edge to a snarl."};
const ui::KnobSpec kReverbKnob{"reverb", "Reverb", 0.f, 1.f, 0.f, false, percentText,
                               "Space around the voice, from a small room to a cave."};

const char* groupTitle(PresetGroup g) {
    switch (g) {
        case PresetGroup::Male: return "Male voices";
        case PresetGroup::Female: return "Female voices";
        case PresetGroup::MaleMonster: return "Male monsters";
        case PresetGroup::FemaleMonster: return "Female monsters";
        case PresetGroup::MaleRobot: return "Male robots";
        case PresetGroup::FemaleRobot: return "Female robots";
        case PresetGroup::Other: return "Other voices";
    }
    return "Voices";
}

// --- Parts of the panel ---

void drawTopBar(PanelState& state, const Style& s) {
    ImGui::PushFont(s.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Voice Changer");
    ImGui::PopFont();
    const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
    const float width = 24.5f * s.px;
    ImGui::SameLine(std::max(right - width, ImGui::GetCursorPosX() + s.px));
    if (ui::button(s, "Guide", state.prefs.showGuide)) state.prefs.showGuide = !state.prefs.showGuide;
    ui::hint(state.prefs.showGuide ? "Fold the Guide away to a thin strip." : "Open the Guide: what every part of the app does, "
                                                                              "and how to make a voice sound real.");
    ImGui::SameLine();
    if (ui::button(s, "A\u2212")) state.prefs = withFontChange(state.prefs, -1);
    ui::hint("Smaller text (Ctrl −)");
    ImGui::SameLine();
    if (ui::button(s, "A+")) state.prefs = withFontChange(state.prefs, 1);
    ui::hint("Larger text (Ctrl +)");
    ImGui::SameLine();
    if (ui::button(s, format("%.0f", state.prefs.fontSize).c_str(), false, ImVec2(2.2f * s.px, 0))) {
        state.prefs.fontSize = UiPrefs::kFontDefault;
    }
    ui::hint("Text size in points. Click to go back to the normal size (Ctrl 0).");
    ImGui::SameLine();
    if (ui::button(s, "Light", !state.prefs.dark)) state.prefs.dark = false;
    ImGui::SameLine(0, 0);
    if (ui::button(s, "Dark", state.prefs.dark)) state.prefs.dark = true;
    ImGui::SameLine();
    if (ui::button(s, "Settings\u2026")) {
        state.askSettings = true;
        state.requests.refreshDevices = true;
    }
}

bool matches(const Preset& p, const std::string& filter) {
    if (filter.empty()) return true;
    const std::string f = lower(filter);
    return lower(p.name).find(f) != std::string::npos || lower(p.description).find(f) != std::string::npos;
}

void drawPresetList(PanelState& state, const Style& s) {
    inputText("##filter", state.filter, ImGui::GetContentRegionAvail().x, "Find a voice");
    ImGui::BeginChild("presets", ImVec2(0, 0), ImGuiChildFlags_None);
    for (const PresetGroup group : kAllGroups) {
        const auto inGroup = [&](const Preset& p) { return p.group == group && matches(p, state.filter); };
        const auto count = std::count_if(state.presets.presets.begin(), state.presets.presets.end(), inGroup);
        if (count == 0) continue;
        const std::string title = std::string(groupTitle(group)) + " (" + std::to_string(count) + ")";
        if (!ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) continue;
        for (const Preset& p : state.presets.presets) {
            if (!inGroup(p)) continue;
            const bool chosen = p.name == state.prefs.presetName;
            const std::string label = p.name + (p.origin == PresetOrigin::User ? "  \u25CF" : "");
            if (ImGui::Selectable((label + "##" + p.name).c_str(), chosen)) state.prefs = withPreset(state.prefs, p);
            if (chosen && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);
            ui::hint(p.description + (p.origin == PresetOrigin::User ? "\n\nOne of your own presets (\u25CF)." : "") +
                     format("\n\n%.0f Hz", p.voice.pitchHz) + format(", voice size %.2f\u00D7", p.voice.formantScale));
        }
    }
    if (!state.presets.problems.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%d preset file%s couldn't be read.", static_cast<int>(state.presets.problems.size()),
                            state.presets.problems.size() == 1 ? "" : "s");
        std::string list;
        for (const Error& e : state.presets.problems) list += describe(e) + "\n";
        ui::hint(list);
    }
    ImGui::EndChild();
    (void)s;
}

void drawDevices(PanelState& state, const HostInfo& host, const Style& s) {
    ui::beginCard(s, "devices", "Sound devices", CardKind::Source, 0.f);
    UiPrefs& p = state.prefs;
    const float comboW = std::max(8.f * s.px, 0.5f * (ImGui::GetContentRegionAvail().x - 4.5f * s.px));
    const auto device = [&](const char* label, const char* id, std::string& chosen, const std::vector<std::string>& names) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(comboW);
        if (ImGui::BeginCombo(id, chosen.empty() ? "System default" : chosen.c_str())) {
            if (ImGui::Selectable("System default", chosen.empty())) chosen.clear();
            for (const std::string& n : names)
                if (ImGui::Selectable(n.c_str(), n == chosen)) chosen = n;
            ImGui::EndCombo();
        }
    };
    device("In", "##input", p.inputDevice, host.inputs);
    ui::hint("The microphone, or the sound interface it is plugged into.");
    ImGui::SameLine();
    device("Out", "##output", p.outputDevice, host.outputs);
    ui::hint("Headphones or speakers: where Listen and the Recordings play.");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Buffer");
    for (const int size : {128, 256, 512, 1024}) {
        ImGui::SameLine(0, size == 128 ? -1.f : 0.f);
        if (ui::button(s, std::to_string(size).c_str(), p.bufferSize == size)) p.bufferSize = size;
    }
    ui::hint("Smaller buffers answer sooner but may crackle on a busy computer. 256 is a good start.");
    ImGui::SameLine();
    ImGui::TextUnformatted("Rate");
    for (const int rate : {44100, 48000}) {
        ImGui::SameLine(0, rate == 44100 ? -1.f : 0.f);
        if (ui::button(s, format("%.1f kHz", rate / 1000.0).c_str(), p.sampleRate == rate)) p.sampleRate = rate;
    }
    ui::hint("The sample rate both devices run at, and the Recordings are saved at.");
    ImGui::TextDisabled("Delay %.0f ms \u00B7 dropouts %d late, %d lost \u00B7 cushion %.0f ms",
                        static_cast<double>(host.meters.latencyMs), host.meters.dropouts, host.meters.overruns,
                        static_cast<double>(host.meters.cushionMs));
    ui::hint("Delay: from your mouth to your ears. Late: the microphone's sound came late, so Listen paused (the "
             "Recordings keep everything). Lost: sound was thrown away because nothing took it. Cushion: changed "
             "sound held back so a microphone that sends in bursts doesn't make Listen stutter; it grows after each "
             "dropout, up to 100 ms, and shrinks again when all is well. If the numbers keep growing, choose a "
             "bigger buffer.");
    ui::endCard();
}

std::string hzOrKhzText(float v) { return v >= 1000.f ? format("%.1f kHz", v / 1000.f) : format("%.0f Hz", v); }
std::string thresholdText(float v) { return format("%.0f dB", v); }
std::string ratioText(float v) { return format("%.1f:1", v); }
std::string msText(float v) { return v < 10.f ? format("%.1f ms", v) : format("%.0f ms", v); }

// The Input Filters' knobs. See spec: Input Filters.
const FilterSettings kFilterDefaults{};
const ui::KnobSpec kHighPassKnob{"fhp", "Below", kHighPassRange.min, kHighPassRange.max, kFilterDefaults.highPassHz, true, hzOrKhzText,
                                 "Sound below this is removed. 80 Hz suits most voices; up to 120 Hz for a thin, close microphone."};
const ui::KnobSpec kLowKnob{"flow", "Low", kEqRange.min, kEqRange.max, 0.f, false, dbText, "Body: a shelf below 120 Hz."};
const ui::KnobSpec kMidKnob{"fmid", "Mid", kEqRange.min, kEqRange.max, 0.f, false, dbText,
                            "A bell at the Mid Hz: down to clear boxiness, up for clarity."};
const ui::KnobSpec kMidHzKnob{"fmidhz", "Mid Hz", kMidHzRange.min, kMidHzRange.max, kFilterDefaults.midHz, true, hzOrKhzText,
                              "Where the Mid bell sits."};
const ui::KnobSpec kHighKnob{"fhigh", "High", kEqRange.min, kEqRange.max, 0.f, false, dbText, "Air: a shelf above 8 kHz."};
const ui::KnobSpec kDeEssKnob{"fdeess", "Above", kDeEssThresholdRange.min, kDeEssThresholdRange.max, kFilterDefaults.deEssThresholdDb,
                              false, thresholdText,
                              "\"S\" sounds louder than this are turned down, at most 12 dB. Lower catches more."};
const ui::KnobSpec kDeEssHzKnob{"fdeesshz", "S Hz", kDeEssHzRange.min, kDeEssHzRange.max, kFilterDefaults.deEssHz, true, hzOrKhzText,
                                "Where the \"s\" sounds are: about 5 to 8 kHz."};
const ui::KnobSpec kThresholdKnob{"fthr", "Threshold", kThresholdRange.min, kThresholdRange.max, kFilterDefaults.thresholdDb, false,
                                  thresholdText, "Peaks louder than this are turned down."};
const ui::KnobSpec kRatioKnob{"fratio", "Ratio", kRatioRange.min, kRatioRange.max, kFilterDefaults.ratio, true, ratioText,
                              "How much: at 3:1, 3 dB over the threshold comes out 1 dB over. 2 to 4 sounds natural."};
const ui::KnobSpec kAttackKnob{"fattack", "Attack", kAttackRange.min, kAttackRange.max, kFilterDefaults.attackMs, true, msText,
                               "How fast it turns down. Slower keeps the start of each word crisp."};
const ui::KnobSpec kReleaseKnob{"frelease", "Release", kReleaseRange.min, kReleaseRange.max, kFilterDefaults.releaseMs, true, msText,
                                "How fast it lets go. Too fast pumps; too slow leaves quiet words quiet."};
const ui::KnobSpec kMakeupKnob{"fmakeup", "Makeup", kMakeupRange.min, kMakeupRange.max, kFilterDefaults.makeupDb, false, dbText,
                               "Adds back the level the compressor took."};
const ui::KnobSpec kFilterOutKnob{"fout", "Level", kFilterOutputRange.min, kFilterOutputRange.max, 0.f, false, dbText,
                                  "Raises or lowers the recording after the filters, before the Limiter."};

/// One stage's title line: its switch, its name, and what it is doing now, if anything.
/// @param on     The stage's switch; null for a stage that is always on.
/// @param doing  How many dB it turns down now; below 0 shows nothing.
void filterStage(const Style& s, const char* id, const char* name, bool* on, float doing, const char* help) {
    ImGui::AlignTextToFramePadding();
    if (on) {
        if (ui::toggle(s, id, *on)) *on = !*on;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
    }
    if (!on || *on) ImGui::TextUnformatted(name);
    else ImGui::TextDisabled("%s off", name);
    ui::hint(help);
    if (on && *on && doing >= 0.f) {
        ImGui::SameLine();
        ImGui::TextDisabled("turning down %.0f dB", static_cast<double>(doing));
        ui::hint("How much this stage is turning the sound down right now.");
    }
}

/// A stage's knobs in a row that wraps, dimmed while the stage is off. Double-click a knob to put it back.
void filterKnobs(const Style& s, bool on, std::initializer_list<std::pair<const ui::KnobSpec*, float*>> knobs) {
    ImGui::BeginDisabled(!on);
    bool first = true;
    for (const auto& [spec, field] : knobs) {
        if (!first) ui::flow(ui::kKnobW * s.px);
        first = false;
        if (const auto changed = ui::knob(s, *spec, *field)) *field = *changed;
    }
    ImGui::EndDisabled();
}

/// The Input Filters, in a folding section of the Microphone box, one group per stage. See spec: Input Filters.
/// @param open Whether the section is unfolded; kept in the settings, so it stays as the user left it.
void drawFilters(FilterSettings& f, bool& open, const HostInfo& host, const Style& s) {
    ImGui::SetNextItemOpen(open, ImGuiCond_Always);
    open = ImGui::CollapsingHeader("Filters: high-pass, EQ, de-esser, compressor, limiter");
    if (!open) return;
    filterStage(s, "hp", "High-pass", &f.highPassOn, -1.f, "Removes rumble, handling noise and breath pops below its frequency.");
    filterKnobs(s, f.highPassOn, {{&kHighPassKnob, &f.highPassHz}});
    ImGui::Separator();
    filterStage(s, "eq", "EQ", &f.eqOn, -1.f, "Shapes the tone of the recording: body, clarity and air. All at 0 dB changes nothing.");
    filterKnobs(s, f.eqOn, {{&kLowKnob, &f.lowDb}, {&kMidKnob, &f.midDb}, {&kMidHzKnob, &f.midHz}, {&kHighKnob, &f.highDb}});
    ImGui::Separator();
    filterStage(s, "deess", "De-esser", &f.deEssOn, host.meters.deEssDb, "Turns down loud \"s\" and \"sh\" sounds, and only them.");
    filterKnobs(s, f.deEssOn, {{&kDeEssKnob, &f.deEssThresholdDb}, {&kDeEssHzKnob, &f.deEssHz}});
    ImGui::Separator();
    filterStage(s, "comp", "Compressor", &f.compressorOn, host.meters.compressorDb,
                "Evens out loud and quiet words, so the recording keeps a steady level.");
    filterKnobs(s, f.compressorOn, {{&kThresholdKnob, &f.thresholdDb}, {&kRatioKnob, &f.ratio}, {&kAttackKnob, &f.attackMs},
                                    {&kReleaseKnob, &f.releaseMs}, {&kMakeupKnob, &f.makeupDb}});
    ImGui::Separator();
    filterStage(s, "fout", "Output", nullptr, -1.f, "The level of the filtered microphone, before the Limiter.");
    filterKnobs(s, true, {{&kFilterOutKnob, &f.outputDb}});
    ImGui::Separator();
    filterStage(s, "lim", "Limiter", &f.limiterOn, host.meters.limitingDb > 0.5f ? host.meters.limitingDb : -1.f,
                "Keeps every peak under -1 dB, so nothing before it can make the recording distort. Best left on.");
}

void drawMicrophone(PanelState& state, const HostInfo& host, const Style& s) {
    ui::beginCard(s, "mic", "Microphone", CardKind::Level, 0.f);
    MicSettings& m = state.prefs.mic;
    const double now = ImGui::GetTime();
    if (host.meters.clips != state.clipsSeen) {
        state.clipsSeen = host.meters.clips;
        state.clipLitUntil = now + 2.0;
    }
    const bool clipping = now < state.clipLitUntil;
    const float meterW = std::max(6.f * s.px, ImGui::GetContentRegionAvail().x - 15.f * s.px);
    ui::meter(s, "In", host.meters.inputPeak, meterW);
    ui::hint("The microphone as it arrives, before anything in the app. If this is low, turn up the gain on your "
             "microphone or sound interface: that is cleaner than Gain here.");
    ui::meter(s, "Recorded", host.meters.micPeak, meterW);
    ui::hint("The microphone after Gain, Auto level, the Gate and the Filters: what is recorded and what the voice "
             "changer hears. Speak so it stays out of the red.");
    ImGui::SameLine();
    ui::litButton("Clip", clipping, s.theme.record, s.theme.onRecord);
    ui::hint("Lights up when the microphone itself is too loud. Mic Gain can't undo that: turn the microphone's "
             "own level down in your system's sound settings, for example with pavucontrol.");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (host.meters.limitingDb > 0.5f) {
        ImGui::TextDisabled("limiting %.0f dB", static_cast<double>(host.meters.limitingDb));
    } else if (host.meters.gateGain < 0.5f && host.meters.inputPeak > 1e-4f) {
        ImGui::TextDisabled("gate closed");
    } else {
        ImGui::TextDisabled(" ");
    }
    ui::hint("Limiting: the Limiter is keeping loud sounds from distorting. Gate closed: the room is quiet enough "
             "that the Gate turns it down.");

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Gain");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(9.f * s.px);
    ImGui::SliderFloat("##micgain", &m.gainDb, kMicGainRange.min, kMicGainRange.max, "%+.0f dB");
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) m.gainDb = 0.f;
    ui::hint("Makes the microphone louder or quieter before anything else. Double-click: back to 0 dB.");
    ui::flow(ImGui::CalcTextSize("Auto level").x + 9.f * s.px);
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Auto level");
    ImGui::SameLine();
    if (ui::toggle(s, "autolevel", m.autoLevel)) m.autoLevel = !m.autoLevel;
    if (m.autoLevel) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%+.0f dB", static_cast<double>(host.meters.autoGainDb));
    }
    ImGui::EndGroup();
    ui::hint("Brings your speech to an even level by itself: up slowly when you are quiet, down quickly when you are loud. "
             "It never turns up silence.");
    ui::flow(15.f * s.px);
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Gate");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(9.f * s.px);
    ImGui::SliderFloat("##gate", &m.gateDb, kGateRange.min, kGateRange.max, m.gateDb <= kGateRange.min ? "Off" : "%.0f dB");
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) m.gateDb = kGateRange.fallback;
    ImGui::EndGroup();
    ui::hint("Turns down sound quieter than this, such as a fan or the room. Too high cuts off quiet words; "
             "all the way left turns it off. Double-click: back to -65 dB.");
    drawFilters(m.filters, state.prefs.showFilters, host, s);
    if (clipping) {
        ImGui::PushStyleColor(ImGuiCol_Text, s.theme.record);
        ImGui::TextWrapped("The microphone itself is clipping. Turn its level down in your system's sound settings.");
        ImGui::PopStyleColor();
    }
    ui::endCard();
}

void drawOwnVoice(PanelState& state, const HostInfo& host, const Style& s) {
    ui::beginCard(s, "own", "Your voice", CardKind::Source, 0.f);
    UiPrefs& p = state.prefs;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("You speak");
    ImGui::SameLine();
    const auto choose = [&](VoiceType type) {
        if (p.voiceType == type) return;
        p.voiceType = type;
        p.ownPitchHz = typicalVoice(type).pitchHz;
        ++state.learnReset;
    };
    if (ui::button(s, "Lower", p.voiceType == VoiceType::Lower)) choose(VoiceType::Lower);
    ui::hint("A typical man's voice. Starts from 120 Hz and a voice size of 1.00.");
    ImGui::SameLine(0, 0);
    if (ui::button(s, "Higher", p.voiceType == VoiceType::Higher)) choose(VoiceType::Higher);
    ui::hint("A typical woman's voice. Starts from 210 Hz and a voice size of 1.14.");

    ui::flow(ImGui::CalcTextSize("Learn my pitch").x + 4.f * s.px);
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Learn my pitch");
    ImGui::SameLine();
    if (ui::toggle(s, "learn", p.learnPitch)) {
        p.learnPitch = !p.learnPitch;
        ++state.learnReset;
    }
    ui::hint("While on, the app listens to how high you usually speak and works out the shift from that. "
             "Turn it off to set your pitch by hand.");
    ImGui::EndGroup();
    ui::flow(16.f * s.px);
    ImGui::BeginGroup();
    if (p.learnPitch) {
        const float own = host.meters.ownPitchHz > 0.f ? host.meters.ownPitchHz : p.ownPitchHz;
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Your pitch: %.0f Hz", static_cast<double>(own));
        ImGui::SameLine();
        if (ui::button(s, "Start over")) {
            p.ownPitchHz = typicalVoice(p.voiceType).pitchHz;
            ++state.learnReset;
        }
        ui::hint("Forget what was learned, for example when someone else speaks now.");
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Your pitch");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(9.f * s.px);
        float hz = p.ownPitchHz;
        if (ImGui::SliderFloat("##ownpitch", &hz, kPitchRange.min, kPitchRange.max, "%.0f Hz", ImGuiSliderFlags_Logarithmic)) {
            p.ownPitchHz = hz;
            ++state.learnReset;
        }
    }
    ImGui::EndGroup();
    if (host.meters.heardPitchHz > 0.f) {
        ui::flow(7.f * s.px);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("hearing %.0f Hz", static_cast<double>(host.meters.heardPitchHz));
    }
    ui::endCard();
}

void drawTargetVoice(PanelState& state, const HostInfo& host, const Style& s) {
    const Preset* preset = findPreset(state.presets, state.prefs.presetName);
    const bool edited = isEdited(state.prefs.voice, preset);
    const std::string title = (preset ? preset->name : std::string("No preset")) + (edited ? "  (edited)" : "");
    ui::beginCard(s, "target", title.c_str(), CardKind::Filter, 0.f);
    if (preset && !preset->description.empty()) ImGui::TextWrapped("%s", preset->description.c_str());

    VoiceSettings& v = state.prefs.voice;
    bool first = true;
    const auto place = [&](const ui::KnobSpec& k, float& field) {
        if (!first) ui::flow(ui::kKnobW * s.px);
        first = false;
        if (const auto changed = ui::knob(s, k, field)) field = *changed;
    };
    place(kPitchKnob, v.pitchHz);
    place(kFormantKnob, v.formantScale);
    place(kBreathKnob, v.breath);
    place(kTremorKnob, v.tremor);
    place(kRaspKnob, v.rasp);
    place(kWarmthKnob, v.warmthDb);
    place(kPresenceKnob, v.presenceDb);
    place(kAirKnob, v.airDb);
    place(kOutputKnob, v.outputDb);
    ImGui::SetNextItemOpen(anyEffect(v.fx), ImGuiCond_Appearing);
    if (ImGui::CollapsingHeader("Effects: robot and monster")) {
        first = true;
        place(kRobotKnob, v.fx.robot);
        place(kVocoderKnob, v.fx.vocoder);
        place(kRingHzKnob, v.fx.ringHz);
        place(kRingMixKnob, v.fx.ringMix);
        place(kMetalHzKnob, v.fx.metalHz);
        place(kMetalKnob, v.fx.metal);
        place(kCrushBitsKnob, v.fx.crushBits);
        place(kCrushRateKnob, v.fx.crushRateHz);
        place(kGrowlKnob, v.fx.growl);
        place(kDriveKnob, v.fx.drive);
        place(kReverbKnob, v.fx.reverb);
    }

    const ShiftControl shift = controlFor(v, OwnVoice{host.meters.ownPitchHz > 0.f && state.prefs.learnPitch ? host.meters.ownPitchHz : state.prefs.ownPitchHz,
                                                      ownVoiceOf(state.prefs).formantScale});
    ImGui::TextDisabled("From your voice: pitch %s, Formants %+.0f%%", semitoneText(shift.pitchRatio).c_str(),
                        100.0 * (static_cast<double>(shift.formantRatio) - 1.0));
    ui::hint("How far your voice is moved to reach this one. Shifts of more than an octave aren't possible, "
             "and the larger the shift, the less natural it sounds.");

    if (ui::button(s, "Save")) {
        if (preset && preset->origin == PresetOrigin::User) {
            Preset mine = *preset;
            mine.voice = storedVoice(v);
            const Result<std::filesystem::path> r = savePreset(userPresetDir(), mine);
            if (const Error* e = errorOf(r)) {
                say(state, describe(*e));
            } else {
                v = mine.voice;
                say(state, "Saved \u201C" + mine.name + "\u201D");
                state.requests.reloadPresets = true;
            }
        } else {
            state.askSaveAs = true;
        }
    }
    ui::hint(preset && preset->origin == PresetOrigin::User ? "Save the changes into this preset."
                                                             : "Built-in presets stay as they are: this saves a copy of your own.");
    ImGui::SameLine();
    if (ui::button(s, "Save as\u2026")) state.askSaveAs = true;
    ImGui::SameLine();
    ImGui::BeginDisabled(!edited || !preset);
    if (ui::button(s, "Revert") && preset) v = preset->voice;
    ImGui::EndDisabled();
    ui::hint("Back to the preset as it was saved.");
    if (preset && preset->origin == PresetOrigin::User) {
        ImGui::SameLine();
        if (ui::litButton("Delete\u2026", true, s.theme.danger, s.theme.onDanger)) state.askDelete = true;
    }
    ui::endCard();
}

void drawListenAndRecord(PanelState& state, const HostInfo& host, const Style& s) {
    ui::beginCard(s, "listen", "Listen and record", CardKind::Effect, 0.f);
    UiPrefs& p = state.prefs;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Listen");
    ImGui::SameLine();
    if (ui::toggle(s, "monitor", p.monitor)) {
        p.monitor = !p.monitor;
        if (p.monitor) p.seenHeadphoneHint = true;
    }
    ui::hint("Hear the Changed Voice as you speak. Use headphones: speakers would feed back into the microphone.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(8.f * s.px);
    ImGui::SliderFloat("##monitordb", &p.monitorDb, -40.f, 6.f, "%+.0f dB");
    ui::hint("How loud you hear yourself. It doesn't change the recording.");
    ImGui::SameLine(0, 1.5f * s.px);
    ImGui::TextUnformatted("Compare");
    ImGui::SameLine();
    if (ui::toggle(s, "bypass", state.bypass)) state.bypass = !state.bypass;
    ui::hint("While on, you hear your own voice unchanged.");
    if (!p.seenHeadphoneHint) ImGui::TextDisabled("Put on headphones before you turn on Listen.");
    const int glitches = host.meters.dropouts + host.meters.overruns;
    if (glitches != state.glitchesSeen) {
        state.glitchesSeen = glitches;
        // Sound cards often stumble once while they start; only later dropouts are worth a word.
        if (ImGui::GetTime() > 3.0) state.glitchShownUntil = ImGui::GetTime() + 5.0;
    }
    if (ImGui::GetTime() < state.glitchShownUntil) {
        ImGui::PushStyleColor(ImGuiCol_Text, s.theme.record);
        ImGui::TextWrapped("Listen paused for a moment: the microphone was late. Recordings keep everything. If it "
                           "happens often, a bigger buffer under Sound devices may help.");
        ImGui::PopStyleColor();
    }

    const float meterW = std::max(6.f * s.px, ImGui::GetContentRegionAvail().x - 16.f * s.px);
    ui::meter(s, "Voice", host.meters.outputPeak, meterW);

    ImGui::Spacing();
    ImGui::BeginDisabled(!host.hasInput || host.finishing);
    const char* label = host.recording ? "\u25A0  Stop" : "\u25CF  Record";
    if (ui::litButton(label, host.recording, s.theme.record, s.theme.onRecord, ImVec2(8.f * s.px, 0)))
        state.requests.toggleRecording = true;
    ImGui::EndDisabled();
    ui::hint(host.hasInput ? "Record your microphone as it is, to a WAV file (Ctrl R). Render it with any voice afterwards under Recordings."
                           : "There is no microphone to record from. Choose one under Sound devices.");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (host.recording) {
        ImGui::Text("%s", clockText(host.recordSeconds).c_str());
    } else if (host.finishing) {
        ImGui::TextUnformatted("Finishing the files\u2026");
    } else {
        ImGui::TextDisabled("Saves your raw voice; render it below");
    }
    ImGui::SameLine();
    if (ui::button(s, "Open folder")) state.requests.openFolder = host.recordingDir;
    ui::hint(host.recordingDir);
    ui::endCard();
}

/// The Voice Difference line: how different the chosen Track sounds from another one, 0 to 10.
void drawDifference(PanelState& state, const HostInfo& host, const Style& s) {
    const TrackRow* chosen = findTrack(state.tracks, state.chosenTrack);
    if (!chosen) return;
    const std::string against = comparisonFile(state);
    const TrackRow* other = findTrack(state.tracks, against);
    const auto name = [](const Track& t) { return trackLabel(t) + ", " + takeTitle(t.timestamp).substr(11); };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Difference from");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(12.f * s.px);
    if (ImGui::BeginCombo("##against", other ? name(other->track).c_str() : "(choose a track)")) {
        for (const TrackRow& row : state.tracks) {
            if (row.track.file.string() == state.chosenTrack) continue;
            if (ImGui::Selectable(name(row.track).c_str(), row.track.file.string() == against)) state.compareWith = row.track.file.string();
        }
        ImGui::EndCombo();
    }
    ui::hint("Which track the chosen one is compared with. At first, the raw file of the same recording: your own voice.");
    ImGui::SameLine();
    if (!other) {
        ImGui::TextDisabled("%s", chosen->track.kind == TrackKind::Raw ? "this is your own voice" : "nothing to compare");
    } else if (!host.difference) {
        ImGui::TextDisabled("measuring\u2026");
    } else {
        const VoiceDifference& d = *host.difference;
        ImGui::Text("%.1f of 10", static_cast<double>(d.score));
        char traits[256];
        std::snprintf(traits, sizeof traits,
                      "\nPitch %+.1f semitones, Formants (voice size) %+.1f semitones, clarity %+.1f dB, brightness "
                      "%+.1f dB per octave, melody %+.1f semitones, tremor %+.2f semitones.",
                      static_cast<double>(d.pitchSemitones), static_cast<double>(d.formantSemitones),
                      static_cast<double>(d.clarityDb), static_cast<double>(d.tiltDbPerOctave),
                      static_cast<double>(d.spreadSemitones), static_cast<double>(d.wobbleSemitones));
        ui::hint(std::string("How different the two voices sound: 0 is the same, about 5 a young man against an old "
                             "one, 10 a little girl against an old man.") + traits);
    }
}

/// The Render line: a button that changes the chosen recording's raw file with the voice in use, or how
/// far a running Render is, with Stop.
void drawRender(PanelState& state, const HostInfo& host, const Style& s) {
    if (host.rendering) {
        if (ui::button(s, "Stop")) state.requests.stopRender = true;
        ui::hint("Stop the Render. Nothing is saved.");
        ImGui::SameLine();
        const std::string what = "Rendering " + host.renderingWhat;
        ImGui::ProgressBar(host.renderProgress, ImVec2(-1.f, 0.f), what.c_str());
        return;
    }
    const TrackRow* raw = rawRowOf(state.tracks, state.chosenTrack);
    const std::string name = renderName(state);
    ImGui::BeginDisabled(!raw);
    const std::string label = "Render with " + name;
    if (ui::button(s, label.c_str()) && raw) state.requests.render = raw->track;
    ImGui::EndDisabled();
    ui::hint(raw ? "Change this recording's raw file with the voice chosen now, and add the result to the list as "
                   "\u201CRender: " + name + "\u201D. It works out your pitch and level from the whole recording first, "
                   "so it sounds cleaner than the live version. You can keep using the app meanwhile."
                 : std::string("This recording has no raw file to render from."));
}

void drawRecordings(PanelState& state, const HostInfo& host, const Style& s) {
    ui::beginCard(s, "recordings", "Recordings", CardKind::Level, 0.f);
    if (state.tracks.empty()) {
        ImGui::TextDisabled("No recordings yet. Press Record above, then they show up here.");
        if (ui::button(s, "Refresh")) state.requests.rescanTakes = true;
        ui::endCard();
        return;
    }
    const float rows = static_cast<float>(std::min<std::size_t>(state.tracks.size(), 8));
    ImGui::BeginChild("tracks", ImVec2(0, rows * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y),
                      ImGuiChildFlags_FrameStyle);
    std::string lastStamp;
    for (const TrackRow& row : state.tracks) {
        const Track& t = row.track;
        const std::string file = t.file.string();
        const bool chosen = file == state.chosenTrack;
        ImGui::PushID(file.c_str());
        // The Recording's time on its first Track only, so the files of one Recording read as a group.
        const std::string when = t.timestamp == lastStamp ? std::string{} : takeTitle(t.timestamp);
        lastStamp = t.timestamp;
        const float x = ImGui::GetCursorPosX();
        bool tick = state.ticked.count(file) > 0;
        // A checkbox no taller than the text, so the list stays compact.
        // The list is drawn in the frame color, so the box gets an outline to show against it.
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, std::max(1.f, 0.07f * s.px));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const bool flipped = ImGui::Checkbox("##tick", &tick);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (flipped) {
            if (tick) state.ticked.insert(file);
            else state.ticked.erase(file);
        }
        ImGui::SameLine();
        if (ImGui::Selectable(when.empty() ? "##track" : when.c_str(), chosen,
                              ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_SpanAllColumns)) {
            if (!chosen) {
                state.chosenTrack = file;
                state.cursorSeconds = 0.0;
                if (host.playing) state.requests.togglePlay = true;  // stop the one that played
            }
            if (ImGui::IsMouseDoubleClicked(0) && !host.playing) state.requests.togglePlay = true;
        }
        ImGui::SameLine(x + 12.5f * s.px);
        if (t.kind == TrackKind::Raw) ImGui::TextDisabled("%s", trackLabel(t).c_str());
        else ImGui::TextUnformatted(trackLabel(t).c_str());
        ImGui::SameLine(std::max(x + 25.f * s.px, ImGui::GetContentRegionMax().x - 3.f * s.px));
        ImGui::TextDisabled("%s", clockText(row.seconds).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();

    const TrackRow* row = findTrack(state.tracks, state.chosenTrack);
    ImGui::BeginDisabled(!row || !host.hasOutput);
    if (ui::button(s, host.playing ? "\u25A0  Stop" : "\u25B6  Play", host.playing, ImVec2(6.f * s.px, 0))) state.requests.togglePlay = true;
    ImGui::EndDisabled();
    ui::hint(!host.hasOutput ? "There is nothing to play on. Choose headphones or speakers under Sound devices."
                             : "Play the chosen track from the bar's position (Space). Listen is muted while it plays.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!row || host.playing);
    if (ui::litButton("Delete\u2026", row && !host.playing, s.theme.danger, s.theme.onDanger)) state.askDeleteTrack = true;
    ImGui::EndDisabled();
    ui::hint("Delete the chosen track's file. It asks first. The other files of the recording stay.");
    ImGui::SameLine();
    if (ui::button(s, "Refresh")) state.requests.rescanTakes = true;
    ui::hint("Look for recordings again, for example after you moved files in the folder.");
    // Ticks of files that are gone count for nothing.
    std::erase_if(state.ticked, [&](const std::string& f) { return !findTrack(state.tracks, f); });
    const bool allTicked = state.ticked.size() == state.tracks.size();
    if (ui::button(s, allTicked ? "Deselect all" : "Select all")) {
        state.ticked.clear();
        if (!allTicked)
            for (const TrackRow& r : state.tracks) state.ticked.insert(r.track.file.string());
    }
    ui::hint(allTicked ? "Untick every line." : "Tick every line, for Delete selected.");
    ImGui::SameLine();
    ImGui::BeginDisabled(state.ticked.empty() || host.playing);
    const std::string deleteLabel = format("Delete selected (%.0f)\u2026", static_cast<double>(state.ticked.size()));
    if (ui::litButton(deleteLabel.c_str(), !state.ticked.empty() && !host.playing, s.theme.danger, s.theme.onDanger))
        state.askDeleteTicked = true;
    ImGui::EndDisabled();
    ui::hint("Delete the files of every ticked line, and the settings files of ticked Renders. It asks first.");
    drawRender(state, host, s);
    drawDifference(state, host, s);
    const double length = host.playing ? host.playLength : (row ? row->seconds : 0.0);
    const double at = host.playing ? host.playSeconds : state.cursorSeconds;
    float position = static_cast<float>(at);
    const std::string label = clockText(at) + " / " + clockText(length);
    ImGui::SetNextItemWidth(-1.f);
    ImGui::BeginDisabled(!row || length <= 0.0);
    if (ImGui::SliderFloat("##position", &position, 0.f, static_cast<float>(std::max(length, 0.01)), label.c_str())) {
        state.cursorSeconds = position;
        if (host.playing) state.requests.seekTo = position;
    }
    ImGui::EndDisabled();
    ui::hint("Drag to jump to another place.");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Volume");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(8.f * s.px);
    ImGui::SliderFloat("##playbackdb", &state.prefs.playbackDb, -40.f, 12.f, "%+.0f dB");
    ui::hint("How loud recordings play. It doesn't change the files. Ctrl-click to type a number.");
    // The meter's label and bar line up with the Voice meter above, so it gets a line of its own.
    ui::meter(s, "Playing", host.playbackPeak, std::max(6.f * s.px, ImGui::GetContentRegionAvail().x - 16.f * s.px));
    ui::endCard();
}

void drawDeleteTicked(PanelState& state, const Style& s) {
    if (state.askDeleteTicked) ImGui::OpenPopup("Delete selected");
    state.askDeleteTicked = false;
    if (!ImGui::BeginPopupModal("Delete selected", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const std::size_t count = state.ticked.size();
    ImGui::Text("Delete %zu file%s? This can't be undone.", count, count == 1 ? "" : "s");
    if (ui::litButton("Delete", true, s.theme.danger, s.theme.onDanger)) {
        for (const std::string& f : state.ticked)
            if (const TrackRow* row = findTrack(state.tracks, f)) state.requests.deleteTracks.push_back(row->track);
        state.ticked.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::button(s, "Keep them") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void drawDeleteTrack(PanelState& state, const Style& s) {
    if (state.askDeleteTrack) ImGui::OpenPopup("Delete track");
    state.askDeleteTrack = false;
    if (!ImGui::BeginPopupModal("Delete track", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const TrackRow* row = findTrack(state.tracks, state.chosenTrack);
    if (row) ImGui::Text("Delete \u201C%s\u201D from %s?", trackLabel(row->track).c_str(), takeTitle(row->track.timestamp).c_str());
    ImGui::TextUnformatted("This deletes its file and can't be undone. The recording's other files stay.");
    if (ui::litButton("Delete", true, s.theme.danger, s.theme.onDanger)) {
        if (row) state.requests.deleteTrack = row->track;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::button(s, "Keep it") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void drawSettings(PanelState& state, const HostInfo& host, const Style& s) {
    if (state.askSettings) ImGui::OpenPopup("Settings");
    state.askSettings = false;
    ImGui::SetNextWindowSize(ImVec2(30.f * s.px, 0));
    if (!ImGui::BeginPopupModal("Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    UiPrefs& p = state.prefs;
    ImGui::TextDisabled("Microphone, output, buffer and rate are in the Sound devices box.");
    ImGui::Separator();
    ImGui::TextUnformatted("Voice engine");
    ImGui::SameLine();
    if (ui::button(s, "Grains", p.engine == VoiceEngine::Grains)) p.engine = VoiceEngine::Grains;
    ui::hint("Cuts your voice into tiny pieces, one per vibration of the vocal cords, and lays them down at the new "
             "pitch. The most natural for speech. The default.");
    ImGui::SameLine(0, 0);
    if (ui::button(s, "Spectral", p.engine == VoiceEngine::Spectral)) p.engine = VoiceEngine::Spectral;
    ui::hint("Moves the voice in the frequency domain. Smoother on breathy or noisy sound, but it can sound a little "
             "more synthetic.");
    ImGui::Separator();
    ImGui::TextUnformatted("Recordings");
    for (const int bits : kAllowedBits) {
        ImGui::SameLine();
        const char* name = bits == 16 ? "16-bit" : bits == 24 ? "24-bit" : "32-bit float";
        if (ui::button(s, name, p.recordingBits == bits)) p.recordingBits = bits;
    }
    ImGui::TextUnformatted("Folder");
    inputText("##folder", p.recordingDir, 22.f * s.px, defaultRecordingDir().c_str());
    ImGui::SameLine();
    if (ui::button(s, "Default")) p.recordingDir.clear();
    ImGui::Separator();
    if (ui::button(s, "Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void drawSaveAs(PanelState& state, const Style& s) {
    if (state.askSaveAs) {
        const Preset* preset = findPreset(state.presets, state.prefs.presetName);
        state.saveName = uniqueName(state.presets.presets, preset ? preset->name + " (mine)" : "My voice");
        state.saveDescription = preset ? preset->description : "";
        state.saveGroup = preset ? preset->group : PresetGroup::Other;
        ImGui::OpenPopup("Save as");
    }
    state.askSaveAs = false;
    if (!ImGui::BeginPopupModal("Save as", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("Name");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    inputText("##name", state.saveName, 24.f * s.px);
    ImGui::TextUnformatted("Description");
    inputText("##description", state.saveDescription, 24.f * s.px, "What it sounds like");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("List");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(12.f * s.px);
    if (ImGui::BeginCombo("##group", groupTitle(state.saveGroup))) {
        for (const PresetGroup g : kAllGroups)
            if (ImGui::Selectable(groupTitle(g), state.saveGroup == g)) state.saveGroup = g;
        ImGui::EndCombo();
    }
    const Preset* same = findPreset(state.presets, state.saveName);
    if (same && same->origin == PresetOrigin::User) ImGui::TextDisabled("This replaces your preset of that name.");
    if (same && same->origin == PresetOrigin::Factory) ImGui::TextDisabled("Yours will be shown instead of the built-in one.");
    const bool ok = ui::button(s, "Save", true) || ImGui::IsKeyPressed(ImGuiKey_Enter);
    ImGui::SameLine();
    if (ui::button(s, "Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    if (ok) {
        Preset mine{state.saveName, state.saveGroup, state.saveDescription, storedVoice(state.prefs.voice), PresetOrigin::User};
        const Result<std::filesystem::path> r = savePreset(userPresetDir(), mine);
        if (const Error* e = errorOf(r)) {
            say(state, describe(*e));
        } else {
            state.prefs.presetName = mine.name;
            state.prefs.voice = mine.voice;
            state.requests.reloadPresets = true;
            say(state, "Saved \u201C" + mine.name + "\u201D");
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

void drawDelete(PanelState& state, const Style& s) {
    if (state.askDelete) ImGui::OpenPopup("Delete preset");
    state.askDelete = false;
    if (!ImGui::BeginPopupModal("Delete preset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("Delete \u201C%s\u201D? This can't be undone.", state.prefs.presetName.c_str());
    if (ui::litButton("Delete", true, s.theme.danger, s.theme.onDanger)) {
        const Result<std::filesystem::path> r = deletePreset(userPresetDir(), state.prefs.presetName);
        if (const Error* e = errorOf(r)) say(state, describe(*e));
        else say(state, "Deleted \u201C" + state.prefs.presetName + "\u201D");
        state.requests.reloadPresets = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::button(s, "Keep it") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/// Draw one line of the Guide: a paragraph, a bullet or a numbered step.
void drawGuideLine(const std::string& line, const Style& s) {
    const bool bullet = line.rfind("- ", 0) == 0;
    const bool step = line.size() > 2 && std::isdigit(static_cast<unsigned char>(line[0])) && line[1] == '.';
    if (!bullet && !step) {
        ImGui::TextWrapped("%s", line.c_str());
        return;
    }
    // A hanging indent, so wrapped lines start under the text and not under the mark.
    const float indent = 1.2f * s.px;
    ImGui::TextDisabled("%s", bullet ? "•" : line.substr(0, 2).c_str());
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, indent - ImGui::GetItemRectSize().x));
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(line.c_str() + (bullet ? 2 : 3));
    ImGui::PopTextWrapPos();
}

/// The folded Guide: a thin strip with one button that opens it again.
void drawGuideStrip(PanelState& state, const Style& s) {
    const CardColors& c = s.theme.card(CardKind::Note);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.fill);
    ImGui::PushStyleColor(ImGuiCol_Border, c.border);
    ImGui::BeginChild("guidestrip", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.3f * s.px));
    const bool openIt = ui::button(s, "\u00AB", false, ImVec2(-1, 1.6f * s.px));
    ImGui::PopStyleVar();
    if (openIt) state.prefs.showGuide = true;
    ui::hint("Open the Guide");
    const ImVec2 p = ImGui::GetCursorScreenPos();
    // "Guide" written downwards, one letter under the other, so the strip says what it is.
    const char* letters[] = {"G", "u", "i", "d", "e"};
    for (int i = 0; i < 5; ++i)
        ui::textAt(s.bold, ImVec2(p.x, p.y + static_cast<float>(i) * 1.2f * s.px), ImGui::GetContentRegionAvail().x, 0.5f, packColor(c.title), letters[i]);
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void drawGuide(PanelState& state, const Style& s) {
    ui::beginCard(s, "guide", "Guide", CardKind::Note, -1.f);
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, ImGui::GetStyle().FramePadding.y));
    const bool fold = ui::button(s, "\u00BB", false, ImVec2(ImGui::GetFrameHeight(), 0));
    ImGui::PopStyleVar();
    if (fold) state.prefs.showGuide = false;
    ui::hint("Fold the Guide away to a thin strip.");
    ImGui::PushStyleColor(ImGuiCol_Text, s.theme.muted);
    ImGui::TextWrapped("How to use Voice Changer. Click a heading to open or close it.");
    ImGui::PopStyleColor();
    ImGui::BeginChild("guidetext", ImVec2(0, 0), ImGuiChildFlags_None);
    for (const GuideSection& section : guideSections()) {
        ImGui::PushFont(s.bold);
        const bool open = ImGui::CollapsingHeader(section.title.c_str(), section.openAtFirst ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        ImGui::PopFont();
        if (!open) continue;
        ImGui::Indent(0.3f * s.px);
        for (const std::string& line : section.lines) drawGuideLine(line, s);
        ImGui::Unindent(0.3f * s.px);
        ImGui::Spacing();
    }
    ImGui::EndChild();
    ui::endCard();
}

void drawStatus(const PanelState& state, const HostInfo& host) {
    if (!state.message.empty() && ImGui::GetTime() < state.messageUntil) {
        ImGui::TextUnformatted(state.message.c_str());
    } else {
        ImGui::TextDisabled("%s", host.audioStatus.c_str());
    }
}

void handleKeys(PanelState& state) {
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.KeyCtrl || io.WantTextInput) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) state.prefs = withFontChange(state.prefs, 1);
    if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) state.prefs = withFontChange(state.prefs, -1);
    if (ImGui::IsKeyPressed(ImGuiKey_0)) state.prefs.fontSize = UiPrefs::kFontDefault;
    if (ImGui::IsKeyPressed(ImGuiKey_R)) state.requests.toggleRecording = true;
}

/// Space plays and stops the chosen Recording, unless a text field has the keyboard.
void handlePlayKey(PanelState& state) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyCtrl || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !state.chosenTrack.empty()) state.requests.togglePlay = true;
}

}  // namespace

const TrackRow* rawRowOf(const std::vector<TrackRow>& rows, const std::string& chosen) {
    const TrackRow* row = findTrack(rows, chosen);
    if (!row) return nullptr;
    for (const TrackRow& r : rows)
        if (r.track.timestamp == row->track.timestamp && r.track.kind == TrackKind::Raw) return &r;
    return nullptr;
}

std::string renderName(const PanelState& state) {
    const std::string name = state.prefs.presetName.empty() ? "My voice" : state.prefs.presetName;
    return isEdited(state.prefs.voice, findPreset(state.presets, state.prefs.presetName)) ? name + " (edited)" : name;
}

std::string comparisonFile(const PanelState& state) {
    if (state.chosenTrack.empty()) return {};
    if (!state.compareWith.empty() && state.compareWith != state.chosenTrack && findTrack(state.tracks, state.compareWith))
        return state.compareWith;
    const TrackRow* raw = rawRowOf(state.tracks, state.chosenTrack);
    return raw && raw->track.file.string() != state.chosenTrack ? raw->track.file.string() : std::string{};
}

const TrackRow* findTrack(const std::vector<TrackRow>& rows, const std::string& file) {
    for (const TrackRow& r : rows)
        if (r.track.file.string() == file) return &r;
    return nullptr;
}

const Preset* findPreset(const PresetList& list, const std::string& name) {
    for (const Preset& p : list.presets)
        if (p.name == name) return &p;
    return nullptr;
}

VoiceSettings storedVoice(const VoiceSettings& voice) {
    // The same rounding as dumpPreset(), so what is saved and what is in use compare equal.
    const auto r = [](float x) { return std::round(x * 100.f) / 100.f; };
    const VoiceSettings v = clampVoice(voice);
    VoiceSettings out{r(v.pitchHz), r(v.formantScale), r(v.breath), r(v.tremor), r(v.rasp), r(v.warmthDb), r(v.presenceDb), r(v.airDb), r(v.outputDb), {}};
    for (const EffectField& f : kEffectFields) out.fx.*f.member = r(v.fx.*f.member);
    return out;
}

bool isEdited(const VoiceSettings& voice, const Preset* preset) {
    return !preset || !(storedVoice(voice) == storedVoice(preset->voice));
}

UiPrefs withPreset(UiPrefs p, const Preset& preset) {
    p.presetName = preset.name;
    p.voice = preset.voice;
    return p;
}

OwnVoice ownVoiceOf(const UiPrefs& p) { return OwnVoice{p.ownPitchHz, typicalVoice(p.voiceType).formantScale}; }

ChainControl chainControlOf(const PanelState& state) {
    ChainControl c;
    c.voice = state.prefs.voice;
    c.mic = state.prefs.mic;
    c.engine = state.prefs.engine;
    c.own = ownVoiceOf(state.prefs);
    c.learn = state.prefs.learnPitch;
    c.learnReset = state.learnReset;
    c.bypass = state.bypass;
    return c;
}

std::string semitoneText(float ratio) {
    const double semitones = 12.0 * std::log2(static_cast<double>(std::max(ratio, 1e-3f)));
    if (std::fabs(semitones) < 0.05) return "unchanged";
    return format("%+.1f semitones", semitones);
}

std::string clockText(double seconds) {
    const long whole = static_cast<long>(std::max(0.0, seconds));
    char text[32];
    std::snprintf(text, sizeof text, "%ld:%02ld", whole / 60, whole % 60);
    return text;
}

void drawPanel(PanelState& state, const HostInfo& host, const Theme& theme, const Fonts& fonts) {
    const Style s{theme, fonts.px, fonts.bold, fonts.small};
    handleKeys(state);
    handlePlayKey(state);
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(view->WorkPos);
    ImGui::SetNextWindowSize(view->WorkSize);
    ImGui::Begin("Voice Changer", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoSavedSettings);
    drawTopBar(state, s);
    ImGui::Separator();
    const float statusH = ImGui::GetFrameHeightWithSpacing();
    const float listW = std::clamp(17.f * s.px, 12.f * s.px, ImGui::GetContentRegionAvail().x * 0.4f);
    ImGui::BeginChild("left", ImVec2(listW, -statusH), ImGuiChildFlags_None);
    drawPresetList(state, s);
    ImGui::EndChild();
    ImGui::SameLine();
    // The open Guide sits beside the controls when there is room, and takes their place when there isn't.
    // Folded, it is a thin strip at the right.
    const float rest = ImGui::GetContentRegionAvail().x;
    const bool open = state.prefs.showGuide;
    const bool besides = rest >= 52.f * s.px;
    const float guideW = !open ? 2.6f * s.px : besides ? std::min(26.f * s.px, 0.4f * rest) : rest;
    if (!open || besides) {
        const float controlsW = rest - guideW - ImGui::GetStyle().ItemSpacing.x;
        ImGui::BeginChild("right", ImVec2(controlsW, -statusH), ImGuiChildFlags_None);
        drawDevices(state, host, s);
        drawMicrophone(state, host, s);
        drawOwnVoice(state, host, s);
        drawTargetVoice(state, host, s);
        drawListenAndRecord(state, host, s);
        drawRecordings(state, host, s);
        ImGui::EndChild();
        ImGui::SameLine();
    }
    ImGui::BeginChild("guidecolumn", ImVec2(guideW, -statusH), ImGuiChildFlags_None);
    if (open) {
        drawGuide(state, s);
    } else {
        drawGuideStrip(state, s);
    }
    ImGui::EndChild();
    drawStatus(state, host);
    drawSettings(state, host, s);
    drawSaveAs(state, s);
    drawDelete(state, s);
    drawDeleteTrack(state, s);
    drawDeleteTicked(state, s);
    ImGui::End();
}

}  // namespace vc
