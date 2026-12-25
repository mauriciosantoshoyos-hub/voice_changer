// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/chain.h"

#include "dsp/pitch.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// Speech quieter than this, after Mic Gain, is taken for silence: Auto Level leaves its setting alone.
constexpr float kSpeechFloorDb = -55.f;
/// How long Learn My Pitch remembers what it heard: long enough to know a voice, short enough to follow a new one.
constexpr float kLearnMemorySeconds = 30.f;

float follow(float from, float to, float k) { return from + (to - from) * k; }
float coefficient(float seconds, float rate) { return 1.f - std::exp(-1.f / (seconds * rate)); }

/// Move the shift settings towards `target` a little each block, so changing Presets glides.
ShiftControl glide(const ShiftControl& from, const ShiftControl& target, float k) {
    ShiftControl c = target;
    c.pitchRatio = std::exp2(follow(std::log2(from.pitchRatio), std::log2(target.pitchRatio), k));
    c.formantRatio = std::exp2(follow(std::log2(from.formantRatio), std::log2(target.formantRatio), k));
    c.breath = follow(from.breath, target.breath, k);
    c.tremor = follow(from.tremor, target.tremor, k);
    c.rasp = follow(from.rasp, target.rasp, k);
    c.robot = follow(from.robot, target.robot, k);
    c.growl = follow(from.growl, target.growl, k);
    return c;
}

/// Move the tone settings and level a little towards `target`.
VoiceSettings glideTone(const VoiceSettings& from, const VoiceSettings& target, float k) {
    VoiceSettings v = target;
    v.warmthDb = follow(from.warmthDb, target.warmthDb, k);
    v.presenceDb = follow(from.presenceDb, target.presenceDb, k);
    v.airDb = follow(from.airDb, target.airDb, k);
    v.outputDb = follow(from.outputDb, target.outputDb, k);
    v.fx = glideEffects(from.fx, target.fx, k);
    return v;
}

/// Work the tone filters' coefficients out again, but only for the settings that moved since last time.
void refreshCoefficients(ChainState& s) {
    constexpr float kStepDb = 0.01f;  // finer than anyone hears
    if (std::fabs(s.tone.warmthDb - s.coeffsWarmth) > kStepDb) {
        s.warmthCoeffs = lowShelf(200.f, s.tone.warmthDb, s.rate);
        s.coeffsWarmth = s.tone.warmthDb;
    }
    if (std::fabs(s.tone.presenceDb - s.coeffsPresence) > kStepDb) {
        s.presenceCoeffs = peak(3000.f, s.tone.presenceDb, 0.9f, s.rate);
        s.coeffsPresence = s.tone.presenceDb;
    }
    if (std::fabs(s.tone.airDb - s.coeffsAir) > kStepDb) {
        s.airCoeffs = highShelf(6000.f, s.tone.airDb, s.rate);
        s.coeffsAir = s.tone.airDb;
    }
}

/// Learn My Pitch: the Own Pitch is the median of what was heard over the last half minute or so, once
/// half a second of voice has been heard. Until then the starting value stays. See spec: Learn My Pitch.
void learn(ChainState& s, float heardHz, float seconds) {
    s.heardPitches = withPitchReading(s.heardPitches, heardHz, seconds, kLearnMemorySeconds);
    const float median = histogramMedianHz(s.heardPitches, 0.5f);
    if (median > 0.f) s.learnedPitch = std::clamp(median, kMinPitchHz, kMaxPitchHz);
}

/// Run one sample through the look-ahead Limiter and return it, the look-ahead later and turned down if needed.
/// The gain reaches what a peak needs by the time the peak comes out, gliding there over the look-ahead,
/// so nothing passes the ceiling and the gain never steps (which would click). See spec: Microphone.
float limitSample(ChainState& s, float x, float ceiling, float release, float& lowest) {
    const std::size_t n = s.limiterIn.size(), at = s.limiterAt;
    s.limiterIn[at] = x;
    const float delayed = s.limiterIn[(at + 1) % n];  // the oldest: the look-ahead ago
    const float a = std::fabs(x);
    s.limiterNeeded[at] = a > ceiling ? ceiling / a : 1.f;
    const float held = *std::min_element(s.limiterNeeded.begin(), s.limiterNeeded.end());
    s.limiterGain = held < s.limiterGain ? held : follow(s.limiterGain, held, release);
    s.limiterReleased[at] = s.limiterGain;
    float sum = 0.f;
    for (const float g : s.limiterReleased) sum += g;
    const float gain = std::min(1.f, sum / static_cast<float>(n));
    s.limiterAt = (at + 1) % n;
    lowest = std::min(lowest, gain);
    return delayed * gain;
}

/// The Microphone stage on one block, in place: high-pass, Mic Gain and Auto Level, Gate, the Input Filters
/// and the Limiter last, so nothing before it can make the recording distort. Fills the microphone part of
/// `report`. See spec: Microphone, Input Filters.
void treatMic(ChainState& s, const MicSettings& mic, std::span<float> block, ChainReport& report) {
    const float rate = s.rate;
    const float speechK = coefficient(0.3f, rate), limiterRelease = coefficient(0.15f, rate);
    const float gateAttack = coefficient(0.002f, rate), gateRelease = coefficient(0.15f, rate);
    const float gateHoldSamples = 0.1f * rate;
    const float manual = dbToGain(mic.gainDb);
    const float gainGlide = coefficient(0.01f, rate);
    float limiting = 1.f;
    const float seconds = static_cast<float>(block.size()) / rate;
    prepareFilters(s.filters, mic.filters, seconds);
    // With the Limiter off its ceiling is out of reach, so it lets everything through but stays as late.
    const float ceiling = mic.filters.limiterOn ? kLimiterCeiling : 1e6f;
    FilterWork work;
    for (float& x : block) {
        s.micGain = follow(s.micGain, manual, gainGlide);
        const float y = highPassSample(s.filters, mic.filters, x) * s.micGain;
        s.speechLevel = follow(s.speechLevel, y * y, speechK);
        const float leveled = y * dbToGain(s.autoGainDb);
        // Gate: open at once, stay open 100 ms after the level falls, then close gently.
        const float level = std::fabs(leveled);
        s.gateLevel = follow(s.gateLevel, level, level > s.gateLevel ? gateAttack : gateRelease);
        const float target = gateGain(gainToDb(s.gateLevel), mic.gateDb);
        s.gateHold = target >= 1.f ? gateHoldSamples : std::max(0.f, s.gateHold - 1.f);
        const float wanted = s.gateHold > 0.f ? 1.f : target;
        s.gateSmooth = follow(s.gateSmooth, wanted, wanted > s.gateSmooth ? gateAttack * 4.f : gateRelease);
        const float filtered = filterSample(s.filters, mic.filters, leveled * s.gateSmooth, work);
        // A slow release, so the Limiter doesn't pump.
        x = limitSample(s, filtered, ceiling, limiterRelease, limiting);
        report.micPeak = std::max(report.micPeak, std::fabs(x));
    }
    s.autoGainDb = mic.autoLevel ? autoLevelStep(s.autoGainDb, 10.f * std::log10(s.speechLevel + 1e-12f), seconds) : 0.f;
    report.autoGainDb = s.autoGainDb;
    report.limitingDb = -gainToDb(limiting);
    report.gateGain = s.gateSmooth;
    report.deEssDb = work.deEssDb;
    report.compressorDb = work.compressorDb;
}

}  // namespace

MicSettings clampMic(MicSettings m) {
    m.gainDb = std::isfinite(m.gainDb) ? std::clamp(m.gainDb, kMicGainRange.min, kMicGainRange.max) : 0.f;
    m.gateDb = std::isfinite(m.gateDb) ? std::clamp(m.gateDb, kGateRange.min, kGateRange.max) : kGateRange.fallback;
    m.filters = clampFilters(m.filters);
    return m;
}

float autoLevelStep(float currentDb, float levelDb, float seconds) {
    if (levelDb < kSpeechFloorDb) return currentDb;  // silence: keep the setting for the next words
    const float wanted = std::clamp(kAutoLevelTargetDb - levelDb, kAutoLevelMinDb, kAutoLevelMaxDb);
    // 3 dB a second up, 12 dB a second down.
    const float step = wanted > currentDb ? std::min(wanted - currentDb, 3.f * seconds) : std::max(wanted - currentDb, -12.f * seconds);
    return std::clamp(currentDb + step, kAutoLevelMinDb, kAutoLevelMaxDb);
}

ChainState makeChain(float rate) {
    ChainState s;
    s.rate = rate;
    s.filters = makeFilters(rate);
    const std::size_t look = static_cast<std::size_t>(std::lround(kLimiterLookaheadSeconds * rate)) + 1;
    s.limiterIn.assign(look, 0.f);
    s.limiterNeeded.assign(look, 1.f);
    s.limiterReleased.assign(look, 1.f);
    s.shifter = makeShifter(rate);
    s.spectral = makeSpectral(rate);
    s.effects = makeEffects(rate);
    s.delay.assign(static_cast<std::size_t>(std::max(1, shifterLatency(s.shifter) - spectralLatency(s.spectral))), 0.f);
    s.spectralOut.assign(kMaxBlock, 0.f);
    s.block.assign(kMaxBlock, 0.f);
    s.shifted.assign(kMaxBlock, 0.f);
    return s;
}

std::span<const float> treatedInput(const ChainState& s, std::size_t n) {
    return std::span<const float>(s.block.data(), std::min(n, s.block.size()));
}

int limiterLatency(const ChainState& s) { return static_cast<int>(s.limiterIn.size()) - 1; }

int chainLatency(const ChainState& s) { return shifterLatency(s.shifter) + limiterLatency(s); }

ChainReport runChain(ChainState& s, const ChainControl& control, std::span<const float> in, std::span<float> out) {
    const std::size_t n = std::min<std::size_t>(in.size(), kMaxBlock);
    ChainReport report;
    if (!s.learnedValid || control.learnReset != s.learnReset || !control.learn) {
        s.learnedPitch = std::clamp(control.own.pitchHz, kMinPitchHz, kMaxPitchHz);
        s.learnReset = control.learnReset;
        s.learnedValid = true;
        s.heardPitches = control.learn ? PitchHistogram{} : s.heardPitches;
    }
    for (std::size_t i = 0; i < n; ++i) {
        report.inputPeak = std::max(report.inputPeak, std::fabs(in[i]));
        s.block[i] = in[i];
    }
    report.clipped = report.inputPeak >= kClipLevel;
    if (!s.autoValid) {
        // Auto Level rises only 3 dB a second, so starting from 0 dB a short Recording of a faint microphone
        // stayed faint (M's 5 s one peaked at -24 dB). It starts where it was last time instead.
        s.autoGainDb = std::isfinite(control.autoLevelStartDb) ? std::clamp(control.autoLevelStartDb, kAutoLevelMinDb, kAutoLevelMaxDb) : 0.f;
        s.autoValid = true;
    }
    const std::span<float> block(s.block.data(), n);
    treatMic(s, clampMic(control.mic), block, report);

    const VoiceSettings voice = clampVoice(control.voice);
    const OwnVoice own{s.learnedPitch, control.own.formantScale};
    ShiftControl target = controlFor(voice, own);
    target.knownPitchHz = control.knownPitchHz;
    const float blockSeconds = static_cast<float>(n) / s.rate;
    s.smoothed = s.smoothedValid ? glide(s.smoothed, target, 1.f - std::exp(-blockSeconds / 0.08f)) : target;
    s.smoothedValid = true;
    // The Shifter runs even while Compare is on, so pitch is still heard and learned.
    const std::span<float> shifted(s.shifted.data(), n);
    runShifter(s.shifter, s.smoothed, block, shifted);
    if (control.engine == VoiceEngine::Spectral) {
        const std::span<float> spectral(s.spectralOut.data(), n);
        runSpectral(s.spectral, s.smoothed, block, spectral);
        for (std::size_t i = 0; i < n; ++i) {
            shifted[i] = s.delay[s.delayAt];
            s.delay[s.delayAt] = spectral[i];
            s.delayAt = (s.delayAt + 1) % s.delay.size();
        }
    }
    report.heardPitchHz = s.shifter.period > 0.f ? s.rate / s.shifter.period : 0.f;
    if (control.learn) learn(s, report.heardPitchHz, blockSeconds);
    report.ownPitchHz = s.learnedPitch;

    const float fromGain = dbToGain(s.toneValid ? s.tone.outputDb : voice.outputDb);
    s.tone = glideTone(s.toneValid ? s.tone : voice, voice, 1.f - std::exp(-blockSeconds / 0.03f));
    s.toneValid = true;
    refreshCoefficients(s);
    const float toGain = dbToGain(s.tone.outputDb);
    const float fade = coefficient(0.01f, s.rate), bypassTarget = control.bypass ? 1.f : 0.f;
    for (std::size_t i = 0; i < n; ++i) {
        const auto a = biquadStep(s.warmthCoeffs, s.warmth, shifted[i]);
        const auto b = biquadStep(s.presenceCoeffs, s.presence, a.y);
        const auto c = biquadStep(s.airCoeffs, s.air, b.y);
        s.warmth = a.next;
        s.presence = b.next;
        s.air = c.next;
        shifted[i] = c.y;
    }
    runEffects(s.effects, s.tone.fx, s.tone.pitchHz, shifted);
    for (std::size_t i = 0; i < n; ++i) {
        const float gain = fromGain + (toGain - fromGain) * static_cast<float>(i + 1) / static_cast<float>(n);
        const float changed = softClip(shifted[i] * gain);
        // Compare crossfades instead of switching, so it doesn't click.
        s.bypassMix = follow(s.bypassMix, bypassTarget, fade);
        out[i] = changed + (block[i] - changed) * s.bypassMix;
        report.outputPeak = std::max(report.outputPeak, std::fabs(out[i]));
    }
    return report;
}

}  // namespace vc
