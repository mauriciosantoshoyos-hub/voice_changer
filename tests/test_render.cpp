// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "presets/preset.h"
#include "doctest.h"
#include "signals.h"
#include "tape/render.h"
#include "tape/render_job.h"
#include "temp_dir.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <thread>

using namespace vc;

namespace {

constexpr float kRate = 48000.f;

void writeSound(const std::filesystem::path& path, const std::vector<float>& samples) {
    Result<WavWriter> w = WavWriter::create(path, 1, static_cast<int>(kRate), 32);
    REQUIRE(valueOf(w));
    REQUIRE(std::get<WavWriter>(w).write(samples));
    REQUIRE(std::get<WavWriter>(w).close());
}

RenderSettings higherVoice() {
    RenderSettings r;
    r.preset = "Test";
    r.voice.pitchHz = 180.f;
    return r;
}

}  // namespace

TEST_CASE("render: the whole-clip pitch follows the voice, without octave errors or flicker") {
    const test::Speaker who{120.f, 3.f, 1.f, -30.f, 0.f, 1};
    const PitchTrack t = analysePitch(test::speech(who, kRate), kRate);
    CHECK(medianPitch(t) == doctest::Approx(120.f).epsilon(0.04));
    std::size_t voiced = 0, flips = 0;
    for (std::size_t i = 0; i < t.hz.size(); ++i) {
        if (t.hz[i] > 0.f) {
            ++voiced;
            CHECK(t.hz[i] < 1.6f * medianPitch(t));
            CHECK(t.hz[i] > 0.625f * medianPitch(t));
        }
        if (i > 0 && (t.hz[i] > 0.f) != (t.hz[i - 1] > 0.f)) ++flips;
    }
    CHECK(static_cast<float>(voiced) > 0.8f * static_cast<float>(t.hz.size()));
    CHECK(flips < 20);  // five vowels: about two changes each, not dozens
    CHECK(pitchAt(t, -1.0) == 0.f);
    CHECK(pitchAt(t, 100.0) == 0.f);
    const std::vector<float> silence(48000, 0.f);
    CHECK(medianPitch(analysePitch(silence, kRate)) == 0.f);
}

TEST_CASE("render: one steady gain brings the clip's speech to Auto Level's target") {
    const auto quiet = test::sine(200.f, kRate, 2.f, 0.01f);  // about -43 dB of power
    const float rmsDb = 20.f * std::log10(test::rms(quiet));
    CHECK(clipGainDb(quiet, kRate) == doctest::Approx(kAutoLevelTargetDb - rmsDb).epsilon(0.02));
    // Pauses don't count: half silence changes nothing.
    std::vector<float> paused(quiet);
    paused.resize(2 * quiet.size(), 0.f);
    CHECK(clipGainDb(paused, kRate) == doctest::Approx(clipGainDb(quiet, kRate)).epsilon(0.02));
    CHECK(clipGainDb(std::vector<float>(48000, 0.f), kRate) == 0.f);
    CHECK(clipGainDb(test::sine(200.f, kRate, 1.f, 0.00001f), kRate) == kMicGainRange.max);
}

TEST_CASE("render: the changed sound lines up with the raw one and hits the target pitch") {
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const MonoSound raw{48000, test::vowel(120.f, formants, kRate, 1.5f)};
    const auto made = renderSound(raw, higherVoice(), [](float) { return true; });
    REQUIRE(valueOf(made));
    const MonoSound& out = valueOf(made)->first;
    CHECK(out.samples.size() == raw.samples.size());
    CHECK(valueOf(made)->second.ownPitchHz == doctest::Approx(120.f).epsilon(0.03));
    const std::span<const float> middle = std::span<const float>(out.samples).subspan(24000, 24000);
    CHECK(test::medianPitch(middle, kRate) == doctest::Approx(180.f).epsilon(0.03));
    CHECK(test::rms(middle) > 0.03f);  // speech brought to about -24 dBFS
    const auto stopped = renderSound(raw, higherVoice(), [](float done) { return done < 0.5f; });
    REQUIRE(errorOf(stopped));
    CHECK(errorOf(stopped)->context == "stopped");
}

TEST_CASE("render: files keep the raw file's timestamp, add the Preset, and never overwrite") {
    const Track raw = *parseTrack("/m/2026-12-25T104617-raw.wav");
    const auto none = [](const std::filesystem::path&) { return false; };
    const auto all = [](const std::filesystem::path&) { return true; };
    CHECK(renderedFile(raw, "Older Man", "2026-12-25T160102", none) == "/m/2026-12-25T104617-rendered-Older Man.wav");
    const std::filesystem::path again = renderedFile(raw, "Older Man", "2026-12-25T160102", all);
    CHECK(again == "/m/2026-12-25T104617-rendered-Older Man (2026-12-25T160102).wav");
    REQUIRE(parseTrack(again));
    CHECK(parseTrack(again)->preset == "Older Man");
    CHECK(parseTrack(again)->renderedAt == "2026-12-25T160102");
    CHECK(renderedFile(raw, "a/b", "2026-12-25T160102", none).filename() == "2026-12-25T104617-rendered-a_b.wav");
    CHECK(parseTrack(renderedFile(raw, "Older Man (edited)", "2026-12-25T160102", none))->preset == "Older Man (edited)");
}

TEST_CASE("render: saves the file and its settings next to the raw one, then a second one beside it") {
    test::TempDir dir;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    writeSound(dir.path / "2026-12-25T104617-raw.wav", test::vowel(120.f, formants, kRate, 1.f));
    const Track raw = *parseTrack(dir.path / "2026-12-25T104617-raw.wav");
    const auto ok = [](float) { return true; };
    const Result<std::filesystem::path> first = renderTrack(raw, higherVoice(), "2026-12-25T160000", 24, ok);
    REQUIRE(valueOf(first));
    CHECK(valueOf(first)->filename() == "2026-12-25T104617-rendered-Test.wav");
    const std::optional<std::string> text = readTextFile(renderSettingsFile(*valueOf(first)));
    REQUIRE(text);
    const nlohmann::json j = nlohmann::json::parse(*text);
    CHECK(j["raw_file"] == "2026-12-25T104617-raw.wav");
    CHECK(j["preset"] == "Test");
    CHECK(j["voice"]["pitch_hz"].get<float>() == doctest::Approx(180.f));
    CHECK(j["own_pitch_hz"].get<float>() == doctest::Approx(120.f).epsilon(0.03));
    CHECK(j.contains("gain_db"));
    const Result<std::filesystem::path> second = renderTrack(raw, higherVoice(), "2026-12-25T160500", 24, ok);
    REQUIRE(valueOf(second));
    CHECK(valueOf(second)->filename() == "2026-12-25T104617-rendered-Test (2026-12-25T160500).wav");
    CHECK(scanTracks(dir.path).size() == 3);
    // A stopped Render leaves nothing behind.
    CHECK(errorOf(renderTrack(raw, higherVoice(), "2026-12-25T161000", 24, [](float) { return false; })));
    CHECK(scanTracks(dir.path).size() == 3);
    CHECK(errorOf(renderTrack(*parseTrack(dir.path / "2026-12-24T000000-raw.wav"), higherVoice(), "x", 24, ok)));
}

TEST_CASE("render: a job runs on its own thread and hands back the file") {
    test::TempDir dir;
    writeSound(dir.path / "2026-12-25T104617-raw.wav", test::sine(150.f, kRate, 0.5f));
    RenderJob job(*parseTrack(dir.path / "2026-12-25T104617-raw.wav"), higherVoice(), "2026-12-25T160000", 16);
    for (int i = 0; i < 500 && !job.done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE(job.done());
    CHECK(job.progress() == 1.f);
    const auto files = job.finish();
    REQUIRE(files.size() == 1);
    REQUIRE(valueOf(files[0]));
    CHECK(std::filesystem::exists(*valueOf(files[0])));
}

TEST_CASE("render: a batch makes one file per voice on several threads, and stops when asked") {
    test::TempDir dir;
    writeSound(dir.path / "2026-12-25T104617-raw.wav", test::sine(150.f, kRate, 0.5f));
    const Track raw = *parseTrack(dir.path / "2026-12-25T104617-raw.wav");
    std::vector<RenderItem> items;
    for (const char* name : {"Alto", "Ogre", "Classic Robot", "Tenor", "Siren"}) {
        RenderSettings s = higherVoice();
        s.preset = name;
        items.push_back({raw, s});
    }
    RenderJob job(items, "2026-12-25T160000", 16, 3);
    CHECK(job.total() == 5);
    for (int i = 0; i < 1000 && !job.done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE(job.done());
    CHECK(job.progress() == doctest::Approx(1.f));
    const auto files = job.finish();
    REQUIRE(files.size() == 5);
    for (std::size_t i = 0; i < files.size(); ++i) {
        REQUIRE(valueOf(files[i]));
        CHECK(valueOf(files[i])->filename().string() == "2026-12-25T104617-rendered-" + items[i].settings.preset + ".wav");
    }
    // Stopped at once: nothing more is saved, and every item says it was stopped or finished.
    std::vector<RenderItem> many(20, items[0]);
    RenderJob stopped(many, "2026-12-25T170000", 16, 1);
    stopped.stop();
    for (int i = 0; i < 1000 && !stopped.done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE(stopped.done());
    int stops = 0;
    for (const auto& r : stopped.finish()) stops += errorOf(r) && errorOf(r)->context == "stopped";
    CHECK(stops >= 19);
}

TEST_CASE("render: a batch leaves two cores free, uses at least one and at most four") {
    CHECK(renderWorkers(1) == 1);
    CHECK(renderWorkers(2) == 1);
    CHECK(renderWorkers(4) == 2);
    CHECK(renderWorkers(16) == 4);
}

TEST_CASE("render: every Factory Preset keeps the length, never clips and never chops a faint voice") {
    // A faint speaker, as M's microphone gives: about -45 dBFS. Every Preset must come out whole, the same
    // length, under full scale, and without the voice breaking into bursts (the first bit crush did).
    std::vector<float> raw = test::speech(test::Speaker{111.f, 3.f, 1.f, -35.f, 0.f, 6}, kRate);
    const float k = 0.0056f / test::rms(raw);
    for (float& x : raw) x *= k;
    std::vector<float> lead(static_cast<std::size_t>(0.5f * kRate), 0.f);  // a pause first, as in a real take
    raw.insert(raw.begin(), lead.begin(), lead.end());
    const MonoSound sound{static_cast<int>(kRate), raw};
    const PresetList list = loadPresets(VC_SOURCE_PRESET_DIR, {});
    REQUIRE(list.presets.size() == 120);
    const std::size_t frame = static_cast<std::size_t>(0.005f * kRate);
    for (const Preset& p : list.presets) {
        CAPTURE(p.name);
        RenderSettings settings;
        settings.preset = p.name;
        settings.voice = p.voice;
        const auto made = renderSound(sound, settings, [](float) { return true; });
        REQUIRE(valueOf(made));
        const std::vector<float>& out = valueOf(made)->first.samples;
        CHECK(out.size() == raw.size());
        float peak = 0.f;
        for (const float x : out) peak = std::max(peak, std::fabs(x));
        CHECK(peak < 0.98f);
        // Chops: a 5 ms frame more than 30 dB under both of its neighbours 10 ms away, during the speech.
        int chops = 0;
        const auto level = [&](std::size_t at) { return test::rms(std::span<const float>(out).subspan(at, frame)) + 1e-9f; };
        for (std::size_t at = lead.size() + 4 * frame; at + 6 * frame < out.size() - static_cast<std::size_t>(0.3f * kRate); at += frame) {
            const float here = level(at), before = level(at - 2 * frame), after = level(at + 2 * frame);
            chops += here < 0.03f * before && here < 0.03f * after;
        }
        CHECK(chops == 0);
    }
}
