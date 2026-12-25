// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the panel without a window, to catch Dear ImGui's assertions and check the pure helpers.
#include "doctest.h"
#include "gui/app.h"
#include "gui/font_data.h"
#include "gui/guide.h"
#include "imgui.h"
#include "presets/preset.h"

#include <cmath>

using namespace vc;

namespace {

/// A Dear ImGui context with fonts and a display, made and destroyed around one test.
struct Headless {
    Fonts fonts;
    Headless() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1200, 800);
        io.DeltaTime = 1.f / 60.f;
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;
        const FontData regular = interRegular(), bold = interSemiBold();
        io.FontDefault = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(regular.data), static_cast<int>(regular.size), 16.f, &c);
        fonts.bold = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bold.data), static_cast<int>(bold.size), 18.f, &c);
        fonts.small = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(regular.data), static_cast<int>(regular.size), 14.f, &c);
        fonts.px = 16.f;
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    }
    ~Headless() { ImGui::DestroyContext(); }
    Headless(const Headless&) = delete;
    Headless& operator=(const Headless&) = delete;

    void frame(PanelState& state, const HostInfo& host, const Theme& theme) {
        ImGui::NewFrame();
        drawPanel(state, host, theme, fonts);
        ImGui::Render();
    }
};

}  // namespace

TEST_CASE("panel: draws in both themes, with and without presets and devices") {
    Headless h;
    PanelState state;
    state.presets = loadPresets(VC_SOURCE_PRESET_DIR, {});
    HostInfo host;
    host.audioStatus = "48 kHz";
    for (const Track& t : sortTracks({"/m/2026-12-25T100000-raw.wav", "/m/2026-12-25T100000-changed-Alto.wav",
                                      "/m/2026-12-25T100000-rendered-Alto.wav", "/m/2026-12-24T100000-raw.wav"}))
        state.tracks.push_back({t, 12.5});
    state.chosenTrack = "/m/2026-12-25T100000-changed-Alto.wav";
    for (const bool dark : {true, false}) {
        const Theme theme = makeTheme(dark);
        applyStyle(theme, 16.f);
        for (int i = 0; i < 3; ++i) h.frame(state, host, theme);
        host.hasInput = true;
        host.recording = true;
        host.recordSeconds = 65.0;
        state.askSettings = state.askSaveAs = true;
        host.playing = true;
        host.hasOutput = true;
        host.playSeconds = 4.0;
        host.playLength = 12.5;
        for (int i = 0; i < 3; ++i) h.frame(state, host, theme);
        host.rendering = true;
        host.renderProgress = 0.4f;
        host.renderingWhat = "Alto";
        for (int i = 0; i < 2; ++i) h.frame(state, host, theme);
        host.rendering = false;
        state.ticked = {"/m/2026-12-25T100000-raw.wav"};
        state.askDeleteTicked = true;
        host.difference = VoiceDifference{4.2f, -3.f, -1.f, 0.f, 0.f, 0.f, 0.f};
        for (int i = 0; i < 2; ++i) h.frame(state, host, theme);
        host.difference.reset();
        state.presets = {};
        state.askDeleteTrack = true;
        for (int i = 0; i < 2; ++i) h.frame(state, host, theme);
        state.tracks.clear();
        host.playing = false;
        for (int i = 0; i < 2; ++i) h.frame(state, host, theme);
        state.presets = loadPresets(VC_SOURCE_PRESET_DIR, {});
        state.prefs.showGuide = !state.prefs.showGuide;
        state.prefs.showFilters = !state.prefs.showFilters;  // the Input Filters folded and unfolded
    }
    // A robot: the Effects section unfolds and draws.
    const Preset* robot = findPreset(state.presets, "Classic Robot");
    REQUIRE(robot);
    const UiPrefs before = state.prefs;
    state.prefs = withPreset(state.prefs, *robot);
    for (int i = 0; i < 2; ++i) h.frame(state, host, makeTheme(true));
    CHECK(state.prefs.voice == robot->voice);
    state.prefs = before;
    // A narrow window: the Guide takes the controls' place.
    ImGui::GetIO().DisplaySize = ImVec2(700, 600);
    state.prefs.showGuide = true;
    for (int i = 0; i < 2; ++i) h.frame(state, host, makeTheme(true));
    CHECK(state.prefs.voice == UiPrefs{}.voice);  // drawing alone changes nothing
}

TEST_CASE("panel: choosing a preset uses its sound, and edits are noticed") {
    const PresetList list = loadPresets(VC_SOURCE_PRESET_DIR, {});
    const Preset* narrator = findPreset(list, "Narrator");
    REQUIRE(narrator);
    UiPrefs p = withPreset(UiPrefs{}, *narrator);
    CHECK(p.presetName == "Narrator");
    CHECK_FALSE(isEdited(p.voice, narrator));
    p.voice.pitchHz += 0.001f;  // finer than a file stores
    CHECK_FALSE(isEdited(p.voice, narrator));
    p.voice.pitchHz += 1.f;
    CHECK(isEdited(p.voice, narrator));
    CHECK(isEdited(p.voice, nullptr));
    CHECK(findPreset(list, "Nobody") == nullptr);
}

TEST_CASE("panel: the control sent to the audio thread follows the panel") {
    PanelState state;
    state.prefs.voiceType = VoiceType::Higher;
    state.prefs.ownPitchHz = 220.f;
    state.prefs.learnPitch = false;
    state.bypass = true;
    state.learnReset = 3;
    const ChainControl c = chainControlOf(state);
    CHECK(c.own.pitchHz == 220.f);
    CHECK(c.own.formantScale == doctest::Approx(1.14f));
    CHECK_FALSE(c.learn);
    CHECK(c.bypass);
    CHECK(c.learnReset == 3);
}

TEST_CASE("panel: texts") {
    CHECK(semitoneText(2.f) == "+12.0 semitones");
    CHECK(semitoneText(1.f) == "unchanged");
    CHECK(semitoneText(std::exp2(-3.f / 12.f)) == "-3.0 semitones");
    CHECK(clockText(65.4) == "1:05");
    CHECK(clockText(-3.0) == "0:00");
}

TEST_CASE("guide: covers every control and the things beginners trip over") {
    std::string all;
    for (const GuideSection& s : guideSections()) {
        CHECK(!s.title.empty());
        CHECK(!s.lines.empty());
        for (const std::string& line : s.lines) all += line + "\n";
    }
    for (const char* word : {"Pitch:", "Voice size:", "Breath:", "Warmth:", "Presence:", "Air:", "Gate:", "Level:", "Lower or Higher",
                             "Learn my pitch", "Start over", "Find a voice", "Save:", "Save as:", "Revert:", "Delete:", "Record",
                             "raw file", "Render with", "Open folder", "Listen", "Compare", "headphones", "sidetone", "Settings",
                             "A\u2212 and A+", "Light and Dark", "Ctrl R", "Play", "Raw", "Live", "Render", "drag the waveform",
                             "folds it away", "Clip", "Gain:", "Auto level", "Limiter", "Voice engine",
                             "pavucontrol", "Sound devices", "In:", "Out:", "Buffer:", "Rate:", "Volume", "gain knob", "Render with", "Tremor:", "Rasp:", "Delete selected", "Select all", "Difference from", "Render N picked", "Cancel", "Export for tuning", "30 MB", "whole group",
                             "Recorded:", "High-pass:", "EQ:", "De-esser:", "Compressor:", "Threshold", "Ratio", "Attack", "Release", "Makeup",
                             "Robot:", "Vocoder:", "Ring Hz", "Metal Hz", "Bits", "Crush:", "Growl", "Drive:", "Reverb:", "monsters", "robots"}) {
        CAPTURE(word);
        CHECK(all.find(word) != std::string::npos);
    }
    CHECK(guideSections().front().openAtFirst);
}

TEST_CASE("panel: a Render starts from the chosen recording's raw file and is named after the voice in use") {
    PanelState state;
    state.presets = loadPresets(VC_SOURCE_PRESET_DIR, {});
    for (const Track& t : sortTracks({"/m/2026-12-25T100000-raw.wav", "/m/2026-12-25T100000-changed-Alto.wav",
                                      "/m/2026-12-24T100000-changed-Alto.wav"}))
        state.tracks.push_back({t, 12.5});
    state.chosenTrack = "/m/2026-12-25T100000-changed-Alto.wav";
    REQUIRE(rawRowOf(state.tracks, state.chosenTrack));
    CHECK(rawRowOf(state.tracks, state.chosenTrack)->track.file == "/m/2026-12-25T100000-raw.wav");
    CHECK_FALSE(rawRowOf(state.tracks, "/m/2026-12-24T100000-changed-Alto.wav"));  // no raw file to start from
    CHECK_FALSE(rawRowOf(state.tracks, "/m/missing.wav"));
    const Preset* alto = findPreset(state.presets, "Alto");
    REQUIRE(alto);
    state.prefs = withPreset(state.prefs, *alto);
    CHECK(renderName(state) == "Alto");
    state.prefs.voice.breath += 0.2f;
    CHECK(renderName(state) == "Alto (edited)");
}
