// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "signals.h"
#include "tape/recorder.h"
#include "tape/wav.h"
#include "temp_dir.h"

using namespace vc;

TEST_CASE("wav: samples survive a round trip in each format") {
    test::TempDir dir;
    const std::vector<float> s{0.f, 0.5f, -0.5f, 0.25f, -1.f};
    for (const int bits : kAllowedBits) {
        const auto path = dir.path / ("t" + std::to_string(bits) + ".wav");
        Result<WavWriter> w = WavWriter::create(path, 1, 44100, bits);
        REQUIRE(valueOf(w));
        REQUIRE(std::get<WavWriter>(w).write(s));
        REQUIRE(std::get<WavWriter>(w).close());
        const Result<MonoSound> r = readWav(path);
        REQUIRE(valueOf(r));
        CHECK(valueOf(r)->sampleRate == 44100);
        REQUIRE(valueOf(r)->samples.size() == s.size());
        for (std::size_t i = 0; i < s.size(); ++i) CHECK(valueOf(r)->samples[i] == doctest::Approx(s[i]).epsilon(bits == 16 ? 1e-3 : 1e-5));
    }
}

TEST_CASE("wav: never writes over a file, and says what is wrong with bad ones") {
    test::TempDir dir;
    const auto path = dir.path / "taken.wav";
    REQUIRE(writeTextFile(path, "something"));
    CHECK(errorOf(WavWriter::create(path, 1, 48000, 24))->kind == ErrorKind::Exists);
    CHECK(errorOf(readWav(path))->kind == ErrorKind::Invalid);
    CHECK(errorOf(readWav(dir.path / "none.wav"))->kind == ErrorKind::NotFound);
}

TEST_CASE("recorder: file names lead with the timestamp") {
    const RecordingFiles f = recordingFiles("/music", "2026-12-25T140312", "Deep Bass");
    CHECK(f.raw == "/music/2026-12-25T140312-raw.wav");
    CHECK(f.changed == "/music/2026-12-25T140312-changed-Deep Bass.wav");
}

TEST_CASE("recorder: records both files, lined up") {
    test::TempDir dir;
    Recorder recorder;
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000000", "Test");
    REQUIRE_FALSE(recorder.start(files, 48000, 32));
    CHECK(recorder.recording());
    CHECK(recorder.start(files, 48000, 32));  // only one at a time
    // The changed sound is the raw sound, 100 samples late, as if a Shifter had worked on it.
    const int latency = 100;
    const auto raw = test::sine(440.f, 48000.f, 0.5f);
    std::vector<float> changed(raw.size(), 0.f);
    std::copy(raw.begin(), raw.end() - latency, changed.begin() + latency);
    for (std::size_t at = 0; at < raw.size(); at += 480)
        recorder.capture(std::span<const float>(raw).subspan(at, 480), std::span<const float>(changed).subspan(at, 480), latency);
    recorder.stop();
    recorder.capture(std::span<const float>(raw).first(480), std::span<const float>(changed).first(480), latency);  // sees the stop
    recorder.settle();
    CHECK_FALSE(recorder.busy());
    const Result<MonoSound> readRaw = readWav(files.raw), readChanged = readWav(files.changed);
    const MonoSound* a = valueOf(readRaw);
    const MonoSound* b = valueOf(readChanged);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->samples.size() == raw.size());
    CHECK(b->samples.size() == raw.size() - latency);
    for (std::size_t i = 0; i < b->samples.size(); i += 97) CHECK(b->samples[i] == doctest::Approx(a->samples[i]));
    const auto message = recorder.takeMessage();
    REQUIRE(message);
    CHECK(message->find("Saved") == 0);
}

TEST_CASE("recorder: finishes the files even when the sound stops coming") {
    test::TempDir dir;
    Recorder recorder;
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000001", "Quiet");
    REQUIRE_FALSE(recorder.start(files, 48000, 16));
    recorder.stop();
    recorder.settle();  // returns after the timeout
    CHECK(std::filesystem::exists(files.raw));
    const Result<MonoSound> r = readWav(files.raw);
    REQUIRE(valueOf(r));
    CHECK(valueOf(r)->samples.empty());
}

TEST_CASE("recorder: a folder that can't be made is an error, and nothing records") {
    Recorder recorder;
    const RecordingFiles files = recordingFiles("/proc/no-such-place", "2026-12-25T000002", "X");
    const auto e = recorder.start(files, 48000, 24);
    REQUIRE(e);
    CHECK(e->kind == ErrorKind::Io);
    CHECK_FALSE(recorder.busy());
}
