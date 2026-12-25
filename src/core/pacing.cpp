// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pacing.h"

#include <algorithm>
#include <cmath>

namespace vc {

double frameInterval(double sinceInput, bool visible) {
    if (!visible) return 1.0 / 5.0;
    return sinceInput < 1.0 ? 1.0 / 60.0 : 1.0 / 30.0;  // 30 fps is plenty for meters
}

int frameWaitMs(double interval, double spent) {
    return static_cast<int>(std::max(0.0, std::floor((interval - spent) * 1000.0)));
}

}  // namespace vc
