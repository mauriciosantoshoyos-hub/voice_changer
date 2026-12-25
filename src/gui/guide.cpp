// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/guide.h"

namespace vc {

std::vector<GuideSection> guideSections() {
    return {
        {"Start here",
         {"Five steps to your first changed voice:",
          "1. Put on headphones. With speakers, the changed voice goes back into the microphone and howls.",
          "2. Under Your voice, choose Lower if you have a typical man's voice, Higher for a typical woman's.",
          "3. Pick a voice in the list on the left, for example Everyday Woman or Everyday Man.",
          "4. Turn on Listen and talk normally for a few seconds. The app learns how high you speak.",
          "5. Press Record when you are ready. Press it again to stop. The recording shows up under Recordings, "
          "where you can play it back.",
          "Click a heading here to open or close it. The \u00BB at the top right of this Guide, or Guide at the top "
          "of the window, folds it away to a thin strip; the \u00AB on the strip opens it again."},
         true},
        {"Your voice",
         {"The app changes your voice relative to how you already sound, so it needs to know a little about you.",
          "- Lower or Higher: your kind of voice. It tells the app how big your throat and mouth are.",
          "- Learn my pitch: while on, the app listens to how high you usually speak and updates Your pitch. "
          "It takes a few seconds of normal talking to settle.",
          "- Start over: forget what was learned, for example when someone else uses the microphone.",
          "- With Learn my pitch off, set Your pitch by hand with the slider.",
          "- \"hearing … Hz\" shows the pitch the app hears right now, while you speak."}},
        {"Choosing a voice",
         {"The list on the left has 20 male and 20 female voices. Click one to use it at once. Hover over a name "
          "to read what it sounds like.",
          "- Type in Find a voice to search the names and descriptions.",
          "- Voices with a dot (\u25CF) are your own saved presets.",
          "- \"From your voice\" under the knobs says how far your voice is moved to reach the one you chose."}},
        {"The knobs",
         {"Drag a knob up or right to turn it up, with Shift for fine steps. Double-click puts it back to normal. "
          "Right-click lets you type a value. Hover over any knob for a short explanation.",
          "- Pitch: how high the new voice usually speaks. Men mostly speak between 85 and 155 Hz, women between "
          "165 and 255 Hz.",
          "- Voice size: how big the throat and mouth of the new voice are. 1.00 is an average man, about 1.17 an "
          "average woman. Higher sounds smaller and younger; lower sounds bigger and older.",
          "- Breath: adds soft breath noise that follows the voice.",
          "- Warmth: more or less body and chest.",
          "- Presence: more or less clarity; how close and forward the voice sounds.",
          "- Air: more or less sparkle on S and T sounds.",
          "- Gate: turns down sound quieter than this, like a fan or the room. Off at its lowest setting.",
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
          "- If quiet words sound watery, lower the Gate. If the room hisses between words, raise it.",
          "- Use Compare to switch to your own voice for a moment and hear the difference."}},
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
         {"Record saves two files at once in your Recording folder:",
          "- The raw file: your microphone exactly as it was, with no changes. Useful to change again later.",
          "- The changed file: the new voice, named after the voice you used.",
          "Both start at the same moment and line up sample for sample, so you can put them side by side in an "
          "editor such as Ardour. Their names start with the date and time, like 2026-12-25T140312-raw.wav.",
          "- Open folder shows the files. Settings lets you choose another folder and 16-bit, 24-bit or 32-bit "
          "float files.",
          "- Ctrl R starts and stops recording too.",
          "- Listen doesn't need to be on to record."}},
        {"Playing back recordings",
         {"The Recordings box lists everything you recorded, newest first, with the voice used and the length.",
          "- Click a recording to choose it, then press Play (or Space). Double-click plays it at once.",
          "- Raw and Changed pick which file you hear. Switch while it plays to compare your own voice with the new "
          "one at the same moment.",
          "- Drag the bar to jump to another place.",
          "- Listen is muted while a recording plays, so you don't hear yourself over it.",
          "- Delete removes both files of the chosen recording. It asks first.",
          "- Refresh looks again, for example after you moved files in the folder."}},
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
         {"Settings… at the top right chooses the microphone, the headphones or speakers, the sample rate and the "
          "buffer.",
          "- A smaller buffer answers sooner but may crackle on a busy computer. 256 is a good start.",
          "- If no microphone is found, Record is greyed out and the line at the bottom says why.",
          "- A\u2212 and A+ change the text size; the number puts it back to normal. Light and Dark switch the "
          "colors. The app remembers both."}},
        {"When something is wrong",
         {"- No sound in the headphones: is Listen on, and is the slider above -40 dB? Check the output in Settings.",
          "- The Mic meter doesn't move: choose the microphone in Settings, and check it isn't muted in your "
          "system's sound settings.",
          "- It howls or whistles: use headphones, or turn Listen off.",
          "- The voice sounds robotic or watery: make the shift smaller, lower the Gate, or speak a little closer "
          "to the microphone.",
          "- The pitch shown under Your voice is wrong: press Start over, then talk normally for a few seconds."}},
    };
}

}  // namespace vc
