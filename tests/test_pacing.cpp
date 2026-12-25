// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "core/pacing.h"

using namespace vc;

TEST_CASE("pacing: fast while working the panel, slower for meters, slowest when hidden") {
    CHECK(frameInterval(0.2, true) == doctest::Approx(1.0 / 60.0));
    CHECK(frameInterval(5.0, true) == doctest::Approx(1.0 / 30.0));
    CHECK(frameInterval(0.0, false) == doctest::Approx(0.2));
}

TEST_CASE("pacing: the wait is what is left of the frame, never below zero") {
    CHECK(frameWaitMs(1.0 / 30.0, 0.003) == 30);
    CHECK(frameWaitMs(1.0 / 60.0, 0.05) == 0);
    // A swap that returns at once, as for a window on another workspace, still waits.
    CHECK(frameWaitMs(0.2, 0.0) == 200);
}
