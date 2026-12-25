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

TEST_CASE("recorder: the file name leads with the timestamp") {
    CHECK(recordingFiles("/music", "2026-12-25T140312").raw == "/music/2026-12-25T140312-raw.wav");
}

TEST_CASE("recorder: records the microphone, every sample") {
    test::TempDir dir;
    Recorder recorder;
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000000");
    REQUIRE_FALSE(recorder.start(files, 48000, 32));
    CHECK(recorder.recording());
    CHECK(recorder.start(files, 48000, 32));  // only one at a time
    const auto raw = test::sine(440.f, 48000.f, 0.5f);
    for (std::size_t at = 0; at < raw.size(); at += 480) recorder.capture(std::span<const float>(raw).subspan(at, 480));
    recorder.stop();
    recorder.capture(std::span<const float>(raw).first(480));  // sees the stop
    recorder.settle();
    CHECK_FALSE(recorder.busy());
    const Result<MonoSound> read = readWav(files.raw);
    REQUIRE(valueOf(read));
    REQUIRE(valueOf(read)->samples.size() == raw.size());
    for (std::size_t i = 0; i < raw.size(); i += 97) CHECK(valueOf(read)->samples[i] == doctest::Approx(raw[i]));
    CHECK(std::distance(std::filesystem::directory_iterator(dir.path), std::filesystem::directory_iterator{}) == 1);
    const auto message = recorder.takeMessage();
    REQUIRE(message);
    CHECK(message->find("Saved") == 0);
}

TEST_CASE("recorder: finishes the files even when the sound stops coming") {
    test::TempDir dir;
    Recorder recorder;
    const RecordingFiles files = recordingFiles(dir.path, "2026-12-25T000001");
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
    const RecordingFiles files = recordingFiles("/proc/no-such-place", "2026-12-25T000002");
    const auto e = recorder.start(files, 48000, 24);
    REQUIRE(e);
    CHECK(e->kind == ErrorKind::Io);
    CHECK_FALSE(recorder.busy());
}
