// SPDX-License-Identifier: GPL-3.0-or-later
// How often the panel is drawn. See spec: Panel, frame rate.
#pragma once

namespace vc {

/// @brief Seconds between frames: fast while the user works the panel, slower when only meters move, and
/// slowest while the window can't be seen. The app never relies on the display's vsync alone, because
/// a window on another i3 workspace isn't shown and its buffer swaps return at once, which would spin.
/// @param sinceInput Seconds since the last mouse or key event.
/// @param visible    Whether the window can be seen (not minimized, not hidden on another workspace).
/// @return 1/60 s within a second of input, 1/30 s otherwise, 1/5 s while not visible.
double frameInterval(double sinceInput, bool visible);

/// @brief Whole milliseconds to wait for the next event before drawing again.
/// @param interval  frameInterval() for now.
/// @param spent     Seconds the last frame took to make.
/// @return 0 when the frame is already late.
int frameWaitMs(double interval, double spent);

}  // namespace vc
