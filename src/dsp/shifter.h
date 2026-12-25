// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/biquad.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vc {

/// @brief How the Shifter changes one block of sound. Plain values, made fresh for every block.
struct ShiftControl {
    float pitchRatio = 1.f;    // output pitch ÷ input pitch; 2 is an octave up
    float formantRatio = 1.f;  // how far the Formants move: above 1 sounds like a smaller person
    float breath = 0.f;        // 0..1, how much breath noise to add along the voice
    float tremor = 0.f;        // 0..1, a slow wobble of pitch (up to ±0.7 semitone) and level, around 5.5 Hz
    float rasp = 0.f;          // 0..1, how uneven each grain's timing and strength is: roughness
    float robot = 0.f;         // 0..1, how far each grain's pitch is pulled to targetHz, flattening the melody
    float growl = 0.f;         // 0..1, how much softer every second grain is: a rumble an octave down
    float targetHz = 0.f;      // the Target Pitch, for robot
    float ownPitchHz = 150.f;  // the speaker's usual pitch; readings far from it are taken for errors
    // The pitch where marks are being made, when a whole-clip analysis already knows it (Render):
    // -1 means detect it live, 0 means no pitch here.
    float knownPitchHz = -1.f;

    bool operator==(const ShiftControl&) const = default;
};

/// @brief One analysis mark: a point the Shifter cuts a grain around.
struct Mark {
    int64_t at = 0;      // absolute input sample
    float period = 0.f;  // samples to the next mark
    bool voiced = false;
};

/// @brief Everything a running Shifter remembers. Owned by the audio thread.
///
/// The buffers are made once by makeShifter() and then changed in place, because the audio thread
/// may not allocate (coding-style: audio exception). Only runShifter() touches them.
struct ShifterState {
    float rate = 48000.f;
    int latency = 2048;           // samples from input to output
    int unvoicedPeriod = 240;     // grain spacing where there is no pitch: 5 ms
    std::vector<float> hann;      // one Hann window, made once and read at any grain length
    std::vector<float> input;     // ring of the last samples, by absolute index
    std::vector<float> output;    // ring that grains are added into, by absolute index
    int64_t written = 0;          // input samples taken so far
    // Pitch: YIN on a copy at a quarter of the rate.
    int decimation = 4;
    BiquadCoeffs antiAlias;
    BiquadState antiAlias1, antiAlias2;
    std::vector<float> slow, slowWindow, scratch, region;
    std::size_t slowAt = 0;
    int slowFill = 0, sinceDetect = 0;
    float period = 0.f;           // current pitch period in samples; 0 while unvoiced
    float pendingPeriod = 0.f;    // a reading far from the current one, waiting to be confirmed
    int unvoicedCount = 0;
    // Marks
    std::vector<Mark> marks;      // ring of analysis marks ahead of the synthesis point
    std::size_t markHead = 0, markCount = 0;
    double nextSynthesis = 0.0;   // where the next grain goes, in output samples
    // Breath
    BiquadCoeffs breathLow, breathHigh;
    BiquadState breathState1, breathState2;
    float breathLevel = 0.f;
    uint32_t noise = 0x9E3779B9u;
    // Tremor and Rasp: where the wobble is, how fast it goes now, the grains' own random numbers, and
    // whether this grain is the stronger or the weaker of a pair.
    float tremorPhase = 0.f, tremorHz = 5.5f;
    uint32_t grainNoise = 0x2545F491u;
    bool weakGrain = false;
};

/// @brief Return a Shifter for sound at `rate` Hz, with every buffer made.
ShifterState makeShifter(float rate);

/// @brief Return how many samples the Shifter delays the sound by.
int shifterLatency(const ShifterState& s);

/// @brief Change the pitch and Formants of `in` and write the result to `out`, which may be the same buffer.
///
/// Pitch-synchronous overlap-add (TD-PSOLA): the voice is cut into grains two periods long, centred one
/// pitch period apart, and laid down again at the new period. Each grain keeps the shape of the throat
/// and mouth, so the voice keeps its own Formants; stretching or squeezing each grain moves them as
/// `control.formantRatio` says. Breath, consonants and silence pass through at their own pace.
/// See spec: Shifter.
/// @param s       The Shifter's state, changed in place.
/// @param control How to shift this block.
/// @param in      Mono samples.
/// @param out     Room for as many samples as `in` has.
void runShifter(ShifterState& s, const ShiftControl& control, std::span<const float> in, std::span<float> out);

/// @brief Take one pitch reading into the Shifter's current period, as it does 200 times a second.
/// Readings far from the Own Pitch are ignored, a jump of over half an octave must be heard twice, and the
/// voice counts as stopped only after three readings without pitch (15 ms).
/// @param s The Shifter whose period changes.
/// @param c Supplies the Own Pitch the reading is checked against.
/// @param hz The reading in Hz; 0 when no pitch was heard.
void takeShifterReading(ShifterState& s, const ShiftControl& c, float hz);

/// @brief Return the offset, within ±`reach`, at which `x` around `candidate` looks most like it does
/// around `previous`. Pitch marks then stay on the same point of each cycle. Exposed for tests.
/// @param x         The signal, indexed so that both windows fit.
/// @param previous  Centre of the window to match.
/// @param candidate Where the next mark is expected.
/// @param halfWidth Half the length of the compared windows.
/// @param reach     How far from `candidate` to look, either way.
int bestAlignment(std::span<const float> x, std::size_t previous, std::size_t candidate, int halfWidth, int reach);

}  // namespace vc
