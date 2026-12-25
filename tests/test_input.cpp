// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "dsp/chain.h"
#include "dsp/input.h"
#include "signals.h"

#include <cmath>

using namespace vc;

namespace {

constexpr float kRate = 48000.f;

/// Run `in` through the Input Filters alone (after the high-pass), in blocks of 256.
std::vector<float> filtered(const std::vector<float>& in, const FilterSettings& f, FilterWork* most = nullptr) {
    FilterState s = makeFilters(kRate);
    std::vector<float> out(in.size());
    for (std::size_t at = 0; at < in.size(); at += 256) {
        const std::size_t n = std::min<std::size_t>(256, in.size() - at);
        prepareFilters(s, f, static_cast<float>(n) / kRate);
        FilterWork work;
        for (std::size_t i = at; i < at + n; ++i) out[i] = filterSample(s, f, highPassSample(s, f, in[i]), work);
        if (most) {
            most->deEssDb = std::max(most->deEssDb, work.deEssDb);
            most->compressorDb = std::max(most->compressorDb, work.compressorDb);
        }
    }
    return out;
}

/// The RMS of the last half of `x`, in dB: where the filters have settled.
float settledDb(const std::vector<float>& x) {
    return 20.f * std::log10(test::rms(std::span<const float>(x).subspan(x.size() / 2)));
}

}  // namespace

TEST_CASE("input filters: all off leave the sound exactly as it was") {
    const auto in = test::sine(300.f, kRate, 0.5f, 0.7f);
    CHECK(filtered(in, filtersOff()) == in);
    // A flat EQ changes nothing either, even switched on.
    FilterSettings eq = filtersOff();
    eq.eqOn = true;
    CHECK(filtered(in, eq) == in);
}

TEST_CASE("input filters: settings are clamped, and not-a-number becomes the default") {
    FilterSettings f;
    f.ratio = 0.f;
    f.highPassHz = 5000.f;
    f.makeupDb = std::nanf("");
    const FilterSettings c = clampFilters(f);
    CHECK(c.ratio == 1.f);
    CHECK(c.highPassHz == 300.f);
    CHECK(c.makeupDb == FilterSettings{}.makeupDb);
}

TEST_CASE("input filters: the high-pass removes rumble and keeps the voice") {
    FilterSettings f = filtersOff();
    f.highPassOn = true;
    f.highPassHz = 100.f;
    CHECK(settledDb(filtered(test::sine(30.f, kRate, 1.f), f)) < settledDb(test::sine(30.f, kRate, 1.f)) - 18.f);
    CHECK(settledDb(filtered(test::sine(1000.f, kRate, 1.f), f)) == doctest::Approx(settledDb(test::sine(1000.f, kRate, 1.f))).epsilon(0.02));
}

TEST_CASE("input filters: each EQ band raises or lowers its own part") {
    FilterSettings f = filtersOff();
    f.eqOn = true;
    f.lowDb = 6.f;
    f.midHz = 2000.f;
    f.midDb = -6.f;
    f.highDb = 6.f;
    const auto gainAt = [&](float hz) { return settledDb(filtered(test::sine(hz, kRate, 0.5f, 0.1f), f)) - settledDb(test::sine(hz, kRate, 0.5f, 0.1f)); };
    CHECK(gainAt(50.f) == doctest::Approx(6.f).epsilon(0.1));
    CHECK(gainAt(2000.f) == doctest::Approx(-6.f).epsilon(0.1));
    CHECK(gainAt(15000.f) == doctest::Approx(6.f).epsilon(0.1));
    CHECK(std::fabs(gainAt(500.f)) < 2.f);
}

TEST_CASE("input filters: the compressor turns loud sound down by its ratio, and makeup gain adds back") {
    FilterSettings f = filtersOff();
    f.compressorOn = true;
    f.thresholdDb = -30.f;
    f.ratio = 4.f;
    f.makeupDb = 0.f;
    const auto loud = test::sine(400.f, kRate, 1.f, 0.5f);  // peaks at -6 dB: 24 dB over
    FilterWork most;
    const auto out = filtered(loud, f, &most);
    // 24 dB over at 4:1 leaves 6 dB over: 18 dB down at the peaks.
    CHECK(settledDb(out) - settledDb(loud) == doctest::Approx(-18.f).epsilon(0.08));
    CHECK(most.compressorDb == doctest::Approx(18.f).epsilon(0.08));
    // Quiet sound, well under the threshold, is left alone.
    const auto quiet = test::sine(400.f, kRate, 1.f, 0.005f);
    CHECK(settledDb(filtered(quiet, f)) == doctest::Approx(settledDb(quiet)).epsilon(0.01));
    f.makeupDb = 10.f;
    CHECK(settledDb(filtered(quiet, f)) - settledDb(quiet) == doctest::Approx(10.f).epsilon(0.02));
    // The knee: half way into it, a quarter of the full slope's change.
    CHECK(compressorCurve(-30.f, -30.f, 4.f) == doctest::Approx(-0.75f * 3.f * 3.f / 12.f));
    CHECK(compressorCurve(-40.f, -30.f, 4.f) == 0.f);
}

TEST_CASE("input filters: the compressor's attack takes effect fast and its release slowly") {
    FilterSettings f = filtersOff();
    f.compressorOn = true;
    f.thresholdDb = -30.f;
    f.ratio = 10.f;
    f.attackMs = 5.f;
    f.releaseMs = 500.f;
    std::vector<float> in = test::sine(400.f, kRate, 0.5f, 0.5f);
    const auto quiet = test::sine(400.f, kRate, 0.5f, 0.02f);
    in.insert(in.end(), quiet.begin(), quiet.end());
    const auto out = filtered(in, f);
    const auto window = [&](std::size_t from) { return test::rms(std::span<const float>(out).subspan(from, 960)) / test::rms(std::span<const float>(in).subspan(from, 960)); };
    CHECK(window(4800) < 0.2f);        // 100 ms into the loud part: well down
    CHECK(window(24000 + 960) < 0.5f);  // 20 ms after it ends: still down, letting go slowly
}

TEST_CASE("input filters: the de-esser turns down a loud \"s\" but not the voice under it") {
    FilterSettings f = filtersOff();
    f.deEssOn = true;
    f.deEssHz = 6500.f;
    f.deEssThresholdDb = -30.f;
    FilterWork most;
    const auto hiss = test::sine(6500.f, kRate, 0.5f, 0.3f);
    CHECK(settledDb(filtered(hiss, f, &most)) < settledDb(hiss) - 6.f);
    CHECK(most.deEssDb > 6.f);
    CHECK(most.deEssDb <= 12.01f);
    const auto voice = test::sine(300.f, kRate, 0.5f, 0.3f);
    CHECK(settledDb(filtered(voice, f)) == doctest::Approx(settledDb(voice)).epsilon(0.01));
}

TEST_CASE("input filters: the Microphone stage's level is what gets recorded, and the Limiter guards it") {
    ChainState s = makeChain(kRate);
    ChainControl c;
    c.learn = false;
    c.mic.autoLevel = false;
    c.mic.gainDb = 24.f;
    c.mic.filters.compressorOn = false;
    const auto in = test::sine(300.f, kRate, 0.5f, 0.3f);
    std::vector<float> out(in.size()), treated;
    float reported = 0.f;
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512) {
        const ChainReport r = runChain(s, c, std::span<const float>(in).subspan(at, 512), std::span<float>(out).subspan(at, 512));
        const auto t = treatedInput(s, 512);
        treated.insert(treated.end(), t.begin(), t.end());
        reported = std::max(reported, r.micPeak);
    }
    float highest = 0.f;
    for (const float x : treated) highest = std::max(highest, std::fabs(x));
    CHECK(highest <= kLimiterCeiling + 1e-3f);
    CHECK(highest > 0.8f);  // loud, as the meter showed
    CHECK(reported == doctest::Approx(highest));
    // With the Limiter off, the same gain goes over.
    ChainState s2 = makeChain(kRate);
    c.mic.filters.limiterOn = false;
    float over = 0.f;
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512) {
        runChain(s2, c, std::span<const float>(in).subspan(at, 512), std::span<float>(out).subspan(at, 512));
        for (const float x : treatedInput(s2, 512)) over = std::max(over, std::fabs(x));
    }
    CHECK(over > 1.f);
}

TEST_CASE("input filters: the defaults bring a faint microphone to a usable recording level") {
    // M's USB microphone gave speech at about -50 dB; with Mic Gain at +12 and the defaults it should record well.
    ChainState s = makeChain(kRate);
    ChainControl c;
    c.learn = false;
    c.mic.gainDb = 12.f;
    const auto in = test::speech(test::Speaker{110.f, 3.f, 1.f, -40.f, 0.f, 4}, kRate);
    std::vector<float> scaled(in.size());
    const float k = 0.003f / std::max(1e-6f, test::rms(in));  // about -50 dB
    for (std::size_t i = 0; i < in.size(); ++i) scaled[i] = in[i] * k;
    std::vector<float> out(in.size()), treated;
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512) {
        runChain(s, c, std::span<const float>(scaled).subspan(at, 512), std::span<float>(out).subspan(at, 512));
        const auto t = treatedInput(s, 512);
        treated.insert(treated.end(), t.begin(), t.end());
    }
    CHECK(settledDb(treated) > -30.f);
}

TEST_CASE("input filters: Auto Level starts where it was last time, within its range") {
    for (const auto& [start, expected] : {std::pair{12.f, 12.f}, std::pair{40.f, kAutoLevelMaxDb}, std::pair{std::nanf(""), 0.f}}) {
        ChainState s = makeChain(kRate);
        ChainControl c;
        c.learn = false;
        c.autoLevelStartDb = start;
        std::vector<float> silence(512, 0.f), out(512);
        const ChainReport r = runChain(s, c, silence, out);
        CHECK(r.autoGainDb == doctest::Approx(expected));  // silence holds it where it started
    }
}
