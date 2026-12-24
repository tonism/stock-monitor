#include "snap.h"

static BOOL CALLBACK CollectWindow(HWND hwnd, LPARAM context) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    DWORD owner = 0;
    GetWindowThreadProcessId(hwnd, &owner);
    if (owner == GetCurrentProcessId()) return TRUE;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked) return TRUE;

    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, _countof(cls));
    if (!_wcsicmp(cls, L"Progman") || !_wcsicmp(cls, L"WorkerW") ||
        !_wcsicmp(cls, L"Shell_TrayWnd") || !_wcsicmp(cls, L"Shell_SecondaryTrayWnd"))
        return TRUE;

    RECT r{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) ||
        IsRectEmpty(&r)) {
        if (!GetWindowRect(hwnd, &r)) return TRUE;
    }
    if (r.right - r.left >= 40 && r.bottom - r.top >= 40)
        reinterpret_cast<SnapTargets*>(context)->windows.push_back(r);
    return TRUE;
}

void SnapTargets::Capture() {
    windows.clear();
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(this));
}

struct NearestEdge {
    int distance;
    int shift = 0;
    int guide = 0;

    void Consider(int from, int to, int side) {
        int d = to - from;
        if (abs(d) >= distance) return;
        distance = abs(d);
        shift = d;
        guide = side;
    }
};

int SnapTargets::Adjust(RECT& r, UINT edge, int minWidth, UINT dpi, const RECT* work) const {
    const int limit = DpiScale(12, dpi) + 1;
    const int gap = DpiScale(28, dpi);
    const bool moving = edge == 0;
    const bool left = edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT;
    const bool right = edge == WMSZ_RIGHT || edge == WMSZ_TOPRIGHT || edge == WMSZ_BOTTOMRIGHT;
    if (!moving && !left && !right) return 0;

    NearestEdge x{limit}, y{limit};
    auto horizontal = [&](int target) {
        if (moving || (left && r.right - target >= minWidth))
            x.Consider(r.left, target, kGuideLeft);
        if (moving || (right && target - r.left >= minWidth))
            x.Consider(r.right, target, kGuideRight);
    };
    if (work) {
        if (moving || (left && r.right - work->left >= minWidth))
            x.Consider(r.left, work->left, kGuideLeft);
        if (moving || (right && work->right - r.left >= minWidth))
            x.Consider(r.right, work->right, kGuideRight);
        if (moving) {
            y.Consider(r.top, work->top, kGuideTop);
            y.Consider(r.bottom, work->bottom, kGuideBottom);
        }
    }

    for (const RECT& other : windows) {
        if (other.bottom < r.top - gap || other.top > r.bottom + gap ||
            other.right < r.left - gap || other.left > r.right + gap) continue;
        horizontal(other.left);
        horizontal(other.right);
        if (moving) {
            y.Consider(r.top, other.top, kGuideTop);
            y.Consider(r.top, other.bottom, kGuideTop);
            y.Consider(r.bottom, other.top, kGuideBottom);
            y.Consider(r.bottom, other.bottom, kGuideBottom);
        } else {
            // Matching widths is just another candidate for the moving edge.
            const int width = other.right - other.left;
            horizontal(left ? r.right - width : r.left + width);
        }
    }
    if (moving) OffsetRect(&r, x.shift, y.shift);
    else if (left) r.left += x.shift;
    else r.right += x.shift;
    return x.guide | y.guide;
}
