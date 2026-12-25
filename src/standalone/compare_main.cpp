// SPDX-License-Identifier: GPL-3.0-or-later
// voice-changer-compare: the Voice Difference meter for WAV files. Two files give the score and each trait;
// more give a table of every pair. See spec: Voice Difference.
#include "analysis/voice_meter.h"
#include "core/error.h"
#include "tape/wav.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {
using namespace vc;

constexpr const char* kUsage =
    "voice-changer-compare A.wav B.wav [C.wav ...]\n"
    "voice-changer-compare --profile A.wav   (the traits the meter measured, as JSON)\n";

void printPair(const VoiceDifference& d) {
    std::printf("difference %.1f of 10\n", static_cast<double>(d.score));
    std::printf("  pitch     %+.1f semitones\n", static_cast<double>(d.pitchSemitones));
    std::printf("  formants  %+.1f semitones\n", static_cast<double>(d.formantSemitones));
    std::printf("  clarity   %+.1f dB\n", static_cast<double>(d.clarityDb));
    std::printf("  tilt      %+.1f dB per octave\n", static_cast<double>(d.tiltDbPerOctave));
    std::printf("  spread    %+.1f semitones\n", static_cast<double>(d.spreadSemitones));
    std::printf("  wobble    %+.2f semitones\n", static_cast<double>(d.wobbleSemitones));
}

/// Every pair: a table in the order given, each row a file, each column the score against that file.
void printTable(const std::vector<std::string>& names, const std::vector<VoiceProfile>& profiles) {
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        std::printf("%-28s", std::filesystem::path(names[i]).stem().string().substr(0, 27).c_str());
        for (std::size_t j = 0; j < profiles.size(); ++j)
            std::printf(" %4.1f", static_cast<double>(compareVoices(profiles[i], profiles[j]).score));
        std::printf("\n");
    }
}

}  // namespace

/// Print the traits of one file as JSON, for tuning tools.
int printProfile(const char* file) {
    const Result<MonoSound> r = readWav(file);
    if (const Error* e = errorOf(r)) {
        std::fprintf(stderr, "%s\n", describe(*e).c_str());
        return 1;
    }
    const VoiceProfile p = profileVoice(valueOf(r)->samples, static_cast<float>(valueOf(r)->sampleRate));
    std::printf("{\"voiced\": %s, \"pitched\": %s, \"pitch\": %.4f, \"spread\": %.4f, \"wobble\": %.4f, \"clarity\": %.4f, \"tilt\": %.4f, \"shape\": [",
                p.voiced ? "true" : "false", p.pitched ? "true" : "false", static_cast<double>(p.pitchSemitones), static_cast<double>(p.spreadSemitones),
                static_cast<double>(p.wobbleSemitones), static_cast<double>(p.clarityDb), static_cast<double>(p.tiltDbPerOctave));
    for (std::size_t i = 0; i < p.shape.size(); ++i) std::printf("%s%.3f", i ? ", " : "", static_cast<double>(p.shape[i]));
    std::printf("]}\n");
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--profile") == 0) return printProfile(argv[2]);
    if (argc < 3 || std::strcmp(argv[1], "--help") == 0) {
        std::fputs(kUsage, argc < 3 ? stderr : stdout);
        return argc < 3 ? 2 : 0;
    }
    std::vector<std::string> names;
    std::vector<VoiceProfile> profiles;
    for (int i = 1; i < argc; ++i) {
        const Result<MonoSound> r = readWav(argv[i]);
        if (const Error* e = errorOf(r)) {
            std::fprintf(stderr, "%s\n", describe(*e).c_str());
            return 1;
        }
        VoiceProfile p = profileVoice(valueOf(r)->samples, static_cast<float>(valueOf(r)->sampleRate));
        if (!p.voiced) std::fprintf(stderr, "No sound found in %s\n", argv[i]);
        else if (!p.pitched) std::fprintf(stderr, "No pitch found in %s: only its sound colour is compared\n", argv[i]);
        names.emplace_back(argv[i]);
        profiles.push_back(std::move(p));
    }
    if (profiles.size() == 2) {
        printPair(compareVoices(profiles[0], profiles[1]));
    } else {
        printTable(names, profiles);
    }
    return 0;
}
