// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/prefs.h"
#include "engine/engine.h"

#include <SDL.h>

#include <string>
#include <vector>

namespace vc {

/// @brief The sound card: a microphone device that feeds the Engine and an output device that it plays on.
///
/// A plain stateful object at the edge (coding-style: shell). SDL calls its callbacks on threads of its own.
class AudioIo {
public:
    explicit AudioIo(Engine& engine) : engine_(engine) {}
    AudioIo(const AudioIo&) = delete;
    AudioIo& operator=(const AudioIo&) = delete;
    ~AudioIo() { close(); }

    /// @brief Close what is open and open the devices in `prefs`, or the system's defaults if that fails.
    void open(const UiPrefs& prefs);
    void close();
    bool hasInput() const { return input_ != 0; }
    bool hasOutput() const { return output_ != 0; }
    /// @brief Report whether `id`, from an SDL device event, is one of the devices in use.
    bool uses(SDL_AudioDeviceID id) const { return id == input_ || id == output_; }
    /// What runs, or why nothing does.
    const std::string& status() const { return status_; }
    /// @brief Return the names of the devices: microphones when `capture` is set, else outputs.
    static std::vector<std::string> devices(bool capture);

private:
    static void SDLCALL playback(void* self, Uint8* stream, int bytes);
    static void SDLCALL capture(void* self, Uint8* stream, int bytes);
    SDL_AudioDeviceID openDevice(const std::string& name, bool capture, const UiPrefs& prefs, SDL_AudioSpec& got);

    Engine& engine_;
    SDL_AudioDeviceID input_ = 0, output_ = 0;
    std::string status_;
};

}  // namespace vc
