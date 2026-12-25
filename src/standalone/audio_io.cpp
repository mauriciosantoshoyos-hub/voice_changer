// SPDX-License-Identifier: GPL-3.0-or-later
#include "standalone/audio_io.h"

#include <cstdio>
#include <span>

namespace vc {

void SDLCALL AudioIo::playback(void* self, Uint8* stream, int bytes) {
    auto* io = static_cast<AudioIo*>(self);
    io->engine_.render(reinterpret_cast<float*>(stream), bytes / static_cast<int>(2 * sizeof(float)));
}

void SDLCALL AudioIo::capture(void* self, Uint8* stream, int bytes) {
    auto* io = static_cast<AudioIo*>(self);
    const std::size_t n = static_cast<std::size_t>(bytes) / sizeof(float);
    io->engine_.pushInput(std::span<const float>(reinterpret_cast<const float*>(stream), n));
}

std::vector<std::string> AudioIo::devices(bool capture) {
    std::vector<std::string> out;
    const int iscapture = capture ? 1 : 0;
    for (int i = 0; i < SDL_GetNumAudioDevices(iscapture); ++i)
        if (const char* name = SDL_GetAudioDeviceName(i, iscapture)) out.emplace_back(name);
    return out;
}

SDL_AudioDeviceID AudioIo::openDevice(const std::string& name, bool isCapture, const UiPrefs& prefs, SDL_AudioSpec& got) {
    SDL_AudioSpec want{};
    want.freq = prefs.sampleRate;  // both devices at the same rate; SDL converts if the card can't
    want.format = AUDIO_F32SYS;
    want.channels = isCapture ? 1 : 2;
    want.samples = static_cast<Uint16>(prefs.bufferSize);
    want.callback = isCapture ? capture : playback;
    want.userdata = this;
    const int changes = isCapture ? 0 : SDL_AUDIO_ALLOW_SAMPLES_CHANGE;
    const int capture = isCapture ? 1 : 0;
    if (!name.empty()) {
        if (const SDL_AudioDeviceID id = SDL_OpenAudioDevice(name.c_str(), capture, &want, &got, changes)) return id;
    }
    return SDL_OpenAudioDevice(nullptr, capture, &want, &got, changes);
}

void AudioIo::open(const UiPrefs& prefs) {
    close();
    SDL_AudioSpec out{}, in{};
    output_ = openDevice(prefs.outputDevice, false, prefs, out);
    const std::string outputProblem = output_ ? "" : SDL_GetError();
    const int rate = output_ ? out.freq : prefs.sampleRate;
    const int block = output_ ? out.samples : prefs.bufferSize;
    engine_.prepare(static_cast<float>(rate), block);
    input_ = openDevice(prefs.inputDevice, true, prefs, in);
    const std::string inputProblem = input_ ? "" : SDL_GetError();

    char text[160];
    std::snprintf(text, sizeof text, "%g kHz  \u00B7  %d samples", rate / 1000.0, block);
    status_ = text;
    if (!input_) status_ += "  \u00B7  no microphone: " + inputProblem;
    if (!output_) status_ += "  \u00B7  nothing to listen on: " + outputProblem;
    if (input_) SDL_PauseAudioDevice(input_, 0);
    if (output_) SDL_PauseAudioDevice(output_, 0);
}

void AudioIo::close() {
    // Closing waits for a running callback, so the Engine is never used by a device that is gone.
    if (input_) SDL_CloseAudioDevice(input_);
    if (output_) SDL_CloseAudioDevice(output_);
    input_ = output_ = 0;
}

}  // namespace vc
