// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/guide.h"

namespace vc {

std::vector<GuideSection> guideSections() {
    return {
        {"Start here",
         {"Six steps to your first changed voice:",
          "1. Put on headphones. With speakers, the changed voice goes back into the microphone and howls. Under "
          "Sound devices at the top, choose your microphone (In) and your headphones (Out).",
          "2. Talk normally and watch Level under Microphone. It should move well into the bar but stay out of the "
          "red, and Clip should stay dark. Auto level, on at first, helps with that.",
          "3. Under Your voice, choose Lower if you have a typical man's voice, Higher for a typical woman's.",
          "4. Pick a voice in the list on the left, for example Everyday Woman or Everyday Man.",
          "5. Turn on Listen and talk normally for a few seconds. The app learns how high you speak.",
          "6. Press Record when you are ready. Press it again to stop. The recording shows up under Recordings, "
          "where you can play it back.",
          "Click a heading here to open or close it. The \u00BB at the top right of this Guide, or Guide at the top "
          "of the window, folds it away to a thin strip; the \u00AB on the strip opens it again."},
         true},
        {"Sound devices",
         {"The box at the top chooses where the sound comes from and goes to.",
          "- In: the microphone, or the sound interface it is plugged into. Out: your headphones or speakers.",
          "- Buffer: how much sound is handled at a time. Smaller answers sooner but may crackle on a busy "
          "computer, and very small ones make every program's sound work harder. 512 is a good start.",
          "- Rate: the sample rate both devices run at, and the recordings are saved at. 48 kHz is usual.",
          "- The grey line shows the delay from your mouth to your ears, and the dropouts: \"late\" means the "
          "microphone's sound came late, so Listen paused for a moment (recordings keep everything); \"lost\" means "
          "sound was thrown away. If they keep growing, choose a bigger buffer.",
          "- A sound interface has its own gain knob. Turn it up until loud words move Level well into the bar; "
          "the app's Gain can't make up for a very quiet input without bringing up its hiss too."}},
        {"Microphone",
         {"Everything else depends on a clean microphone signal, so start here.",
          "- In: the microphone as it arrives. If it hardly moves, turn up the gain on your microphone or sound "
          "interface first: that adds less hiss than Gain here.",
          "- Recorded: what is recorded and what the voice changer hears, after Gain, Auto level, the Gate and the "
          "Filters. Speak so it moves well into the bar and stays out of the red.",
          "- Clip: lights up when the microphone itself is too loud, before the app gets the sound. Nothing in the app "
          "can undo that: turn the microphone's own level down in your system's sound settings, for example in "
          "pavucontrol under Input Devices, until Clip stays dark.",
          "- Gain: makes the microphone louder or quieter. Raise it if Level hardly moves.",
          "- Auto level: brings your speech to an even level by itself. It rises slowly when you are quiet and falls "
          "quickly when you are loud, and it never turns up silence. The number beside it shows what it adds now.",
          "- A Limiter at the end keeps loud sounds from distorting; \"limiting\" shows while it works.",
          "- Gate: turns down sound quieter than its setting, such as a fan or the room. If the ends of quiet words "
          "get cut off, move it left; all the way left turns it off. \"gate closed\" shows while it holds sound back.",
          "- Headsets with their own noise cancelling already silence the room; then the Gate can stay low or off."}},
        {"Microphone filters",
         {"Unfold Filters in the Microphone box for the usual voice-recording chain. Each stage has its own switch, "
          "and the settings are kept for next time. The defaults suit most voices.",
          "- High-pass: removes rumble and breath pops below its frequency, 80 Hz at first.",
          "- EQ: Low adds body, Mid clears boxiness or adds clarity at its frequency, High adds air. All at 0 dB "
          "changes nothing.",
          "- De-esser: turns down harsh \"s\" sounds above its level, and only them.",
          "- Compressor: evens out loud and quiet words. Threshold is where it starts, Ratio how hard it works, "
          "Attack and Release how fast it moves, and Makeup adds the level back. The number beside it shows how "
          "much it turns down now.",
          "- Output Level, then the Limiter, which keeps every peak under -1 dB.",
          "Each stage is a row of knobs, like the voice knobs, dimmed while its switch is off. Double-click a knob to put it back."}},
        {"Your voice",
         {"The app changes your voice relative to how you already sound, so it needs to know a little about you.",
          "- Lower or Higher: your kind of voice. It tells the app how big your throat and mouth are.",
          "- Learn my pitch: while on, the app listens to how high you usually speak and updates Your pitch. "
          "It takes a few seconds of normal talking to settle.",
          "- Start over: forget what was learned, for example when someone else uses the microphone.",
          "- With Learn my pitch off, set Your pitch by hand with the slider.",
          "- \"hearing … Hz\" shows the pitch the app hears right now, while you speak."}},
        {"Choosing a voice",
         {"The list on the left has 20 voices in each of six groups: men, women, male and female monsters, and "
          "male and female robots. Click one to use it at once. Hover over a name to read what it sounds like.",
          "- Type in Find a voice to search the names and descriptions.",
          "- Voices with a dot (\u25CF) are your own saved presets.",
          "- \"From your voice\" under the knobs says how far your voice is moved to reach the one you chose."}},
        {"The knobs",
         {"Drag a knob up or right to turn it up, with Shift for fine steps. Double-click puts it back to normal. "
          "Right-click lets you type a value. Hover over any knob for a short explanation.",
          "- Pitch: how high the new voice usually speaks. Men mostly speak between 85 and 155 Hz, women between "
          "165 and 255 Hz.",
          "- Voice size: how big the throat and mouth of the new voice are. 1.00 is an average man, about 1.14 an "
          "average woman. Higher sounds smaller and younger; lower sounds bigger and older.",
          "- Breath: adds soft breath noise that follows the voice.",
          "- Tremor: a slow, uneven wobble in pitch and loudness, as in an old or shaky voice.",
          "- Rasp: roughness, as in a gravelly, tired or old voice.",
          "- Warmth: more or less body and chest.",
          "- Presence: more or less clarity; how close and forward the voice sounds.",
          "- Air: more or less sparkle on S and T sounds.",
          "- Level: how loud the changed voice is, for listening and for the recording."}},
        {"Making it believable",
         {"A changed voice sounds real when pitch and voice size go together, the way they do in people.",
          "- Move Pitch and Voice size together. A high pitch with a big voice size sounds odd, and so does a low "
          "pitch with a small one.",
          "- Keep the shift small. The closer the new voice is to yours, the more natural it sounds. A shift of up "
          "to about 7 semitones works best; the app never goes past an octave (12).",
          "- Speak the way the new voice would. Pitch and size are only part of it: speed, energy and pauses matter "
          "as much.",
          "- A little Breath (5 to 20%) makes most voices softer and more human, especially female ones.",
          "- An old voice needs more than a lower pitch: some Tremor and Rasp, less Air and a little Breath. "
          "Grandfather and Grandmother show how.",
          "- If quiet words sound watery or get cut off, lower the Gate. If the room hisses between words, raise it.",
          "- Give the app a few seconds of normal talking first, so it knows your pitch; the shift is right from then on.",
          "- Try the other voice engine in Settings. Grains, the default, sounds most natural for speech; Spectral is "
          "smoother on breathy voices.",
          "- Use Compare to switch to your own voice for a moment and hear the difference."}},
        {"Robots and monsters",
         {"The monster and robot voices add Effects on top of the pitch and voice size. They are in the fold-out "
          "Effects section under the knobs, which opens by itself when the voice uses any.",
          "- Robot: holds the pitch flat at the voice's pitch instead of following yours.",
          "- Vocoder: swaps your voice for a buzz shaped by your words, the classic robot.",
          "- Ring and Ring Hz: ring modulation, from a wobble to a metallic alien tone.",
          "- Metal and Metal Hz: a ringing resonance, as if you spoke into a pipe or a can.",
          "- Bits and Crush: fewer bits or a lower sample rate for an old-computer, lo-fi sound.",
          "- Growl and Drive: a rumbling flutter and distortion, for beasts.",
          "- Reverb: space around the voice, from a room to a cave.",
          "Every Effect at 0 or Off leaves the voice as it was. Saved presets keep their Effects."}},
        {"Saving your own presets",
         {"Any knob you turn marks the voice as \"(edited)\" in its title.",
          "- Save: on one of your own presets, saves the changes into it. On a built-in voice, it opens Save as, "
          "because the built-in voices never change.",
          "- Save as: saves a copy with a new name, a description and a list (male, female or other).",
          "- Revert: goes back to the voice as it was saved.",
          "- Delete: removes one of your own presets. It asks first.",
          "- If you give your preset the name of a built-in voice, yours is shown instead. Delete yours to get "
          "the built-in one back."}},
        {"Recording",
         {"Record saves your own voice, before the voice is changed, in your Recording folder: the microphone after "
          "Gain, Auto level, the Gate and the Filters, just as the Recorded meter shows. Its name starts with the "
          "date and time, like 2026-12-25T140312-raw.wav.",
          "- To get the changed voice, choose the recording under Recordings and press Render with: any voice, as "
          "often as you like. Renders line up with the raw file sample for sample, so you can put them side by "
          "side in an editor such as Ardour.",
          "- Open folder shows the files. Settings lets you choose another folder and 16-bit, 24-bit or 32-bit "
          "float files.",
          "- Ctrl R starts and stops recording too.",
          "- Listen doesn't need to be on to record."}},
        {"Playing back recordings",
         {"The Recordings box shows each recording as a block: its date and time, its length, and its files under "
          "it, one row each with a small waveform and its length. Newest first.",
          "- Raw (grey): your own voice, as recorded.",
          "- Render (coloured by the voice's group: blue men, pink women, green male monsters, purple female "
          "monsters, teal male robots, amber female robots): the voice changed afterwards. Live: changed while "
          "recording, in recordings from earlier versions.",
          "- Click a row to choose it, then press Play (or Space). Double-click plays it at once.",
          "- The large waveform shows the chosen file, scaled to its own loudest moment, with its peak level beside "
          "its name. Click or drag the waveform to move the playhead.",
          "- Volume sets how loud recordings play, and the bar beside it shows their level. It doesn't change the "
          "files.",
          "- Listen is muted while a recording plays, so you don't hear yourself over it.",
          "- Delete removes the chosen file. It asks first; the recording's other files stay.",
          "- Tick the boxes to delete several files at once with Delete selected. The box at the top is Select all.",
          "- Difference from shows how different the chosen file sounds from another one, 0 to 10: 0 is the same, "
          "about 5 a young man against an old one, 10 a little girl against an old man. At first it compares with "
          "the recording's raw file, so it shows how far your voice was changed. Hover for the details.",
          "- Refresh looks again, for example after you moved files in the folder."}},
        {"Rendering a recording again",
         {"Render changes a recording's raw file afterwards, with any voice. It sounds cleaner than the live "
          "version: knowing the whole recording, it finds your pitch and level more surely and makes fewer glitches.",
          "1. Choose any file of the recording under Recordings.",
          "2. Choose a voice on the left, and change its knobs if you like.",
          "3. Press Render with, which names the voice. A bar shows how far it is; Cancel throws it away.",
          "- Many voices at once: tick voices in the list on the left, or a whole group with the box on its header, "
          "or all of them with the box at the top. Then press Render N picked. They render in the background at "
          "low priority, leaving two of your computer's cores free; Cancel keeps the ones already finished.",
          "- The result appears under the recording with the voice's name, and a single Render is chosen, ready "
          "to play.",
          "- Its file keeps the recording's date and time and adds the voice's name. Rendering the same voice "
          "again adds the time of the new Render instead of replacing the old one. An edited voice is called, "
          "for example, Alto (edited).",
          "- Next to each Render, a small .json file keeps the exact settings, so it can be made again.",
          "- Export for tuning packs the chosen recording's raw file, every Render and their settings into .zip "
          "files in the Recording folder, each under 30 MB, at half the sample rate, ready to send for tuning "
          "the voices. Long recordings with many Renders need several files.",
          "- Listen and Record keep working while it renders."}},
        {"Listening and feedback",
         {"Listen plays the changed voice in your headphones while you speak. Always use headphones: speakers feed "
          "back into the microphone and howl.",
          "- The slider next to Listen sets how loud you hear yourself. It doesn't change the recording.",
          "- You hear yourself about 40 ms late. That is normal for a voice changer; most people stop noticing it "
          "after a minute.",
          "- Mic and Voice show the levels. Speak so Mic stays out of the red at the top."}},
        {"Hear only the changed voice",
         {"Listen plays only the changed voice, never your own, so with a headset you hear just the new voice "
          "while you talk.",
          "1. Plug in your headset.",
          "2. Open Settings\u2026 and choose the headset as Microphone and as Headphones or speakers.",
          "3. Turn on Listen. Compare must be off: while it is on, you hear your own voice instead.",
          "- Some headsets play your microphone back to you (called sidetone or mic monitoring). Turn that off in "
          "the headset's or the system's sound settings, or you hear your real voice too.",
          "- Closed headphones block more of your real voice than open ones. A little of it always reaches you "
          "through your head; that is normal."}},
        {"Settings and sound devices",
         {"Settings… at the top right chooses the voice engine and how recordings are saved. The microphone, the "
          "headphones, the buffer and the rate are in the Sound devices box.",
          "- Voice engine: Grains (natural, the default) or Spectral (smoother on breath and noise). Compare them on a "
          "recording.",
          "- Bluetooth headsets send the microphone as phone-call sound: a narrow band, often with its own noise "
          "cancelling that mutes the quiet moments between words. Those gaps are already in the Raw Recording, "
          "and the changed voice can only be as clean as what comes in. A wired or USB microphone sounds much "
          "better.",
          "- If no microphone is found, Record is greyed out and the line at the bottom says why.",
          "- A\u2212 and A+ change the text size; the number puts it back to normal. Light and Dark switch the "
          "colors. The app remembers both."}},
        {"When something is wrong",
         {"- No sound in the headphones: is Listen on, and is the slider above -40 dB? Check Out under Sound devices.",
          "- The Mic meter doesn't move: choose the microphone (In) under Sound devices, and check it isn't muted in your "
          "system's sound settings.",
          "- It howls or whistles: use headphones, or turn Listen off.",
          "- The voice sounds robotic or watery: make the shift smaller, lower the Gate, try the other voice engine in "
          "Settings, or speak a little closer to the microphone.",
          "- Clip lights up: turn the microphone's own level down in the system's sound settings.",
          "- The voice cuts out or sounds rough on loud words: lower Gain until \"limiting\" seldom shows, and "
          "check whether the Raw Recording has the same gaps (then they come from the microphone).",
          "- The voice is too quiet: raise Gain, or turn on Auto level.",
          "- The pitch shown under Your voice is wrong: press Start over, then talk normally for a few seconds."}},
    };
}

}  // namespace vc
