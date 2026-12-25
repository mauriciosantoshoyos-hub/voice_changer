// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/input.h"

#include <algorithm>
#include <cmath>

namespace vc {
namespace {

constexpr float kLowShelfHz = 120.f, kHighShelfHz = 8000.f, kMidQ = 1.f, kDeEssQ = 1.4f;
constexpr float kKneeDb = 6.f;
constexpr float kDeEssMostDb = 12.f;  // the de-esser never takes more, so "s" sounds stay
constexpr float kDeEssRatio = 4.f;

float follow(float from, float to, float k) {
    const float v = from + (to - from) * k;
    return std::fabs(v - to) < 1e-5f * std::max(1.f, std::fabs(to)) ? to : v;  // land exactly, so off is exact
}
float coefficient(float seconds, float rate) { return 1.f - std::exp(-1.f / (seconds * rate)); }
float toDb(float x) { return 20.f * std::log10(std::max(x, 1e-6f)); }
float fromDb(float db) { return std::pow(10.f, db / 20.f); }

float in(float v, FilterRange r, float fallback) { return std::isfinite(v) ? std::clamp(v, r.min, r.max) : fallback; }

/// The numbers the filters glide towards: a stage that is off glides to where it changes nothing.
FilterSettings aimFor(const FilterSettings& f) {
    FilterSettings a = f;
    if (!f.eqOn) a.lowDb = a.midDb = a.highDb = 0.f;
    if (!f.compressorOn) a.makeupDb = 0.f;
    return a;
}

float glideHz(float from, float to, float k) { return std::exp2(follow(std::log2(from), std::log2(to), k)); }

/// Run `x` through `c` unless its gain is so near 0 dB that it would change nothing, so a flat EQ is exact.
float maybe(const BiquadCoeffs& c, BiquadState& st, float db, float x) {
    if (std::fabs(db) < 0.01f) return x;
    const auto r = biquadStep(c, st, x);
    st = r.next;
    return r.y;
}

}  // namespace

FilterSettings clampFilters(FilterSettings f) {
    const FilterSettings d;
    for (const FilterNumber& n : kFilterNumbers) f.*n.member = in(f.*n.member, n.range, d.*n.member);
    return f;
}

FilterSettings filtersOff() {
    FilterSettings f;
    for (const FilterSwitch& s : kFilterSwitches) f.*s.member = false;
    return f;
}

float compressorCurve(float levelDb, float thresholdDb, float ratio) {
    const float over = levelDb - thresholdDb, slope = 1.f / std::max(1.f, ratio) - 1.f;
    if (2.f * over < -kKneeDb) return 0.f;
    if (2.f * over <= kKneeDb) return slope * (over + kKneeDb / 2.f) * (over + kKneeDb / 2.f) / (2.f * kKneeDb);
    return slope * over;
}

FilterState makeFilters(float rate) {
    FilterState s;
    s.rate = rate;
    return s;
}

void prepareFilters(FilterState& s, const FilterSettings& target, float seconds) {
    const FilterSettings aim = aimFor(clampFilters(target));
    if (!s.nowValid) {
        s.now = aim;
        s.nowValid = true;
        s.highPassMix = target.highPassOn ? 1.f : 0.f;
    }
    const float k = 1.f - std::exp(-seconds / 0.03f);
    FilterSettings n = aim;
    n.highPassHz = glideHz(s.now.highPassHz, aim.highPassHz, k);
    n.midHz = glideHz(s.now.midHz, aim.midHz, k);
    n.deEssHz = glideHz(s.now.deEssHz, aim.deEssHz, k);
    n.lowDb = follow(s.now.lowDb, aim.lowDb, k);
    n.midDb = follow(s.now.midDb, aim.midDb, k);
    n.highDb = follow(s.now.highDb, aim.highDb, k);
    n.makeupDb = follow(s.now.makeupDb, aim.makeupDb, k);
    n.outputDb = follow(s.now.outputDb, aim.outputDb, k);
    s.now = n;
    // Work coefficients out again only for what moved.
    const std::array<float, 5> wanted{n.highPassHz, n.lowDb, n.midHz * 1000.f + n.midDb, n.highDb, n.deEssHz};
    if (std::fabs(wanted[0] - s.coeffsFor[0]) > 0.01f) s.highPass = highPass(n.highPassHz, 0.707f, s.rate);
    if (std::fabs(wanted[1] - s.coeffsFor[1]) > 0.001f) s.low = lowShelf(kLowShelfHz, n.lowDb, s.rate);
    if (std::fabs(wanted[2] - s.coeffsFor[2]) > 0.001f) s.mid = peak(n.midHz, n.midDb, kMidQ, s.rate);
    if (std::fabs(wanted[3] - s.coeffsFor[3]) > 0.001f) s.high = highShelf(kHighShelfHz, n.highDb, s.rate);
    if (std::fabs(wanted[4] - s.coeffsFor[4]) > 0.01f) s.band = bandPass(n.deEssHz, kDeEssQ, s.rate);
    s.coeffsFor = wanted;
}

float highPassSample(FilterState& s, const FilterSettings& target, float x) {
    const auto r = biquadStep(s.highPass, s.highPassState, x);
    s.highPassState = r.next;
    // Crossfade over 10 ms when switched, because jumping between filtered and unfiltered sound clicks.
    s.highPassMix = follow(s.highPassMix, target.highPassOn ? 1.f : 0.f, coefficient(0.01f, s.rate));
    return x + (r.y - x) * s.highPassMix;
}

float filterSample(FilterState& s, const FilterSettings& target, float x, FilterWork& work) {
    const FilterSettings& n = s.now;
    float y = maybe(s.low, s.lowState, n.lowDb, x);
    y = maybe(s.mid, s.midState, n.midDb, y);
    y = maybe(s.high, s.highState, n.highDb, y);

    // De-esser: only the "s" band is turned down, by taking part of it away; at a gain of 1 nothing changes.
    const auto b = biquadStep(s.band, s.bandState, y);
    s.bandState = b.next;
    const float bandDb = toDb(std::fabs(b.y));
    s.deEssLevelDb = follow(s.deEssLevelDb, bandDb, bandDb > s.deEssLevelDb ? coefficient(0.001f, s.rate) : coefficient(0.06f, s.rate));
    const float over = s.deEssLevelDb - n.deEssThresholdDb;
    const float wantDb = target.deEssOn && over > 0.f ? -std::min(kDeEssMostDb, over * (1.f - 1.f / kDeEssRatio)) : 0.f;
    const float want = fromDb(wantDb);
    s.deEssGain = follow(s.deEssGain, want, want < s.deEssGain ? coefficient(0.001f, s.rate) : coefficient(0.06f, s.rate));
    y += (s.deEssGain - 1.f) * b.y;
    work.deEssDb = std::max(work.deEssDb, -toDb(s.deEssGain));

    // Compressor: the gain change follows the peaks, down at the attack's pace and back at the release's.
    const float wanted = target.compressorOn ? compressorCurve(toDb(std::fabs(y)), n.thresholdDb, n.ratio) : 0.f;
    const float pace = wanted < s.compressorDb ? coefficient(n.attackMs / 1000.f, s.rate) : coefficient(n.releaseMs / 1000.f, s.rate);
    s.compressorDb = follow(s.compressorDb, wanted, pace);
    work.compressorDb = std::max(work.compressorDb, -s.compressorDb);
    const float gainDb = s.compressorDb + n.makeupDb + n.outputDb;
    return gainDb == 0.f ? y : y * fromDb(gainDb);
}

}  // namespace vc
