#include "render.h"
#include "snap.h"
#include <time.h>

// One order for painting, hit testing and minimum width.
static constexpr HudButton kWindowButtons[] = {BTN_PIN, BTN_SNAP, BTN_MIN, BTN_CLOSE};
static constexpr int kButtonCount = _countof(kWindowButtons);
static constexpr int kButtonSize = 22;
static constexpr int kButtonInset = 4;
static constexpr int kButtonBgGap = 2;

static HFONT MakeFont(UINT dpi, int dip, int weight) {
    int px = -DpiScale(dip, dpi);
    return CreateFontW(px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

static COLORREF Blend(COLORREF a, COLORREF b, float t) {
    int r = (int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t);
    int g = (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t);
    int bl = (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t);
    return RGB(r, g, bl);
}

static COLORREF DimColor(COLORREF c) {
    return RGB(GetRValue(c) / 3, GetGValue(c) / 3, GetBValue(c) / 3);
}

static COLORREF BorderColor(COLORREF c) {
    return RGB(GetRValue(c) * 2 / 5, GetGValue(c) * 2 / 5, GetBValue(c) * 2 / 5);
}

static COLORREF SessionColor(SessionKind kind) {
    if (kind == kSessRegular) return RGB(22, 22, 22);
    if (kind == kSessPre) return RGB(12, 12, 12);
    return RGB(16, 16, 16);
}

static void FormatLocalHm(int64_t unix, wchar_t* out, int cap) {
    time_t t = (time_t)unix;
    tm loc{};
    localtime_s(&loc, &t);
    swprintf_s(out, cap, L"%02d:%02d", loc.tm_hour, loc.tm_min);
}

static void FormatLocalDay(int64_t unix, wchar_t* out, int cap) {
    time_t t = (time_t)unix;
    tm loc{};
    localtime_s(&loc, &t);
    swprintf_s(out, cap, L"%04d-%02d-%02d", loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday);
}

static const wchar_t* SessionKindName(SessionKind kind) {
    if (kind == kSessPre) return L"pre";
    if (kind == kSessPost) return L"after";
    return L"regular";
}

void RenderInit(RenderState* rs, UINT dpi) {
    *rs = {};
    rs->hoverLabel = -1;
    rs->hoverHitCount = 0;
    RenderSetDpi(rs, dpi);
}

static void FreeBuffer(RenderState& rs) {
    if (rs.buffer) DeleteDC(rs.buffer);
    if (rs.bitmap) DeleteObject(rs.bitmap);
    rs.buffer = nullptr;
    rs.bitmap = nullptr;
    rs.size = {};
}

void RenderShutdown(RenderState* rs) {
    FreeBuffer(*rs);
    if (rs->fontName) DeleteObject(rs->fontName);
    if (rs->fontSmall) DeleteObject(rs->fontSmall);
    if (rs->fontBold) DeleteObject(rs->fontBold);
    if (rs->fontTiny) DeleteObject(rs->fontTiny);
    rs->fontName = rs->fontSmall = rs->fontBold = rs->fontTiny = nullptr;
}

static int MeasureFontHeight(HFONT font) {
    HDC hdc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(hdc, font);
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);
    return tm.tmHeight > 0 ? tm.tmHeight : 1;
}

void RenderSetDpi(RenderState* rs, UINT dpi) {
    RenderShutdown(rs);
    rs->dpi = dpi;
    rs->labelColW = 0;
    rs->fontName = MakeFont(dpi, 12, FW_NORMAL);
    rs->fontSmall = MakeFont(dpi, 11, FW_NORMAL);
    rs->fontBold = MakeFont(dpi, 11, FW_BOLD);
    rs->fontTiny = MakeFont(dpi, 10, FW_NORMAL);
    rs->labelH = MeasureFontHeight(rs->fontSmall);
    rs->labelBoldH = MeasureFontHeight(rs->fontBold);
}

static int LabelColWidth(const RenderState& rs) {
    if (rs.labelColW > 0) return rs.labelColW;
    return DpiScale(96, rs.dpi);
}

int HeadingHeight(UINT dpi) {
    return DpiScale(kButtonInset, dpi) + DpiScale(kButtonSize, dpi) + DpiScale(kButtonInset, dpi);
}

static int LabelBottomMargin(UINT dpi) {
    return DpiScale(2, dpi);
}

int MinClientWidth(UINT dpi, int labelColW) {
    int labels = labelColW > 0 ? labelColW : DpiScale(96, dpi);
    int plot = 24;
    int minW = plot + labels;
    int headerMin = 2 * DpiScale(kButtonInset, dpi) + DpiScale(8, dpi)
                  + (1 + kButtonCount) * DpiScale(kButtonSize, dpi);
    if (minW < headerMin) minW = headerMin;
    return minW;
}

int MinClientHeight(const RenderState& rs, const QuoteCache* cache, const wchar_t* primary) {
    if (!cache || cache->count < 1) return HeadingHeight(rs.dpi);
    int h = DpiScale(kButtonInset, rs.dpi) + DpiScale(kButtonSize, rs.dpi);
    int normal = rs.labelH > 0 ? rs.labelH : DpiScale(16, rs.dpi);
    int bold = rs.labelBoldH > 0 ? rs.labelBoldH : normal;
    for (int i = 0; i < cache->count; i++) {
        bool isPrimary = primary && primary[0] && !_wcsicmp(cache->series[i].symbol, primary);
        h += isPrimary ? bold : normal;
    }
    h += LabelBottomMargin(rs.dpi);
    return h;
}

int PlotHours(const RECT& client, UINT dpi, int labelColW) {
    (void)dpi;
    int plotW = (client.right - client.left) - labelColW;
    if (plotW < 24) plotW = 24;
    return plotW;
}

RECT ButtonClusterRect(int clientW, int clientH, UINT dpi) {
    (void)clientH;
    int btn = DpiScale(kButtonSize, dpi);
    int inset = DpiScale(kButtonInset, dpi);
    RECT r;
    r.right = clientW - inset;
    r.left = r.right - kButtonCount * btn;
    r.top = inset;
    r.bottom = r.top + btn;
    return r;
}

RECT ButtonBackgroundRect(RECT cell, UINT dpi) {
    int gap = DpiScale(kButtonBgGap, dpi);
    if (gap < 2) gap = 2;
    int cellW = cell.right - cell.left;
    int cellH = cell.bottom - cell.top;
    int bgW = cellW - gap;
    int bgH = cellH - gap;
    if (bgW < 1) bgW = 1;
    if (bgH < 1) bgH = 1;
    RECT bg;
    bg.left = cell.left + (cellW - bgW) / 2;
    bg.top = cell.top + (cellH - bgH) / 2;
    bg.right = bg.left + bgW;
    bg.bottom = bg.top + bgH;
    return bg;
}

static void DrawButtonBackground(HDC hdc, RECT cell, UINT dpi) {
    RECT bg = ButtonBackgroundRect(cell, dpi);
    HBRUSH brush = CreateSolidBrush(kBg);
    FillRect(hdc, &bg, brush);
    DeleteObject(brush);
}

HudButton HitButton(const RenderState& rs, int clientW, int clientH, int x, int y) {
    POINT pt{x, y};
    RECT add = rs.addRc;
    if (add.right <= add.left) {
        add.left = DpiScale(kButtonInset, rs.dpi);
        add.top = DpiScale(kButtonInset, rs.dpi);
        add.right = add.left + DpiScale(kButtonSize, rs.dpi);
        add.bottom = add.top + DpiScale(kButtonSize, rs.dpi);
    }
    if (PtInRect(&add, pt)) return BTN_ADD;
    RECT c = ButtonClusterRect(clientW, clientH, rs.dpi);
    if (!PtInRect(&c, pt)) return BTN_NONE;
    return kWindowButtons[(x - c.left) / DpiScale(kButtonSize, rs.dpi)];
}

int HitLabel(const RenderState& rs, int x, int y) {
    POINT pt{x, y};
    for (int i = 0; i < rs.labelCount; i++)
        if (PtInRect(&rs.labels[i].rc, pt)) return rs.labels[i].index;
    return -1;
}

int HitBlocks(const RenderState& rs, int x, int y, int* out, int maxOut) {
    POINT pt{x, y};
    if (!PtInRect(&rs.plotRc, pt)) return 0;
    int n = 0;
    for (int i = 0; i < rs.blockCount && n < maxOut; i++) {
        RECT vis = rs.blocks[i].vis;
        vis.left -= 2;
        vis.right += 2;
        vis.top -= 3;
        vis.bottom += 3;
        if (PtInRect(&vis, pt)) out[n++] = i;
    }
    return n;
}

static COLORREF SeriesColor(const ChartModel& model, int i) {
    if (model.colors) return model.colors[i];
    return kLineColors[i];
}

static void EnsureBuffer(RenderState& rs, HDC dest, int w, int h) {
    if (rs.buffer && rs.size.cx == w && rs.size.cy == h) return;
    FreeBuffer(rs);
    rs.buffer = CreateCompatibleDC(dest);
    rs.bitmap = CreateCompatibleBitmap(dest, w, h);
    SelectObject(rs.buffer, rs.bitmap);
    rs.size.cx = w;
    rs.size.cy = h;
}

static void DrawGlyphBtn(HDC hdc, RECT r, HudButton id, COLORREF color, bool active) {
    int cx = (r.left + r.right) / 2;
    int cy = (r.top + r.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    if (id == BTN_ADD) {
        MoveToEx(hdc, cx - 5, cy, NULL);
        LineTo(hdc, cx + 6, cy);
        MoveToEx(hdc, cx, cy - 5, NULL);
        LineTo(hdc, cx, cy + 6);
    } else if (id == BTN_SNAP) {
        Rectangle(hdc, cx - 7, cy - 3, cx - 1, cy + 5);
        Rectangle(hdc, cx + 1, cy - 5, cx + 7, cy + 3);
        if (active) {
            MoveToEx(hdc, cx - 7, cy + 6, NULL);
            LineTo(hdc, cx + 8, cy + 6);
        }
    } else if (id == BTN_PIN) {
        MoveToEx(hdc, cx, cy - 6, NULL);
        LineTo(hdc, cx, cy + 6);
        MoveToEx(hdc, cx - 4, cy - 2, NULL);
        LineTo(hdc, cx + 4, cy - 2);
        if (active) {
            HBRUSH br = CreateSolidBrush(color);
            RECT d{cx - 2, cy - 6, cx + 3, cy - 2};
            FillRect(hdc, &d, br);
            DeleteObject(br);
        }
    } else if (id == BTN_MIN) {
        MoveToEx(hdc, cx - 5, cy + 3, NULL);
        LineTo(hdc, cx + 6, cy + 3);
    } else if (id == BTN_CLOSE) {
        MoveToEx(hdc, cx - 4, cy - 4, NULL);
        LineTo(hdc, cx + 5, cy + 5);
        MoveToEx(hdc, cx + 4, cy - 4, NULL);
        LineTo(hdc, cx - 5, cy + 5);
    }
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
    DeleteObject(pen);
}

static void FormatPrice(float v, wchar_t* out, int cap) {
    if (!_finite(v)) {
        wcsncpy_s(out, cap, L"N/A", _TRUNCATE);
        return;
    }
    if (fabsf(v) >= 1.0e20f) swprintf_s(out, cap, L"%.6g", v);
    else if (fabsf(v) >= 1000.0f) swprintf_s(out, cap, L"%.0f", v);
    else if (fabsf(v) >= 100.0f) swprintf_s(out, cap, L"%.2f", v);
    else swprintf_s(out, cap, L"%.3f", v);
}

static int MeasureText(HDC hdc, HFONT font, const wchar_t* text) {
    SelectObject(hdc, font);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, text, (int)wcslen(text), &sz);
    return sz.cx;
}

void RenderUpdateLabelCol(RenderState& rs, HDC hdc, const QuoteCache* cache) {
    int zeroW = MeasureText(hdc, rs.fontBold, L"0");
    if (zeroW < 1) zeroW = 1;
    int maxText = zeroW * 6;
    if (cache) {
        for (int i = 0; i < cache->count; i++) {
            const QuoteSeries& s = cache->series[i];
            wchar_t px[24];
            wchar_t line[64];
            if (s.ok) FormatPrice(s.lastPrice, px, 24);
            else wcsncpy_s(px, L"N/A", _TRUNCATE);
            swprintf_s(line, L"%s %s", s.symbol, px);
            int wSmall = MeasureText(hdc, rs.fontSmall, line);
            int wBold = MeasureText(hdc, rs.fontBold, line);
            int w = wSmall > wBold ? wSmall : wBold;
            if (w > maxText) maxText = w;
        }
    }
    int pad = DpiScale(8, rs.dpi);
    int need = maxText + zeroW + pad;
    if (rs.labelColW <= 0) {
        rs.labelColW = need;
    } else if (maxText + pad + zeroW > rs.labelColW) {
        rs.labelColW = need;
    } else if (need + zeroW <= rs.labelColW) {
        rs.labelColW = need;
    }
}

static int TimeToX(int64_t t, int64_t t0, const RECT& plot) {
    double hours = (double)(t - t0) / 3600.0;
    return plot.left + (int)(hours + (hours >= 0 ? 0.5 : -0.5));
}

static void PackLabels(int* placed, const int* prefer, const int* heights, int n,
                       int ceiling, int bottom, int gap) {
    if (n < 1) return;
    int order[kMaxInstruments];
    for (int i = 0; i < n; i++) order[i] = i;
    for (int a = 0; a < n; a++) {
        for (int b = a + 1; b < n; b++) {
            if (prefer[order[b]] < prefer[order[a]]) {
                int t = order[a]; order[a] = order[b]; order[b] = t;
            }
        }
    }
    int cursor = ceiling;
    for (int a = 0; a < n; a++) {
        int i = order[a];
        int top = prefer[i];
        if (top < cursor) top = cursor;
        placed[i] = top;
        cursor = top + heights[i] + gap;
    }
    int last = order[n - 1];
    int overflow = placed[last] + heights[last] - bottom;
    if (overflow > 0) {
        for (int i = 0; i < n; i++) placed[i] -= overflow;
    }
    if (n > 0 && placed[order[0]] < ceiling) {
        cursor = ceiling;
        for (int a = 0; a < n; a++) {
            int i = order[a];
            placed[i] = cursor;
            cursor += heights[i] + gap;
        }
    }
}

static int PriceToY(float price, float lo, float hi, const RECT& plot) {
    if (!(hi > lo)) return (plot.top + plot.bottom) / 2;
    float t = (price - lo) / (hi - lo);
    t = ClampF(t, 0.0f, 1.0f);
    return plot.bottom - 1 - (int)(t * (plot.bottom - plot.top - 1) + 0.5f);
}

static void DrawSeries(HDC hdc, const QuoteSeries& s, float lo, float hi,
                       const RECT& plot, int64_t t0, int64_t t1, COLORREF color, bool primary, UINT dpi) {
    POINT* pts = (POINT*)malloc(sizeof(POINT) * (size_t)(s.barCount > 0 ? s.barCount : 1));
    if (!pts) return;
    int first = 0;
    while (first < s.barCount && s.bars[first].t < t0) ++first;
    int start = first > 0 ? first - 1 : first;
    int last = s.barCount - 1;
    while (last >= 0 && s.bars[last].t > t1) --last;
    int end = last + 1 < s.barCount ? last + 1 : last;
    int n = 0;
    for (int i = start; i <= end && i < s.barCount; i++) {
        const Bar& b = s.bars[i];
        pts[n].x = TimeToX(b.t, t0, plot);
        pts[n].y = PriceToY(b.close, lo, hi, plot);
        n++;
    }
    if (n < 2) {
        if (n == 1) {
            HBRUSH br = CreateSolidBrush(color);
            RECT d{pts[0].x - 1, pts[0].y - 1, pts[0].x + 2, pts[0].y + 2};
            FillRect(hdc, &d, br);
            DeleteObject(br);
        }
        free(pts);
        return;
    }
    if (primary) {
        int borderW = DpiScale(3, dpi);
        if (borderW < 3) borderW = 3;
        HPEN border = CreatePen(PS_SOLID, borderW, BorderColor(color));
        HGDIOBJ old = SelectObject(hdc, border);
        Polyline(hdc, pts, n);
        SelectObject(hdc, old);
        DeleteObject(border);
    }
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old = SelectObject(hdc, pen);
    Polyline(hdc, pts, n);
    SelectObject(hdc, old);
    DeleteObject(pen);
    free(pts);
}

void RenderPaint(RenderState& rs, HDC dest, const RECT& client, const ChartModel& model) {
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    EnsureBuffer(rs, dest, w, h);
    HDC hdc = rs.buffer;
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(hdc, &client, bg);
    DeleteObject(bg);

    RECT buttons = ButtonClusterRect(w, h, rs.dpi);
    int heading = (model.cache && model.cache->count > 0) ? buttons.bottom : HeadingHeight(rs.dpi);
    RenderUpdateLabelCol(rs, hdc, model.cache);
    int labelW = LabelColWidth(rs);
    rs.plotRc.left = 0;
    rs.plotRc.top = 0;
    rs.plotRc.right = w - labelW;
    rs.plotRc.bottom = h;
    rs.addRc.left = DpiScale(kButtonInset, rs.dpi);
    rs.addRc.top = DpiScale(kButtonInset, rs.dpi);
    rs.addRc.right = rs.addRc.left + DpiScale(kButtonSize, rs.dpi);
    rs.addRc.bottom = rs.addRc.top + DpiScale(kButtonSize, rs.dpi);

    int hours = PlotHours(client, rs.dpi, labelW);
    int64_t t1 = model.now;
    int64_t t0 = t1 - (int64_t)hours * 3600;

    const QuoteCache* cache = model.cache;
    float visMin[kMaxInstruments]{};
    float visMax[kMaxInstruments]{};
    bool visOk[kMaxInstruments]{};
    if (cache) {
        for (int i = 0; i < cache->count; i++)
            SessionsVisibleRange(&cache->series[i], t0, t1, &visMin[i], &visMax[i], &visOk[i]);
    }

    MarketGroup groups[kMaxInstruments]{};
    SessionBlock* blocks = (SessionBlock*)calloc((size_t)kMaxPeriods, sizeof(SessionBlock));
    if (!blocks) return;
    int groupCount = cache ? SessionsGroup(cache, groups, kMaxInstruments) : 0;
    int blockCount = cache ? SessionsBuildBlocks(cache, groups, groupCount, t0, t1, visMin, visMax,
                                                 blocks, kMaxPeriods) : 0;

    HRGN clip = CreateRectRgn(rs.plotRc.left, rs.plotRc.top, rs.plotRc.right, rs.plotRc.bottom);
    SelectClipRgn(hdc, clip);

    rs.blockCount = 0;
    for (int i = 0; i < blockCount; i++) {
        const SessionBlock& b = blocks[i];
        int x0 = TimeToX(b.start < t0 ? t0 : b.start, t0, rs.plotRc);
        int x1 = TimeToX(b.end > t1 ? t1 : b.end, t0, rs.plotRc);
        if (x1 <= x0) x1 = x0 + 1;
        int y0 = rs.plotRc.top + (int)(b.yHigh / 1000.0f * (rs.plotRc.bottom - rs.plotRc.top) + 0.5f);
        int y1 = rs.plotRc.top + (int)(b.yLow / 1000.0f * (rs.plotRc.bottom - rs.plotRc.top) + 0.5f);
        if (y1 < y0) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (y1 - y0 < 2) { y0 -= 1; y1 += 1; }
        RECT rc{x0, y0, x1, y1};
        HBRUSH br = CreateSolidBrush(SessionColor(b.kind));
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        RECT visible{};
        if (rs.blockCount < kMaxPeriods && IntersectRect(&visible, &rc, &rs.plotRc)) {
            BlockHit& hit = rs.blocks[rs.blockCount++];
            hit.vis = visible;
            hit.kind = b.kind;
            hit.start = b.start;
            hit.end = b.end;
            wcsncpy_s(hit.name, groups[b.group].name, _TRUNCATE);
        }
    }
    if (rs.hoverWindow)
        rs.hoverHitCount = HitBlocks(rs, rs.hoverX, rs.hoverY, rs.hoverHits, kMaxHoverHits);
    else
        rs.hoverHitCount = 0;

    int primaryIndex = -1;
    if (cache && model.primary && model.primary[0]) {
        for (int i = 0; i < cache->count; i++)
            if (!_wcsicmp(cache->series[i].symbol, model.primary)) primaryIndex = i;
    }
    if (cache) {
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < cache->count; i++) {
                bool isPrimary = i == primaryIndex;
                if (pass == 0 && isPrimary) continue;
                if (pass == 1 && !isPrimary) continue;
                if (!cache->series[i].ok || !visOk[i]) continue;
                DrawSeries(hdc, cache->series[i], visMin[i], visMax[i], rs.plotRc, t0, t1,
                           SeriesColor(model, i), isPrimary, rs.dpi);
            }
        }
    }
    SelectClipRgn(hdc, NULL);
    DeleteObject(clip);

    rs.labelCount = 0;
    SetBkMode(hdc, TRANSPARENT);
    int labelBottom = h - (cache && cache->count > 0 ? LabelBottomMargin(rs.dpi) : 0);
    if (labelBottom < heading) labelBottom = heading;
    if (cache) {
        int prefer[kMaxInstruments];
        int placed[kMaxInstruments];
        int heights[kMaxInstruments];
        int nPlace = cache->count;
        int stack = 0;
        int normalH = rs.labelH > 0 ? rs.labelH : DpiScale(16, rs.dpi);
        int boldH = rs.labelBoldH > 0 ? rs.labelBoldH : normalH;
        for (int i = 0; i < nPlace; i++) {
            bool primary = i == primaryIndex;
            heights[i] = primary ? boldH : normalH;
            stack += heights[i];
            int endY = (rs.plotRc.top + rs.plotRc.bottom) / 2;
            if (cache->series[i].ok && visOk[i]) {
                for (int b = cache->series[i].barCount - 1; b >= 0; b--) {
                    const Bar& bar = cache->series[i].bars[b];
                    if (bar.t < t0 - 3600 || bar.t > t1 + 3600) continue;
                    endY = PriceToY(bar.close, visMin[i], visMax[i], rs.plotRc);
                    break;
                }
            }
            prefer[i] = endY - heights[i] / 2;
        }
        int wantGap = DpiScale(2, rs.dpi);
        int room = labelBottom - heading;
        int gap = (nPlace > 1 && room >= stack + (nPlace - 1) * wantGap) ? wantGap : 0;
        PackLabels(placed, prefer, heights, nPlace, heading, labelBottom, gap);
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < nPlace; i++) {
                bool primary = i == primaryIndex;
                if (pass == 0 && primary) continue;
                if (pass == 1 && !primary) continue;
                const QuoteSeries& s = cache->series[i];
                RECT rc{rs.plotRc.right + DpiScale(4, rs.dpi), placed[i],
                        w - DpiScale(4, rs.dpi), placed[i] + heights[i]};
                rs.labels[rs.labelCount].rc = rc;
                rs.labels[rs.labelCount].index = i;
                rs.labelCount++;
                COLORREF col = s.ok ? SeriesColor(model, i) : kError;
                if (s.stale) col = DimColor(SeriesColor(model, i));
                SetTextColor(hdc, col);
                SelectObject(hdc, primary ? rs.fontBold : rs.fontSmall);
                wchar_t line[64];
                wchar_t px[24];
                if (s.ok) FormatPrice(s.lastPrice, px, 24);
                else wcsncpy_s(px, L"N/A", _TRUNCATE);
                swprintf_s(line, L"%s %s", s.symbol, px);
                DrawTextW(hdc, line, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
    }

    if (rs.hoverHitCount > 0) {
        wchar_t lines[kMaxHoverHits][96];
        int nTip = 0;
        int tipW = 0;
        SelectObject(hdc, rs.fontTiny);
        for (int i = 0; i < rs.hoverHitCount && nTip < kMaxHoverHits; i++) {
            int bi = rs.hoverHits[i];
            if (bi < 0 || bi >= rs.blockCount) continue;
            const BlockHit& hit = rs.blocks[bi];
            wchar_t day[16], day2[16], a[16], b[16];
            FormatLocalDay(hit.start, day, 16);
            FormatLocalDay(hit.end, day2, 16);
            FormatLocalHm(hit.start, a, 16);
            FormatLocalHm(hit.end, b, 16);
            if (wcscmp(day, day2) == 0)
                swprintf_s(lines[nTip], L"%s  %s  %s  %s-%s", hit.name, SessionKindName(hit.kind), day, a, b);
            else
                swprintf_s(lines[nTip], L"%s  %s  %s %s - %s %s", hit.name, SessionKindName(hit.kind), day, a, day2, b);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, lines[nTip], (int)wcslen(lines[nTip]), &sz);
            if (sz.cx > tipW) tipW = sz.cx;
            nTip++;
        }
        if (nTip > 0) {
            int lineH = DpiScale(14, rs.dpi);
            int tx = rs.hoverX + DpiScale(12, rs.dpi);
            int ty = rs.hoverY + DpiScale(14, rs.dpi);
            int boxH = nTip * lineH + 4;
            if (tx + tipW + 8 > w) tx = w - tipW - 8;
            if (ty + boxH + 2 > h) ty = rs.hoverY - boxH - 8;
            if (tx < 4) tx = 4;
            if (ty < 4) ty = 4;
            RECT box{tx - 4, ty - 2, tx + tipW + 4, ty + nTip * lineH + 2};
            HBRUSH br = CreateSolidBrush(RGB(16, 16, 16));
            FillRect(hdc, &box, br);
            DeleteObject(br);
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(48, 48, 48));
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, box.left, box.top, box.right, box.bottom);
            SelectObject(hdc, oldBr);
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
            SetTextColor(hdc, RGB(200, 200, 200));
            for (int i = 0; i < nTip; i++)
                TextOutW(hdc, tx, ty + i * lineH, lines[i], (int)wcslen(lines[i]));
        }
    }

    COLORREF btnCol = Blend(kBg, kMuted, 0.55f);
    RECT cluster = ButtonClusterRect(w, h, rs.dpi);
    int btn = DpiScale(kButtonSize, rs.dpi);
    RECT cell{cluster.left, cluster.top, cluster.left + btn, cluster.bottom};
    for (HudButton id : kWindowButtons) {
        bool active = (id == BTN_PIN && rs.topmost) || (id == BTN_SNAP && rs.snap);
        DrawButtonBackground(hdc, cell, rs.dpi);
        DrawGlyphBtn(hdc, cell, id, (active || rs.hoverBtn == id) ? kText : btnCol, active);
        OffsetRect(&cell, btn, 0);
    }

    DrawButtonBackground(hdc, rs.addRc, rs.dpi);
    DrawGlyphBtn(hdc, rs.addRc, BTN_ADD, rs.hoverBtn == BTN_ADD ? kText : btnCol, false);

    HBRUSH borderBrush = CreateSolidBrush(kBorder);
    FrameRect(hdc, &client, borderBrush);
    DeleteObject(borderBrush);

    if (rs.snapGuide) {
        HPEN guide = CreatePen(PS_SOLID, 1, RGB(255, 196, 72));
        HGDIOBJ oldGuide = SelectObject(hdc, guide);
        if (rs.snapGuide & kGuideLeft) {
            MoveToEx(hdc, 0, 0, NULL);
            LineTo(hdc, 0, h);
        }
        if (rs.snapGuide & kGuideRight) {
            MoveToEx(hdc, w - 1, 0, NULL);
            LineTo(hdc, w - 1, h);
        }
        if (rs.snapGuide & kGuideTop) {
            MoveToEx(hdc, 0, 0, NULL);
            LineTo(hdc, w, 0);
        }
        if (rs.snapGuide & kGuideBottom) {
            MoveToEx(hdc, 0, h - 1, NULL);
            LineTo(hdc, w, h - 1);
        }
        SelectObject(hdc, oldGuide);
        DeleteObject(guide);
    }

    BitBlt(dest, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    free(blocks);
}
