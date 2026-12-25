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
    CHECK(m.latencyMs < 70.f);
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
    engine.pushInput(std::span<const float>(s).first(2048));  // plays, not yet heard, until Compare has faded in
    engine.render(stereo.data(), 256);
    engine.render(stereo.data(), 256);
    engine.setMonitor(true, 1.f);
    engine.pushInput(std::span<const float>(s).subspan(2048, 256));
    engine.render(stereo.data(), 256);
    float start = 0.f, end = 0.f;
    for (int i = 0; i < 8; ++i) start = std::max(start, std::fabs(stereo[static_cast<std::size_t>(2 * i)]));
    for (int i = 192; i < 256; ++i) end = std::max(end, std::fabs(stereo[static_cast<std::size_t>(2 * i)]));
    CHECK(start < 0.02f);  // starts from silence
    CHECK(end > 0.3f);     // and is up by the end of the block
}

namespace {

/// Feed `mic` to the engine the way a Bluetooth headset does: in bursts of 1 to 8 blocks with gaps between,
/// while the sound card asks for one 256-frame block at a time. Return what was heard, left channel.
std::vector<float> renderBursty(Engine& engine, const std::vector<float>& mic) {
    constexpr std::size_t block = 256;
    std::vector<float> stereo(2 * block), heard;
    uint32_t seed = 12345u;
    std::size_t sent = 0, owed = 0;
    for (std::size_t asked = 0; asked < mic.size() + 8 * block; asked += block) {
        owed += block;
        seed = seed * 1664525u + 1013904223u;
        const std::size_t burst = block * (1u + (seed >> 29));  // 1 to 8 blocks
        if (owed >= burst && sent < mic.size()) {               // the headset sends only now and then
            const std::size_t n = std::min(owed, mic.size() - sent);
            engine.pushInput(std::span<const float>(mic).subspan(sent, n));
            sent += n;
            owed = 0;
        }
        engine.render(stereo.data(), static_cast<int>(block));
        for (std::size_t i = 0; i < block; ++i) heard.push_back(stereo[2 * i]);
    }
    return heard;
}

}  // namespace

TEST_CASE("engine: a bursty microphone loses nothing from the Recordings, and Listen never clicks") {
    test::TempDir dir;
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    ChainControl c;
    c.bypass = true;  // the changed sound is the microphone's, so a gap or a click is easy to see
    c.mic.autoLevel = false;
    c.mic.gateDb = kGateRange.min;
    engine.setControl(c);
    engine.setMonitor(true, 1.f);
    const auto mic = test::sine(200.f, 48000.f, 3.f, 0.5f);
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000004", "Bursty");
    REQUIRE_FALSE(recorder.start(files, 48000, 24));
    const std::vector<float> heard = renderBursty(engine, mic);
    recorder.stop();
    engine.pushInput(std::span<const float>(mic).first(256));
    engine.pump();
    recorder.settle();

    // Every microphone sample is in the raw Recording, in order.
    const Result<MonoSound> raw = readWav(files.raw);
    REQUIRE(valueOf(raw));
    const std::vector<float>& got = valueOf(raw)->samples;
    REQUIRE(got.size() == mic.size());
    float worst = 0.f;
    for (std::size_t i = 0; i < got.size(); ++i) worst = std::max(worst, std::fabs(got[i] - mic[i]));
    CHECK(worst < 1e-5f);

    // The changed Recording is just as long, with no silent gap once the sound has started.
    const Result<MonoSound> changed = readWav(files.changed);
    REQUIRE(valueOf(changed));
    const std::vector<float>& ch = valueOf(changed)->samples;
    CHECK(ch.size() + static_cast<std::size_t>(engine.latencySamples()) + 48 >= mic.size());
    std::size_t quietRun = 0, longestQuiet = 0;
    for (std::size_t i = 4800; i + 4800 < ch.size(); ++i) {
        quietRun = std::fabs(ch[i]) < 1e-4f ? quietRun + 1 : 0;
        longestQuiet = std::max(longestQuiet, quietRun);
    }
    CHECK(longestQuiet < 8);  // a 200 Hz sine only crosses zero

    // What is heard pauses at most a few times while the Cushion grows, always with a fade, never a jump.
    float biggestStep = 0.f;
    std::size_t stepAt = 0;
    for (std::size_t i = 1; i < heard.size(); ++i) {
        const float step = std::fabs(heard[i] - heard[i - 1]);
        if (step > biggestStep) stepAt = i;
        biggestStep = std::max(biggestStep, step);
    }
    INFO("biggest step at sample ", stepAt, " ", heard[stepAt - 2], " ", heard[stepAt - 1], " ", heard[stepAt], " ", heard[stepAt + 1]);
    const float sineStep = 2.f * 3.14159265f * 200.f / 48000.f * 0.5f;
    CHECK(biggestStep < 2.f * sineStep);
    CHECK(engine.meters().dropouts <= 3);
    CHECK(engine.meters().cushionMs <= 100.f);
}

TEST_CASE("engine: the Cushion grows after a dropout and the delay stays bounded") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    const float before = engine.meters().cushionMs;
    const auto s = test::sine(200.f, 48000.f, 0.05f);
    std::vector<float> stereo(512);
    engine.pushInput(s);
    for (int i = 0; i < 12; ++i) engine.render(stereo.data(), 256);  // runs dry: one dropout
    CHECK(engine.meters().dropouts == 1);
    CHECK(engine.meters().cushionMs > before);
    for (int i = 0; i < 40; ++i) {  // many more dropouts never make it more than 100 ms
        engine.pushInput(std::span<const float>(s).first(2400));
        for (int k = 0; k < 30; ++k) engine.render(stereo.data(), 256);
    }
    CHECK(engine.meters().cushionMs <= 100.f);
}
