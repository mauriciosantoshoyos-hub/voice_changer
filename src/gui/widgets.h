// SPDX-License-Identifier: GPL-3.0-or-later
// Controls drawn with Dear ImGui, after Synthia's: knobs, toggles, meters and cards.
#pragma once

#include "analysis/waveform.h"
#include "gui/theme.h"
#include "imgui.h"

#include <functional>
#include <optional>
#include <string>

namespace vc::ui {

/// @brief What every widget needs to draw itself. Made once per frame and passed down.
struct Style {
    const Theme& theme;
    float px;  // pixels per em: everything scales with the text
    ImFont* bold;
    ImFont* small;

    ImVec2 size(float w, float h) const { return ImVec2(w * px, h * px); }
};

/// @brief Show an explanation when the mouse rests on the last widget, even a disabled one.
void hint(const std::string& text);

/// @brief Draw text at a screen position, cut with "…" when it is wider than `maxWidth`.
/// @param align 0 left, 0.5 centered, 1 right.
void textAt(ImFont* font, ImVec2 pos, float maxWidth, float align, ImU32 color, const std::string& text);

/// @brief Continue the current row if the next item fits, else start a new one.
/// @param nextWidth Width of the next item, in pixels.
void flow(float nextWidth);

/// @brief A push button.
/// @param active Draws it in the accent color, for a choice that is selected.
bool button(const Style& s, const char* label, bool active = false, ImVec2 size = ImVec2(0, 0));
/// @brief A push button that lights up in `color`, with `ink` for its text, while `on`.
bool litButton(const char* label, bool on, ImVec4 color, ImVec4 ink, ImVec2 size = ImVec2(0, 0));
/// @brief An on/off pill. Returns true when clicked.
bool toggle(const Style& s, const char* id, bool on);

/// @brief What a knob turns: its range, how its value reads and what it means.
struct KnobSpec {
    const char* id;
    const char* name;
    float min, max, fallback;
    bool logarithmic;                         // equal turns for equal ratios, as for Hz
    std::function<std::string(float)> text;   // how a value reads, with its unit
    std::string help;                         // what it does, in a sentence or two
};

/// @brief Width and height of one knob with its value and name, in ems.
inline constexpr float kKnobW = 5.6f;
inline constexpr float kKnobH = 4.9f;

/// @brief A rotary knob with its value and name underneath.
///
/// Drag up or right to turn it, with Shift for fine steps. Double-click resets. Right-click types a value.
/// @return The new value when the user changed it.
std::optional<float> knob(const Style& s, const KnobSpec& spec, float value);

/// @brief A level meter: a bar from -60 dB to 0 dB, red at the top.
/// @param peak The level as a factor.
void meter(const Style& s, const char* label, float peak, float width);

/// @brief A waveform: the sound's peaks mirrored about a centre line, scaled to the file's own loudest peak,
/// with a playhead.
/// @param id      Unique within the window.
/// @param wave    The overview to draw; null draws an empty frame that says it is still being read.
/// @param size    In pixels.
/// @param at      Where the playhead is, as a fraction of the length (0..1); below 0 for none.
/// @param ink     The color of the waveform.
/// @param seek    Whether clicking or dragging moves the playhead.
/// @return The fraction clicked or dragged to, when `seek` is on.
std::optional<double> waveform(const Style& s, const char* id, const WaveOverview* wave, ImVec2 size, double at, ImVec4 ink, bool seek);

/// @brief A small rounded label, like a tag: `ink` text on a faint fill of the same color.
void badge(const Style& s, const char* text, ImVec4 ink);

/// @brief Start a card: a rounded panel with a title. End it with endCard().
/// @param height In pixels; 0 fits the contents, below 0 fills the rest of the column.
void beginCard(const Style& s, const char* id, const char* title, CardKind kind, float height);
void endCard();

}  // namespace vc::ui
