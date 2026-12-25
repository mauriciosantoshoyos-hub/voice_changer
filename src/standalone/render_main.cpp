// SPDX-License-Identifier: GPL-3.0-or-later
// voice-changer-render: run a WAV file through a Preset without a sound card. By default it is a Render
// (the whole clip's pitch and level worked out first, see spec: Render); --live runs it as the live app would.
#include "core/files.h"
#include "dsp/chain.h"
#include "presets/preset.h"
#include "tape/render.h"
#include "tape/wav.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace vc;

constexpr const char* kUsage =
    "voice-changer-render --in IN.wav --out OUT.wav [--preset NAME] [--own lower|higher]\n"
    "                     [--own-pitch-hz HZ] [--no-learn] [--bits 16|24|32]\n"
    "                     [--mic-gain-db DB] [--no-auto-level] [--gate-db DB] [--live]\n"
    "Without --live it renders: pitch and level come from the whole clip, and the --own-pitch-hz,\n"
    "--no-learn, --mic-gain-db and --no-auto-level options don't apply.\n"
    "Environment: VC_PRESET_DIR (the Factory Presets)\n";

struct Options {
    std::string in, out, preset;
    VoiceType own = VoiceType::Lower;
    std::optional<float> ownPitchHz;
    bool learn = true;
    bool live = false;
    int bits = 24;
    MicSettings mic;
};

/// Return the options, or an error message for a wrong command line.
Result<Options> parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (a == "--in" && hasValue) {
            o.in = argv[++i];
        } else if (a == "--out" && hasValue) {
            o.out = argv[++i];
        } else if (a == "--preset" && hasValue) {
            o.preset = argv[++i];
        } else if (a == "--own" && hasValue) {
            o.own = std::strcmp(argv[++i], "higher") == 0 ? VoiceType::Higher : VoiceType::Lower;
        } else if (a == "--own-pitch-hz" && hasValue) {
            o.ownPitchHz = static_cast<float>(std::atof(argv[++i]));
        } else if (a == "--mic-gain-db" && hasValue) {
            o.mic.gainDb = static_cast<float>(std::atof(argv[++i]));
        } else if (a == "--gate-db" && hasValue) {
            o.mic.gateDb = static_cast<float>(std::atof(argv[++i]));
        } else if (a == "--no-auto-level") {
            o.mic.autoLevel = false;
        } else if (a == "--live") {
            o.live = true;
        } else if (a == "--no-learn") {
            o.learn = false;
        } else if (a == "--bits" && hasValue) {
            o.bits = std::atoi(argv[++i]);
        } else {
            return Error{ErrorKind::Invalid, a};
        }
    }
    if (o.in.empty() || o.out.empty()) return Error{ErrorKind::Invalid, "--in and --out are needed"};
    if (o.bits != 16 && o.bits != 24 && o.bits != 32) return Error{ErrorKind::Invalid, "--bits must be 16, 24 or 32"};
    return o;
}

std::optional<Preset> findPreset(const std::string& name) {
    const PresetList list = loadPresets(factoryPresetDir(), userPresetDir());
    for (const Preset& p : list.presets)
        if (p.name == name) return p;
    return std::nullopt;
}

/// Write `sound` to `path`. Says why on stderr when it can't.
bool save(const std::string& path, const MonoSound& sound, int bits) {
    Result<WavWriter> made = WavWriter::create(path, 1, sound.sampleRate, bits);
    if (const Error* e = errorOf(made)) {
        std::fprintf(stderr, "%s\n", describe(*e).c_str());
        return false;
    }
    WavWriter& writer = std::get<WavWriter>(made);
    return writer.write(sound.samples) && writer.close();
}

/// Render `sound` with the voice in `control`, the way the app's Render does.
int renderFile(const Options& o, const MonoSound& sound, const ChainControl& control) {
    const RenderSettings settings{o.preset, control.voice, VoiceEngine::Grains, control.own.formantScale, o.mic.gateDb};
    const auto made = renderSound(sound, settings, [](float) { return true; });
    if (const Error* e = errorOf(made)) {
        std::fprintf(stderr, "%s\n", describe(*e).c_str());
        return 1;
    }
    std::fprintf(stderr, "own pitch %.0f Hz, gain %+.1f dB\n", static_cast<double>(valueOf(made)->second.ownPitchHz),
                 static_cast<double>(valueOf(made)->second.gainDb));
    return save(o.out, valueOf(made)->first, o.bits) ? 0 : 1;
}

int run(const Options& o) {
    const Result<MonoSound> read = readWav(o.in);
    if (const Error* e = errorOf(read)) {
        std::fprintf(stderr, "%s\n", describe(*e).c_str());
        return 1;
    }
    const MonoSound& sound = *valueOf(read);
    ChainControl control;
    if (!o.preset.empty()) {
        const auto preset = findPreset(o.preset);
        if (!preset) {
            std::fprintf(stderr, "No preset named \"%s\"\n", o.preset.c_str());
            return 1;
        }
        control.voice = preset->voice;
    }
    control.own = typicalVoice(o.own);
    if (!o.live) return renderFile(o, sound, control);
    if (o.ownPitchHz) control.own.pitchHz = *o.ownPitchHz;
    control.learn = o.learn;
    control.mic = o.mic;

    ChainState chain = makeChain(static_cast<float>(sound.sampleRate));
    const std::size_t latency = static_cast<std::size_t>(chainLatency(chain));
    // Run the latency's worth of silence after the end, then drop it from the start, so the output lines up.
    std::vector<float> input = sound.samples;
    input.resize(input.size() + latency, 0.f);
    std::vector<float> output(input.size());
    ChainReport last;
    for (std::size_t at = 0; at < input.size(); at += 256) {
        const std::size_t n = std::min<std::size_t>(256, input.size() - at);
        last = runChain(chain, control, std::span<const float>(input.data() + at, n), std::span<float>(output.data() + at, n));
    }
    Result<WavWriter> made = WavWriter::create(o.out, 1, sound.sampleRate, o.bits);
    if (const Error* e = errorOf(made)) {
        std::fprintf(stderr, "%s\n", describe(*e).c_str());
        return 1;
    }
    WavWriter& writer = std::get<WavWriter>(made);
    const bool ok = writer.write(std::span<const float>(output.data() + latency, sound.samples.size())) && writer.close();
    std::fprintf(stderr, "own pitch at the end: %.0f Hz\n", static_cast<double>(last.ownPitchHz));
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--help") == 0) {
            std::fputs(kUsage, stdout);
            return 0;
        }
    const Result<Options> options = parseArgs(argc, argv);
    if (const Error* e = errorOf(options)) {
        std::fprintf(stderr, "%s\n%s", describe(*e).c_str(), kUsage);
        return 2;
    }
    return run(*valueOf(options));
}
