// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/engine.h"
#include "signals.h"
#include "temp_dir.h"

using namespace vc;

TEST_CASE("engine: is silent until monitoring is on, then plays the Changed Voice") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    ChainControl c;
    c.voice.pitchHz = 120.f;
    c.own = OwnVoice{120.f, 1.f};
    c.learn = false;
    engine.setControl(c);
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto mic = test::vowel(120.f, formants, 48000.f, 1.f);
    std::vector<float> stereo(512);
    std::vector<float> heard;
    for (std::size_t at = 0; at + 256 <= mic.size(); at += 256) {
        engine.pushInput(std::span<const float>(mic).subspan(at, 256));
        if (at >= 24000) engine.setMonitor(true, 1.f);
        engine.render(stereo.data(), 256);
        for (int i = 0; i < 256; ++i) {
            CHECK(stereo[static_cast<std::size_t>(2 * i)] == stereo[static_cast<std::size_t>(2 * i + 1)]);
            heard.push_back(stereo[static_cast<std::size_t>(2 * i)]);
        }
    }
    CHECK(test::rms(std::span<const float>(heard).first(20000)) == 0.f);
    CHECK(test::rms(std::span<const float>(heard).subspan(30000)) > 0.05f);
    const EngineMeters m = engine.meters();
    CHECK(m.inputPeak > 0.1f);
    CHECK(m.heardPitchHz == doctest::Approx(120.f).epsilon(0.03));
    CHECK(m.latencyMs > 30.f);
    CHECK(m.latencyMs < 60.f);
}

TEST_CASE("engine: a late microphone gives silence and counts a dropout") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    engine.setMonitor(true, 1.f);
    std::vector<float> stereo(512, 1.f);
    engine.render(stereo.data(), 256);
    for (const float x : stereo) CHECK(x == 0.f);
    const auto s = test::sine(200.f, 48000.f, 0.02f);
    engine.pushInput(s);
    for (int i = 0; i < 5; ++i) engine.render(stereo.data(), 256);  // 960 samples last for three blocks
    CHECK(engine.meters().dropouts == 1);
}

TEST_CASE("engine: keeps the delay short when the microphone runs ahead") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    const auto s = test::sine(200.f, 48000.f, 0.5f);
    engine.pushInput(s);  // half a second waits
    std::vector<float> stereo(512);
    engine.render(stereo.data(), 256);
    // What is left is at most what the next blocks need.
    engine.pushInput(std::span<const float>(s).first(10));
    int blocks = 0;
    for (; blocks < 100 && engine.meters().dropouts == 0; ++blocks) engine.render(stereo.data(), 256);
    CHECK(blocks < 10);
}

TEST_CASE("engine: records without a sound card through pump()") {
    test::TempDir dir;
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000003", "Pump");
    REQUIRE_FALSE(recorder.start(files, 48000, 24));
    const auto s = test::sine(200.f, 48000.f, 0.25f);
    engine.pushInput(s);
    engine.pump();
    recorder.stop();
    engine.pushInput(std::span<const float>(s).first(256));
    engine.pump();
    recorder.settle();
    const Result<MonoSound> r = readWav(files.raw);
    REQUIRE(valueOf(r));
    CHECK(valueOf(r)->samples.size() == s.size());
}

TEST_CASE("engine: microphone sound that can't be taken is counted, not blocked on") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    const std::vector<float> lots(40000, 0.1f);  // more than the queue holds
    engine.pushInput(lots);
    CHECK(engine.meters().overruns == 1);
}

TEST_CASE("engine: Listen fades in over a block instead of switching") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    ChainControl c;
    c.bypass = true;
    c.mic.autoLevel = false;
    c.mic.gateDb = kGateRange.min;
    engine.setControl(c);
    const auto s = test::sine(200.f, 48000.f, 0.2f, 0.5f);
    std::vector<float> stereo(512);
    engine.pushInput(std::span<const float>(s).first(256));
    engine.render(stereo.data(), 256);
    engine.setMonitor(true, 1.f);
    engine.pushInput(std::span<const float>(s).subspan(256, 256));
    engine.render(stereo.data(), 256);
    float start = 0.f, end = 0.f;
    for (int i = 0; i < 8; ++i) start = std::max(start, std::fabs(stereo[static_cast<std::size_t>(2 * i)]));
    for (int i = 192; i < 256; ++i) end = std::max(end, std::fabs(stereo[static_cast<std::size_t>(2 * i)]));
    CHECK(start < 0.02f);  // starts from silence
    CHECK(end > 0.3f);     // and is up by the end of the block
}
