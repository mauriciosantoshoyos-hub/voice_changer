// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/render.h"

#include "core/files.h"
#include "dsp/biquad.h"
#include "dsp/pitch.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace vc {
namespace fs = std::filesystem;
namespace {

constexpr int kDecimation = 4;          // the pitch is found at a quarter of the rate, as live
constexpr float kStepSeconds = 0.005f;  // a reading every 5 ms, as live
constexpr std::size_t kRenderBlock = 240;

/// Return the clip low-passed and kept at every fourth sample, scaled so its loudest sample is 0.5:
/// the detector's silence threshold is absolute, and a quiet microphone shouldn't count as silence.
std::vector<float> slowCopy(std::span<const float> samples, float rate) {
    const BiquadCoeffs lp = lowPass(0.4f * rate / kDecimation, 0.707f, rate);
    BiquadState a, b;
    float top = 0.f;
    for (const float x : samples) top = std::max(top, std::fabs(x));
    const float scale = top > 0.f ? 0.5f / top : 1.f;
    std::vector<float> out;
    out.reserve(samples.size() / kDecimation + 1);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto r1 = biquadStep(lp, a, samples[i] * scale);
        a = r1.next;
        const auto r2 = biquadStep(lp, b, r1.y);
        b = r2.next;
        if (i % kDecimation == 0) out.push_back(r2.y);
    }
    return out;
}

/// Return the readings with octave errors folded back: towards the clip's median first, then towards the
/// median of the neighbours on both sides.
std::vector<float> foldOctaves(std::vector<float> hz) {
    PitchTrack t{kStepSeconds, hz};
    const float median = medianPitch(t);
    if (median <= 0.f) return hz;
    const auto fold = [](float f, float towards) {
        while (f > 1.6f * towards) f *= 0.5f;
        while (f > 0.f && f < 0.625f * towards) f *= 2.f;
        return f;
    };
    for (float& f : hz) f = f > 0.f ? fold(f, median) : 0.f;
    std::vector<float> out = hz;
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (hz[i] <= 0.f) continue;
        std::vector<float> near;
        for (std::size_t j = i >= 4 ? i - 4 : 0; j < std::min(hz.size(), i + 5); ++j)
            if (hz[j] > 0.f) near.push_back(hz[j]);
        std::nth_element(near.begin(), near.begin() + static_cast<long>(near.size() / 2), near.end());
        out[i] = fold(hz[i], near[near.size() / 2]);
    }
    return out;
}

/// Return the readings with short gaps in a voice filled and very short voiced bits dropped.
std::vector<float> tidyVoicing(std::vector<float> hz) {
    const std::size_t n = hz.size();
    // Gaps of one or two readings between voiced ones are detector misses: draw a line across.
    for (std::size_t i = 1; i + 1 < n; ++i) {
        if (hz[i] > 0.f || hz[i - 1] <= 0.f) continue;
        std::size_t j = i;
        while (j < n && hz[j] <= 0.f && j - i < 3) ++j;
        if (j < n && j - i <= 2 && hz[j] > 0.f) {
            for (std::size_t k = i; k < j; ++k) {
                const float w = static_cast<float>(k - i + 1) / static_cast<float>(j - i + 1);
                hz[k] = hz[i - 1] * std::pow(hz[j] / hz[i - 1], w);
            }
        }
    }
    // Voiced bits of fewer than three readings are usually noise that looked periodic.
    for (std::size_t i = 0; i < n;) {
        if (hz[i] <= 0.f) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < n && hz[j] > 0.f) ++j;
        if (j - i < 3) std::fill(hz.begin() + static_cast<long>(i), hz.begin() + static_cast<long>(j), 0.f);
        i = j;
    }
    return hz;
}

/// Return the Microphone stage the Render runs with: the clip's own steady level, Auto Level off, and the
/// Input Filters off but for the high-pass and the Limiter, because the Recording went through them already.
MicSettings renderMic(float gainDb, float gateDb) {
    MicSettings m;
    m.gainDb = gainDb;
    m.autoLevel = false;
    m.gateDb = gateDb;
    m.filters = filtersOff();
    m.filters.highPassOn = true;
    m.filters.limiterOn = true;
    return clampMic(m);
}

}  // namespace

PitchTrack analysePitch(std::span<const float> samples, float rate) {
    const std::vector<float> slow = slowCopy(samples, rate);
    const float slowRate = rate / kDecimation;
    const std::size_t window = static_cast<std::size_t>(pitchWindow(slowRate));
    const std::size_t hop = static_cast<std::size_t>(std::lround(kStepSeconds * slowRate));
    std::vector<float> scratch(static_cast<std::size_t>(slowRate / kMinPitchHz) + 4, 0.f);
    std::vector<float> hz;
    // Reading k is about the moment k * step: its window is centred there.
    for (std::size_t centre = 0; centre < slow.size(); centre += hop) {
        if (centre < window / 2 || centre + window / 2 >= slow.size()) {
            hz.push_back(0.f);
            continue;
        }
        const auto found = detectPitch(std::span<const float>(slow).subspan(centre - window / 2, window), slowRate, scratch);
        hz.push_back(found ? found->hz : 0.f);
    }
    return PitchTrack{kStepSeconds, tidyVoicing(foldOctaves(std::move(hz)))};
}

float pitchAt(const PitchTrack& track, double seconds) {
    if (track.hz.empty() || seconds < 0.0) return 0.f;
    const std::size_t i = static_cast<std::size_t>(std::lround(seconds / static_cast<double>(track.stepSeconds)));
    return i < track.hz.size() ? track.hz[i] : 0.f;
}

float medianPitch(const PitchTrack& track) {
    std::vector<float> voiced;
    for (const float f : track.hz)
        if (f > 0.f) voiced.push_back(f);
    if (voiced.empty()) return 0.f;
    std::nth_element(voiced.begin(), voiced.begin() + static_cast<long>(voiced.size() / 2), voiced.end());
    return voiced[voiced.size() / 2];
}

float clipGainDb(std::span<const float> samples, float rate) {
    const std::size_t frame = std::max<std::size_t>(1, static_cast<std::size_t>(0.05f * rate));
    std::vector<double> power;
    for (std::size_t at = 0; at + frame <= samples.size(); at += frame) {
        double sum = 0.0;
        for (std::size_t i = at; i < at + frame; ++i) sum += static_cast<double>(samples[i]) * samples[i];
        power.push_back(sum / static_cast<double>(frame));
    }
    if (power.empty()) return 0.f;
    std::vector<double> sorted = power;
    std::sort(sorted.begin(), sorted.end());
    const double loud = sorted[sorted.size() * 95 / 100];
    if (loud <= 1e-12) return 0.f;
    double sum = 0.0;
    int count = 0;
    for (const double p : power)
        if (p >= loud * std::pow(10.0, -2.5)) {  // within 25 dB of the loud stretches
            sum += p;
            ++count;
        }
    const float levelDb = static_cast<float>(10.0 * std::log10(sum / count));
    return std::clamp(kAutoLevelTargetDb - levelDb, kMicGainRange.min, kMicGainRange.max);
}

Result<std::pair<MonoSound, RenderReport>> renderSound(const MonoSound& raw, const RenderSettings& settings,
                                                       const std::function<bool(float)>& progress) {
    const float rate = static_cast<float>(raw.sampleRate);
    const PitchTrack track = analysePitch(raw.samples, rate);
    RenderReport report;
    report.ownPitchHz = medianPitch(track);
    report.gainDb = clipGainDb(raw.samples, rate);
    if (!progress(0.1f)) return Error{ErrorKind::Invalid, "stopped"};

    ChainState chain = makeChain(rate);
    const std::size_t latency = static_cast<std::size_t>(chainLatency(chain));
    ChainControl control;
    control.voice = settings.voice;
    control.engine = settings.engine;
    control.own = OwnVoice{report.ownPitchHz > 0.f ? report.ownPitchHz : typicalVoice(VoiceType::Lower).pitchHz,
                           settings.ownFormantScale};
    control.learn = false;
    control.mic = renderMic(report.gainDb, settings.gateDb);
    // The Shifter makes its marks about half its delay behind the newest sample, and gets the
    // microphone the Limiter's look-ahead late: the pitch it needs is the pitch at that moment.
    const double behind = static_cast<double>(shifterLatency(chain.shifter) / 2 + limiterLatency(chain));

    std::vector<float> input = raw.samples;
    input.resize(input.size() + latency, 0.f);  // run the delay out, then drop it from the start
    std::vector<float> output(input.size());
    for (std::size_t at = 0; at < input.size(); at += kRenderBlock) {
        const std::size_t n = std::min(kRenderBlock, input.size() - at);
        control.knownPitchHz = pitchAt(track, (static_cast<double>(at + n) - behind) / rate);
        runChain(chain, control, std::span<const float>(input.data() + at, n), std::span<float>(output.data() + at, n));
        if (at % (kRenderBlock * 200) == 0 && !progress(0.1f + 0.9f * static_cast<float>(at) / static_cast<float>(input.size())))
            return Error{ErrorKind::Invalid, "stopped"};
    }
    MonoSound out{raw.sampleRate, std::vector<float>(output.begin() + static_cast<long>(latency), output.end())};
    return std::make_pair(std::move(out), report);
}

fs::path renderedFile(const Track& raw, const std::string& preset, const std::string& now,
                      const std::function<bool(const fs::path&)>& exists) {
    const fs::path folder = raw.file.parent_path();
    const std::string name = safeFileName(preset.empty() ? "voice" : preset);
    const fs::path plain = folder / (raw.timestamp + "-rendered-" + name + ".wav");
    if (!exists(plain)) return plain;
    return folder / (raw.timestamp + "-rendered-" + name + " (" + now + ").wav");
}

std::string renderSettingsText(const RenderSettings& settings, const RenderReport& report, const Track& raw,
                               const std::string& now) {
    const VoiceSettings& v = settings.voice;
    nlohmann::json j = {
        {"version", 1},
        {"rendered_at", now},
        {"raw_file", raw.file.filename().string()},
        {"preset", settings.preset},
        {"voice",
         {{"pitch_hz", v.pitchHz}, {"formant_scale", v.formantScale}, {"breath", v.breath}, {"warmth_db", v.warmthDb},
          {"presence_db", v.presenceDb}, {"air_db", v.airDb}, {"output_db", v.outputDb}}},
        {"voice_engine", settings.engine == VoiceEngine::Spectral ? "spectral" : "grains"},
        {"own_formant_scale", settings.ownFormantScale},
        {"gate_db", settings.gateDb},
        {"own_pitch_hz", report.ownPitchHz},
        {"gain_db", report.gainDb},
    };
    for (const EffectField& f : kEffectFields)
        if (v.fx.*f.member != 0.f) j["voice"][f.key] = v.fx.*f.member;
    return j.dump(2) + "\n";
}

Result<fs::path> renderTrack(const Track& raw, const RenderSettings& settings, const std::string& now, int bits,
                             const std::function<bool(float)>& progress) {
    const Result<MonoSound> sound = readWav(raw.file);
    if (const Error* e = errorOf(sound)) return *e;
    Result<std::pair<MonoSound, RenderReport>> made = renderSound(*valueOf(sound), settings, progress);
    if (const Error* e = errorOf(made)) return *e;
    const auto& [changed, report] = *valueOf(made);
    const fs::path file = renderedFile(raw, settings.preset, now, [](const fs::path& p) {
        std::error_code ec;
        return fs::exists(p, ec);
    });
    Result<WavWriter> writer = WavWriter::create(file, 1, changed.sampleRate, bits);
    if (const Error* e = errorOf(writer)) return *e;
    WavWriter& w = std::get<WavWriter>(writer);
    if (!w.write(changed.samples) || !w.close()) return Error{ErrorKind::Io, file.string()};
    if (!writeTextFile(renderSettingsFile(file), renderSettingsText(settings, report, raw, now)))
        return Error{ErrorKind::Io, renderSettingsFile(file).string()};
    return file;
}

}  // namespace vc
