// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/chain.h"

#include "dsp/pitch.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

/// Seconds of speech after which the Own Pitch has moved most of the way to a new speaker.
constexpr float kLearnSeconds = 4.f;

float follow(float from, float to, float k) { return from + (to - from) * k; }

/// Move the shift settings towards `target` a little each block, so changing Presets glides.
ShiftControl glide(const ShiftControl& from, const ShiftControl& target, float k) {
    ShiftControl c = target;
    c.pitchRatio = std::exp2(follow(std::log2(from.pitchRatio), std::log2(target.pitchRatio), k));
    c.formantRatio = std::exp2(follow(std::log2(from.formantRatio), std::log2(target.formantRatio), k));
    c.breath = follow(from.breath, target.breath, k);
    return c;
}

/// Feed one input sample to the pitch detector; detect every few milliseconds.
void listen(ChainState& s, float x) {
    const auto f1 = biquadStep(s.antiAlias, s.antiAlias1, x);
    const auto f2 = biquadStep(s.antiAlias, s.antiAlias2, f1.y);
    s.antiAlias1 = f1.next;
    s.antiAlias2 = f2.next;
    if (++s.decimationPhase < s.decimation) return;
    s.decimationPhase = 0;
    const std::size_t size = s.pitchRing.size();
    s.pitchRing[s.pitchAt] = f2.y;
    s.pitchAt = (s.pitchAt + 1) % size;
    s.pitchFill = std::min(s.pitchFill + 1, static_cast<int>(size));
    const float slowRate = s.rate / static_cast<float>(s.decimation);
    const int every = static_cast<int>(slowRate / 200.f);  // 200 times a second
    if (s.pitchFill < static_cast<int>(size) || ++s.sinceDetect < every) return;
    s.sinceDetect = 0;
    // Oldest sample first.
    std::copy(s.pitchRing.begin() + static_cast<long>(s.pitchAt), s.pitchRing.end(), s.pitchWindow.begin());
    std::copy(s.pitchRing.begin(), s.pitchRing.begin() + static_cast<long>(s.pitchAt),
              s.pitchWindow.begin() + static_cast<long>(size - s.pitchAt));
    const auto heard = detectPitch(s.pitchWindow, slowRate, s.pitchScratch);
    s.heardPitch = heard ? heard->hz : 0.f;
    if (heard && s.learnedValid) s.learnedPitch = followOwnPitch(s.learnedPitch, heard->hz, 1.f / 200.f, kLearnSeconds);
}

}  // namespace

ChainState makeChain(float rate) {
    ChainState s;
    s.rate = rate;
    s.rumble = highPass(70.f, 0.707f, rate);
    s.shifter = makeShifter(rate);
    s.decimation = std::max(1, static_cast<int>(std::lround(rate / 12000.f)));
    const float slowRate = rate / static_cast<float>(s.decimation);
    s.antiAlias = lowPass(0.4f * slowRate, 0.707f, rate);
    s.pitchWindow.assign(static_cast<std::size_t>(pitchWindow(slowRate)), 0.f);
    s.pitchRing = s.pitchWindow;
    s.pitchScratch.assign(static_cast<std::size_t>(slowRate / kMinPitchHz) + 4, 0.f);
    s.block.assign(kMaxBlock, 0.f);
    return s;
}

int chainLatency(const ChainState& s) { return shifterLatency(s.shifter); }

ChainReport runChain(ChainState& s, const ChainControl& control, std::span<const float> in, std::span<float> out) {
    const std::size_t n = std::min<std::size_t>(in.size(), kMaxBlock);
    ChainReport report;
    if (!s.learnedValid || control.learnReset != s.learnReset || !control.learn) {
        s.learnedPitch = std::clamp(control.own.pitchHz, kMinPitchHz, kMaxPitchHz);
        s.learnReset = control.learnReset;
        s.learnedValid = true;
    }
    const VoiceSettings voice = clampVoice(control.voice);
    const float attack = 1.f - std::exp(-1.f / (0.002f * s.rate)), release = 1.f - std::exp(-1.f / (0.08f * s.rate));
    float* block = s.block.data();
    for (std::size_t i = 0; i < n; ++i) {
        const float x = in[i];
        report.inputPeak = std::max(report.inputPeak, std::fabs(x));
        const auto r = biquadStep(s.rumble, s.rumbleState, x);
        s.rumbleState = r.next;
        const float level = std::fabs(r.y);
        s.gateLevel = follow(s.gateLevel, level, level > s.gateLevel ? attack : release);
        const float target = gateGain(gainToDb(s.gateLevel), voice.gateDb);
        s.gateSmooth = follow(s.gateSmooth, target, target > s.gateSmooth ? attack * 4.f : release);
        block[i] = r.y * s.gateSmooth;
        listen(s, block[i]);
    }
    report.gateGain = s.gateSmooth;
    report.heardPitchHz = s.heardPitch;
    report.ownPitchHz = s.learnedPitch;

    if (control.bypass) {
        std::copy_n(in.begin(), n, out.begin());
        report.outputPeak = report.inputPeak;
        return report;
    }
    const OwnVoice own{s.learnedPitch, control.own.formantScale};
    const ShiftControl target = controlFor(voice, own);
    const float blockSeconds = static_cast<float>(n) / s.rate;
    s.smoothed = s.smoothedValid ? glide(s.smoothed, target, 1.f - std::exp(-blockSeconds / 0.08f)) : target;
    s.smoothedValid = true;
    runShifter(s.shifter, s.smoothed, std::span<const float>(block, n), std::span<float>(block, n));

    const BiquadCoeffs warmth = lowShelf(200.f, voice.warmthDb, s.rate);
    const BiquadCoeffs presence = peak(3000.f, voice.presenceDb, 0.9f, s.rate);
    const BiquadCoeffs air = highShelf(8000.f, voice.airDb, s.rate);
    const float gain = dbToGain(voice.outputDb);
    for (std::size_t i = 0; i < n; ++i) {
        const auto a = biquadStep(warmth, s.warmth, block[i]);
        const auto b = biquadStep(presence, s.presence, a.y);
        const auto c = biquadStep(air, s.air, b.y);
        s.warmth = a.next;
        s.presence = b.next;
        s.air = c.next;
        out[i] = softClip(c.y * gain);
        report.outputPeak = std::max(report.outputPeak, std::fabs(out[i]));
    }
    return report;
}

}  // namespace vc
