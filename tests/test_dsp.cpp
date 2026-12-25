// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "dsp/biquad.h"
#include "dsp/chain.h"
#include "dsp/fft.h"
#include "dsp/pitch.h"
#include "dsp/shifter.h"
#include "dsp/voice.h"
#include "signals.h"

#include <array>
#include <cmath>

using namespace vc;

TEST_CASE("fft: forward then inverse gives the input back") {
    const FftPlan plan = makeFftPlan(64);
    std::vector<Complex> data(64);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = Complex(std::sin(0.3f * static_cast<float>(i)), 0.1f * static_cast<float>(i % 5));
    const std::vector<Complex> original = data;
    fftInPlace(plan, data, false);
    fftInPlace(plan, data, true);
    for (std::size_t i = 0; i < data.size(); ++i) CHECK(std::abs(data[i] / 64.f - original[i]) < 1e-4f);
}

TEST_CASE("fft: a cosine lands in its bin") {
    const FftPlan plan = makeFftPlan(256);
    std::vector<Complex> data(256);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = Complex(std::cos(2.f * std::numbers::pi_v<float> * 10.f * static_cast<float>(i) / 256.f), 0.f);
    fftInPlace(plan, data, false);
    CHECK(std::abs(data[10]) == doctest::Approx(128.f).epsilon(0.001));
    CHECK(std::abs(data[11]) < 1e-3f);
}

TEST_CASE("biquad: shelves and bells have the gain asked for") {
    const float rate = 48000.f;
    CHECK(gainToDb(biquadGain(lowShelf(200.f, 6.f, rate), 30.f, rate)) == doctest::Approx(6.f).epsilon(0.05));
    CHECK(gainToDb(biquadGain(lowShelf(200.f, 6.f, rate), 5000.f, rate)) == doctest::Approx(0.f).epsilon(0.05));
    CHECK(gainToDb(biquadGain(highShelf(8000.f, -4.f, rate), 20000.f, rate)) == doctest::Approx(-4.f).epsilon(0.1));
    CHECK(gainToDb(biquadGain(peak(3000.f, 5.f, 0.9f, rate), 3000.f, rate)) == doctest::Approx(5.f).epsilon(0.01));
    CHECK(biquadGain(highPass(70.f, 0.707f, rate), 20.f, rate) < 0.1f);
    CHECK(biquadGain(lowPass(3000.f, 0.707f, rate), 12000.f, rate) < 0.1f);
}

TEST_CASE("pitch: finds a sine and a vowel, and nothing in silence") {
    const float rate = 12000.f;
    std::vector<float> scratch(static_cast<std::size_t>(rate / kMinPitchHz) + 4);
    const auto s = test::sine(147.f, rate, 0.2f);
    const auto p = detectPitch(std::span<const float>(s).first(static_cast<std::size_t>(pitchWindow(rate))), rate, scratch);
    REQUIRE(p);
    CHECK(p->hz == doctest::Approx(147.f).epsilon(0.01));
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto v = test::vowel(110.f, formants, rate, 0.5f);
    CHECK(test::medianPitch(v, rate) == doctest::Approx(110.f).epsilon(0.02));
    const std::vector<float> quiet(1000, 0.f);
    CHECK_FALSE(detectPitch(quiet, rate, scratch));
    CHECK_FALSE(detectPitch(std::span<const float>(s).first(10), rate, scratch));  // too short
}

TEST_CASE("pitch: the Own Pitch is the median of what was heard, so phrase starts and octave errors don't pull it") {
    PitchHistogram h{};
    CHECK(histogramMedianHz(h, 0.5f) == 0.f);  // nothing heard yet
    // A voice around 110 Hz whose phrases start high, with an octave error now and then.
    for (int i = 0; i < 400; ++i) {
        const float hz = i % 10 == 0 ? 220.f : i % 4 == 0 ? 140.f : 108.f + static_cast<float>(i % 5);
        h = withPitchReading(h, hz, 0.005f, 30.f);
    }
    CHECK(histogramMedianHz(h, 0.5f) == doctest::Approx(110.f).epsilon(0.03));
    CHECK(histogramMedianHz(h, 5.f) == 0.f);  // two seconds is not yet five
    // Half a minute of a new voice takes over.
    for (int i = 0; i < 12000; ++i) h = withPitchReading(h, 200.f, 0.005f, 30.f);
    CHECK(histogramMedianHz(h, 0.5f) == doctest::Approx(200.f).epsilon(0.02));
    // No pitch only fades it.
    const PitchHistogram faded = withPitchReading(h, 0.f, 1.f, 30.f);
    CHECK(histogramMedianHz(faded, 0.5f) == doctest::Approx(200.f).epsilon(0.02));
}

TEST_CASE("voice: control follows the Target Voice and the Own Voice") {
    VoiceSettings target;
    target.pitchHz = 210.f;
    target.formantScale = 1.14f;
    const ShiftControl c = controlFor(target, typicalVoice(VoiceType::Lower));
    CHECK(c.pitchRatio == doctest::Approx(1.75f));
    CHECK(c.formantRatio == doctest::Approx(1.14f));
    const ShiftControl same = controlFor(target, typicalVoice(VoiceType::Higher));
    CHECK(same.pitchRatio == doctest::Approx(1.f));
    CHECK(same.formantRatio == doctest::Approx(1.f));
    target.pitchHz = 400.f;
    CHECK(controlFor(target, OwnVoice{100.f, 1.f}).pitchRatio == doctest::Approx(2.f));  // an octave at most
}

TEST_CASE("voice: settings are clamped and NaN falls back") {
    VoiceSettings v;
    v.pitchHz = 9000.f;
    v.breath = std::nanf("");
    v.warmthDb = -500.f;
    const VoiceSettings c = clampVoice(v);
    CHECK(c.pitchHz == kPitchRange.max);
    CHECK(c.breath == kBreathRange.fallback);
    CHECK(c.warmthDb == kToneRange.min);
}

TEST_CASE("voice: soft clip never passes ±1 and leaves quiet sound alone") {
    CHECK(softClip(0.5f) == 0.5f);
    CHECK(softClip(-0.79f) == -0.79f);
    for (float x = -20.f; x <= 20.f; x += 0.37f) CHECK(std::fabs(softClip(x)) <= 1.f);
    CHECK(softClip(std::nanf("")) == 0.f);
    CHECK(softClip(3.f) > softClip(1.f));
}

TEST_CASE("voice: the Gate fades quiet sound and is off at its lowest setting") {
    CHECK(gateGain(-30.f, -50.f) == 1.f);
    CHECK(gateGain(-60.f, -50.f) == doctest::Approx(dbToGain(-20.f)));
    CHECK(gateGain(-200.f, -50.f) == doctest::Approx(dbToGain(-40.f)));  // never more than 40 dB down
    CHECK(gateGain(-120.f, kGateRange.min) == 1.f);
}

TEST_CASE("shifter: a ratio of 1 keeps the sound") {
    const float rate = 48000.f;
    const auto in = test::sine(220.f, rate, 1.f, 0.3f);
    const auto out = test::shifted(in, rate, ShiftControl{});
    const std::span<const float> middle(out.data() + 12000, 24000);
    CHECK(test::rms(middle) == doctest::Approx(test::rms(std::span<const float>(in.data() + 12000, 24000))).epsilon(0.1));
    CHECK(test::medianPitch(middle, rate) == doctest::Approx(220.f).epsilon(0.01));
}

TEST_CASE("shifter: pitch moves by the ratio, up and down") {
    const float rate = 48000.f;
    const std::array<float, 4> formants{650.f, 1100.f, 2500.f, 3500.f};
    const auto in = test::vowel(120.f, formants, rate, 1.5f);
    for (const float ratio : {0.75f, 1.5f, 1.75f}) {
        ShiftControl c;
        c.pitchRatio = ratio;
        c.formantRatio = 1.f;
        c.ownPitchHz = 120.f;
        const auto out = test::shifted(in, rate, c);
        CAPTURE(ratio);
        CHECK(test::medianPitch(std::span<const float>(out).subspan(12000, 48000), rate) == doctest::Approx(120.f * ratio).epsilon(0.03));
        CHECK(test::rms(out) > 0.3f * test::rms(in));
        CHECK(test::rms(out) < 3.f * test::rms(in));
    }
}

TEST_CASE("shifter: Formants stay put when only the pitch moves, and move when asked") {
    // The third Formant is measured: it stands alone, so the measurement can't mix it up with a neighbor.
    const float rate = 48000.f;
    const std::array<float, 4> formants{700.f, 1200.f, 2600.f, 3500.f};
    const auto in = test::vowel(120.f, formants, rate, 1.5f);
    const float f3 = test::envelopePeak(in, rate, 2200.f, 3000.f, 120.f);
    CHECK(f3 == doctest::Approx(2600.f).epsilon(0.03));

    ShiftControl keep;
    keep.pitchRatio = 1.6f;
    keep.formantRatio = 1.f;
    keep.ownPitchHz = 120.f;
    const auto kept = test::shifted(in, rate, keep);
    CHECK(test::envelopePeak(kept, rate, 2200.f, 3000.f, 120.f) == doctest::Approx(f3).epsilon(0.04));

    ShiftControl moved = keep;
    moved.formantRatio = 1.2f;
    const auto out = test::shifted(in, rate, moved);
    CHECK(test::envelopePeak(out, rate, 2800.f, 3400.f, 120.f) == doctest::Approx(f3 * 1.2f).epsilon(0.04));

    ShiftControl down = keep;
    down.pitchRatio = 0.7f;
    down.formantRatio = 0.85f;
    const auto low = test::shifted(in, rate, down);
    CHECK(test::envelopePeak(low, rate, 1900.f, 2500.f, 120.f) == doctest::Approx(f3 * 0.85f).epsilon(0.04));
}

TEST_CASE("shifter: silence stays silent and breath adds noise only along a voice") {
    const float rate = 48000.f;
    ShiftControl c;
    c.breath = 1.f;
    const std::vector<float> quiet(48000, 0.f);
    CHECK(test::rms(test::shifted(quiet, rate, c)) == 0.f);
}

TEST_CASE("chain: runs blocks of any size, reports levels and pitch") {
    const float rate = 48000.f;
    ChainState s = makeChain(rate);
    ChainControl c;
    c.voice.pitchHz = 200.f;
    c.own = OwnVoice{120.f, 1.f};
    c.learn = false;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto in = test::vowel(120.f, formants, rate, 1.f);
    std::vector<float> out(in.size());
    ChainReport r;
    for (std::size_t at = 0, len = 1; at < in.size(); at += len, len = len % 700 + 37) {
        len = std::min(len, in.size() - at);
        r = runChain(s, c, std::span<const float>(in.data() + at, len), std::span<float>(out.data() + at, len));
    }
    CHECK(r.heardPitchHz == doctest::Approx(120.f).epsilon(0.03));
    CHECK(r.ownPitchHz == doctest::Approx(120.f).epsilon(0.002));
    for (const float x : out) CHECK(std::fabs(x) <= 1.f);
    CHECK(test::medianPitch(std::span<const float>(out).subspan(12000), rate) == doctest::Approx(200.f).epsilon(0.03));
}

TEST_CASE("chain: learns the Own Pitch while learning is on") {
    const float rate = 48000.f;
    ChainState s = makeChain(rate);
    ChainControl c;
    c.own = OwnVoice{120.f, 1.f};
    c.learn = true;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto in = test::vowel(180.f, formants, rate, 8.f);
    std::vector<float> out(512);
    ChainReport r;
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512)
        r = runChain(s, c, std::span<const float>(in.data() + at, 512), out);
    CHECK(r.ownPitchHz == doctest::Approx(180.f).epsilon(0.08));
    c.learnReset = 1;
    r = runChain(s, c, std::span<const float>(in.data(), 512), out);
    CHECK(r.ownPitchHz == doctest::Approx(120.f).epsilon(0.02));  // starts over, then hears one block
}

TEST_CASE("chain: Compare passes the microphone through, after its gain, late only by the Limiter's look-ahead") {
    ChainState s = makeChain(48000.f);
    ChainControl c;
    c.bypass = true;
    c.mic.autoLevel = false;
    c.mic.gateDb = kGateRange.min;
    c.mic.gainDb = 6.f;
    const auto in = test::sine(300.f, 48000.f, 0.08f, 0.2f);  // fits in one block
    std::vector<float> out(in.size());
    runChain(s, c, in, out);
    const std::size_t look = static_cast<std::size_t>(limiterLatency(s));
    CHECK(look == 48);  // 1 ms
    const std::span<const float> tailIn = std::span<const float>(in).subspan(2400, in.size() - 2400 - look);
    const std::span<const float> tailOut = std::span<const float>(out).subspan(2400 + look);
    CHECK(test::rms(tailOut) == doctest::Approx(2.f * test::rms(tailIn)).epsilon(0.06));  // the rumble filter takes a little
    float dot = 0.f;
    for (std::size_t i = 0; i < tailIn.size(); ++i) dot += tailIn[i] * tailOut[i];
    CHECK(dot / (test::rms(tailIn) * test::rms(tailOut) * static_cast<float>(tailIn.size())) > 0.9f);  // in step after the look-ahead
}

TEST_CASE("mic: Auto Level rises slowly, falls fast, and holds in silence") {
    CHECK(autoLevelStep(0.f, -40.f, 1.f) == doctest::Approx(3.f));     // wants +20, rises 3 dB a second
    CHECK(autoLevelStep(10.f, -10.f, 0.5f) == doctest::Approx(4.f));   // wants -10, falls 12 dB a second
    CHECK(autoLevelStep(10.f, -70.f, 1.f) == 10.f);                    // silence
    CHECK(autoLevelStep(23.f, -54.f, 10.f) == kAutoLevelMaxDb);
    CHECK(autoLevelStep(-10.f, 0.f, 10.f) == kAutoLevelMinDb);
}

TEST_CASE("mic: a quiet microphone is brought up, a loud one is limited, and clipping is reported") {
    const float rate = 48000.f;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto voice = test::vowel(120.f, formants, rate, 12.f);
    ChainControl c;
    c.learn = false;
    std::vector<float> quiet(voice.size()), out(512);
    for (std::size_t i = 0; i < voice.size(); ++i) quiet[i] = voice[i] * 0.03f;  // about -36 dB
    ChainState s = makeChain(rate);
    ChainReport r;
    for (std::size_t at = 0; at + 512 <= quiet.size(); at += 512) r = runChain(s, c, std::span<const float>(quiet).subspan(at, 512), out);
    CHECK(r.autoGainDb > 12.f);
    CHECK_FALSE(r.clipped);

    ChainState loud = makeChain(rate);
    c.mic.autoLevel = false;
    c.mic.gainDb = 24.f;
    float highest = 0.f;
    for (std::size_t at = 0; at + 512 <= 48000; at += 512) {
        r = runChain(loud, c, std::span<const float>(voice).subspan(at, 512), out);
        highest = std::max(highest, r.micPeak);
    }
    CHECK(highest <= kLimiterCeiling + 1e-4f);
    CHECK(r.limitingDb > 6.f);

    std::vector<float> hot(512, 1.f);
    CHECK(runChain(loud, c, hot, out).clipped);
}

TEST_CASE("mic: settings are clamped") {
    MicSettings m;
    m.gainDb = 99.f;
    m.gateDb = std::nanf("");
    const MicSettings c = clampMic(m);
    CHECK(c.gainDb == kMicGainRange.max);
    CHECK(c.gateDb == kGateRange.fallback);
}

TEST_CASE("chain: both engines change the pitch, and the delay is the same for both") {
    const float rate = 48000.f;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto in = test::vowel(120.f, formants, rate, 1.5f);
    for (const VoiceEngine engine : {VoiceEngine::Grains, VoiceEngine::Spectral}) {
        ChainState s = makeChain(rate);
        CHECK(chainLatency(s) == static_cast<int>(std::lround(0.045f * rate) + std::lround(kLimiterLookaheadSeconds * rate)));
        ChainControl c;
        c.engine = engine;
        c.voice.pitchHz = 180.f;
        c.own = OwnVoice{120.f, 1.f};
        c.learn = false;
        std::vector<float> out(in.size());
        for (std::size_t at = 0; at + 256 <= in.size(); at += 256)
            runChain(s, c, std::span<const float>(in).subspan(at, 256), std::span<float>(out).subspan(at, 256));
        CAPTURE(static_cast<int>(engine));
        CHECK(test::medianPitch(std::span<const float>(out).subspan(24000), rate) == doctest::Approx(180.f).epsilon(0.03));
    }
}

TEST_CASE("spectral: pitch and Formants move as asked") {
    const float rate = 48000.f;
    const std::array<float, 4> formants{700.f, 1200.f, 2600.f, 3500.f};
    const auto in = test::vowel(120.f, formants, rate, 1.5f);
    ShiftControl c;
    c.pitchRatio = 1.5f;
    c.formantRatio = 1.2f;
    c.ownPitchHz = 120.f;
    const auto out = test::spectralShifted(in, rate, c);
    CHECK(test::medianPitch(std::span<const float>(out).subspan(12000, 48000), rate) == doctest::Approx(180.f).epsilon(0.03));
    CHECK(test::envelopePeak(out, rate, 2800.f, 3400.f, 120.f) == doctest::Approx(2600.f * 1.2f).epsilon(0.05));
}

TEST_CASE("shifter: marks stay on the same point of each cycle") {
    const auto s = test::sine(100.f, 48000.f, 0.1f);
    // A period is 480 samples. Expecting the next mark 20 samples early, the alignment moves it back.
    CHECK(bestAlignment(s, 600, 600 + 460, 240, 120) == 20);
    CHECK(bestAlignment(s, 600, 600 + 480, 240, 120) == 0);
}

TEST_CASE("shifter: breath and consonants pass at their own level and pace") {
    const float rate = 48000.f;
    std::vector<float> noise(48000);
    uint32_t state = 12345;
    for (float& x : noise) {
        state = state * 1664525u + 1013904223u;
        x = 0.2f * (static_cast<float>(state >> 8) / 8388608.f - 1.f);
    }
    ShiftControl c;
    c.pitchRatio = 1.7f;
    const auto out = test::shifted(noise, rate, c);
    const std::span<const float> middle(out.data() + 6000, 36000);
    CHECK(test::rms(middle) == doctest::Approx(test::rms(std::span<const float>(noise).subspan(6000, 36000))).epsilon(0.2));
}

TEST_CASE("chain: turning a knob glides instead of jumping") {
    const float rate = 48000.f;
    const auto in = test::sine(220.f, rate, 0.4f, 0.3f);
    ChainState s = makeChain(rate);
    ChainControl c;
    c.learn = false;
    c.mic.autoLevel = false;
    std::vector<float> out(in.size());
    float worst = 0.f;
    for (std::size_t at = 0; at + 256 <= in.size(); at += 256) {
        if (at == 9600) {
            c.voice.outputDb = 12.f;  // a sudden 12 dB
            c.voice.warmthDb = 12.f;
        }
        runChain(s, c, std::span<const float>(in).subspan(at, 256), std::span<float>(out).subspan(at, 256));
    }
    for (std::size_t i = 9600 + 2160; i + 1 < out.size(); ++i) worst = std::max(worst, std::fabs(out[i + 1] - out[i]));
    // A 220 Hz sine moves at most 2π·220/48000 of its peak per sample; a jump would be far more.
    CHECK(worst < 0.05f);
}

TEST_CASE("shifter: the Hann table matches the window") {
    const ShifterState s = makeShifter(48000.f);
    REQUIRE(s.hann.size() == 4097);
    CHECK(s.hann.front() == doctest::Approx(0.f));
    CHECK(s.hann[2048] == doctest::Approx(1.f));
    CHECK(s.hann[1024] == doctest::Approx(0.5f));
}

TEST_CASE("mic: the Limiter glides its gain down before a loud syllable, instead of stepping") {
    // A sudden step in gain flattens the start of a loud syllable and is heard as a crunch.
    const float rate = 48000.f;
    ChainState s = makeChain(rate);
    ChainControl c;
    c.bypass = true;  // hear the microphone stage itself
    c.learn = false;
    c.mic.autoLevel = false;
    c.mic.gateDb = kGateRange.min;
    c.mic.filters = filtersOff();  // the Limiter alone, so out / in is its gain
    c.mic.filters.limiterOn = true;
    const auto soft = test::sine(2000.f, rate, 0.2f, 0.1f);
    const auto loud = test::sine(2000.f, rate, 0.2f, 3.f);  // about 10 dB over the ceiling
    std::vector<float> in(soft);
    in.insert(in.end(), loud.begin(), loud.end());
    std::vector<float> out(in.size());
    for (std::size_t at = 0; at + 512 <= in.size(); at += 512) {
        runChain(s, c, std::span<const float>(in).subspan(at, 512), std::span<float>(out).subspan(at, 512));
    }
    const std::size_t look = static_cast<std::size_t>(limiterLatency(s));
    float highest = 0.f, biggestJump = 0.f, before = 1.f;
    std::size_t beforeAt = soft.size() - 2400;
    for (std::size_t i = beforeAt; i + look < out.size() - 512; ++i) {
        highest = std::max(highest, std::fabs(out[i + look]));
        const float x = in[i], amplitude = i < soft.size() ? 0.1f : 3.f;
        if (std::fabs(x) < 0.5f * amplitude) continue;  // read the gain as out / in only near the peaks
        const float gain = out[i + look] / x;
        biggestJump = std::max(biggestJump, std::fabs(gain - before) / static_cast<float>(i - beforeAt));
        before = gain;
        beforeAt = i;
    }
    CHECK(highest <= kLimiterCeiling + 1e-3f);
    CHECK(biggestJump < 0.05f);  // per sample; the old Limiter dropped by about 0.7 at once
}

TEST_CASE("pitch: the Shifter keeps the voice through two missed readings") {
    ShifterState s = makeShifter(48000.f);
    ShiftControl c;
    c.ownPitchHz = 120.f;
    takeShifterReading(s, c, 120.f);
    takeShifterReading(s, c, 0.f);
    takeShifterReading(s, c, 0.f);
    CHECK(s.period == doctest::Approx(400.f));
    takeShifterReading(s, c, 0.f);
    CHECK(s.period == 0.f);
}

namespace {

/// The pitch every 5 ms through `sound`, voiced readings only.
std::vector<float> pitchTrackOf(std::span<const float> sound, float rate) {
    const std::size_t window = static_cast<std::size_t>(pitchWindow(rate));
    std::vector<float> scratch(static_cast<std::size_t>(rate / kMinPitchHz) + 4), out;
    for (std::size_t at = 0; at + window <= sound.size(); at += 240)
        if (const auto p = detectPitch(sound.subspan(at, window), rate, scratch)) out.push_back(p->hz);
    return out;
}

/// How much the pitch moves around its median, in semitones (the spread of the middle 80%).
float pitchWobble(std::span<const float> sound, float rate) {
    std::vector<float> t = pitchTrackOf(sound, rate);
    std::sort(t.begin(), t.end());
    return 12.f * std::log2(t[t.size() * 9 / 10] / t[t.size() / 10]);
}

}  // namespace

TEST_CASE("shifter: Tremor wobbles the pitch, Rasp roughens it, and neither moves the pitch overall") {
    const float rate = 48000.f;
    const std::array<float, 3> formants{700.f, 1200.f, 2600.f};
    const auto in = test::vowel(120.f, formants, rate, 2.f);
    ShiftControl plain;
    plain.ownPitchHz = 120.f;
    ShiftControl shaky = plain, rough = plain;
    shaky.tremor = 1.f;
    rough.rasp = 1.f;
    const auto a = test::shifted(in, rate, plain), b = test::shifted(in, rate, shaky), c = test::shifted(in, rate, rough);
    const auto middle = [](const std::vector<float>& x) { return std::span<const float>(x).subspan(12000, 72000); };
    const float still = pitchWobble(middle(a), rate), wobbly = pitchWobble(middle(b), rate);
    CHECK(still < 0.4f);
    CHECK(wobbly > 2.f * still);
    CHECK(wobbly > 0.6f);  // up to ±0.7 semitone
    CHECK(wobbly < 2.f);
    CHECK(test::medianPitch(middle(b), rate) == doctest::Approx(120.f).epsilon(0.03));
    CHECK(test::medianPitch(middle(c), rate) == doctest::Approx(120.f).epsilon(0.03));
    // Rasp: the waveform no longer repeats from one period to the next.
    const auto unevenness = [](std::span<const float> x) {
        double diff = 0.0, energy = 0.0;
        for (std::size_t i = 400; i < x.size(); ++i) {
            diff += std::pow(static_cast<double>(x[i]) - x[i - 400], 2.0);  // 400 samples: one period at 120 Hz
            energy += static_cast<double>(x[i]) * x[i];
        }
        return diff / energy;
    };
    CHECK(unevenness(middle(c)) > 3.0 * unevenness(middle(a)));
}

TEST_CASE("shifter: Robot holds the pitch at the Target Pitch, whatever the speaker's melody") {
    const float rate = 48000.f;
    const test::Speaker who{120.f, 4.f, 1.f, -40.f, 0.f, 1};
    const auto in = test::speech(who, rate);
    ShiftControl free;
    free.ownPitchHz = 120.f;
    free.targetHz = 150.f;
    free.pitchRatio = 1.25f;
    ShiftControl flat = free;
    flat.robot = 1.f;
    const auto middle = [](const std::vector<float>& x) { return std::span<const float>(x).subspan(24000, x.size() - 48000); };
    const auto a = test::shifted(in, rate, free), b = test::shifted(in, rate, flat);
    CHECK(pitchWobble(middle(a), rate) > 3.f);
    CHECK(pitchWobble(middle(b), rate) < 1.f);
    CHECK(test::medianPitch(middle(b), rate) == doctest::Approx(150.f).epsilon(0.03));
}
