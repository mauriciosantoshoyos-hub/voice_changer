# Spec review log

## v0.1 (2026-12-25)

- **What:** first spec, written together with the first build.
- **Why:** the request was a live voice changer in the voice_changer repository, on Synthia's stack, with 20 male and 20 female believable presets, preset saving, recording of the raw and the changed sound, and GPL v3.
- **Decided:** see the list "Decided here" in spec.md. The main choices are Target Pitch instead of a fixed shift, learning the speaker's pitch, a peak-locked phase vocoder with true-envelope Formant correction, and Listen off at first.
