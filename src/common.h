#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <float.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWCP_DONOTROUND
#define DWMWCP_DONOTROUND 1
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

static const wchar_t kWndClass[] = L"StockMonitorHud";
static const wchar_t kAddClass[] = L"StockMonitorAdd";
static const wchar_t kMutexName[] = L"Local\\stock-monitor.single";
static const UINT kTrayMsg = WM_APP + 1;
static const UINT kFetchMsg = WM_APP + 2;
static const UINT kSeasonMsg = WM_APP + 3;
static const UINT kRewardMsg = WM_APP + 4;
static const UINT kTimerRefresh = 1;
static const UINT kTimerSave = 2;
static const UINT kTimerLongPress = 4;
static const int kMaxHoverHits = 16;

enum {
    IDM_SHOWHIDE = 1001,
    IDM_TOPMOST,
    IDM_AUTOSTART,
    IDM_RESETPOS,
    IDM_QUIT
};

static const int kMaxInstruments = 8;
static const int kMaxBars = 18000;
static const int kMaxPeriods = 2048;
static const int kSymbolCap = 24;
static const int kRefreshMs = 60000;

inline int DpiScale(int logical, UINT dpi) {
    return MulDiv(logical, (int)dpi, 96);
}

inline int ClampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

inline float ClampF(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static const COLORREF kBg = RGB(0, 0, 0);
static const COLORREF kText = RGB(255, 255, 255);
static const COLORREF kMuted = RGB(126, 132, 142);
static const COLORREF kBorder = RGB(51, 51, 51);
static const COLORREF kGrid = RGB(28, 28, 28);
static const COLORREF kError = RGB(180, 80, 80);

static const COLORREF kLineColors[kMaxInstruments] = {
    RGB(80, 180, 255),
    RGB(255, 196, 72),
    RGB(120, 220, 140),
    RGB(255, 120, 160),
    RGB(190, 150, 255),
    RGB(80, 220, 210),
    RGB(255, 150, 80),
    RGB(200, 200, 200)
};
