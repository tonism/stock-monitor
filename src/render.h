#pragma once
#include "common.h"
#include "quotes.h"
#include "sessions.h"

enum HudButton {
    BTN_NONE = 0,
    BTN_ADD,
    BTN_PIN,
    BTN_SNAP,
    BTN_MIN,
    BTN_CLOSE
};

struct LabelHit {
    RECT rc;
    int index;
};

struct BlockHit {
    RECT vis;
    SessionKind kind;
    int64_t start, end;
    wchar_t name[24];
};

struct RenderState {
    HFONT fontName;
    HFONT fontSmall;
    HFONT fontBold;
    HFONT fontTiny;
    HDC buffer;
    HBITMAP bitmap;
    SIZE size;
    UINT dpi;
    bool hoverWindow;
    HudButton hoverBtn;
    int hoverLabel;
    bool topmost;
    bool snap;
    int snapGuide;
    float btnAlpha;
    LabelHit labels[kMaxInstruments];
    int labelCount;
    BlockHit blocks[kMaxPeriods];
    int blockCount;
    int hoverHits[kMaxHoverHits];
    int hoverHitCount;
    int hoverX, hoverY;
    RECT addRc;
    RECT plotRc;
    int labelColW;
};

struct ChartModel {
    const QuoteCache* cache;
    const COLORREF* colors;
    const wchar_t* primary;
    int64_t now;
};

void RenderInit(RenderState* rs, UINT dpi);
void RenderShutdown(RenderState* rs);
void RenderSetDpi(RenderState* rs, UINT dpi);
RECT ButtonClusterRect(int clientW, int clientH, UINT dpi);
HudButton HitButton(const RenderState& rs, int clientW, int clientH, int x, int y);
int HitLabel(const RenderState& rs, int x, int y);
int HitBlocks(const RenderState& rs, int x, int y, int* out, int maxOut);
int MinClientWidth(UINT dpi, int labelColW);
int PlotHours(const RECT& client, UINT dpi, int labelColW);
void RenderUpdateLabelCol(RenderState& rs, HDC hdc, const QuoteCache* cache);
void RenderPaint(RenderState& rs, HDC dest, const RECT& client, const ChartModel& model);
