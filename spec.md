# Voice Changer: Spec v0.11

## 1. Goal

Voice Changer takes the sound of a microphone and changes the voice in it while you speak, so you sound like another person. It comes with 20 male and 20 female Presets, lets you save Presets of your own, records the Raw Recording, renders it afterwards with any voice, and plays both back.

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
| DSP core (pure, or state changed in place on the audio thread) | `src/dsp/` | biquads, pitch detection, the Grains engine (`shifter.*`), the Spectral engine (`spectral.*`, `fft.*`), the Voice Chain with the Microphone stage |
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

1. **Microphone stage** (5.2): the high-pass, Mic Gain, Auto Level, the Gate, the Input Filters (5.17) and the Limiter. Its output is what is recorded.
2. **Shifter** (5.3), which also detects the pitch: YIN on a copy at about 12 kHz, 200 times a second. That feeds Learn My Pitch and the panel's readout.
3. **Tone:** warmth (low shelf at 200 Hz), presence (bell at 3 kHz), air (high shelf at 6 kHz, so it also works on headsets that stop at 7 kHz).
4. **Effects** (5.16), for robots and monsters. All off for people.
5. **Level** (`output_db`), then a **soft limit** that leaves sound under 0.8 alone and never passes 1.0.

Changing Preset glides the shift over about 80 ms; tone and level glide over about 30 ms (see 5.13, Real-time audio).

**Compare** passes the microphone after the Microphone stage through unchanged and without delay, for listening to the difference. It crossfades over 10 ms.

### 5.2 Microphone

A clean microphone signal matters more than anything after it. The *Microphone* box sits at the top of the controls.

- **Two meters:** *In*, the microphone as it arrives, before anything in the app; and *Recorded*, after the whole Microphone stage: what is recorded and what the voice changer hears. Their difference shows how much the app adds.
- **Clip light:** lights for two seconds whenever the microphone itself reaches full scale (0.99), before any of the app's processing. No setting in the app can repair that, so the light's tooltip and a red line under the box say to turn the microphone's own level down in the system's sound settings (for example pavucontrol).
- **Mic Gain** (`mic_gain_db`, -12 to +30 dB, default 0): added first. Changes glide over 10 ms.
- **Auto Level** (`auto_level`, on by default): watches the speech level (300 ms average) and moves its own gain towards -24 dBFS: up 3 dB a second, down 12 dB a second, between -12 and +18 dB. The target leaves about 20 dB of room for loud syllables, so the Limiter seldom works. Below -55 dBFS it counts as silence and holds its setting, so it never turns up the room. The panel shows what it adds. Its gain is remembered (`auto_level_db`, rounded to a dB, saved when it moved more than 1 dB) and is where it starts next time: from 0 dB, a 5-second Recording from M's faint microphone peaked at only -24 dBFS while it climbed.
- **Order:** the high-pass (5.17), Mic Gain, Auto Level, the Gate, the rest of the Input Filters, the Limiter.
- **Limiter** (`limiter_on`, on by default): last, a peak limiter with a ceiling of -1 dBFS, a 1 ms look-ahead and a 150 ms release, so raising the gain can't make the voice distort. It sees each peak 1 ms early and glides its gain down over that millisecond, so the gain never steps: a sudden step flattens the start of a loud syllable and is heard as a crunch (the first version did this). Everything after it, Compare included, is 1 ms later. "limiting N dB" shows while it works.
- **Gate** (`gate_db`, -90 to -20, default -65; -90 is off): 2 dB down for each dB under the threshold, at most 40 dB down, with a 100 ms hold and a 150 ms release, so quiet word endings survive. It is a microphone setting, not part of a Preset, because it depends on the room. "gate closed" shows while it holds sound back.
- The Raw Recording is the microphone after all of this: what the *Recorded* meter shows (5.6).
- **Why a recording was faint** (M's question on v0.7): M's USB microphone arrives at about -50 dBFS (peaks near -35). The meter showed it after Mic Gain and Auto Level (up to +18 dB), but the file was saved before them, so the file was 20 to 30 dB quieter than the meter. Now the file is saved after them, and the *In* meter shows the level as it arrives. Turning up the interface's own gain is still cleaner than Mic Gain.

### 5.3 Shifter

Two Voice Engines, chosen in Settings (`voice_engine`). Both move Pitch and Formants independently, and both delay the sound by the same 45 ms (the Spectral engine is padded), on top of the Limiter's 1 ms, so switching never changes the timing of Recordings.

**Grains** (the default): pitch-synchronous overlap-add (TD-PSOLA).

- The voice is cut into grains, Hann-windowed, two periods long, centred one pitch period apart. Each new mark is aligned to the last by cross-correlation over a period, so grains sit on the same point of every cycle.
- Grains are laid down again one *new* period apart. Each grain keeps the shape of the throat and mouth, so the voice keeps its Formants without any spectral processing.
- For a Formant Ratio, each grain is squeezed or stretched in time by that ratio (read with interpolation), which moves its Formants.
- Grains are made longer (up to 1.5 periods each side) when needed so that neighbours always overlap; each grain is scaled by spacing ÷ half-length, so the overlapping windows add up to the original level.
- Where there is no pitch (breath, consonants, silence), grains are 5 ms apart and keep their own pace; only the Formant Ratio applies.
- Pitch readings outside 1/2.5 to 2.5 times the Own Pitch are taken for errors; a jump of more than half an octave counts only when the next reading agrees; a voice counts as stopped after three readings (15 ms) without pitch, because a noisy microphone misses one or two and flipping between voiced and unvoiced grains sounds rough.
- Breath is band-limited noise (1.5 to 6.5 kHz) that follows the voice's level.
- **Tremor** bends each voiced grain's pitch by up to ±0.7 semitone and its level by up to ±25%, following a wobble whose rate drifts at random between 4.5 and 6.5 Hz, because a shaky old voice never wobbles at one steady rate.
- **Rasp** places each voiced grain up to 4% early or late, makes it up to 30% louder or softer at random, and every second grain up to 35% softer. Uneven timing and strength from one vibration to the next is what a listener hears as roughness.
- **Robot** (an Effect, 5.16) lays grains down at the Target Pitch instead of the speaker's pitch times the Pitch Ratio, blended by its amount: at 1 the melody is flat.
- **Growl** (an Effect) makes every second grain up to 80% weaker, together with Rasp's alternation (at most 90% weaker in all), which sounds an octave down and rough.
- Tremor, Rasp, Robot and the grain part of Growl work in the Grains engine only; the Spectral engine ignores them.

**Spectral:** a peak-locked phase vocoder (Laroche and Dolson, 1999), 2048-sample FFT, 512-sample hop, with true-envelope Formant correction capped at +20 dB, as in the first version. Smoother on breathy and noisy sound, but more synthetic on clear speech.

- **Latency:** 46 ms (2208 samples at 48 kHz: 45 ms of Shifter and 1 ms of Limiter look-ahead) plus the Cushion and the two device buffers. The panel shows the total.
- **Limits:** Pitch Ratio 0.5 to 2, Formant Ratio 0.6 to 1.6.

### 5.4 Own Voice and Learn My Pitch

The shift is worked out from who is speaking, so one Preset sounds right for anyone.

- **Voice Type:** *Lower* (a typical man: 120 Hz, Formant Scale 1.00) or *Higher* (a typical woman: 210 Hz, Formant Scale 1.14). It sets the Own Formant Scale and the starting Own Pitch.
- **Learn My Pitch** (on by default): the Own Pitch is the median of the pitches heard over about the last 30 seconds (a Pitch Histogram in quarter-semitone steps, older readings fading), once half a second of voice has been heard; until then the starting value stays. A median isn't pulled up by the high start of each phrase or by an octave error, as the first versions' running average was (on M's USB recording it sat 6% high for the first four seconds). The learned value is saved and used at the next start.
- **Start over** goes back to the Voice Type's pitch. Choosing the other Voice Type does too.
- With learning off, the user sets the Own Pitch with a slider.
- **Pitch Ratio** = Target Pitch ÷ Own Pitch. **Formant Ratio** = Formant Scale ÷ Own Formant Scale. Using ratios keeps the speaker's own rise and fall, which is much of what makes speech sound human.

### 5.5 Presets

A Preset is a name, a group, a description and these Voice Settings:

| Field | Range | Default | Meaning |
|---|---|---|---|
| `pitch_hz` | 60 to 400 | 120 | Target Pitch |
| `formant_scale` | 0.6 to 1.6 | 1.0 | Formant Scale |
| `breath` | 0 to 1 | 0 | breath noise |
| `tremor` | 0 to 1 | 0 | slow uneven wobble of pitch and level (5.3) |
| `rasp` | 0 to 1 | 0 | roughness (5.3) |
| `warmth_db` | -12 to 12 | 0 | low shelf at 200 Hz |
| `presence_db` | -12 to 12 | 0 | bell at 3 kHz |
| `air_db` | -12 to 12 | 0 | high shelf at 6 kHz |
| `output_db` | -24 to 12 | 0 | level |
| the 11 Effect fields | see 5.16 | 0 (off) | robot and monster sound |

- **Factory Presets:** 120, read-only, 20 in each Group:
  - *Male* (72 to 216 Hz, Formant Scale 0.86 to 1.14) and *Female* (152 to 245 Hz, 1.06 to 1.33): people, with no Effects. Only the four old voices (Grandfather, Older Man, Grandmother, Older Woman) have Tremor, and they have Rasp too.
  - *Male Monster* and *Female Monster* (for example Ogre, Vampire Lord, Banshee, Medusa): extreme sizes and pitches, Growl, Drive, Breath and Reverb.
  - *Male Robot* and *Female Robot* (for example Classic Robot, Battle Droid, Ship Computer, Doll Bot): Robot or Vocoder in every one, with ring, metal and crush.
- The list shows the six Groups in that order, each folding; *Other* comes last for User Presets saved there.
- **Every Preset is clearly different within its Group,** on all three of M's USB recordings (two of 9 to 12 s and the 5 s one from his full export at v0.10), rendered as 5.14 does, taking each pair's lowest score over the three: every pair in the same Group scores at least 2.2 on the Voice Difference meter (5.15), and every Preset at least 3.2 against the raw voice. The lowest pairs: Commander and Gravelly, Teen Boy and Boyish, Older Woman and Storyteller (2.2); Ice Queen and Witch (2.3); Yeti and Cave Beast, Toy Robot Girl and Doll Bot (2.4); Servant Bot and Old Computer (2.5). The lowest against the raw voice: Older Man and Android (3.2). Pairs across Groups aren't held to it: a female robot may sound like a male one shifted up. (On the 5 s recording, v0.10's Presets had 33 pairs under 2, as low as 0.9 for Everyday Woman and Young Woman, and Grandfather at 2.3 against the raw voice.)
- **How the values were found:** a search that moved each person's Preset only within a band around its character (pitch ±12%, Formant Scale ±0.05, the tone knobs ±2.5 dB) and kept Tremor to the old voices, and each monster's and robot's within a wider band (pitch ±30%, Formant Scale ±0.15, tone ±4 dB), its Effects as designed. Values are searched at the two decimals a Preset file stores, because the meter can tell 0.955 from 0.95 on a short recording.
- Targets above an octave from the speaker are held at the octave: from a 108 Hz voice, Soprano (245 Hz) comes out at about 216 Hz.
- **User Presets:** saved in the user's folder. A User Preset with the same name as a Factory Preset hides it; deleting the User Preset brings the Factory one back.
- **Choosing** a Preset puts its Voice Settings in use. Turning a knob makes it *edited*; the title says so.
- **Save** writes into a User Preset. On a Factory Preset it opens *Save as*, so built-in Presets never change.
- **Save as** asks for a name, a description and a Group (any of the six, or other). A name that is taken by a User Preset replaces it, and the dialog says so.
- **Revert** goes back to the Preset as saved. **Delete** (User Presets only) asks first.
- **Bad files:** a file that isn't valid JSON or has no name is skipped, and the panel says how many couldn't be read (the tooltip lists them). Values out of range are clamped; missing ones get the default. A `gate_db` in older Preset files is ignored: the Gate is a microphone setting now.
- **No presets found** (the folder is missing): the panel says so, and the app still runs with the Voice Settings in use.

### 5.6 Recording

- **Record** (or Ctrl R) saves the microphone after the Microphone stage (Mic Gain, Auto Level, the Gate, the Input Filters and the Limiter), before the voice is changed, to `YYYY-MM-DDTHHMMSS-raw.wav` in the Recording Folder: mono, at the device's sample rate, in 16-bit, 24-bit (default) or 32-bit float.
- **Only the raw file:** "raw" means the speaker's own voice, not yet changed. (Before v0.8 it was the microphone before any of the app's processing, which came out faint; see 5.2.)
- **One file:** changed versions come from Render (5.14), with any voice, as often as wanted, and line up with the raw file. (Versions before 0.6 also saved `-changed-<Preset>.wav` while recording; M asked to record only raw. Those files still show as *Live* Tracks.)
- Headers are kept up to date every second, so a crash leaves playable files.
- Files are never written over. If the file can't be made, nothing records and the status line says why.
- **Disk full** or a write error stops the Recording and says so. If the disk is so slow that the 10-second queue fills, the files are finished and the panel says some sound was lost.
- **Changing the sound devices** or sample rate stops a running Recording first.
- **Stop** finishes the file a moment later; the panel says "Saved …" with its name, and the new Recording is chosen in the list.
- **Open folder** opens the Recording Folder (made if needed) in the file manager.

### 5.7 Playback

The *Recordings* box, under *Listen and record*, plays back what the app recorded.

- **Layout** (M found the first list crowded and unclear): a slim bar on top (Select all box, how many are ticked, *Delete selected…*, *Refresh*); the list, one block per Recording with its date and time, its raw length and how many files, and under it one row per Track: checkbox, a tag (*Raw* grey, *Render* in its voice's Group color, *Live*), the voice's name ("Your voice" for raw), a small waveform and the length; then the chosen Track: its tag, name, time and peak level, a large waveform and *0:12 / 1:05*; then *Play*, *Delete…*, *Export for tuning*, *Render with …*, *Render N picked*; then Volume and the playing meter; then *Difference from*.
- **Group colors:** Male blue, Female pink, Male Monster green, Female Monster purple, Male Robot teal, Female Robot amber, Other the text color; darker in the Light theme so they read on it.
- **Waveforms:** each file's overview is its loudest sample in each of 1200 slices, worked out once on a worker thread, one file at a time, and kept, so the panel never waits ("reading…" shows meanwhile). Drawn on a dB scale against the file's own loudest peak (that peak fills the height, 40 dB below it is the centre line), so even a faint file shows its shape; its peak level shows as text beside the chosen file's name. The large waveform's playhead moves with playback; clicking or dragging it moves the playhead, and while playing seeks there. The small ones show the playhead on the chosen row.
- **Files:** every Track in the Recording Folder: *Raw* (`<stamp>-raw.wav`), *Live: Preset* (`<stamp>-changed-<Preset>.wav`) and *Render: Preset* (`<stamp>-rendered-<Preset>.wav`, or `<stamp>-rendered-<Preset> (<render stamp>).wav` for a later Render of the same Preset). Newest Recording first; its Tracks sit together, raw, live, then Renders in the order they were made. Files whose names don't follow these patterns are left out. (The first versions showed one line per Recording with Raw and Changed buttons; M asked for one line per file.)
- **When it updates:** at start, when a Recording is finished (it is then chosen), after a delete, when the Recording Folder changes, and on *Refresh*.
- **Choose** a Track with a click; double-click plays it at once. When a Recording is finished, it is chosen.
- **Checkboxes:** each row has one. The box in the top bar ticks every row, or none once all are ticked. *Delete selected…* deletes every ticked file, and a ticked Render's settings file, after one question that says how many files. Ticks of files that are gone are dropped.
- **Difference from:** under the buttons, the Voice Difference (5.15) between the chosen Track and another, at first the raw Track of the same Recording, so it says how far the voice was changed. A list picks any other Track. Files are measured on a worker thread and remembered, so the panel never waits; "measuring…" shows meanwhile. The tooltip gives each trait.
- **Play / Stop** (or Space): plays the chosen Track from the playhead. Stop leaves the playhead where it was; Play goes on from there. At the end of the file it goes back to the start.
- **Volume** (`playback_db`, -40 to +12 dB, default 0): how loud Recordings play, without changing the files. It glides over one buffer, so moving it never clicks. A meter beside it shows the level after the volume.
- **Listen is muted while a Recording plays,** so the live voice isn't heard over it. The live voice still runs and still records.
- **Delete…** removes the chosen Track's file (and a Render's settings file), after asking. The Recording's other Tracks stay. Not while it plays.
- The file is read whole into memory and played on the output, resampled if its rate differs from the output's. A file that can't be read gives a message on the status line and the list is read again.
- **No output device:** Play is greyed out and says why.
- Changing the sound devices stops playback.

### 5.8 Listening

- **Listen** (off at first) plays the Changed Voice on the output, with its own level (-40 to +6 dB) that doesn't change the Recording.
- Until the user has turned Listen on once, the panel shows "Put on headphones before you turn on Listen."
- **Voice meter** shows the Changed Voice, -60 to 0 dB. The microphone's meter is in the Microphone box (5.2).
- **Listening fades** in and out over one buffer when Listen or its level changes, so it never clicks.
- When a dropout happens (5.9), a red line says for five seconds that Listen paused, that Recordings keep everything, and that a bigger buffer may help if it happens often. The first three seconds after start are left out, because sound cards often stumble once while they start.

### 5.9 Sound devices

- **Sound devices box,** at the top of the controls, always visible: *In* (the microphone or sound interface) and *Out* (headphones or speakers), each "System default" or a named device; the buffer (128 to 1024, which sets the delay and the safety margin); the sample rate (44.1 or 48 kHz); and a line with the delay from mouth to ear, the dropouts (late and lost) and the Cushion. All are remembered. (The first versions hid these in Settings; M asked for them in the main window.) Settings keeps the Voice Engine and the Recording format and folder.
- **Buffer default 512** (about 11 ms at 48 kHz; it was 256). PipeWire and PulseAudio run the whole sound system at the smallest buffer any program asks for, so a tiny one makes every program's sound work more often and can make other programs stutter. A settings file from before v0.9 that still has the old default 256 moves to 512; a size chosen later is kept.
- **Devices are listed** only when the system says one came or went, and when Settings opens, never every frame.
- **Bluetooth:** a Bluetooth headset's microphone (its HFP or "headset" mode) shares the radio with a Bluetooth keyboard or mouse, and can make them stutter whatever app uses it.
- A chosen device that isn't there falls back to the default. A device that is unplugged makes the app open again what is there; one that appears is used when nothing was open.
- **No microphone:** Record is disabled and says why; the status line names the problem.
- **No output:** listening is impossible, recording still works.
- **Every sample is recorded:** each playback block first runs *all* the microphone sound that has arrived through the Voice Chain and the Recorder, however bursty it came (a Bluetooth headset sends several blocks at once, then none). Only the listening side waits or skips; the Recordings never lose a sample. (The first versions threw away whatever piled up beyond two buffers, which cut pieces out of both Recordings.)
- **The Cushion:** the Changed Voice waits in a queue, and Listen starts only once one buffer of Cushion is there. When the queue runs dry (an underrun, counted as a dropout), Listen fades out over 64 samples, waits for the queue to fill again, and fades back in; the Cushion then grows by half plus a buffer, at most 100 ms. After 30 s without a dropout it shrinks by a tenth, never below one buffer. When more than twice the Cushion piles up (two cards never run at exactly the same speed), Listen skips ahead to the Cushion with a 64-sample crossfade, so the delay stays short without a click.
- **Overruns:** if the playback side stops taking sound altogether, the microphone's blocks are thrown away and counted as overruns; the microphone thread never waits.

### 5.10 Panel

- Left: the Preset list, in its six Groups and *Other voices*, with a search field. User Presets carry a dot.
- Middle, top to bottom: *Sound devices*, *Microphone*, *Your voice*, the chosen Preset's knobs and buttons, *Listen and record*, *Recordings*. It scrolls when the window is short.
- Right: the Guide (5.11). A status line at the bottom.
- Knobs work as in Synthia: drag, Shift for fine steps, double-click for the default, right-click to type a value. Every knob explains itself in its tooltip.
- **Text size:** A− and A+ change it a point at a time (8 to 32), the number goes back to 16. Ctrl −, Ctrl + and Ctrl 0 do the same.
- **Light and Dark** themes, chosen explicitly. Both, and the text size, are remembered.
- **DPI:** the window and the text follow the desktop's Xft.dpi, or `VC_SCALE`.
- **Frame rate:** the panel is drawn 60 times a second for a second after any mouse, key or window event, 30 times a second otherwise (enough for meters), and 5 times a second while the window can't be seen. Between frames it sleeps until the next frame is due or an event comes. It never relies on vsync alone: on i3, a window on another workspace isn't shown and its buffer swaps return at once, so a loop paced by vsync spins. (M noticed a laggy mouse, keyboard and other programs' sound while v0.8 ran: measured under a virtual X screen, v0.8 kept three of four cores busy drawing; with this pacing it uses under one, nearly all of it the software renderer of that test screen.)
- **First launch:** Everyday Man is chosen with its own Voice Settings, Listen is off, the Guide is shown, the window has the same apparent size on any display.

### 5.11 Guide

A beginner's tour of the app, because the panel is small and its words are short.

- **Where:** a column on the right, beside the controls. When the window is too narrow for both (under 52 ems after the Preset list), the open Guide takes the controls' place until it is folded.
- **Folding:** the » button at the top right of the Guide, or *Guide* in the top bar, folds it to a thin strip that reads "Guide" downwards. The « button on the strip, or *Guide* again, opens it. It is open on first launch, and whether it is open is remembered (`show_guide`).
- **Sections,** each opening and closing with a click on its heading: Start here (open at first: six steps from headphones and a good microphone level to the first Recording), Microphone, Your voice, Choosing a voice, The knobs (every knob), Making it believable, Saving your own presets, Recording (raw and changed files, lined up), Playing back recordings, Listening and feedback, Hear only the changed voice, Settings and sound devices, When something is wrong.
- **Hear only the changed voice:** Listen plays only the Changed Voice, never the microphone (Compare is the one exception). The section says to pick the headset as both devices in Settings, keep Compare off, turn off the headset's sidetone, and that some of one's real voice always reaches the ears through the head.
- It uses the panel's text size and theme like everything else.
- The text lives in `src/gui/guide.cpp` as plain data, so a test can check that every control is covered.

### 5.12 voice-changer-render

`voice-changer-render --in IN.wav --out OUT.wav [--preset NAME] [--own lower|higher] [--own-pitch-hz HZ] [--no-learn] [--bits 16|24|32] [--mic-gain-db DB] [--no-auto-level] [--gate-db DB] [--live]`

Renders a WAV file (any channels, mixed to mono) as 5.14 does and writes a mono file of the same length, lined up. With `--live` it runs the file through the Voice Chain as the live app would instead (then the Own Pitch, learning, Mic Gain and Auto Level options apply). Exit code 1 for a missing file, an unknown Preset or an existing output; 2 for a wrong command line.

### 5.13 Real-time audio

The rules the audio path follows, so the sound never stutters, clicks or drifts:

- **Nothing on the audio threads waits.** The capture and playback callbacks never allocate memory, take a lock, log, or touch a file. Every buffer the Voice Chain, the Shifters and the Player use is made before the sound starts (`makeChain`, `makeShifter`, `makeSpectral`).
- **Lock-free queues between threads:** microphone samples from the capture thread to the playback thread; settings from the panel to the audio thread; the two Recording streams from the audio thread to the Recorder, which writes to disk on its own thread with ten seconds of room; finished clips from the panel to the Player by publishing a pointer, freed by the main thread only after the audio thread has finished two more blocks. Every atomic used there is checked at compile time to be lock-free.
- **Buffering:** the buffer size in Settings sets the delay and the margin. All microphone sound is processed and recorded at once; the Changed Voice waits in a queue whose Cushion grows after a dropout and shrinks when all is well, and that skips ahead with a crossfade when two cards drift apart (5.9). Every start, pause and skip of Listen fades, so none clicks. Underruns and overruns are counted and shown (5.8, 5.9).
- **One sample rate:** both devices are opened at the rate chosen in Settings, and SDL converts when a card can't do it, so the Voice Chain never mixes rates. Recordings are written at that rate. A Recording played at another rate is resampled with a cubic (Catmull-Rom) curve.
- **Parameter smoothing:** Preset changes glide over 80 ms, tone and level over 30 ms, Mic Gain over 10 ms; Compare crossfades over 10 ms; the listening level ramps over a buffer. Nothing jumps, so nothing clicks.
- **Denormals:** the audio callbacks flush denormal numbers to zero, so decaying filters never slow the processor down.
- **Precomputed tables ("caching"):** FFT twiddles and bit-reversal, the Spectral engine's window, and one 4096-point Hann table that every grain reads at its own length are made once. Filter coefficients are recomputed only while a tone setting is moving. Presets and the Recordings list are read once and again only when something changed; a clip is read into memory once when it starts playing.
- **Windowing and overlap-add:** the Spectral engine uses Hann analysis and synthesis windows at 4× overlap, scaled by the measured window sum; the Grains engine scales each grain by spacing ÷ half-length so overlapping windows add up to the original level. Both are tested to keep the level at a ratio of 1.

### 5.14 Render

A Render changes a saved Raw Recording afterwards, with any voice. M asked for it: "capture raw, without filter, then apply filter".

- **Start:** *Render with <voice>* in the Recordings box, under the buttons. It renders the raw Track of the chosen Track's Recording with the Voice Settings in use (edits included), the Voice Engine, the Voice Type's Formant Scale and the Gate. Greyed out when the Recording has no raw file. One Render at a time.
- **While it runs:** a progress bar names what it makes, with *Stop*. It runs on its own thread, so Listen, Record and playback go on. A stopped Render saves nothing. Quitting stops it.
- **Better than live, because the whole clip is known first:**
  - Pitch: read every 5 ms over the whole clip, as live, then octave errors folded back towards the clip's median and towards the neighbours on *both* sides; gaps in a voice of up to 10 ms are filled and voiced bits under 15 ms dropped. The Shifter is handed this pitch at the moment its marks are made, instead of guessing it live.
  - Own Pitch: the median of the whole clip, from the first word.
  - Level: one steady gain that brings the clip's speech (the 50 ms stretches within 25 dB of the loud ones) to Auto Level's target, instead of Auto Level moving while it learns.
  - The Input Filters are off but for the high-pass and the Limiter, because the Raw Recording went through them already.
  - The rest is the live Voice Chain, so a Render sounds like the live voice, only steadier. The result lines up with the raw file sample for sample.
- **File name:** the raw file's timestamp, `-rendered-` and the voice's name: `2026-12-25T104617-rendered-Older Man.wav`. An edited voice is named with " (edited)". If that file is already there, the Render's own time goes in brackets after the name, `2026-12-25T104617-rendered-Older Man (2026-12-25T160102).wav`, so nothing is overwritten. Saved in the raw file's folder, in the Recording format chosen in Settings.
- **Settings file:** next to it, the same name with `.json`: `version`, `rendered_at`, `raw_file`, `preset`, `voice` (the Preset fields), `voice_engine`, `own_formant_scale`, `gate_db`, and what the Render worked out: `own_pitch_hz`, `gain_db`. Enough to make it again. Deleting the Render deletes it too.
- **When done:** the status line says so, the list is read again and the new Track is chosen. A failure (the raw file can't be read, the disk is full) is said on the status line.
- **voice-changer-render** (5.12) renders the same way by default; `--live` runs a file as the live app would.

### 5.14.1 Render several voices

M asked to render with many voices at once, up to all of them, and to send the results for tuning.

- **Picking:** each voice in the list has a checkbox; a box on each Group's header picks or unpicks the whole Group (as far as the search shows it); a box at the top picks all or none, beside "N picked". Picked voices are remembered (`picked_voices`).
- **Render N picked:** beside *Render with*, while any are picked; renders the chosen Recording's raw file with each picked Preset as saved (its own Voice Settings, not the knobs in use), named after it.
- **Threads:** all but two of the computer's cores, at least one and at most four, each at nice 10, so the desktop, the live voice and other programs keep room (the lesson of v0.9). Each worker takes the next voice until none is left.
- **Progress:** "Rendering N of M voices" on the bar. *Cancel* stops: finished Renders stay, the ones running save nothing, the rest don't start. At the end the status line says how many were rendered, stopped or failed.

### 5.15 Voice Difference

A meter for how different two voices sound, from 0 to 10. M asked for it: the same audio scores 0, a little girl against an old man 10, a young man against an old man about 5; and every Preset should score at least 2 against every other.

- **Traits measured** on each recording, from its loud parts only:
  - *Pitch:* the median, every 10 ms (YIN on a 12 kHz copy).
  - *Formants:* the spectral envelope by linear prediction (order 18 on a 16 kHz copy, 32 ms frames, averaged over frames within 30 dB of the loudest), on a 1/24-octave grid from 150 Hz to 6 kHz with its tilt removed. The Formant difference is the slide of one envelope against the other, 300 Hz to 4 kHz, that matches best. (The first version used the long-term spectrum, whose single harmonics hid the Formants of high voices.)
  - *Clarity:* how alike the voice is to itself one period later, between 1 and 5 kHz, as a harmonics-to-noise ratio. Breath and Rasp lower it.
  - *Brightness:* the slope of the long-term spectrum, 150 Hz to 6 kHz, in dB per octave.
  - *Melody:* the pitch's spread (the middle half of its range).
  - *Tremor:* the RMS of the pitch around its own 250 ms running median, readings more than 2 semitones off left out as detector slips.
- **Units:** each difference is divided by what a listener clearly hears: pitch 4 semitones, Formants 1.5 semitones, clarity 5 dB, brightness 2 dB per octave, melody 3 semitones, tremor 0.25 semitone. The distance is the square root of the sum of squares.
- **Score** = 10·tanh(0.329·d^1.155), fitted so that made-up speakers land on M's anchors: a second take of the same speaker about 0.3, a young man against an old man about 4.6, a little girl against an old man about 9.9.
- **No pitch found** (under 50 ms of it, as in a voice drowned in ring or noise): pitch, melody and tremor aren't compared, and its clarity counts as -15 dB, about pure noise. Silence gives nothing to compare.
- **Limits:** the meter knows voices only by these traits; it hears neither accent, words nor personality, and two different people with the same traits score low. It needs a few seconds of speech; without any voice it gives 0. Scores between recordings made with different microphones include the microphones' own sound.
- **voice-changer-compare** `A.wav B.wav` prints the score and each trait; with more files, a table of every pair; `--profile A.wav` prints the traits as JSON.

### 5.16 Effects

Robot and monster sound, after the Tone filters, in this order. Each field is off at 0. M asked for 20 each of male and female monsters and robots; pitch and Formants alone can't make a machine or a beast.

| Field | Range | What it does |
|---|---|---|
| `vocoder` | 0 to 1 | a 16-band vocoder (120 Hz to 7 kHz, band-pass Q 5): a sawtooth at the Target Pitch, with 15% noise for consonants, shaped by the voice's own band levels, blended in by the amount |
| `growl` | 0 to 1 | a fast rattling flutter (25 to 45 Hz, up to 70% deep) on the sound, and weak alternate grains in the Shifter (5.3) |
| `drive` | 0 to 1 | soft distortion (tanh), its level kept about the same at any amount |
| `ring_hz`, `ring_mix` | 0 to 2000 Hz; 0 to 1 | ring modulation by a sine: low tones wobble, high ones sound metallic |
| `metal_hz`, `metal` | 40 to 2000 Hz (0 off); 0 to 1 | a damped comb resonance at that note, feedback 0.55 to 0.97 |
| `crush_rate_hz` | 500 to 48000 Hz (0 off) | holds each sample to that rate |
| `crush_bits` | 2 to 16 (0 off) | rounds each sample to that many bits, with steps set against the sound's recent peak (40 ms fall) and none at zero, so it sounds the same at any level. Against full scale, speech at a normal level fell between the steps and came out as bursts with silence between: M heard Glitch Bot, Mainframe, 8-Bit Hero, Glitch Girl, 8-Bit Girl, Toy Robot Girl and Old Computer as cut off |
| `robot` | 0 to 1 | a flat melody at the Target Pitch (5.3) |
| `reverb` | 0 to 1 | a small Schroeder reverb (4 combs, 2 all-passes), up to 60% wet |

- Changing Preset glides the amounts and the Hz values (the Hz in log steps); a Hz value that switches on or off, and the crush settings, jump, so nothing sweeps through the audible range.
- The panel shows them in a folding *Effects: robot and monster* section under the knobs, open when the voice in use has any.
- The Voice Difference meter hears them through the voice's traits only. Some Effects, like a strong vocoder or ring, hide the pitch; the meter then compares colour, brightness and clarity only (5.15).

### 5.17 Input Filters

The usual chain for recording a voice, in the Microphone stage, so the Raw Recording is clean and at a good level. M asked for "common voice track filters, like compressor, gain". They are part of the microphone, not of a Preset, and are kept in the settings across launches. They sit in a folding *Filters* section of the Microphone box as a grid: one outlined block per stage, side by side while they fit and on the next row when the box is too narrow (M's ask); a stage's knobs split across rows only when that stage alone is wider than the box. Each block has its switch and name on a line, then its knobs (the same knob as the Voice Settings, with the value and unit under it), dimmed while the stage is off. M asked for knobs because they are easier to read than sliders. Double-click puts a knob back.

| Stage | Fields (ui.json `input_filters`) | Default | What it does |
|---|---|---|---|
| High-pass | `high_pass_on`, `high_pass_hz` (20 to 300) | on, 80 Hz | removes rumble and breath pops; first, before Mic Gain |
| EQ | `eq_on`, `eq_low_db` (±12, shelf at 120 Hz), `eq_mid_hz` (300 to 8000), `eq_mid_db` (±12, bell Q 1), `eq_high_db` (±12, shelf at 8 kHz) | on, all 0 dB | tone; at 0 dB the filters are skipped, so a flat EQ changes nothing |
| De-esser | `de_ess_on`, `de_ess_hz` (3000 to 12000), `de_ess_threshold_db` (-60 to 0) | on, 6500 Hz, -30 dB | a band-pass (Q 1.4) finds the "s" sound; above the threshold, that band alone is turned down at 4:1, at most 12 dB, attack 1 ms, release 60 ms |
| Compressor | `compressor_on`, `compressor_threshold_db` (-60 to 0), `compressor_ratio` (1 to 20), `compressor_attack_ms` (0.5 to 100), `compressor_release_ms` (20 to 1000), `compressor_makeup_db` (0 to 24) | on, -20 dB, 3:1, 10 ms, 120 ms, +6 dB | a peak compressor with a 6 dB soft knee; its gain change moves at the attack's pace down and the release's back |
| Output | `filters_output_db` (-24 to 12) | 0 dB | the filtered level, before the Limiter |
| Limiter | `limiter_on` | on | 5.2 |

- **Readouts:** beside De-esser and Compressor, "turning down N dB" now; beside the Limiter while it works.
- **Order:** high-pass, Mic Gain, Auto Level, Gate, EQ, de-esser, compressor, output, Limiter. The Gate comes before the compressor, so the compressor's makeup never raises the room.
- **Switching** a stage glides: the high-pass crossfades over 10 ms, EQ gains and makeup glide to 0 dB, the de-esser and compressor let go at their release. With every stage off, the sound passes exactly as it came, only the Limiter's look-ahead (1 ms) late.
- **Level:** with the defaults, speech from a -50 dBFS microphone with 12 dB of Mic Gain records at about -24 dBFS (measured on test speech), 25 dB louder than before v0.8.

### 5.18 Export for tuning

*Export for tuning* packs the chosen Recording's Tracks (raw, every Render, any Live) and each Render's settings file into .zip files in the Recording Folder, for M to send so the Presets can be tuned. Uploads allow 30 MB a file.

- **Names:** `<now>-tuning-<Recording's stamp>.zip`; in several parts `…-part2of3.zip`.
- **Size:** sound at 44.1 kHz or more is saved at half its rate (a 63-tap low-pass first) in 16 bits: a quarter of a 24-bit file, and still everything up to 11 kHz, more than the Voice Difference meter uses. Files are stored, not compressed (sound hardly compresses). Each .zip holds at most 28 MB; more makes more parts, in list order. A 12 s Recording with all 120 Renders makes about three.
- **manifest.json** in the first part: the Recording, the time, and for each sound its file, kind, voice with Group, and sample rates.
- **No Renders yet:** the button is greyed out and its tooltip says to render first; if asked anyway, the status line says there is nothing to tune and nothing is written. (M's first export held only the raw file.)
- Runs on a worker thread; the button reads *Exporting…* meanwhile. Errors (a file that can't be read, a full disk) say so on the status line; nothing half-written stays, because each .zip is written to a temporary file first.

## 6. Settings and saved files

| File | Where | Format |
|---|---|---|
| Settings | `$VC_CONFIG_DIR/ui.json`, else `$XDG_CONFIG_HOME/voice_changer/ui.json`, else `~/.config/voice_changer/ui.json` | JSON, below |
| User Presets | `$XDG_DATA_HOME/voice_changer/presets/<name>.json`, else `~/.local/share/voice_changer/presets/` | Preset file |
| Factory Presets | `$VC_PRESET_DIR`, else `../share/voice_changer/presets` next to the program, else `../presets` | Preset file |
| Recordings | the Recording Folder: `recording_dir`, else `$XDG_MUSIC_DIR/Voice Changer`, else `~/Music/Voice Changer` | WAV |
| Render settings | next to each rendered WAV, same name with `.json` (5.14) | JSON |
| Export for tuning | the Recording Folder, `<now>-tuning-<stamp>.zip` (5.18) | stored .zip of 16-bit WAVs and JSON |

Every file is written to a temporary file first and then renamed, so a crash never leaves half a file. Recordings, the app's only saved files in the sense of exports, lead with the timestamp. Preset files are named after the Preset, because the user picks them by name (see Decided here).

**ui.json fields:** `version` (2), `font_size` (points), `theme` (`dark` or `light`), `window_width`, `window_height` (pixels), `input_device`, `output_device` (empty for the default), `sample_rate` (Hz), `buffer_size` (samples), `own_voice` (`lower` or `higher`), `learn_pitch`, `own_pitch_hz`, `monitor`, `monitor_db`, `playback_db`, `recording_dir`, `recording_bits`, `preset`, `voice` (the Voice Settings in use, edits included, with the Preset field names), `mic_gain_db`, `auto_level`, `gate_db`, `input_filters` (an object with the fields in 5.17), `voice_engine` (`grains` or `spectral`), `seen_headphone_hint`, `show_guide`, `show_filters` (whether the Filters are unfolded), `picked_voices` (the names of the picked Presets), `auto_level_db` (where Auto Level starts). Missing or invalid fields get their defaults; values out of range are clamped.

**Preset file fields:** `version` (1), `name`, `group` (`male`, `female`, `male_monster`, `female_monster`, `male_robot`, `female_robot` or `other`), `description`, and the fields in 5.5. Effect fields at 0 are left out of the file. Numbers are stored with two decimals.

## 7. Logging

The app writes no log files. Problems go to the status line, and the few that happen before there is a window (no display, no OpenGL) go to stderr. If logging is added later, it follows the logging skill.

## 8. Tests

`ctest --test-dir build` runs them all. They need no sound card and no display.

- **DSP:** FFT round trip and bins; biquad gains; YIN on a sine and a vowel, nothing on silence or too little sound; the Own Pitch is the median of what was heard, unmoved by phrase starts and octave errors, and follows a new voice within half a minute; the Grains engine keeps sound at ratio 1, moves pitch by 0.75, 1.5 and 1.75, keeps the third Formant when only pitch moves, moves it by 1.2 and 0.85 when asked, keeps silence silent, lets noise through at its own level, aligns marks to the cycle, and reads its Hann table right; the Spectral engine moves pitch and Formants; both engines through the Voice Chain hit the target pitch with the same delay; Voice Chain with blocks of odd sizes, learning, Start over, Compare (after the gain, late only by the Limiter's 1 ms); a voice counts as stopped only after three missed pitch readings; knob moves glide without jumps; soft limit; Gate (2 dB per dB, at most 40 dB); clamping and NaN.
- **Input Filters:** all off leave the sound exactly as it was, and so does a flat EQ; clamping and not-a-number; the high-pass removes 30 Hz and keeps 1 kHz; each EQ band moves its own part; the compressor turns a tone 24 dB over down to 6 dB over at 4:1, reports it, leaves quiet sound alone, adds makeup, and has a soft knee; attack is fast and release slow; the de-esser turns down a loud 6.5 kHz tone at most 12 dB and leaves a 300 Hz one alone; what is recorded is the Microphone stage's output, under the Limiter's ceiling, and over it with the Limiter off; a -50 dBFS microphone with 12 dB of Mic Gain records above -30 dBFS.
- **Microphone:** Auto Level rises 3 dB/s, falls 12 dB/s, holds in silence and stays in range; a quiet voice is brought up more than 12 dB; with 24 dB of gain the Limiter keeps every peak under the ceiling; the Limiter glides its gain down before a peak instead of stepping (fails on an instant-attack limiter); a full-scale microphone is reported as clipping; settings are clamped.
- **Presets:** 20 in each of the six Groups, all valid; people believable (ranges in 5.5) with no Effects, every monster and robot with at least one, every robot with Robot or Vocoder; Groups and Effects survive a round trip, and people's files hold no Effect fields; round trip; broken files reported; User Preset hides and returns the Factory one; delete; names with slashes; unique names; missing folders.
- **Recording:** WAV round trip in each format; never overwrite; bad files; the file name; every microphone sample recorded, after the Microphone stage, and only the raw file made; finished after the audio stops; a folder that can't be made.
- **Voice Difference:** the same recording 0, another take under 1, young man against old man 4 to 6, girl against old man over 9; symmetric; rises with each trait; breath lowers clarity, Tremor raises the tremor trait, Formants are measured through a pitch change; no voice gives 0; the score curve.
- **Presets:** only the old voices have Tremor, and they have Rasp.
- **Effects:** all off changes nothing; settings clamped; the ring modulator moves a tone to its sum and difference; bit crush keeps only its levels and rate crush holds samples; the vocoder buzzes at the carrier, whatever pitch went in; metal rings on and reverb leaves a tail; drive and growl change the sound but keep its level; Hz values that switch on don't sweep; Robot holds the pitch flat at the Target Pitch.
- **Voice Difference, no pitch:** a hiss is still compared, by colour, and counts as all noise.
- **Tremor and Rasp:** Tremor wobbles the pitch by about ±0.7 semitone, Rasp makes the waveform differ from one period to the next, and neither moves the pitch overall.
- **Render:** the whole-clip pitch follows the voice without octave errors or flicker; one steady gain reaches Auto Level's target and ignores pauses; the changed sound lines up with the raw one and hits the target pitch; stopping returns "stopped"; file names keep the raw timestamp, add the voice, and add the Render's time instead of overwriting; the file and its settings file are saved, a second Render beside it, a stopped one leaves nothing; a job runs on its own thread; the panel renders the chosen Recording's raw file and names an edited voice "(edited)".
- **Waveforms:** each slice holds its loudest sample and the length is kept; short sounds get fewer slices; a column shows the loudest slice it covers at any width; the cache reads a file in the background, keeps it, forgets it, and marks an unreadable file.
- **Render several voices:** a batch makes one file per voice on several threads, named after each; stopping at once leaves the rest stopped; workers leave two cores free, at least one, at most four.
- **Every Factory Preset rendered** on a faint (-45 dBFS) synthetic speaker after a pause: the same length, peaks under 0.98, and no 5 ms frame 30 dB under both neighbours during speech.
- **Auto Level** starts where it was last time, clamped, and 0 dB for not-a-number.
- **Bit crush** keeps a quiet sine at most of its level and makes it clearly coarser, loud or quiet.
- **Export for tuning:** the standard CRC-32; a stored zip with its signatures and entry count; half rate keeps 1 kHz and removes 15 kHz; parts stay under the limit in order, an oversize entry alone; names; a Recording's files and settings in one zip that unzip reads, at 24 kHz; nothing to export is an error.
- **Playback:** Track names read back (raw, live, rendered, a later Render with its time, Preset names with hyphens and brackets), odd names left out; sorted newest Recording first, then raw, live and Renders in order; one file deleted at a time, a Render with its settings file; the volume glides over a buffer and the meter shows the level after it; scanning a folder and a missing one; the length from the header alone; the Player plays to its end in both channels, starts where asked, seeks, follows another rate, stops, and frees a replaced clip only after the audio thread moved on; the Engine mutes Listen while a Recording plays.
- **Engine:** silent until Listen, then the Changed Voice in both channels; Listen fades in over a buffer; dropout counted; overrun counted without blocking; delay kept short; recording without an output device; a microphone that sends in bursts of 1 to 8 blocks loses no sample from the raw Recording, leaves no gap in the changed one, and Listen never jumps by more than a sine's own step (fails on the first versions, which dropped input and cut to silence); the Cushion grows after a dropout and stays at most 100 ms.
- **Settings:** round trip, including the microphone settings and the Voice Engine; a missing preset name means the default; clamping; junk gives defaults; text size limits; Own Pitch from the Voice Type.
- **Panel:** the Sound devices box is in the main window; draws headless in both themes, with dialogs open, with and without Presets, with the Guide open and folded, in a narrow window, with and without Recordings, playing, and with the delete dialog open; edited detection; the control sent to the audio thread; texts.
- **Guide:** every section has a title and text; every knob, button and term a beginner needs is mentioned; Start here is open at first.
- **Not tested automatically:** a real microphone, real devices coming and going, listening quality by ear, the Guix build.

## 9. Milestones

- **0.1:** everything above but the Guide.
- **0.1.1:** the Guide.
- **0.1.2:** Playback, and the Guide folding to a strip.
- **0.1.3:** the Microphone box, the Grains engine, faster learning, retuned Presets, the real-time audio rules in 5.13.
- **0.7:** Effects and the four monster and robot Groups.
- **0.11 (this):** checked and retuned from M's full export; bit crush that works at any level; Auto Level remembered; Export refuses a recording with no Renders.
- **0.10:** waveforms and the new Recordings layout, the Filters as a grid, Render several voices, Export for tuning.
- **0.9:** the panel paced so it never spins, and a 512-sample buffer by default.
- **0.8:** the Input Filters, the In and Recorded meters, and the Raw Recording saved after the Microphone stage.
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
- **Grains is the default Voice Engine** and Spectral stays as a choice: Grains keeps the natural shape of each vocal cycle, Spectral is smoother on breathy sound, and the user can compare both on their own voice.
- **The Gate is a microphone setting**, default -65 dB and gentler than before, because it depends on the room, not the voice; old Presets' `gate_db` is ignored.
- **The Raw Recording is saved after the Microphone stage** (from v0.8), so what M sees on the meter is what is saved. The untouched microphone isn't kept as a second file, because M asked for one file per recording; the filters can be switched off for that.
- **The Limiter moved to the end of the Microphone stage**, after the compressor's makeup, so nothing in the stage can make the recording distort.
- **Input Filters' defaults are on**, gently (3:1 from -20 dB, de-essing from -30 dB), because M's recordings are speech.
- **Auto Level is on by default**, with a Limiter after it, so a quiet microphone is usable at once and a loud one can't distort.
- **Female Presets got a slightly smaller Formant shift** (and the typical woman's Formant Scale is 1.14), and male ones stop at 0.90, for more natural results from a male voice.
- **The delay is 45 ms** (from 32 ms) so grains of voices down to 70 Hz fit.
- **Recordings are read whole into memory** for playback: simple and safe on the audio thread; fine for clips of a few minutes.
- **Recordings keep every sample:** the Voice Chain runs all the microphone sound that arrives and only Listen waits, so a late or bursty microphone never cuts a Recording; a bigger delay on Listen (the Cushion, at most 100 ms) is the price.
- **A 1 ms look-ahead Limiter and a lower Auto Level target (-24 dBFS, at most +18 dB):** the instant Limiter clicked on loud syllables at high gain.
- **A Render reuses the live Voice Chain** with the pitch and level worked out first, rather than a separate offline engine, so the two sound alike and share their tests.
- **A second Render of the same voice gets the Render's time in its name**, so nothing is overwritten (M's naming: the raw timestamp, then the voice).
- **Presets are held apart within their own Group only** (at least 2), not against every other Preset (people too, from v0.11): a female robot and a male robot shifted up can be near, and that is expected.
- **Effects come after Tone and before Level**, so the soft limit catches anything an Effect makes louder.
- **Formant Scale reaches 0.6 to 1.6** (from 0.75 to 1.4) for giants and tiny creatures.
- **Waveforms are scaled to each file's own peak**, with the peak level as text, so a faint raw file still shows its shape and its level is still plain.
- **A batch renders each picked Preset as saved**, not the knobs in use, because a batch is for comparing voices.
- **Export stores half-rate 16-bit WAVs** in plain .zip files and splits at 28 MB, rather than adding a FLAC library: no new dependency, and any unzip tool reads them.
- The program is called **Voice Changer** (`voice-changer`); its folders are named `voice_changer` after the repository.

## 13. Glossary

- **Voice Difference:** how different two voices sound, 0 to 10 (5.15).
- **Waveform:** a picture of a file's loudness over time (5.7).
- **Picked voices:** the Presets ticked in the list for Render several voices (5.14.1).
- **Export for tuning:** .zip files of one Recording's Tracks, to send for tuning (5.18).
- **Effect:** one of the robot and monster sound steps: Robot, Vocoder, Growl, Drive, Ring, Metal, Crush, Reverb (5.16).
- **Group:** which list a Preset is in: Male, Female, Male Monster, Female Monster, Male Robot, Female Robot or Other.
- **Robot:** the Effect that holds the pitch flat at the Target Pitch (5.3).
- **Vocoder:** the Effect that replaces the voice with a buzz shaped by its band levels (5.16).
- **Rasp:** roughness from uneven timing and strength from one vibration to the next; a Voice Setting (5.3).
- **Tremor:** a slow, uneven wobble of pitch and level, the sign of an old voice; a Voice Setting (5.3).
- **Changed Voice:** the sound after the Voice Chain.
- **Changed Recording:** a WAV file of the Changed Voice: a Render, or a Live Track from versions before 0.6.
- **Auto Level:** the Microphone stage's own gain that brings speech to an even level (5.2).
- **Clip light:** the light that shows the microphone itself reached full scale (5.2).
- **Compare:** passing the microphone through unchanged, to hear the difference.
- **Cushion:** Changed Voice held back before it is heard, so a microphone that sends in bursts doesn't make Listen stutter (5.9).
- **Dropout:** a moment where Listen pauses because sound didn't arrive in time (an underrun), or where microphone sound was thrown away because nothing took it (an overrun). Recordings are not cut by underruns.
- **Pitch Histogram:** how long each pitch was heard lately, in quarter-semitone steps; Learn My Pitch takes its median (5.4).
- **Track:** one playable file of a Recording: Raw, Live or Render (5.7).
- **Sound devices box:** the box at the top of the controls that chooses In, Out, buffer and rate (5.9).
- **Factory Preset:** a Preset that comes with the app; read-only.
- **Formant:** a resonance of the throat and mouth; where they lie tells a listener how big the speaker is.
- **Formant Ratio:** how far the Shifter moves the Formants: Formant Scale ÷ Own Formant Scale.
- **Formant Scale:** the size of a voice's throat and mouth as a number: 1.00 is an average adult man, about 1.14 an average adult woman. Shown as *Voice size*.
- **Grains:** the default Voice Engine: pitch-synchronous grains (5.3).
- **Guide:** the column that explains the app to a beginner (5.11).
- **Gate:** the step in the Microphone stage that turns quiet sound down, so background noise isn't changed into noise.
- **Learn My Pitch:** the app listening to the speaker and keeping the Own Pitch up to date.
- **Limiter:** the step that keeps the microphone's peaks under -1 dBFS (5.2).
- **Listen:** playing the Changed Voice on the output while speaking.
- **Mic Gain:** the user's own gain for the microphone (5.2).
- **Microphone stage:** the high-pass, Mic Gain, Auto Level, the Gate, the Input Filters and the Limiter (5.2).
- **Input Filters:** the high-pass, EQ, de-esser, compressor, output level and Limiter on the microphone (5.17).
- **Compressor:** the Input Filter that turns loud peaks down, so the level stays even (5.17).
- **De-esser:** the Input Filter that turns down only loud "s" sounds (5.17).
- **Own Formant Scale:** the speaker's Formant Scale, from the Voice Type.
- **Own Pitch:** how high the speaker usually speaks, in Hz.
- **Own Voice:** the Own Pitch and the Own Formant Scale together.
- **Pitch:** how high a voice is, in Hz.
- **Pitch Ratio:** how far the Shifter moves the pitch: Target Pitch ÷ Own Pitch.
- **Preset:** a named Target Voice with a description and a group.
- **Raw Recording:** the WAV file of the speaker's own voice before it is changed: the microphone after the Microphone stage.
- **Recordings box:** the part of the panel that lists Recordings and plays them back (5.7).
- **Recording:** a Raw Recording made by Record; changed versions are Renders of it.
- **Render:** a Changed Track made afterwards from a Raw Recording, with the whole clip's pitch and level known first (5.14).
- **Recording Folder:** where Recordings go.
- **Shifter:** the step that moves Pitch and Formants.
- **Spectral:** the second Voice Engine: a phase vocoder (5.3).
- **Spectral Envelope:** the smooth outline of a sound's spectrum; its peaks are the Formants.
- **Target Pitch:** the usual speaking pitch of the voice to sound like.
- **Target Voice:** the voice to sound like: a Target Pitch, a Formant Scale and the tone settings.
- **User Preset:** a Preset the user saved.
- **Voice Chain:** everything the microphone sound goes through, in order (5.1).
- **Voice Engine:** which method the Shifter uses: Grains or Spectral (5.3).
- **Voice Settings:** the values of a Target Voice: pitch, size, breath, Tremor, Rasp, tone, level and the Effects (5.5).
- **Voice Type:** *Lower* or *Higher*, the kind of speaker the app starts from.
