// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "dsp/effects.h"
#include "signals.h"

using namespace vc;

namespace {

constexpr float kRate = 48000.f;

/// Run `in` through the Effects in blocks of 256.
std::vector<float> effected(const std::vector<float>& in, const EffectSettings& e, float carrierHz = 120.f) {
    EffectsState s = makeEffects(kRate);
    std::vector<float> out = in;
    for (std::size_t at = 0; at < out.size(); at += 256)
        runEffects(s, clampEffects(e), carrierHz, std::span<float>(out).subspan(at, std::min<std::size_t>(256, out.size() - at)));
    return out;
}

/// How much of `x` lies within 3 Hz of `hz`, against all of it.
float shareAt(const std::vector<float>& x, float hz) {
    double re = 0.0, im = 0.0, all = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double w = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / kRate;
        re += x[i] * std::cos(w);
        im += x[i] * std::sin(w);
        all += static_cast<double>(x[i]) * x[i];
    }
    return static_cast<float>((re * re + im * im) * 2.0 / static_cast<double>(x.size()) / (all + 1e-30));
}

}  // namespace

TEST_CASE("effects: off changes nothing, and settings are clamped") {
    const auto in = test::sine(300.f, kRate, 0.1f);
    CHECK(effected(in, {}) == in);
    CHECK_FALSE(anyEffect({}));
    EffectSettings wild;
    wild.ringHz = 99999.f;
    wild.crushBits = 1.f;
    wild.crushRateHz = 10.f;
    wild.metalHz = 5.f;
    wild.reverb = std::nanf("");
    const EffectSettings c = clampEffects(wild);
    CHECK(c.ringHz == 2000.f);
    CHECK(c.crushBits == 2.f);
    CHECK(c.crushRateHz == 500.f);
    CHECK(c.metalHz == 40.f);
    CHECK(c.reverb == 0.f);
}

TEST_CASE("effects: the ring modulator moves a tone to its sum and difference") {
    EffectSettings e;
    e.ringHz = 100.f;
    e.ringMix = 1.f;
    const auto out = effected(test::sine(500.f, kRate, 1.f), e);
    CHECK(shareAt(out, 400.f) + shareAt(out, 600.f) > 0.9f);
    CHECK(shareAt(out, 500.f) < 0.05f);
}

TEST_CASE("effects: crushing keeps only so many levels at any loudness, and holds samples") {
    EffectSettings bits;
    bits.crushBits = 3.f;
    // The steps are set against the recent peak, so it works the same loud or quiet.
    for (const float level : {0.9f, 0.01f}) {
        CAPTURE(level);
        const auto in = test::sine(300.f, kRate, 0.2f, level);
        const auto a = effected(in, bits);
        std::vector<float> diff(a.size());
        for (std::size_t i = 0; i < a.size(); ++i) diff[i] = a[i] - in[i];
        CHECK(test::rms(diff) > 0.1f * test::rms(in));  // clearly coarser
        // A quiet voice is crushed, not silenced (the first version rounded it to nothing).
        CHECK(test::rms(a) > 0.6f * test::rms(in));
    }
    EffectSettings rate;
    rate.crushRateHz = 4800.f;
    const auto b = effected(test::sine(300.f, kRate, 0.1f), rate);
    int changes = 0;
    for (std::size_t i = 1; i < b.size(); ++i) changes += b[i] != b[i - 1];
    CHECK(changes <= static_cast<int>(b.size() / 10) + 2);
}

TEST_CASE("effects: the vocoder buzzes at the carrier, whatever pitch went in") {
    EffectSettings e;
    e.vocoder = 1.f;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto out = effected(test::vowel(110.f, formants, kRate, 1.f), e, 170.f);
    CHECK(test::medianPitch(std::span<const float>(out).subspan(12000), kRate) == doctest::Approx(170.f).epsilon(0.05));
    CHECK(test::rms(out) > 0.02f);
}

TEST_CASE("effects: metal rings on, reverb leaves a tail, drive and growl change the sound but not its level much") {
    std::vector<float> click(48000, 0.f);
    click[100] = 1.f;
    EffectSettings metal;
    metal.metalHz = 200.f;
    metal.metal = 1.f;
    EffectSettings room;
    room.reverb = 1.f;
    const auto m = effected(click, metal), r = effected(click, room);
    CHECK(test::rms(std::span<const float>(m).subspan(4800, 4800)) > 1e-3f);  // still ringing 100 ms later
    CHECK(test::rms(std::span<const float>(r).subspan(9600, 4800)) > 1e-3f);  // and a tail 200 ms later
    const auto tone = test::sine(150.f, kRate, 0.5f, 0.3f);
    for (const auto setting : {&EffectSettings::drive, &EffectSettings::growl}) {
        EffectSettings e;
        e.*setting = 1.f;
        const auto out = effected(tone, e);
        CHECK(out != tone);
        CHECK(test::rms(out) == doctest::Approx(test::rms(tone)).epsilon(0.6));
    }
}

TEST_CASE("effects: a change of Preset glides, and a frequency that switches on doesn't sweep") {
    EffectSettings a, b;
    b.reverb = 1.f;
    b.ringHz = 300.f;
    const EffectSettings half = glideEffects(a, b, 0.5f);
    CHECK(half.reverb == doctest::Approx(0.5f));
    CHECK(half.ringHz == 300.f);
}
