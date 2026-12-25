#pragma once
#include "common.h"
#include <vector>

enum SnapGuide {
    kGuideLeft = 1,
    kGuideRight = 2,
    kGuideTop = 4,
    kGuideBottom = 8
};

// Take one snapshot per drag. Monitor, DPI and proposed bounds can change mid-drag.
struct SnapTargets {
    std::vector<RECT> windows;
    void Capture();

    // edge == 0 moves the whole window; WMSZ_* adjusts only the dragged edge.
    int Adjust(RECT& bounds, UINT edge, int minWidth, int minHeight, UINT dpi, const RECT* work) const;
};
