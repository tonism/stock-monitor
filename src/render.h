#pragma once
#include "common.h"
#include "quotes.h"
#include "sessions.h"
#include "season.h"
#include "move.h"
#include "reward.h"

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
    LabelHit labels[kMaxInstruments];
    int labelCount;
    std::vector<SessionBlock> sessions;
    std::vector<BlockHit> blocks;
    std::vector<POINT> points;
    int hoverHits[kMaxHoverHits];
    int hoverHitCount;
    int hoverX, hoverY;
    RECT addRc;
    RECT plotRc;
    RECT seasonSymbolRc;
    RECT seasonYearsRc;
    RECT moveSymbolRc;
    int labelColW;
    int labelH;
    int labelBoldH;
};

struct ChartModel {
    const QuoteCache* cache;
    const COLORREF* colors;
    const wchar_t* primary;
    int64_t now;
    const QuoteSeries* season;
    const SeasonView* seasonView;
    const wchar_t* seasonSymbol;
    const wchar_t* moveSymbol;
    int seasonYears;
    bool seasonLoading;
    const RewardView* reward;
    bool rewardLoading;
};

void RenderInit(RenderState* rs, UINT dpi);
void RenderShutdown(RenderState* rs);
void RenderSetDpi(RenderState* rs, UINT dpi);
RECT ButtonClusterRect(int clientW, int clientH, UINT dpi);
RECT ButtonBackgroundRect(RECT cell, UINT dpi);
HudButton HitButton(const RenderState& rs, int clientW, int clientH, int x, int y);
int HitLabel(const RenderState& rs, int x, int y);
int HitSeason(const RenderState& rs, int x, int y);
int HitMove(const RenderState& rs, int x, int y);
int HitBlocks(const RenderState& rs, int x, int y, int* out, int maxOut);
int HeadingHeight(UINT dpi);
int MinClientWidth(UINT dpi, int labelColW);
int MinClientHeight(const RenderState& rs, const QuoteCache* cache, const wchar_t* primary);
int PlotHours(const RECT& client, UINT dpi, int labelColW);
void RenderUpdateLabelCol(RenderState& rs, HDC hdc, const QuoteCache* cache);
void RenderPaint(RenderState& rs, HDC dest, const RECT& client, const ChartModel& model);
