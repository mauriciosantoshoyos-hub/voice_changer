// SPDX-License-Identifier: GPL-3.0-or-later
// The Guide: a beginner's tour of the app, shown beside the controls. See spec: Guide.
#pragma once

#include <string>
#include <vector>

namespace vc {

/// @brief One section of the Guide.
///
/// Each line is a paragraph; a line that starts with "- " is a bullet, and one that starts with
/// a number and ". " is a step.
struct GuideSection {
    std::string title;
    std::vector<std::string> lines;
    bool openAtFirst = false;  // shown unfolded the first time the Guide opens
};

/// @brief Return the Guide's sections, in reading order.
std::vector<GuideSection> guideSections();

}  // namespace vc
