# Spec review log

## v0.6 (2026-12-25)

- **What:** Tremor and Rasp Voice Settings (5.3, 5.5); all 40 Factory Presets retuned so each scores at least 3 against M's own voice and every pair at least 2 (5.5); the Voice Difference meter (5.15) with a linear-prediction envelope, a clarity measure between 1 and 5 kHz and a tremor trait; the meter in the Recordings box; checkboxes with Select all and Delete selected (5.7).
- **Also:** Record saves only the raw file (5.6); changed versions come from Render.
- **Why:** M asked for the meter, said Grandfather sounded much like their own voice (it scored 2.3), asked for checkboxes to delete many recordings at once, and asked to record only raw.
- **Decided:** Tremor only in the old voices; the search kept each Preset within a band around its character; the meter's units and curve as in 5.15.

## v0.5, third change (2026-12-25)

- **What:** Render (5.14): change a saved raw file afterwards with any voice, on its own thread, with the whole clip's pitch and level known first; file named after the raw timestamp and the voice, a settings file next to it; voice-changer-render renders this way by default.
- **Why:** M asked to "capture raw, without filter, then apply filter", with each rendered track keeping the raw file's timestamp and adding the filter's name.

## v0.5, second change (2026-12-25)

- **What:** a Sound devices box in the main window (In, Out, buffer, rate, delay, dropouts, Cushion) instead of Settings (5.9, 5.10); a playback Volume with a meter (5.7, `playback_db`); Learn My Pitch takes the median of a Pitch Histogram instead of a running average (5.4).
- **Also:** the Recordings list shows one line per file (Track: Raw, Live, Render) instead of one per Recording with Raw and Changed buttons (5.7); Delete removes one file.
- **Why:** M asked for playback volume, for the devices in the main window, and to "get rid of the raw and changed, just list each track". M's USB recordings showed the running average chasing the high start of each phrase, so Older Man came out at 103 Hz instead of 108.

## v0.5 (2026-12-25)

- **What:** the engine now runs and records all microphone sound and keeps the Changed Voice in a queue with a growing Cushion (5.9, 5.13); the Limiter looks ahead 1 ms and glides instead of stepping, with a 150 ms release (5.2); Auto Level aims at -24 dBFS, at most +18 dB (5.2); a voice counts as stopped after three missed pitch readings (5.3); latency is 46 ms; new tests for a bursty microphone and for the Limiter's gain.
- **Why:** M asked why the sound still drops out and sounds crunchy, with a new raw and Older Man recording.
- **Found:** every silent gap in the Older Man file is in the raw file too, at the same moments (1.0 s at the start, 1.8 s at 6.0 s, 0.2 s at 9.2 and 9.8 s, 1.1 s at 10.4 s): the Bluetooth headset's own noise cancelling muted the microphone. The live file was about 14 dB louder than the raw one, so the Limiter worked on loud syllables, and its instant gain steps flattened their starts: a render with +14 dB through the old Limiter has the same glitch at 5.48 s as the live file, and the new one doesn't. The old engine also threw away microphone sound that came in bursts and cut to silence on an underrun, which could cut pieces out of both Recordings and click while listening.
- **Decided:** see "Decided here".

## v0.4 (2026-12-25)

- **What:** added the Microphone stage and box (5.2: Mic Gain, Auto Level, Limiter, Clip light, the Gate moved out of Presets), the Grains engine as the default Shifter with the phase vocoder kept as Spectral (5.3), faster learning of the Own Pitch (5.4), retuned Formant Scales (5.5), dropout reporting (5.8, 5.9) and a section on real-time audio (5.13). Sections renumbered.
- **Why:** M tried it on real hardware: "the mic keeps clipping and the changed voice sounds synthetic", and asked for mic controls and sound-processing best practices (buffering, caching).
- **Found in M's recordings:** the raw file never reached full scale (peak -11.6 dBFS, speech around -31 dBFS), so nothing clipped digitally. It is band-limited at 7 kHz, as a Bluetooth headset sends it, and a third of it is exact silence where the headset's own noise cancelling closed. The old Gate (-55 dB, 3 dB per dB) took up to 13 dB off quiet speech, which cut word endings. The Own Pitch started at 120 Hz against M's 108 Hz and learned slowly, so Big Guy came out at 81 Hz instead of 90.
- **Decided:** see "Decided here" in spec.md: Grains by default with Spectral as a choice, the Gate as a microphone setting, Auto Level on, smaller Formant shifts for female voices, 45 ms delay.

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

## v0.6 → v0.7 (2026-12-25)

- **Changed:** added Effects (5.16): vocoder, growl, drive, ring, metal, crush, robot, reverb; 80 Factory Presets in four new Groups (male and female monsters and robots); Group combo in Save as; Formant Scale range 0.6 to 1.6; the meter compares a voice whose pitch is lost by colour only.
- **Why:** M asked for 20 each of male and female monsters and robots. Pitch and Formants alone can't make a machine or a beast.
- **Decided:** monsters and robots are held at least 2 apart within their own Group (measured lowest 2.1 on M's two longer USB recordings), not across Groups; Effects go after Tone and before Level.

## v0.7 → v0.8 (2026-12-25)

- **Changed:** added the Input Filters (5.17): high-pass, EQ, de-esser, compressor, output level and Limiter, each with a switch, kept in ui.json; the Limiter moved to the end of the Microphone stage; two meters (In and Recorded); the Raw Recording is now saved after the Microphone stage; Render turns the filters off but for the high-pass and the Limiter.
- **Why:** M asked for "common voice track filters, like compressor, gain" on the recording, and asked why the raw recording was faint while the meter looked fine. The meter showed the sound after Mic Gain and Auto Level; the file was saved before them. M's microphone arrives at about -50 dBFS.
- **Decided:** one file per recording, after the filters (no untouched copy); defaults on and gentle; Gate before the compressor.
- **v0.8, later the same day:** the Input Filters' sliders became knobs, grouped per stage under each switch, at M's ask ("make the voice filters knobs... so much easier to read").

## v0.8 → v0.9 (2026-12-25)

- **Changed:** the panel sleeps between frames (60 fps for a second after input, 30 fps otherwise, 5 fps while hidden) instead of relying on vsync; the buffer default is 512 (from 256), and old settings files with 256 move to 512; ui.json version 2.
- **Why:** M's mouse, keyboard and other programs' sound lagged while the app ran, and only then. Measured under a virtual X screen with no vsync, v0.8's drawing loop kept about three of four cores busy; v0.9 uses under one there, nearly all of it software rendering. The voice processing itself uses 3 to 5% of one core.
- **Decided:** keep vsync on as well, to avoid tearing; note in Sound devices that a Bluetooth headset mic can disturb a Bluetooth keyboard.

## v0.9 → v0.10 (2026-12-25)

- **Changed:** waveforms (small per file, large for the chosen one, click or drag to seek), a new Recordings layout (one block per Recording, rows with Group-colored tags), the Input Filters as a wrapping grid of blocks, Render several voices (picking in the list, worker threads at nice 10 leaving two cores free, Cancel), Export for tuning (.zip parts under 28 MB, half-rate 16-bit WAVs, a manifest).
- **Why:** M asked for waveforms and a clearer Recordings section, the filters as a grid that stays horizontal per filter, and rendering with many voices to send samples for tuning.
- **Decided:** waveforms scaled to each file's own peak; a batch uses each Preset as saved; no FLAC dependency, split into parts instead.

## v0.10 → v0.11 (2026-12-25)

- **Checked M's full export** (the 5 s recording of 14:39:45 and all 120 Renders): every Render has the raw file's length and no clipped samples; the raw file went through the Input Filters (no rumble, the Gate quietening the pauses) but peaks at -24 dBFS, because Auto Level climbs 3 dB a second from 0 dB; seven robots with bit crush broke quiet speech into bursts.
- **Changed:** bit crush steps set against the recent peak, with none at zero; Auto Level remembered (`auto_level_db`); Export refuses a Recording with no Renders; 51 Presets retuned on all three recordings, within each Group; a test renders every Factory Preset on a faint voice and checks length, clipping and chops.
- **Decided:** people's Presets, like monsters and robots, are held apart within their Group only.
