# Voice Changer: Spec v0.3

## 1. Goal

Voice Changer takes the sound of a microphone and changes the voice in it while you speak, so you sound like another person. It comes with 20 male and 20 female Presets, lets you save Presets of your own, and records the Raw Recording and the Changed Recording side by side, and plays them back.

## 2. Principle

**Believable over impressive.** A changed voice should sound like a person who could exist, not like an effect. When a choice trades realism for drama, realism wins. That is why the app moves Pitch and Formants separately, keeps the speaker's own intonation, and limits every shift to one octave.

## 3. Scope

- **Platform:** Linux, X11 (i3 is the target desktop). Built and packaged with Guix. Other Linux systems build it with CMake.
- **Stack:** the same as Synthia: C++20, Dear ImGui with SDL2 and OpenGL 3.3, nlohmann/json, doctest, the Inter font built in. No Qt.
- **Hardware:** any microphone and any output that SDL2 can open (PulseAudio, PipeWire or ALSA). Headphones are needed to listen, or the speakers feed back into the microphone.
- **License:** GPL-3.0-or-later. Vendored libraries keep their own licenses (see `third_party/README.md`).
- **Out of scope:** Windows and macOS, plugins (VST3, CLAP, LV2), a virtual microphone for other programs, singing correction, effects like robot or echo, network streaming.

## 4. Architecture

One program, `voice-changer`, plus a command-line tool, `voice-changer-render`, that runs a WAV file through a Preset without a sound card.

| Part | Files | What it does |
|---|---|---|
| DSP core (pure, or state changed in place on the audio thread) | `src/dsp/` | FFT, biquads, pitch detection, the Shifter, the Voice Chain |
| Presets | `src/presets/preset.*` | Preset type, reading and writing Preset files, the two folders |
| Settings | `src/core/prefs.*`, `src/core/files.*` | ui.json, folders, timestamps, safe file names |
| Engine | `src/engine/engine.*` | links the microphone, the Voice Chain, the output and the Recorder |
| Recorder | `src/tape/recorder.*`, `src/tape/wav.*` | writes the two WAV files on a thread of its own |
| Playback | `src/tape/takes.*`, `src/engine/player.*` | finds the Recordings in the folder; plays one on the output |
| Panel | `src/gui/` | Dear ImGui panel, theme and widgets taken from Synthia |
| Shell | `src/standalone/` | window, SDL audio devices, main loop, the render tool |

**Threads.** SDL's capture callback pushes microphone samples into a lock-free queue. SDL's playback callback takes them out, runs the Voice Chain and hands the result to the speakers and the Recorder. The Recorder's own thread writes files. The main thread draws the panel and sends new settings through another lock-free queue. The audio threads never lock, allocate or touch files.

**When there is no output device,** the main thread runs the Voice Chain on whatever the microphone delivered, so recording still works.

**Skills the code follows:** coding-style (functional core, thin stateful shell, errors as values, docstrings), guix. The app writes no log files (see 7).

## 5. Features

### 5.1 Voice Chain

Every block of microphone sound goes through these steps, in this order:

1. **Rumble filter:** a 70 Hz high-pass.
2. **Gate:** turns quiet sound down by 3 dB for each dB under the threshold, so a fan or the room isn't turned into noise. `gate_db` of -90 turns it off.
3. **Pitch detection:** YIN on a copy at about 12 kHz, 200 times a second. Feeds Learn My Pitch and the panel's readout.
4. **Shifter:** see 5.2.
5. **Tone:** warmth (low shelf at 200 Hz), presence (bell at 3 kHz), air (high shelf at 8 kHz).
6. **Level** (`output_db`), then a **soft limit** that leaves sound under 0.8 alone and never passes 1.0.

Changing Preset glides the shift over about 80 ms, so there is no jump.

**Compare** passes the microphone through unchanged, for listening to the difference. Recordings still get both files.

### 5.2 Shifter

A peak-locked phase vocoder (Laroche and Dolson, 1999) with a 2048-sample FFT and a 512-sample hop at 44.1 or 48 kHz.

- Each spectral peak moves with the bins around it and keeps their phase relation. This keeps a voice clear instead of phasey.
- The Spectral Envelope is measured each frame with the true-envelope method (cepstral smoothing, raised onto the peaks three times). Its smoothing follows the Own Pitch: quefrencies up to half the speaker's period are kept.
- After the pitch moves, each bin is corrected so the envelope ends up where the Formant Ratio says. Pitch and Formants move independently.
- Corrections are capped at +20 dB, so quiet valleys don't become hiss.
- Breath adds noise shaped by the moved envelope, fading in from 700 Hz to 2 kHz.
- **Latency:** 1536 samples (32 ms at 48 kHz) plus the two device buffers. The panel shows the total.
- **Limits:** Pitch Ratio 0.5 to 2, Formant Ratio 0.6 to 1.6.

### 5.3 Own Voice and Learn My Pitch

The shift is worked out from who is speaking, so one Preset sounds right for anyone.

- **Voice Type:** *Lower* (a typical man: 120 Hz, Formant Scale 1.00) or *Higher* (a typical woman: 210 Hz, Formant Scale 1.17). It sets the Own Formant Scale and the starting Own Pitch.
- **Learn My Pitch** (on by default): each pitch heard moves the Own Pitch a little, in octaves, so most of the way to a new speaker takes about 4 seconds of speech. One wild reading moves it by half a semitone at most. The learned value is saved and used at the next start.
- **Start over** goes back to the Voice Type's pitch. Choosing the other Voice Type does too.
- With learning off, the user sets the Own Pitch with a slider.
- **Pitch Ratio** = Target Pitch ÷ Own Pitch. **Formant Ratio** = Formant Scale ÷ Own Formant Scale. Using ratios keeps the speaker's own rise and fall, which is much of what makes speech sound human.

### 5.4 Presets

A Preset is a name, a group, a description and these Voice Settings:

| Field | Range | Default | Meaning |
|---|---|---|---|
| `pitch_hz` | 60 to 400 | 120 | Target Pitch |
| `formant_scale` | 0.75 to 1.4 | 1.0 | Formant Scale |
| `breath` | 0 to 1 | 0 | breath noise |
| `warmth_db` | -12 to 12 | 0 | low shelf at 200 Hz |
| `presence_db` | -12 to 12 | 0 | bell at 3 kHz |
| `air_db` | -12 to 12 | 0 | high shelf at 8 kHz |
| `gate_db` | -90 to -20 | -60 | Gate threshold; -90 is off |
| `output_db` | -24 to 12 | 0 | level |

- **Factory Presets:** 20 male (82 to 165 Hz, Formant Scale 0.88 to 1.07) and 20 female (165 to 245 Hz, 1.10 to 1.24). They are read-only.
- **User Presets:** saved in the user's folder. A User Preset with the same name as a Factory Preset hides it; deleting the User Preset brings the Factory one back.
- **Choosing** a Preset puts its Voice Settings in use. Turning a knob makes it *edited*; the title says so.
- **Save** writes into a User Preset. On a Factory Preset it opens *Save as*, so built-in Presets never change.
- **Save as** asks for a name, a description and a list (male, female, other). A name that is taken by a User Preset replaces it, and the dialog says so.
- **Revert** goes back to the Preset as saved. **Delete** (User Presets only) asks first.
- **Bad files:** a file that isn't valid JSON or has no name is skipped, and the panel says how many couldn't be read (the tooltip lists them). Values out of range are clamped; missing ones get the default.
- **No presets found** (the folder is missing): the panel says so, and the app still runs with the Voice Settings in use.

### 5.5 Recording

- **Record** (or Ctrl R) starts two WAV files at once in the Recording Folder:
  - `YYYY-MM-DDTHHMMSS-raw.wav`: the microphone as it was, before any filter.
  - `YYYY-MM-DDTHHMMSS-changed-<Preset>.wav`: the Changed Voice.
- Both are mono, at the device's sample rate, in 16-bit, 24-bit (default) or 32-bit float.
- **Lined up:** the start of the Changed Recording skips the Shifter's latency, so sample *n* of both files is the same moment.
- Headers are kept up to date every second, so a crash leaves playable files.
- Files are never written over. If either file can't be made, nothing records and the status line says why.
- **Disk full** or a write error stops the Recording and says so. If the disk is so slow that the 10-second queue fills, the files are finished and the panel says some sound was lost.
- **Changing the sound devices** or sample rate stops a running Recording first.
- **Stop** finishes the files a moment later; the panel says "Saved …" with both names.
- **Open folder** opens the Recording Folder (made if needed) in the file manager.

### 5.6 Playback

The *Recordings* box, under *Listen and record*, plays back what the app recorded.

- **List:** every Recording in the Recording Folder, newest first: date and time, the Preset used ("(raw only)" when the changed file is missing) and the length. Files whose names don't follow the Recording pattern are left out.
- **When it updates:** at start, when a Recording is finished (it is then chosen), after a delete, when the Recording Folder changes, and on *Refresh*.
- **Choose** a Recording with a click; double-click plays it at once.
- **Play / Stop** (or Space): plays the chosen Recording from the position bar. Stop leaves the bar where it was; Play goes on from there. At the end of the file the bar goes back to the start.
- **Raw / Changed:** which file plays. Switching while it plays loads the other file at the same moment, so the two can be compared. A missing file's button is greyed out.
- **Position bar:** shows where it is and how long it is; dragging jumps there.
- **Listen is muted while a Recording plays,** so the live voice isn't heard over it. The live voice still runs and still records.
- **Delete…** removes both files of the chosen Recording, after asking. Not while it plays.
- The file is read whole into memory and played on the output, resampled if its rate differs from the output's. A file that can't be read gives a message on the status line and the list is read again.
- **No output device:** Play is greyed out and says why.
- Changing the sound devices stops playback.

### 5.7 Listening

- **Listen** (off at first) plays the Changed Voice on the output, with its own level (-40 to +6 dB) that doesn't change the Recording.
- Until the user has turned Listen on once, the panel shows "Put on headphones before you turn on Listen."
- **Meters** show the microphone and the Changed Voice, -60 to 0 dB. "gate closed" shows while the Gate holds sound back.

### 5.8 Sound devices

- **Settings** chooses the microphone and the output (or the system's defaults), the sample rate (44.1 or 48 kHz) and the buffer (128 to 1024).
- A chosen device that isn't there falls back to the default. A device that is unplugged makes the app open again what is there; one that appears is used when nothing was open.
- **No microphone:** Record is disabled and says why; the status line names the problem.
- **No output:** listening is impossible, recording still works.
- **Dropouts:** when the microphone is late, the output is silent for that block. When it runs ahead (two cards never run at exactly the same speed), what piles up beyond two buffers is dropped, so the delay stays short.

### 5.9 Panel

- Left: the Preset list, grouped *Male voices*, *Female voices*, *Other voices*, with a search field. User Presets carry a dot.
- Middle, top to bottom: *Your voice*, the chosen Preset's knobs and buttons, *Listen and record*, *Recordings*. It scrolls when the window is short.
- Right: the Guide (5.10). A status line at the bottom.
- Knobs work as in Synthia: drag, Shift for fine steps, double-click for the default, right-click to type a value. Every knob explains itself in its tooltip.
- **Text size:** A− and A+ change it a point at a time (8 to 32), the number goes back to 16. Ctrl −, Ctrl + and Ctrl 0 do the same.
- **Light and Dark** themes, chosen explicitly. Both, and the text size, are remembered.
- **DPI:** the window and the text follow the desktop's Xft.dpi, or `VC_SCALE`.
- **First launch:** Everyday Man is chosen with its own Voice Settings, Listen is off, the Guide is shown, the window has the same apparent size on any display.

### 5.10 Guide

A beginner's tour of the app, because the panel is small and its words are short.

- **Where:** a column on the right, beside the controls. When the window is too narrow for both (under 52 ems after the Preset list), the open Guide takes the controls' place until it is folded.
- **Folding:** the » button at the top right of the Guide, or *Guide* in the top bar, folds it to a thin strip that reads "Guide" downwards. The « button on the strip, or *Guide* again, opens it. It is open on first launch, and whether it is open is remembered (`show_guide`).
- **Sections,** each opening and closing with a click on its heading: Start here (open at first: five steps from headphones to the first Recording), Your voice, Choosing a voice, The knobs (every knob), Making it believable, Saving your own presets, Recording (raw and changed files, lined up), Playing back recordings, Listening and feedback, Hear only the changed voice, Settings and sound devices, When something is wrong.
- **Hear only the changed voice:** Listen plays only the Changed Voice, never the microphone (Compare is the one exception). The section says to pick the headset as both devices in Settings, keep Compare off, turn off the headset's sidetone, and that some of one's real voice always reaches the ears through the head.
- It uses the panel's text size and theme like everything else.
- The text lives in `src/gui/guide.cpp` as plain data, so a test can check that every control is covered.

### 5.11 voice-changer-render

`voice-changer-render --in IN.wav --out OUT.wav [--preset NAME] [--own lower|higher] [--own-pitch-hz HZ] [--no-learn] [--bits 16|24|32]`

Runs a WAV file (any channels, mixed to mono) through the Voice Chain and writes a mono file of the same length, lined up. Exit code 1 for a missing file, an unknown Preset or an existing output; 2 for a wrong command line.

## 6. Settings and saved files

| File | Where | Format |
|---|---|---|
| Settings | `$VC_CONFIG_DIR/ui.json`, else `$XDG_CONFIG_HOME/voice_changer/ui.json`, else `~/.config/voice_changer/ui.json` | JSON, below |
| User Presets | `$XDG_DATA_HOME/voice_changer/presets/<name>.json`, else `~/.local/share/voice_changer/presets/` | Preset file |
| Factory Presets | `$VC_PRESET_DIR`, else `../share/voice_changer/presets` next to the program, else `../presets` | Preset file |
| Recordings | the Recording Folder: `recording_dir`, else `$XDG_MUSIC_DIR/Voice Changer`, else `~/Music/Voice Changer` | WAV |

Every file is written to a temporary file first and then renamed, so a crash never leaves half a file. Recordings, the app's only saved files in the sense of exports, lead with the timestamp. Preset files are named after the Preset, because the user picks them by name (see Decided here).

**ui.json fields:** `version` (1), `font_size` (points), `theme` (`dark` or `light`), `window_width`, `window_height` (pixels), `input_device`, `output_device` (empty for the default), `sample_rate` (Hz), `buffer_size` (samples), `own_voice` (`lower` or `higher`), `learn_pitch`, `own_pitch_hz`, `monitor`, `monitor_db`, `recording_dir`, `recording_bits`, `preset`, `voice` (the Voice Settings in use, edits included, with the Preset field names), `seen_headphone_hint`, `show_guide`. Missing or invalid fields get their defaults; values out of range are clamped.

**Preset file fields:** `version` (1), `name`, `group` (`male`, `female` or `other`), `description`, and the fields in 5.4. Numbers are stored with two decimals.

## 7. Logging

The app writes no log files. Problems go to the status line, and the few that happen before there is a window (no display, no OpenGL) go to stderr. If logging is added later, it follows the logging skill.

## 8. Tests

`ctest --test-dir build` runs them all. They need no sound card and no display.

- **DSP:** FFT round trip and bins; biquad gains; YIN on a sine and a vowel, nothing on silence or too little sound; Own Pitch follows slowly and ignores octave jumps; Shifter keeps sound at ratio 1, moves pitch by 0.75, 1.5 and 1.75, keeps the third Formant when only pitch moves, moves it by 1.2 and 0.85 when asked, keeps silence silent; Voice Chain with blocks of odd sizes, learning, Start over, Compare; soft limit; Gate; clamping and NaN.
- **Presets:** 20 male and 20 female, all valid and believable (ranges in 5.4); round trip; broken files reported; User Preset hides and returns the Factory one; delete; names with slashes; unique names; missing folders.
- **Recording:** WAV round trip in each format; never overwrite; bad files; file names; both files lined up; finished after the audio stops; a folder that can't be made.
- **Playback:** Recording file names read back, odd names left out; grouped newest first with a missing half; the other file used when one is missing; scanning a folder and a missing one; the length from the header alone; deleting both files; the Player plays to its end in both channels, starts where asked, seeks, follows another rate, stops, and frees a replaced clip only after the audio thread moved on; the Engine mutes Listen while a Recording plays.
- **Engine:** silent until Listen, then the Changed Voice in both channels; dropout counted; delay kept short; recording without an output device.
- **Settings:** round trip; clamping; junk gives defaults; text size limits; Own Pitch from the Voice Type.
- **Panel:** draws headless in both themes, with dialogs open, with and without Presets, with the Guide open and folded, in a narrow window, with and without Recordings, playing, and with the delete dialog open; edited detection; the control sent to the audio thread; texts.
- **Guide:** every section has a title and text; every knob, button and term a beginner needs is mentioned; Start here is open at first.
- **Not tested automatically:** a real microphone, real devices coming and going, listening quality by ear, the Guix build.

## 9. Milestones

- **0.1:** everything above but the Guide.
- **0.1.1:** the Guide.
- **0.1.2 (this):** Playback, and the Guide folding to a strip.
- **0.2:** a virtual microphone (a PulseAudio or PipeWire null sink) so other programs can hear the Changed Voice.

## 10. Parked

- Export and import of Presets as files with timestamped names.
- A lower-latency mode (1024-sample FFT) for those who accept less clarity in deep voices.
- Following the pitch's range as well as its median ("expressiveness").
- Whisper and age effects (jitter, shimmer).
- Rendering a WAV file from the panel.
- Streaming long Recordings from disk instead of reading them whole, and a level control for playback.

## 11. Open questions

None right now.

## 12. Decided here (you can overrule)

- **Target Pitch, not a semitone shift.** A Preset says how high the target voice speaks; the shift is worked out from the speaker. A man and a woman both get the same voice from the same Preset.
- **Learn My Pitch is on by default**, starting from the Voice Type.
- **Phase vocoder with true-envelope Formant correction**, not PSOLA: it doesn't break when pitch detection fails on consonants or noise.
- **32 ms Shifter latency** (2048-sample FFT) so deep voices keep their harmonics apart.
- **Shifts are limited to one octave** either way; beyond that no voice sounds believable.
- **Listen is off at first** to avoid feedback through speakers.
- **Both Recording files are mono** and lined up; the changed one is named after the Preset.
- **24-bit is the default** Recording format.
- **Preset files are named after the Preset** (`Narrator.json`), not with a timestamp, so they can be found and replaced by name. Recordings carry the timestamp.
- **Factory Presets are read-only;** saving one makes a User Preset.
- **Compare** (bypass) passes the microphone through undelayed.
- **No log files;** the status line is enough for now.
- **Everyday Man** is the first Preset on first launch.
- **The Guide is a column beside the controls,** open at first and folded to a thin strip with one button, rather than a separate window or a step-by-step tour: it can be read while trying things.
- **Playback is in the main window,** under recording, with Raw and Changed switching at the same moment, because comparing the two is the reason to listen back.
- **Listen is muted during playback,** so the user hears the Recording and not themselves.
- **Recordings are read whole into memory** for playback: simple and safe on the audio thread; fine for clips of a few minutes.
- The program is called **Voice Changer** (`voice-changer`); its folders are named `voice_changer` after the repository.

## 13. Glossary

- **Changed Voice:** the sound after the Voice Chain.
- **Changed Recording:** the WAV file of the Changed Voice.
- **Compare:** passing the microphone through unchanged, to hear the difference.
- **Factory Preset:** a Preset that comes with the app; read-only.
- **Formant:** a resonance of the throat and mouth; where they lie tells a listener how big the speaker is.
- **Formant Ratio:** how far the Shifter moves the Formants: Formant Scale ÷ Own Formant Scale.
- **Formant Scale:** the size of a voice's throat and mouth as a number: 1.00 is an average adult man, about 1.17 an average adult woman. Shown as *Voice size*.
- **Guide:** the column that explains the app to a beginner (5.10).
- **Gate:** the step that turns quiet sound down, so background noise isn't changed into noise.
- **Learn My Pitch:** the app listening to the speaker and keeping the Own Pitch up to date.
- **Listen:** playing the Changed Voice on the output while speaking.
- **Own Formant Scale:** the speaker's Formant Scale, from the Voice Type.
- **Own Pitch:** how high the speaker usually speaks, in Hz.
- **Own Voice:** the Own Pitch and the Own Formant Scale together.
- **Pitch:** how high a voice is, in Hz.
- **Pitch Ratio:** how far the Shifter moves the pitch: Target Pitch ÷ Own Pitch.
- **Preset:** a named Target Voice with a description and a group.
- **Raw Recording:** the WAV file of the microphone as it was.
- **Recordings box:** the part of the panel that lists Recordings and plays them back (5.6).
- **Recording:** one Raw Recording and one Changed Recording made together.
- **Recording Folder:** where Recordings go.
- **Shifter:** the step that moves Pitch and Formants.
- **Spectral Envelope:** the smooth outline of a sound's spectrum; its peaks are the Formants.
- **Target Pitch:** the usual speaking pitch of the voice to sound like.
- **Target Voice:** the voice to sound like: a Target Pitch, a Formant Scale and the tone settings.
- **User Preset:** a Preset the user saved.
- **Voice Chain:** everything the microphone sound goes through, in order (5.1).
- **Voice Settings:** the eight values of a Target Voice (5.4).
- **Voice Type:** *Lower* or *Higher*, the kind of speaker the app starts from.
