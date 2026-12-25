// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "engine/engine.h"
#include "engine/player.h"
#include "signals.h"
#include "tape/takes.h"
#include "tape/wav.h"
#include "temp_dir.h"

using namespace vc;

namespace {

void writeSound(const std::filesystem::path& path, const std::vector<float>& samples, int rate) {
    Result<WavWriter> w = WavWriter::create(path, 1, rate, 32);
    REQUIRE(valueOf(w));
    REQUIRE(std::get<WavWriter>(w).write(samples));
    REQUIRE(std::get<WavWriter>(w).close());
}

}  // namespace

TEST_CASE("takes: file names are read back") {
    const auto raw = parseTakeFile("2026-12-25T140312-raw.wav");
    REQUIRE(raw);
    CHECK(raw->timestamp == "2026-12-25T140312");
    CHECK(raw->side == TakeSide::Raw);
    const auto changed = parseTakeFile("2026-12-25T140312-changed-Late-Night DJ.wav");
    REQUIRE(changed);
    CHECK(changed->side == TakeSide::Changed);
    CHECK(changed->preset == "Late-Night DJ");
    CHECK_FALSE(parseTakeFile("2026-12-25T140312-changed-.wav"));
    CHECK_FALSE(parseTakeFile("2026-12-25T14:03:12-raw.wav"));
    CHECK_FALSE(parseTakeFile("notes.txt"));
    CHECK_FALSE(parseTakeFile("2026-12-25T140312-raw.mp3"));
}

TEST_CASE("takes: grouped newest first, with missing halves allowed") {
    const std::vector<std::filesystem::path> files{"/m/2026-12-24T090000-raw.wav", "/m/2026-12-25T100000-changed-Alto.wav",
                                                   "/m/2026-12-25T100000-raw.wav", "/m/2026-12-25T110000-changed-Tenor.wav",
                                                   "/m/other.wav"};
    const std::vector<Take> takes = groupTakes(files);
    REQUIRE(takes.size() == 3);
    CHECK(takes[0].timestamp == "2026-12-25T110000");
    CHECK(takes[0].raw.empty());
    CHECK(takeFile(takes[0], TakeSide::Raw) == takes[0].changed);  // the other file when one is missing
    CHECK(takes[1].preset == "Alto");
    CHECK(takes[1].raw == "/m/2026-12-25T100000-raw.wav");
    CHECK(takes[2].changed.empty());
    CHECK(takeTitle("2026-12-25T140312") == "2026-12-25 14:03:12");
    CHECK(takeTitle("odd") == "odd");
}

TEST_CASE("takes: scanned from a folder, deleted both files at once") {
    test::TempDir dir;
    const auto s = test::sine(300.f, 8000.f, 0.5f);
    writeSound(dir.path / "2026-12-25T100000-raw.wav", s, 8000);
    writeSound(dir.path / "2026-12-25T100000-changed-Alto.wav", s, 8000);
    writeTextFile(dir.path / "readme.txt", "x");
    const std::vector<Take> takes = scanTakes(dir.path);
    REQUIRE(takes.size() == 1);
    const Result<WavInfo> info = readWavInfo(takes[0].raw);
    REQUIRE(valueOf(info));
    CHECK(valueOf(info)->seconds() == doctest::Approx(0.5));
    const Result<int> gone = deleteTake(takes[0]);
    REQUIRE(valueOf(gone));
    CHECK(*valueOf(gone) == 2);
    CHECK(scanTakes(dir.path).empty());
    CHECK(scanTakes(dir.path / "missing").empty());
    CHECK(errorOf(readWavInfo(dir.path / "readme.txt"))->kind == ErrorKind::Invalid);
}

TEST_CASE("player: plays a clip to its end, in both channels") {
    Player p;
    p.play(MonoSound{48000, std::vector<float>(1000, 0.25f)}, 0.0);
    CHECK(p.playing());
    CHECK(p.length() == doctest::Approx(1000.0 / 48000.0));
    std::vector<float> stereo(2 * 512, 0.f);
    p.mix(stereo.data(), 512, 48000.f);
    for (const float x : stereo) CHECK(x == doctest::Approx(0.25f));
    std::fill(stereo.begin(), stereo.end(), 0.f);
    p.mix(stereo.data(), 512, 48000.f);
    p.mix(stereo.data(), 512, 48000.f);
    CHECK_FALSE(p.playing());
    CHECK(p.position() == doctest::Approx(p.length()));
}

TEST_CASE("player: seeks, starts where asked, and follows another rate") {
    Player p;
    std::vector<float> ramp(48000);
    for (std::size_t i = 0; i < ramp.size(); ++i) ramp[i] = static_cast<float>(i) / 48000.f;
    p.play(MonoSound{24000, ramp}, 1.0);  // a two-second clip at 24 kHz, from its middle
    std::vector<float> stereo(2 * 4, 0.f);
    p.mix(stereo.data(), 4, 48000.f);
    CHECK(stereo[0] == doctest::Approx(0.5f));
    CHECK(stereo[2] - stereo[0] == doctest::Approx(0.5f / 48000.f));  // half a sample of the clip per output sample
    p.seek(0.5);
    std::fill(stereo.begin(), stereo.end(), 0.f);
    p.mix(stereo.data(), 4, 48000.f);
    CHECK(stereo[0] == doctest::Approx(0.25f));
    p.stop();
    CHECK_FALSE(p.playing());
    std::fill(stereo.begin(), stereo.end(), 0.f);
    p.mix(stereo.data(), 4, 48000.f);
    CHECK(stereo[0] == 0.f);
}

TEST_CASE("player: frees replaced clips only after the audio thread moved on") {
    Player p;
    p.play(MonoSound{48000, std::vector<float>(100, 0.1f)}, 0.0);
    p.play(MonoSound{48000, std::vector<float>(100, 0.2f)}, 0.0);
    std::vector<float> stereo(8, 0.f);
    p.collect(false);  // the first clip may still be in use: kept
    p.mix(stereo.data(), 4, 48000.f);
    p.mix(stereo.data(), 4, 48000.f);
    p.collect(false);
    p.collect(true);
    CHECK(p.playing());
}

TEST_CASE("engine: a playing recording is heard, and Listen is muted meanwhile") {
    Recorder recorder;
    Engine engine(recorder);
    engine.prepare(48000.f, 256);
    engine.setMonitor(true, 1.f);
    engine.player().play(MonoSound{48000, std::vector<float>(48000, 0.3f)}, 0.0);
    const auto mic = test::sine(200.f, 48000.f, 0.1f, 0.5f);
    engine.pushInput(mic);
    std::vector<float> stereo(512, 0.f);
    for (int i = 0; i < 4; ++i) engine.render(stereo.data(), 256);
    for (const float x : stereo) CHECK(x == doctest::Approx(0.3f));
}
