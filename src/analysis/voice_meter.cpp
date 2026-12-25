// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysis/voice_meter.h"

#include "dsp/biquad.h"
#include "dsp/fft.h"
#include "dsp/pitch.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vc {
namespace {

// How much of each trait makes one unit of distance: a difference a listener clearly hears.
// See spec: Voice Difference, calibration.
constexpr float kPitchUnit = 4.f;     // semitones
constexpr float kFormantUnit = 1.5f;  // semitones (about 9 % in voice size)
constexpr float kClarityUnit = 5.f;   // dB
constexpr float kTiltUnit = 2.f;      // dB per octave
constexpr float kSpreadUnit = 3.f;    // semitones
constexpr float kWobbleUnit = 0.25f;  // semitones RMS: a tremor clearly heard
// The curve from distance to score: 10·tanh(a·d^b), fitted through the two anchors.
constexpr float kCurveA = 0.329f;
constexpr float kCurveB = 1.155f;
constexpr int kMaxShiftSteps = 16;
constexpr float kNoHarmonicsDb = -15.f;  // the clarity of sound with no pitch at all: about pure noise    // the Formant search reaches ±8 semitones

float median(std::vector<float> v) {
    if (v.empty()) return 0.f;
    const auto mid = v.begin() + static_cast<long>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

float percentile(std::vector<float> v, float p) {
    if (v.empty()) return 0.f;
    std::sort(v.begin(), v.end());
    return v[static_cast<std::size_t>(p * static_cast<float>(v.size() - 1))];
}

struct PitchTrack {
    std::vector<float> semitones;  // voiced readings only
    std::vector<int> frame;        // which 10 ms frame each reading is from, to find runs without gaps
    std::vector<float> clarityDb;  // harmonics against noise between 1 and 5 kHz, per reading
};

/// Return how alike `x` is to itself one period of `lag` samples later, searching 2 samples either way
/// because a rough voice's periods vary: 1 for a perfect repeat, 0 for noise.
float periodicity(std::span<const float> x, int lag, int length) {
    float best = 0.f;
    for (int l = std::max(2, lag - 2); l <= lag + 2; ++l) {
        if (l + length > static_cast<int>(x.size())) break;
        double xy = 0, xx = 0, yy = 0;
        for (int i = 0; i < length; ++i) {
            const double a = x[static_cast<std::size_t>(i)], b = x[static_cast<std::size_t>(i + l)];
            xy += a * b;
            xx += a * a;
            yy += b * b;
        }
        best = std::max(best, static_cast<float>(xy / std::sqrt(xx * yy + 1e-30)));
    }
    return best;
}

/// Pitch every 10 ms, from a copy at about 12 kHz, and how harmonic the voice is between 1 and 5 kHz,
/// where breath noise and roughness show.
PitchTrack trackPitch(std::span<const float> samples, float rate) {
    const int decimation = std::max(1, static_cast<int>(std::lround(rate / 12000.f)));
    const float slowRate = rate / static_cast<float>(decimation);
    const BiquadCoeffs aa = lowPass(0.4f * slowRate, 0.707f, rate);
    const BiquadCoeffs hp = highPass(1000.f, 0.707f, rate), lp = lowPass(5000.f, 0.707f, rate);
    BiquadState s1, s2, h1, h2, l1, l2;
    std::vector<float> slow, band(samples.size());
    slow.reserve(samples.size() / static_cast<std::size_t>(decimation) + 1);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto a = biquadStep(aa, s1, samples[i]);
        const auto b = biquadStep(aa, s2, a.y);
        s1 = a.next;
        s2 = b.next;
        if (i % static_cast<std::size_t>(decimation) == 0) slow.push_back(b.y);
        const auto c = biquadStep(hp, h1, samples[i]);
        const auto d = biquadStep(hp, h2, c.y);
        const auto e = biquadStep(lp, l1, d.y);
        const auto f = biquadStep(lp, l2, e.y);
        h1 = c.next;
        h2 = d.next;
        l1 = e.next;
        l2 = f.next;
        band[i] = f.y;
    }
    const std::size_t window = static_cast<std::size_t>(pitchWindow(slowRate));
    const std::size_t hop = static_cast<std::size_t>(slowRate / 100.f);
    std::vector<float> scratch(static_cast<std::size_t>(slowRate / kMinPitchHz) + 4);
    PitchTrack t;
    int frame = 0;
    for (std::size_t at = 0; at + window <= slow.size(); at += hop, ++frame) {
        const auto p = detectPitch(std::span<const float>(slow).subspan(at, window), slowRate, scratch);
        if (!p) continue;
        t.semitones.push_back(12.f * std::log2(p->hz / 100.f));
        t.frame.push_back(frame);
        const std::size_t from = at * static_cast<std::size_t>(decimation);
        const int lag = static_cast<int>(std::lround(rate / p->hz));
        const float r = std::clamp(periodicity(std::span<const float>(band).subspan(from), lag, 3 * lag), 0.01f, 0.999f);
        t.clarityDb.push_back(10.f * std::log10(r / (1.f - r)));
    }
    return t;
}

/// The RMS of the pitch's fast movement, in semitones: each unbroken voiced stretch minus its own
/// 250 ms running median, which is the speech melody. What is left is tremor and unsteadiness. Readings
/// more than 2 semitones off are left out: those are the detector's octave errors.
float wobble(const PitchTrack& t) {
    constexpr int kAverage = 25;  // frames of 10 ms
    double sum = 0.0;
    int count = 0;
    for (std::size_t start = 0; start < t.frame.size();) {
        std::size_t end = start + 1;
        while (end < t.frame.size() && t.frame[end] == t.frame[end - 1] + 1) ++end;
        if (end - start >= static_cast<std::size_t>(kAverage)) {
            for (std::size_t i = start + kAverage / 2; i + kAverage / 2 < end; ++i) {
                // A median, so a few octave errors nearby don't move the melody line.
                std::vector<float> around(t.semitones.begin() + static_cast<long>(i - kAverage / 2),
                                          t.semitones.begin() + static_cast<long>(i + kAverage / 2 + 1));
                const float off = t.semitones[i] - median(std::move(around));
                if (std::fabs(off) > 2.f) continue;  // an octave error of the detector, not a wobble
                sum += static_cast<double>(off) * off;
                ++count;
            }
        }
        start = end;
    }
    return count > 0 ? static_cast<float>(std::sqrt(sum / count)) : 0.f;
}

/// The spectral envelope of the loud frames, in dB, on the log-frequency grid: linear prediction on a
/// copy at about 16 kHz, so single harmonics never show and only the vocal tract's shape is left.
std::vector<float> envelope(std::span<const float> samples, float rate) {
    const int decimation = std::max(1, static_cast<int>(std::lround(rate / 16000.f)));
    const float slowRate = rate / static_cast<float>(decimation);
    const BiquadCoeffs aa = lowPass(0.45f * slowRate, 0.707f, rate);
    BiquadState s1, s2;
    std::vector<float> slow;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto a = biquadStep(aa, s1, samples[i]);
        const auto b = biquadStep(aa, s2, a.y);
        s1 = a.next;
        s2 = b.next;
        if (i % static_cast<std::size_t>(decimation) == 0) slow.push_back(b.y);
    }
    constexpr std::size_t kOrder = 18;
    const std::size_t n = static_cast<std::size_t>(0.032f * slowRate), hop = n / 2;
    std::vector<float> energies;
    for (std::size_t at = 0; at + n <= slow.size(); at += hop) {
        float e = 0.f;
        for (std::size_t i = 0; i < n; ++i) e += slow[at + i] * slow[at + i];
        energies.push_back(e);
    }
    const std::size_t steps = static_cast<std::size_t>(std::log2(kShapeHighHz / kShapeLowHz) / kShapeStepOctaves) + 1;
    std::vector<double> power(steps, 0.0);
    const float loudest = energies.empty() ? 0.f : *std::max_element(energies.begin(), energies.end());
    std::vector<double> frame(n), r(kOrder + 1), a(kOrder + 1), next(kOrder + 1);
    for (std::size_t f = 0; f < energies.size(); ++f) {
        if (energies[f] < loudest * 1e-3f || energies[f] <= 0.f) continue;  // 30 dB under the loudest: a pause
        for (std::size_t i = 0; i < n; ++i)
            frame[i] = slow[f * hop + i] * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(n)));
        for (std::size_t k = 0; k <= kOrder; ++k) {
            double sum = 0.0;
            for (std::size_t i = k; i < n; ++i) sum += frame[i] * frame[i - k];
            r[k] = sum * (k == 0 ? 1.0 + 1e-9 : 1.0);
        }
        // Levinson-Durbin.
        std::fill(a.begin(), a.end(), 0.0);
        a[0] = 1.0;
        double err = r[0];
        for (std::size_t i = 1; i <= kOrder && err > 0.0; ++i) {
            double acc = r[i];
            for (std::size_t j = 1; j < i; ++j) acc += a[j] * r[i - j];
            const double k = -acc / err;
            next = a;
            for (std::size_t j = 1; j < i; ++j) next[j] = a[j] + k * a[i - j];
            next[i] = k;
            a = next;
            err *= 1.0 - k * k;
        }
        for (std::size_t g = 0; g < steps; ++g) {
            const double w = 2.0 * std::numbers::pi * kShapeLowHz * std::exp2(static_cast<double>(g) * kShapeStepOctaves) / slowRate;
            double re = 0.0, im = 0.0;
            for (std::size_t k = 0; k <= kOrder; ++k) {
                re += a[k] * std::cos(w * static_cast<double>(k));
                im -= a[k] * std::sin(w * static_cast<double>(k));
            }
            power[g] += err / (re * re + im * im + 1e-30);
        }
    }
    std::vector<float> grid(steps);
    for (std::size_t g = 0; g < steps; ++g) grid[g] = static_cast<float>(10.0 * std::log10(power[g] + 1e-30));
    return grid;
}

/// The long-term spectrum of the loud frames, in dB, on the log-frequency grid.
std::vector<float> longTermSpectrum(std::span<const float> samples, float rate) {
    const std::size_t n = 2048, hop = 512, half = n / 2;
    const FftPlan plan = makeFftPlan(n);
    std::vector<float> window(n);
    for (std::size_t i = 0; i < n; ++i) window[i] = 0.5f - 0.5f * std::cos(2.f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n));
    std::vector<float> energies;
    for (std::size_t at = 0; at + n <= samples.size(); at += hop) {
        float e = 0.f;
        for (std::size_t i = 0; i < n; ++i) e += samples[at + i] * samples[at + i];
        energies.push_back(e);
    }
    const float loudest = energies.empty() ? 0.f : *std::max_element(energies.begin(), energies.end());
    std::vector<double> power(half + 1, 0.0);
    std::vector<Complex> buf(n);
    for (std::size_t f = 0; f < energies.size(); ++f) {
        if (energies[f] < loudest * 1e-4f || energies[f] <= 0.f) continue;  // 40 dB under the loudest: a pause
        for (std::size_t i = 0; i < n; ++i) buf[i] = Complex(samples[f * hop + i] * window[i], 0.f);
        fftInPlace(plan, buf, false);
        for (std::size_t k = 0; k <= half; ++k) power[k] += std::norm(buf[k]);
    }
    // Average over a third of an octave around each grid point, which hides single harmonics.
    const std::size_t steps = static_cast<std::size_t>(std::log2(kShapeHighHz / kShapeLowHz) / kShapeStepOctaves) + 1;
    std::vector<float> grid(steps);
    const float binHz = rate / static_cast<float>(n);
    for (std::size_t g = 0; g < steps; ++g) {
        const float centre = kShapeLowHz * std::exp2(static_cast<float>(g) * kShapeStepOctaves);
        const std::size_t lo = std::max<std::size_t>(1, static_cast<std::size_t>(centre * std::exp2(-1.f / 6.f) / binHz));
        const std::size_t hi = std::min(half, static_cast<std::size_t>(centre * std::exp2(1.f / 6.f) / binHz) + 1);
        double sum = 0.0;
        for (std::size_t k = lo; k <= hi; ++k) sum += power[k];
        grid[g] = static_cast<float>(10.0 * std::log10(sum / static_cast<double>(hi - lo + 1) + 1e-20));
    }
    return grid;
}

/// The slope of `curve`, in dB per octave, over the grid points between `lowHz` and `highHz`.
float slope(const std::vector<float>& curve, float lowHz, float highHz) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0, count = 0;
    for (std::size_t g = 0; g < curve.size(); ++g) {
        const float hz = kShapeLowHz * std::exp2(static_cast<float>(g) * kShapeStepOctaves);
        if (hz < lowHz || hz > highHz) continue;
        const double x = static_cast<double>(g) * kShapeStepOctaves, y = curve[g];
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
        ++count;
    }
    const double d = count * sxx - sx * sx;
    return d > 0 ? static_cast<float>((count * sxy - sx * sy) / d) : 0.f;
}

/// How far `b` must slide up the grid to look most like `a`, in steps (fractional).
float bestShift(const std::vector<float>& a, const std::vector<float>& b) {
    // Compare where Formants live, 300 Hz to 4 kHz, so pitch harmonics and the band edge don't decide.
    const auto stepOf = [](float hz) { return static_cast<int>(std::log2(hz / kShapeLowHz) / kShapeStepOctaves); };
    const int lo = stepOf(300.f), hi = stepOf(4000.f);
    std::vector<float> scores;
    for (int s = -kMaxShiftSteps; s <= kMaxShiftSteps; ++s) {
        double dot = 0, ea = 0, eb = 0;
        for (int g = lo; g <= hi; ++g) {
            const int h = g + s;
            if (h < 0 || h >= static_cast<int>(b.size())) continue;
            const double x = a[static_cast<std::size_t>(g)], y = b[static_cast<std::size_t>(h)];
            dot += x * y;
            ea += x * x;
            eb += y * y;
        }
        scores.push_back(static_cast<float>(dot / std::sqrt(ea * eb + 1e-20)));
    }
    const std::size_t best = static_cast<std::size_t>(std::max_element(scores.begin(), scores.end()) - scores.begin());
    float shift = static_cast<float>(static_cast<int>(best) - kMaxShiftSteps);
    if (best > 0 && best + 1 < scores.size()) {
        const float l = scores[best - 1], m = scores[best], r = scores[best + 1];
        const float bend = l - 2.f * m + r;
        if (bend < 0.f) shift += std::clamp(0.5f * (l - r) / bend, -0.5f, 0.5f);
    }
    return std::fabs(shift) < 0.02f ? 0.f : shift;  // rounding noise when the two are the same
}

}  // namespace

VoiceProfile profileVoice(std::span<const float> samples, float rate) {
    VoiceProfile p;
    float top = 0.f;
    for (const float x : samples) top = std::max(top, std::fabs(x));
    if (!(top > 1e-5f)) return p;  // silence: nothing to say
    p.voiced = true;
    const PitchTrack t = trackPitch(samples, rate);
    // Under 50 ms of pitch, as in a voice drowned in ring modulation or noise: only the sound's colour is
    // compared, and it counts as having no harmonics at all.
    p.pitched = t.semitones.size() >= 5;
    if (p.pitched) {
        p.pitchSemitones = median(t.semitones);
        p.spreadSemitones = percentile(t.semitones, 0.75f) - percentile(t.semitones, 0.25f);
        p.wobbleSemitones = wobble(t);
        p.clarityDb = median(t.clarityDb);
    } else {
        p.clarityDb = kNoHarmonicsDb;
    }
    p.tiltDbPerOctave = slope(longTermSpectrum(samples, rate), kShapeLowHz, kShapeHighHz);
    const std::vector<float> spectrum = envelope(samples, rate);
    p.shape = spectrum;
    for (std::size_t g = 0; g < p.shape.size(); ++g) p.shape[g] -= p.tiltDbPerOctave * static_cast<float>(g) * kShapeStepOctaves;
    float mean = 0.f;
    for (const float v : p.shape) mean += v;
    mean /= static_cast<float>(p.shape.size());
    for (float& v : p.shape) v -= mean;
    return p;
}

float scoreForDistance(float distance) {
    if (!(distance > 0.f)) return 0.f;
    return 10.f * std::tanh(kCurveA * std::pow(distance, kCurveB));
}

VoiceDifference compareVoices(const VoiceProfile& a, const VoiceProfile& b) {
    VoiceDifference d;
    if (!a.voiced || !b.voiced || a.shape.size() != b.shape.size()) return d;
    const bool pitched = a.pitched && b.pitched;
    d.pitchSemitones = pitched ? b.pitchSemitones - a.pitchSemitones : 0.f;
    // Where b's Formants lie r times higher, b's spectrum at a point matches a's log2(r) octaves lower.
    d.formantSemitones = bestShift(a.shape, b.shape) * kShapeStepOctaves * 12.f;
    d.clarityDb = b.clarityDb - a.clarityDb;
    d.tiltDbPerOctave = b.tiltDbPerOctave - a.tiltDbPerOctave;
    d.spreadSemitones = pitched ? b.spreadSemitones - a.spreadSemitones : 0.f;
    d.wobbleSemitones = pitched ? b.wobbleSemitones - a.wobbleSemitones : 0.f;
    const float parts[] = {d.pitchSemitones / kPitchUnit,      d.formantSemitones / kFormantUnit,
                           d.clarityDb / kClarityUnit,         d.tiltDbPerOctave / kTiltUnit,
                           d.spreadSemitones / kSpreadUnit,    d.wobbleSemitones / kWobbleUnit};
    float sum = 0.f;
    for (const float x : parts) sum += x * x;
    d.score = scoreForDistance(std::sqrt(sum));
    return d;
}

}  // namespace vc
