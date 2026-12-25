// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "analysis/waveform.h"
#include "signals.h"
#include "tape/wav.h"
#include "temp_dir.h"

#include <chrono>
#include <thread>

using namespace vc;

TEST_CASE("waveform: each slice holds its loudest sample, and the length is kept") {
    std::vector<float> x(48000, 0.f);
    x[100] = -0.8f;    // in the first slice of 10
    x[30000] = 0.25f;  // in the seventh
    const WaveOverview w = overviewOf(x, 48000.f, 10);
    REQUIRE(w.peaks.size() == 10);
    CHECK(w.peaks[0] == doctest::Approx(0.8f));
    CHECK(w.peaks[6] == doctest::Approx(0.25f));
    CHECK(w.peaks[3] == 0.f);
    CHECK(w.seconds == doctest::Approx(1.0));
    // A short sound gets fewer slices, never empty ones.
    CHECK(overviewOf(std::vector<float>(4, 0.5f), 48000.f, 10).peaks.size() == 4);
    CHECK(overviewOf({}, 48000.f).peaks.empty());
}

TEST_CASE("waveform: drawn at any width, a column shows the loudest slice it covers") {
    WaveOverview w;
    w.peaks = {0.1f, 0.9f, 0.2f, 0.3f};
    CHECK(peakBetween(w, 0.0, 0.5) == doctest::Approx(0.9f));
    CHECK(peakBetween(w, 0.5, 1.0) == doctest::Approx(0.3f));
    CHECK(peakBetween(w, 0.6, 0.61) == doctest::Approx(0.2f));  // narrower than a slice: the one it is in
    CHECK(peakBetween(WaveOverview{}, 0.0, 1.0) == 0.f);
}

TEST_CASE("waveform: the cache reads a file in the background, keeps it, and forgets it when asked") {
    test::TempDir dir;
    const auto file = dir.path / "2026-12-25T000000-raw.wav";
    {
        Result<WavWriter> made = WavWriter::create(file, 1, 48000, 16);
        REQUIRE(std::holds_alternative<WavWriter>(made));
        WavWriter& w = std::get<WavWriter>(made);
        REQUIRE(w.write(test::sine(200.f, 48000.f, 0.5f, 0.5f)));
        REQUIRE(w.close());
    }
    WaveCache cache;
    std::shared_ptr<const WaveOverview> got;
    for (int i = 0; i < 200 && !got; ++i) {
        got = cache.get(file);
        if (!got) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got);
    CHECK(got->readable);
    CHECK(got->seconds == doctest::Approx(0.5));
    CHECK(cache.get(file) == got);  // kept
    cache.forget(file);
    WaveOverview missing;
    for (int i = 0; i < 200; ++i) {
        if (auto w = cache.get(dir.path / "nothing.wav")) {
            missing = *w;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK_FALSE(missing.readable);
}
