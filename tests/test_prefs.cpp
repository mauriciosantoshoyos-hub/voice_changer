// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/prefs.h"
#include "doctest.h"

using namespace vc;

TEST_CASE("prefs: survive being written and read") {
    UiPrefs p;
    p.fontSize = 20;
    p.dark = false;
    p.inputDevice = "USB Mic";
    p.voiceType = VoiceType::Higher;
    p.learnPitch = false;
    p.ownPitchHz = 199.f;
    p.monitor = true;
    p.monitorDb = -6.f;
    p.playbackDb = -9.f;
    p.voice.fx.metalHz = 300.f;
    p.voice.fx.metal = 0.5f;
    p.voice.tremor = 0.25f;
    p.recordingBits = 16;
    p.presetName = "Narrator";
    p.voice.pitchHz = 98.f;
    p.seenHeadphoneHint = true;
    p.showGuide = false;
    p.showFilters = true;
    p.autoLevelDb = 14.f;
    p.pickedVoices = {"Ogre", "Alto", "Classic Robot"};
    p.mic.gainDb = 12.f;
    p.mic.autoLevel = false;
    p.mic.gateDb = -50.f;
    p.mic.filters.compressorOn = false;
    p.mic.filters.ratio = 6.f;
    p.mic.filters.highPassHz = 120.f;
    p.mic.filters.midDb = -3.f;
    p.engine = VoiceEngine::Spectral;
    CHECK(parseUiPrefs(dumpUiPrefs(p)) == p);
}

TEST_CASE("prefs: bad values are put in range, and junk gives defaults") {
    UiPrefs p = parseUiPrefs(R"({"font_size": 400, "sample_rate": 12345, "buffer_size": 300, "recording_bits": 20,
                                 "own_pitch_hz": -4, "voice": {"pitch_hz": 5}})");
    CHECK(p.fontSize == UiPrefs::kFontMax);
    CHECK(p.sampleRate == 48000);
    CHECK(p.bufferSize == 512);
    CHECK(p.recordingBits == 24);
    CHECK(p.ownPitchHz == kPitchRange.min);
    CHECK(p.voice.pitchHz == kPitchRange.min);
    CHECK(parseUiPrefs("[1, 2]") == UiPrefs{});
    CHECK(parseUiPrefs("") == UiPrefs{});
}

TEST_CASE("prefs: the font changes a point at a time, within limits") {
    UiPrefs p;
    CHECK(withFontChange(p, 1).fontSize == UiPrefs::kFontDefault + 1);
    p.fontSize = UiPrefs::kFontMin;
    CHECK(withFontChange(p, -1).fontSize == UiPrefs::kFontMin);
}

TEST_CASE("prefs: a missing own pitch starts from the voice type") {
    CHECK(parseUiPrefs(R"({"own_voice": "higher"})").ownPitchHz == 210.f);
}

TEST_CASE("prefs: a missing preset name means the default one, an empty one means none") {
    CHECK(parseUiPrefs("{}").presetName == "Everyday Man");
    CHECK(parseUiPrefs(R"({"preset": ""})").presetName.empty());
}

TEST_CASE("prefs: the old 256-sample default moves to 512, and a chosen size stays") {
    CHECK(UiPrefs{}.bufferSize == 512);
    CHECK(parseUiPrefs(R"({"version": 1, "buffer_size": 256})").bufferSize == 512);
    CHECK(parseUiPrefs(R"({"version": 1, "buffer_size": 1024})").bufferSize == 1024);
    CHECK(parseUiPrefs(R"({"version": 2, "buffer_size": 256})").bufferSize == 256);
    UiPrefs p;
    p.bufferSize = 256;
    CHECK(parseUiPrefs(dumpUiPrefs(p)).bufferSize == 256);
}
