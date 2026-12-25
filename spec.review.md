# Spec review log

## v0.3 (2026-12-25)

- **What:** added Playback (5.6): a Recordings box that lists Recordings, plays the raw or the changed file, switches at the same moment, seeks and deletes. The Guide now folds to a thin strip instead of disappearing. Sections renumbered.
- **Why:** M asked to play back clips in the app, and to make the help panel collapsible.
- **Decided:** Listen is muted during playback; files are read whole into memory; Space plays and stops; the » and « buttons fold and open the Guide.

## v0.2 (2026-12-25)

- **What:** added the Guide (5.9), the `show_guide` setting, its tests and the glossary entry. First launch now uses Everyday Man's own Voice Settings, so it no longer shows as edited.
- **Why:** M said the panel is small and asked for a tutorial, and asked whether they can talk and hear only the changed voice in their headset.
- **Decided:** the Guide is a column beside the controls, shown at first; it covers every control, making a voice believable, recording, feedback and hearing only the changed voice.

## v0.1 (2026-12-25)

- **What:** first spec, written together with the first build.
- **Why:** the request was a live voice changer in the voice_changer repository, on Synthia's stack, with 20 male and 20 female believable presets, preset saving, recording of the raw and the changed sound, and GPL v3.
- **Decided:** see the list "Decided here" in spec.md. The main choices are Target Pitch instead of a fixed shift, learning the speaker's pitch, a peak-locked phase vocoder with true-envelope Formant correction, and Listen off at first.
