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

TEST_CASE("tracks: file names are read back") {
    const auto raw = parseTrack("/m/2026-12-25T140312-raw.wav");
    REQUIRE(raw);
    CHECK(raw->timestamp == "2026-12-25T140312");
    CHECK(raw->kind == TrackKind::Raw);
    CHECK(raw->file == "/m/2026-12-25T140312-raw.wav");
    const auto live = parseTrack("2026-12-25T140312-changed-Late-Night DJ.wav");
    REQUIRE(live);
    CHECK(live->kind == TrackKind::Live);
    CHECK(live->preset == "Late-Night DJ");
    const auto rendered = parseTrack("2026-12-25T140312-rendered-Late-Night DJ.wav");
    REQUIRE(rendered);
    CHECK(rendered->kind == TrackKind::Rendered);
    CHECK(rendered->preset == "Late-Night DJ");
    CHECK(rendered->renderedAt.empty());
    const auto again = parseTrack("2026-12-25T140312-rendered-Late-Night DJ (2026-12-25T160102).wav");
    REQUIRE(again);
    CHECK(again->preset == "Late-Night DJ");
    CHECK(again->renderedAt == "2026-12-25T160102");
    CHECK(parseTrack("2026-12-25T140312-rendered-Odd (name).wav")->preset == "Odd (name)");
    CHECK_FALSE(parseTrack("2026-12-25T140312-changed-.wav"));
    CHECK_FALSE(parseTrack("2026-12-25T140312-rendered-.wav"));
    CHECK_FALSE(parseTrack("2026-12-25T14:03:12-raw.wav"));
    CHECK_FALSE(parseTrack("notes.txt"));
    CHECK_FALSE(parseTrack("2026-12-25T140312-raw.mp3"));
}

TEST_CASE("tracks: newest recording first, then raw, live and renders in the order they were made") {
    const std::vector<std::filesystem::path> files{
        "/m/2026-12-24T090000-raw.wav", "/m/2026-12-25T100000-rendered-Alto (2026-12-25T120000).wav",
        "/m/2026-12-25T100000-changed-Alto.wav", "/m/2026-12-25T100000-rendered-Alto.wav",
        "/m/2026-12-25T100000-raw.wav", "/m/2026-12-25T110000-changed-Tenor.wav", "/m/other.wav"};
    const std::vector<Track> t = sortTracks(files);
    REQUIRE(t.size() == 6);
    CHECK(t[0].timestamp == "2026-12-25T110000");  // a changed file without its raw one still shows
    CHECK(t[1].kind == TrackKind::Raw);
    CHECK(t[2].kind == TrackKind::Live);
    CHECK(t[3].kind == TrackKind::Rendered);
    CHECK(t[3].renderedAt.empty());
    CHECK(t[4].renderedAt == "2026-12-25T120000");
    CHECK(t[5].timestamp == "2026-12-24T090000");
    CHECK(trackLabel(t[1]) == "Raw");
    CHECK(trackLabel(t[2]) == "Live: Alto");
    CHECK(trackLabel(t[3]) == "Render: Alto");
    CHECK(trackLabel(t[4]) == "Render: Alto (12:00:00)");
    CHECK(takeTitle("2026-12-25T140312") == "2026-12-25 14:03:12");
    CHECK(takeTitle("odd") == "odd");
}

TEST_CASE("tracks: scanned from a folder, deleted one file at a time, a Render with its settings") {
    test::TempDir dir;
    const auto s = test::sine(300.f, 8000.f, 0.5f);
    writeSound(dir.path / "2026-12-25T100000-raw.wav", s, 8000);
    writeSound(dir.path / "2026-12-25T100000-changed-Alto.wav", s, 8000);
    writeSound(dir.path / "2026-12-25T100000-rendered-Alto.wav", s, 8000);
    writeTextFile(renderSettingsFile(dir.path / "2026-12-25T100000-rendered-Alto.wav"), "{}");
    writeTextFile(dir.path / "readme.txt", "x");
    std::vector<Track> tracks = scanTracks(dir.path);
    REQUIRE(tracks.size() == 3);
    const Result<WavInfo> info = readWavInfo(tracks[0].file);
    REQUIRE(valueOf(info));
    CHECK(valueOf(info)->seconds() == doctest::Approx(0.5));
    CHECK_FALSE(deleteTrack(tracks[1]));  // the live one
    tracks = scanTracks(dir.path);
    REQUIRE(tracks.size() == 2);
    CHECK(tracks[1].kind == TrackKind::Rendered);
    CHECK_FALSE(deleteTrack(tracks[1]));
    CHECK_FALSE(std::filesystem::exists(dir.path / "2026-12-25T100000-rendered-Alto.json"));
    CHECK(scanTracks(dir.path).size() == 1);
    CHECK(scanTracks(dir.path / "missing").empty());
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

TEST_CASE("player: the volume glides over a block, and the meter shows the level after it") {
    Player p;
    p.play(MonoSound{48000, std::vector<float>(48000, 0.4f)}, 0.0);
    std::vector<float> stereo(512, 0.f);
    p.mix(stereo.data(), 256, 48000.f);
    CHECK(stereo[2 * 255] == doctest::Approx(0.4f));
    CHECK(p.peak() == doctest::Approx(0.4f));
    p.setVolume(0.5f);
    std::fill(stereo.begin(), stereo.end(), 0.f);
    p.mix(stereo.data(), 256, 48000.f);
    CHECK(stereo[0] > 0.39f);                           // starts where it was
    CHECK(stereo[2 * 255] == doctest::Approx(0.2f));    // and ends at the new volume
    for (std::size_t i = 2; i < 512; i += 2) CHECK(stereo[i] <= stereo[i - 2] + 1e-6f);  // no jump up
    std::fill(stereo.begin(), stereo.end(), 0.f);
    for (int i = 0; i < 40; ++i) p.mix(stereo.data(), 256, 48000.f);
    CHECK(p.peak() == doctest::Approx(0.2f).epsilon(0.02));
}
