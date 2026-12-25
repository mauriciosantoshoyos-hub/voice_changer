// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysis/voice_meter.h"
#include "doctest.h"
#include "signals.h"

#include <cstdio>

using namespace vc;

namespace {

constexpr float kRate = 48000.f;

/// Return the score between two made-up speakers.
float scoreBetween(const test::Speaker& a, const test::Speaker& b) {
    return compareVoices(profileVoice(test::speech(a, kRate), kRate), profileVoice(test::speech(b, kRate), kRate)).score;
}

// The anchors the meter is calibrated on. See spec: Voice Difference.
const test::Speaker kYoungMan{120.f, 3.5f, 1.0f, -32.f, 0.f, 1};
const test::Speaker kOldMan{105.f, 2.f, 0.96f, -18.f, -4.f, 2};
const test::Speaker kGirl{290.f, 4.5f, 1.38f, -28.f, 2.f, 3};

}  // namespace

TEST_CASE("meter: the same recording scores 0, and another take of the same speaker almost 0") {
    const auto a = test::speech(kYoungMan, kRate);
    const VoiceProfile p = profileVoice(a, kRate);
    REQUIRE(p.voiced);
    CHECK(compareVoices(p, p).score == doctest::Approx(0.f).epsilon(1e-6));
    test::Speaker again = kYoungMan;
    again.seed = 7;
    CHECK(scoreBetween(kYoungMan, again) < 1.f);
}

TEST_CASE("meter: a young man against an old man is about 5, a little girl against an old man about 10") {
    const float men = scoreBetween(kYoungMan, kOldMan), girl = scoreBetween(kGirl, kOldMan);
    MESSAGE("young man / old man ", men, ", girl / old man ", girl);
    CHECK(men > 4.f);
    CHECK(men < 6.f);
    CHECK(girl > 9.f);
    CHECK(girl <= 10.f);
}

TEST_CASE("meter: the score is symmetric and grows with each trait") {
    CHECK(scoreBetween(kYoungMan, kOldMan) == doctest::Approx(scoreBetween(kOldMan, kYoungMan)).epsilon(0.05));
    float last = 0.f;
    for (const float up : {1.f, 3.f, 6.f, 12.f}) {  // semitones
        test::Speaker higher = kYoungMan;
        higher.pitchHz = kYoungMan.pitchHz * std::exp2(up / 12.f);
        const float score = scoreBetween(kYoungMan, higher);
        CHECK(score > last);
        last = score;
    }
    test::Speaker bigger = kYoungMan;
    bigger.formantScale = 1.1f;
    const VoiceDifference d =
        compareVoices(profileVoice(test::speech(kYoungMan, kRate), kRate), profileVoice(test::speech(bigger, kRate), kRate));
    CHECK(d.formantSemitones == doctest::Approx(12.f * std::log2(1.1f)).epsilon(0.25));
    CHECK(d.score > 2.f);
}

TEST_CASE("meter: no voice gives nothing to compare") {
    const std::vector<float> silence(48000, 0.f);
    const VoiceProfile none = profileVoice(silence, kRate);
    CHECK_FALSE(none.voiced);
    const VoiceDifference d = compareVoices(none, profileVoice(test::speech(kYoungMan, kRate), kRate));
    CHECK(d.score == 0.f);
}

TEST_CASE("meter: the score runs from 0 to 10 and rises with the distance") {
    CHECK(scoreForDistance(0.f) == 0.f);
    float last = 0.f;
    for (float d = 0.25f; d < 8.f; d += 0.25f) {
        const float s = scoreForDistance(d);
        CHECK(s > last);
        CHECK(s <= 10.f);
        last = s;
    }
    CHECK(scoreForDistance(0.657f) == doctest::Approx(2.f).epsilon(0.03));
}

TEST_CASE("meter: hears breath as less clarity, Tremor as wobble, and Formants through a pitch change") {
    test::Speaker clean = kYoungMan, breathy = kYoungMan;
    breathy.noiseDb = -10.f;
    const VoiceProfile a = profileVoice(test::speech(clean, kRate), kRate), b = profileVoice(test::speech(breathy, kRate), kRate);
    CHECK(compareVoices(a, b).clarityDb < -2.f);

    const auto voice = test::speech(kYoungMan, kRate);
    ShiftControl steady;
    steady.ownPitchHz = 120.f;
    ShiftControl shaky = steady;
    shaky.tremor = 1.f;
    const VoiceDifference w = compareVoices(profileVoice(test::shifted(voice, kRate, steady), kRate),
                                            profileVoice(test::shifted(voice, kRate, shaky), kRate));
    CHECK(w.wobbleSemitones > 0.15f);

    // Formants measured on a higher voice too: the envelope, not the harmonics, decides.
    ShiftControl up = steady;
    up.pitchRatio = 1.6f;
    ShiftControl upBigger = up;
    upBigger.formantRatio = 1.15f;
    const VoiceDifference f = compareVoices(profileVoice(test::shifted(voice, kRate, up), kRate),
                                            profileVoice(test::shifted(voice, kRate, upBigger), kRate));
    CHECK(f.formantSemitones == doctest::Approx(12.f * std::log2(1.15f)).epsilon(0.3));
}

TEST_CASE("meter: a sound without pitch is still compared by its colour, and counts as all noise") {
    std::vector<float> hiss(96000);
    uint32_t seed = 99u;
    for (float& x : hiss) {
        seed = seed * 1664525u + 1013904223u;
        x = 0.2f * (static_cast<float>(seed >> 8) / 8388608.f - 1.f);
    }
    const VoiceProfile noise = profileVoice(hiss, kRate);
    CHECK(noise.voiced);
    CHECK_FALSE(noise.pitched);
    const VoiceDifference d = compareVoices(profileVoice(test::speech(kYoungMan, kRate), kRate), noise);
    CHECK(d.pitchSemitones == 0.f);
    CHECK(d.clarityDb < -5.f);
    CHECK(d.score > 2.f);
}
