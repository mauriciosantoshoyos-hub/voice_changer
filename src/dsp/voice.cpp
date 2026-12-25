// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/voice.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

float inRange(float v, Range r) { return std::isfinite(v) ? std::clamp(v, r.min, r.max) : r.fallback; }

}  // namespace

VoiceSettings clampVoice(VoiceSettings v) {
    v.pitchHz = inRange(v.pitchHz, kPitchRange);
    v.formantScale = inRange(v.formantScale, kFormantRange);
    v.breath = inRange(v.breath, kBreathRange);
    v.tremor = inRange(v.tremor, kTremorRange);
    v.rasp = inRange(v.rasp, kRaspRange);
    v.warmthDb = inRange(v.warmthDb, kToneRange);
    v.presenceDb = inRange(v.presenceDb, kToneRange);
    v.airDb = inRange(v.airDb, kToneRange);
    v.outputDb = inRange(v.outputDb, kOutputRange);
    v.fx = clampEffects(v.fx);
    return v;
}

OwnVoice typicalVoice(VoiceType type) {
    return type == VoiceType::Lower ? OwnVoice{120.f, 1.f} : OwnVoice{210.f, 1.14f};
}

ShiftControl controlFor(const VoiceSettings& target, const OwnVoice& own) {
    const VoiceSettings t = clampVoice(target);
    const float ownPitch = std::clamp(own.pitchHz, kPitchRange.min, kPitchRange.max);
    const float ownFormant = std::clamp(own.formantScale, kFormantRange.min, kFormantRange.max);
    ShiftControl c;
    c.pitchRatio = std::clamp(t.pitchHz / ownPitch, 0.5f, 2.f);
    c.formantRatio = std::clamp(t.formantScale / ownFormant, 0.6f, 1.6f);
    c.breath = t.breath;
    c.tremor = t.tremor;
    c.rasp = t.rasp;
    c.robot = t.fx.robot;
    c.growl = t.fx.growl;
    c.targetHz = t.pitchHz;
    c.ownPitchHz = ownPitch;
    return c;
}

float softClip(float x) {
    constexpr float knee = 0.8f, room = 1.f - knee;
    const float a = std::fabs(x);
    if (!(a > knee)) return std::isfinite(x) ? x : 0.f;
    const float bent = knee + room * std::tanh((a - knee) / room);
    return std::copysign(bent, x);
}

float gateGain(float levelDb, float thresholdDb) {
    if (thresholdDb <= kGateRange.min || levelDb >= thresholdDb) return 1.f;
    // 2 dB down for each dB under, at most 40 dB: soft enough that quiet word endings survive.
    return dbToGain(std::max(-40.f, 2.f * (levelDb - thresholdDb)));
}

float dbToGain(float db) { return std::pow(10.f, db / 20.f); }
float gainToDb(float gain) { return gain > 1e-6f ? 20.f * std::log10(gain) : -120.f; }

}  // namespace vc
