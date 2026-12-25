// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/shifter.h"

#include "dsp/pitch.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vc {
namespace {

constexpr std::size_t kRing = 1u << 15;  // 0.68 s at 48 kHz: far more history and room than a grain needs
constexpr std::size_t kMask = kRing - 1;
constexpr std::size_t kMaxMarks = 256;
constexpr float kLowestPitchHz = 70.f;   // longer periods would need more delay than the Shifter has

float at(const std::vector<float>& ring, int64_t i) { return ring[static_cast<std::size_t>(i) & kMask]; }

/// The input at a fractional position, by linear interpolation; a grain moved by a Formant Ratio needs it.
float sampleAt(const std::vector<float>& ring, double position) {
    const double floor = std::floor(position);
    const int64_t i = static_cast<int64_t>(floor);
    const float t = static_cast<float>(position - floor);
    const float a = at(ring, i), b = at(ring, i + 1);
    return a + (b - a) * t;
}

constexpr std::size_t kHannSize = 4096;

/// The Hann window at `x` from -1 to 1, read from the table with linear interpolation: far cheaper than a
/// cosine for every sample of every grain.
float hannAt(const std::vector<float>& table, float x) {
    const float position = (std::clamp(x, -1.f, 1.f) + 1.f) * 0.5f * static_cast<float>(kHannSize);
    const std::size_t i = std::min(static_cast<std::size_t>(position), kHannSize - 1);
    const float t = position - static_cast<float>(i);
    return table[i] + (table[i + 1] - table[i]) * t;
}

float nextNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state >> 8) / 8388608.f - 1.f;
}

/// Take a new pitch reading into the current period, guarding against octave errors and single dropouts.
void takeReading(ShifterState& s, const ShiftControl& c, float hz) {
    const float own = std::clamp(c.ownPitchHz, kMinPitchHz, kMaxPitchHz);
    const bool plausible = hz >= std::max(kLowestPitchHz, own / 2.5f) && hz <= own * 2.5f;
    if (!plausible) hz = 0.f;
    if (hz <= 0.f) {
        // Three readings without pitch, 15 ms, before a voice counts as stopped: one or two misses are
        // usually errors on a noisy microphone, and flipping between voiced and unvoiced grains sounds rough.
        if (++s.unvoicedCount >= 3) s.period = 0.f;
        return;
    }
    s.unvoicedCount = 0;
    const float period = s.rate / hz;
    if (s.period <= 0.f) {
        s.period = period;
        s.pendingPeriod = 0.f;
        return;
    }
    // A jump of more than half an octave is believed only when the next reading agrees.
    if (std::fabs(std::log2(period / s.period)) > 0.5f) {
        const bool confirmed = s.pendingPeriod > 0.f && std::fabs(std::log2(period / s.pendingPeriod)) < 0.15f;
        s.pendingPeriod = confirmed ? 0.f : period;
        if (confirmed) s.period = period;
        return;
    }
    s.pendingPeriod = 0.f;
    s.period = 0.5f * (s.period + period);
}

/// Feed one input sample to the pitch detector; detect 200 times a second.
void listen(ShifterState& s, const ShiftControl& c, float x) {
    if (c.knownPitchHz >= 0.f) {  // a Render: the whole-clip analysis knows better than a live guess
        s.period = c.knownPitchHz > 0.f ? s.rate / std::clamp(c.knownPitchHz, kLowestPitchHz, kMaxPitchHz) : 0.f;
        return;
    }
    const auto f1 = biquadStep(s.antiAlias, s.antiAlias1, x);
    const auto f2 = biquadStep(s.antiAlias, s.antiAlias2, f1.y);
    s.antiAlias1 = f1.next;
    s.antiAlias2 = f2.next;
    if (s.written % s.decimation != 0) return;
    const std::size_t size = s.slow.size();
    s.slow[s.slowAt] = f2.y;
    s.slowAt = (s.slowAt + 1) % size;
    s.slowFill = std::min(s.slowFill + 1, static_cast<int>(size));
    const float slowRate = s.rate / static_cast<float>(s.decimation);
    if (s.slowFill < static_cast<int>(size) || ++s.sinceDetect < static_cast<int>(slowRate / 200.f)) return;
    s.sinceDetect = 0;
    std::copy(s.slow.begin() + static_cast<long>(s.slowAt), s.slow.end(), s.slowWindow.begin());
    std::copy(s.slow.begin(), s.slow.begin() + static_cast<long>(s.slowAt), s.slowWindow.begin() + static_cast<long>(size - s.slowAt));
    const auto heard = detectPitch(s.slowWindow, slowRate, s.scratch);
    takeReading(s, c, heard ? heard->hz : 0.f);
}

const Mark& markAt(const ShifterState& s, std::size_t i) { return s.marks[(s.markHead + i) % kMaxMarks]; }

void pushMark(ShifterState& s, Mark m) {
    if (s.markCount == kMaxMarks) return;  // can't happen: marks are used as fast as they are made
    s.marks[(s.markHead + s.markCount) % kMaxMarks] = m;
    ++s.markCount;
}

void popMark(ShifterState& s) {
    s.markHead = (s.markHead + 1) % kMaxMarks;
    --s.markCount;
}

/// Add the next analysis mark after the last one, if the input reaches far enough. Returns false if not yet.
bool extendMarks(ShifterState& s) {
    const Mark last = s.markCount ? markAt(s, s.markCount - 1) : Mark{s.written - s.latency, 0.f, false};
    if (s.period <= 0.f) {
        const int64_t next = last.at + s.unvoicedPeriod;
        if (next >= s.written) return false;
        pushMark(s, {next, static_cast<float>(s.unvoicedPeriod), false});
        return true;
    }
    const int period = static_cast<int>(std::lround(s.period));
    const int half = period / 2, reach = period / 4;
    int64_t next = last.at + period;
    if (next + reach + half >= s.written) return false;
    if (last.voiced) {
        // Stay on the same point of each cycle, so grains line up: compare a period's worth around each mark.
        const int64_t from = last.at - half;
        const std::size_t length = static_cast<std::size_t>(next + reach + half - from + 1);
        if (length <= s.region.size()) {
            for (std::size_t i = 0; i < length; ++i) s.region[i] = at(s.input, from + static_cast<int64_t>(i));
            const std::span<const float> region(s.region.data(), length);
            next += bestAlignment(region, static_cast<std::size_t>(half), static_cast<std::size_t>(next - from), half, reach);
        }
    }
    pushMark(s, {next, s.period, true});
    return true;
}

/// How Tremor and Rasp bend one voiced grain.
struct GrainBend {
    float pitch = 1.f;    // factor on the Pitch Ratio
    float spacing = 1.f;  // factor on the spacing: uneven timing
    float level = 1.f;    // factor on the grain's level
};

/// Return how Tremor and Rasp bend the next voiced grain, and move the Tremor on by `spacing` samples.
/// Tremor: pitch up to ±0.7 semitone and level up to ±25%, at 4.5 to 6.5 Hz drifting at random, because
/// a shaky old voice never wobbles at one steady rate. Rasp: each grain up to 4% early or late and up to
/// 30% louder or softer, and every second grain up to 35% softer, which is heard as roughness.
GrainBend bendGrain(ShifterState& s, const ShiftControl& c, float spacing) {
    GrainBend b;
    if (c.tremor > 0.f) {
        const float wobble = std::sin(s.tremorPhase);
        b.pitch = std::exp2(0.7f * c.tremor * wobble / 12.f);
        b.level = 1.f + 0.25f * c.tremor * wobble;
        s.tremorHz = std::clamp(s.tremorHz + 0.3f * nextNoise(s.grainNoise), 4.5f, 6.5f);
        s.tremorPhase = std::fmod(s.tremorPhase + 2.f * std::numbers::pi_v<float> * s.tremorHz * spacing / s.rate,
                                  2.f * std::numbers::pi_v<float>);
    }
    if (c.rasp > 0.f) {
        b.spacing = 1.f + 0.04f * c.rasp * nextNoise(s.grainNoise);
        b.level *= 1.f + 0.3f * c.rasp * nextNoise(s.grainNoise);
    }
    // Every second grain softer: Rasp a little, the growl up to 80%, which is heard an octave down.
    if (c.rasp > 0.f || c.growl > 0.f) {
        b.level *= s.weakGrain ? 1.f - std::min(0.9f, 0.35f * c.rasp + 0.8f * c.growl) : 1.f;
        s.weakGrain = !s.weakGrain;
    }
    return b;
}

/// Return the Pitch Ratio for a grain whose source period is `period`: the usual ratio, which keeps the
/// speaker's melody, pulled by `robot` towards the ratio that would land exactly on the Target Pitch.
float melodyRatio(const ShifterState& s, const ShiftControl& c, float period) {
    if (c.robot <= 0.f || c.targetHz <= 0.f || period <= 0.f) return c.pitchRatio;
    const float flat = std::clamp(c.targetHz * period / s.rate, 0.5f, 2.f);
    return std::exp2((1.f - c.robot) * std::log2(c.pitchRatio) + c.robot * std::log2(flat));
}

/// Lay down the next grain, if the input and the marks reach far enough. Returns false if not yet.
bool synthesiseNext(ShifterState& s, const ShiftControl& c) {
    const int lookahead = s.latency / 2;
    const double ts = s.nextSynthesis;
    if (ts > static_cast<double>(s.written - lookahead)) return false;
    // Make sure a mark lies beyond ts, and forget the ones that are behind it for good.
    while (s.markCount == 0 || static_cast<double>(markAt(s, s.markCount - 1).at) <= ts)
        if (!extendMarks(s)) return false;
    while (s.markCount >= 2 && static_cast<double>(markAt(s, 1).at) <= ts) popMark(s);
    const Mark& a = markAt(s, 0);
    const Mark& b = s.markCount >= 2 ? markAt(s, 1) : a;
    const Mark m = std::fabs(static_cast<double>(a.at) - ts) <= std::fabs(static_cast<double>(b.at) - ts) ? a : b;

    const GrainBend bend = m.voiced ? bendGrain(s, c, m.period / c.pitchRatio) : GrainBend{};
    const float ratio = m.voiced ? melodyRatio(s, c, m.period) * bend.pitch : 1.f;  // breath and consonants keep their own pace
    const float f = c.formantRatio;
    const float spacing = m.period / ratio * bend.spacing;
    float sourceHalf = m.voiced ? m.period * std::clamp(f / ratio, 1.f, 1.5f) : m.period * std::max(1.f, f);
    // Keep within the input that exists, and within the output that hasn't been played yet.
    sourceHalf = std::min(sourceHalf, static_cast<float>(s.written - 1 - m.at));
    float grainHalf = sourceHalf / f;
    const float room = static_cast<float>(ts - static_cast<double>(s.written - s.latency)) - 1.f;
    grainHalf = std::min(grainHalf, room);
    const int half = static_cast<int>(grainHalf);
    if (half >= 2) {
        // Overlapping Hann windows add up to grainHalf ÷ spacing; dividing by that keeps the level.
        const float gain = bend.level * spacing / std::max(grainHalf, spacing);
        const int64_t centre = static_cast<int64_t>(std::llround(ts));
        for (int j = -half; j <= half; ++j) {
            const float w = hannAt(s.hann, static_cast<float>(j) / grainHalf);
            const float v = sampleAt(s.input, static_cast<double>(m.at) + static_cast<double>(j) * f);
            s.output[static_cast<std::size_t>(centre + j) & kMask] += gain * w * v;
        }
    }
    s.nextSynthesis += std::max(1.f, spacing);
    return true;
}

/// Breath noise that follows the level of the voice, in the band where breath lives.
float breath(ShifterState& s, float amount, float y) {
    const float level = std::fabs(y);
    s.breathLevel += (level - s.breathLevel) * (level > s.breathLevel ? 0.02f : 0.002f);
    if (amount <= 0.f) return 0.f;
    const auto a = biquadStep(s.breathHigh, s.breathState1, nextNoise(s.noise));
    const auto b = biquadStep(s.breathLow, s.breathState2, a.y);
    s.breathState1 = a.next;
    s.breathState2 = b.next;
    return amount * s.breathLevel * b.y;
}

}  // namespace

void takeShifterReading(ShifterState& s, const ShiftControl& c, float hz) { takeReading(s, c, hz); }

int bestAlignment(std::span<const float> x, std::size_t previous, std::size_t candidate, int halfWidth, int reach) {
    int best = 0;
    float bestScore = -2.f;
    const auto window = [&](std::size_t centre) { return x.subspan(centre - static_cast<std::size_t>(halfWidth), static_cast<std::size_t>(2 * halfWidth + 1)); };
    const std::span<const float> ref = window(previous);
    float refEnergy = 0.f;
    for (const float v : ref) refEnergy += v * v;
    for (int d = -reach; d <= reach; ++d) {
        const std::span<const float> other = window(static_cast<std::size_t>(static_cast<long>(candidate) + d));
        float dot = 0.f, energy = 0.f;
        for (std::size_t i = 0; i < ref.size(); ++i) {
            dot += ref[i] * other[i];
            energy += other[i] * other[i];
        }
        const float score = dot / std::sqrt(refEnergy * energy + 1e-20f);
        // Ties go to the expected place.
        if (score > bestScore + 1e-6f || (std::fabs(score - bestScore) <= 1e-6f && std::abs(d) < std::abs(best))) {
            bestScore = score;
            best = d;
        }
    }
    return best;
}

ShifterState makeShifter(float rate) {
    ShifterState s;
    s.rate = rate;
    // 45 ms: room for a grain two periods of a 70 Hz voice long, half before and half after its centre.
    s.latency = static_cast<int>(std::lround(0.045f * rate));
    s.unvoicedPeriod = std::max(16, static_cast<int>(std::lround(0.005f * rate)));
    s.hann.resize(kHannSize + 1);
    for (std::size_t i = 0; i <= kHannSize; ++i)
        s.hann[i] = 0.5f - 0.5f * std::cos(2.f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kHannSize));
    s.input.assign(kRing, 0.f);
    s.output.assign(kRing, 0.f);
    s.decimation = std::max(1, static_cast<int>(std::lround(rate / 12000.f)));
    const float slowRate = rate / static_cast<float>(s.decimation);
    s.antiAlias = lowPass(0.4f * slowRate, 0.707f, rate);
    s.slow.assign(static_cast<std::size_t>(pitchWindow(slowRate)), 0.f);
    s.slowWindow = s.slow;
    s.scratch.assign(static_cast<std::size_t>(slowRate / kMinPitchHz) + 4, 0.f);
    s.region.assign(static_cast<std::size_t>(4.f * rate / kLowestPitchHz), 0.f);
    s.marks.assign(kMaxMarks, Mark{});
    s.breathHigh = highPass(1500.f, 0.707f, rate);
    s.breathLow = lowPass(6500.f, 0.707f, rate);
    return s;
}

int shifterLatency(const ShifterState& s) { return s.latency; }

void runShifter(ShifterState& s, const ShiftControl& control, std::span<const float> in, std::span<float> out) {
    ShiftControl c = control;
    c.pitchRatio = std::clamp(c.pitchRatio, 0.5f, 2.f);
    c.formantRatio = std::clamp(c.formantRatio, 0.6f, 1.6f);
    c.breath = std::clamp(c.breath, 0.f, 1.f);
    c.tremor = std::clamp(c.tremor, 0.f, 1.f);
    c.rasp = std::clamp(c.rasp, 0.f, 1.f);
    c.robot = std::clamp(c.robot, 0.f, 1.f);
    c.growl = std::clamp(c.growl, 0.f, 1.f);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const float x = in[i];
        s.input[static_cast<std::size_t>(s.written) & kMask] = x;
        listen(s, c, x);
        ++s.written;
        while (synthesiseNext(s, c)) {
        }
        const std::size_t slot = static_cast<std::size_t>(s.written - s.latency) & kMask;
        const float y = s.output[slot];
        s.output[slot] = 0.f;  // ready for grains a whole ring later
        out[i] = y + breath(s, c.breath, y);
    }
}

}  // namespace vc
