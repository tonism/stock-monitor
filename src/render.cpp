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

static int ChartMinWidth(UINT dpi, int labelColW) {
    int labels = labelColW > 0 ? labelColW : DpiScale(96, dpi);
    int minW = 24 + labels;
    int headerMin = 2 * DpiScale(kButtonInset, dpi) + DpiScale(8, dpi)
                  + (1 + kButtonCount) * DpiScale(kButtonSize, dpi);
    if (minW < headerMin) minW = headerMin;
    return minW;
}

int MinClientWidth(UINT dpi, int labelColW) {
    return ChartMinWidth(dpi, labelColW) + SeasonPanelWidth(dpi);
}

int MinClientHeight(const RenderState& rs, const QuoteCache* cache, const wchar_t* primary) {
    if (!cache || cache->count < 1) return HeadingHeight(rs.dpi);
    int h = LabelBottomMargin(rs.dpi);
    int normal = rs.labelH > 0 ? rs.labelH : DpiScale(16, rs.dpi);
    int bold = rs.labelBoldH > 0 ? rs.labelBoldH : normal;
    for (int i = 0; i < cache->count; i++) {
        bool isPrimary = primary && primary[0] && !_wcsicmp(cache->series[i].symbol, primary);
        h += isPrimary ? bold : normal;
    }
    h += LabelBottomMargin(rs.dpi);
    if (h < HeadingHeight(rs.dpi)) h = HeadingHeight(rs.dpi);
    int panelMin = MovePanelHeight(rs.dpi, normal) + kRewardLines * normal + SeasonPanelMinHeight(rs.dpi);
    if (h < panelMin) h = panelMin;
    return h;
}

int PlotHours(const RECT& client, UINT dpi, int labelColW) {
    int plotW = (client.right - client.left) - labelColW - SeasonPanelWidth(dpi);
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

int HitSeason(const RenderState& rs, int x, int y) {
    POINT pt{x, y};
    if (PtInRect(&rs.seasonSymbolRc, pt)) return 1;
    if (PtInRect(&rs.seasonYearsRc, pt)) return 2;
    return 0;
}

int HitMove(const RenderState& rs, int x, int y) {
    POINT pt{x, y};
    return PtInRect(&rs.moveSymbolRc, pt) ? 1 : 0;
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
    for (int i = 0; i < (int)rs.blocks.size() && n < maxOut; i++) {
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

static bool EnsureBuffer(RenderState& rs, HDC dest, int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (rs.buffer && rs.size.cx == w && rs.size.cy == h) return true;
    FreeBuffer(rs);
    rs.buffer = CreateCompatibleDC(dest);
    rs.bitmap = CreateCompatibleBitmap(dest, w, h);
    if (!rs.buffer || !rs.bitmap || !SelectObject(rs.buffer, rs.bitmap)) {
        FreeBuffer(rs);
        return false;
    }
    rs.size.cx = w;
    rs.size.cy = h;
    return true;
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
    // Push only the colliding suffix back up. A label at the low shouldn't
    // drag the rest away from their lines at the other end of the chart.
    cursor = bottom;
    for (int a = n - 1; a >= 0; --a) {
        int i = order[a];
        if (placed[i] + heights[i] > cursor) placed[i] = cursor - heights[i];
        cursor = placed[i] - gap;
    }
}

static int PriceToY(float price, float lo, float hi, const RECT& plot) {
    if (!(hi > lo)) return (plot.top + plot.bottom) / 2;
    float t = (price - lo) / (hi - lo);
    t = ClampF(t, 0.0f, 1.0f);
    return plot.bottom - 1 - (int)(t * (plot.bottom - plot.top - 1) + 0.5f);
}

static void DrawSeries(HDC hdc, std::vector<POINT>& pts, const QuoteSeries& s, float lo, float hi,
                       const RECT& plot, int64_t t0, int64_t t1, COLORREF color, bool primary, UINT dpi) {
    int first = 0;
    while (first < s.barCount && s.bars[first].t < t0) ++first;
    int start = first > 0 ? first - 1 : first;
    int last = s.barCount - 1;
    while (last >= 0 && s.bars[last].t > t1) --last;
    int end = last + 1 < s.barCount ? last + 1 : last;
    pts.resize(end - start + 1);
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
        return;
    }
    if (primary) {
        int borderW = DpiScale(3, dpi);
        if (borderW < 3) borderW = 3;
        HPEN border = CreatePen(PS_SOLID, borderW, BorderColor(color));
        HGDIOBJ old = SelectObject(hdc, border);
        Polyline(hdc, pts.data(), n);
        SelectObject(hdc, old);
        DeleteObject(border);
    }
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old = SelectObject(hdc, pen);
    Polyline(hdc, pts.data(), n);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

static int SeasonY(float pct, float lo, float hi, const RECT& plot) {
    if (!(hi > lo)) return (plot.top + plot.bottom) / 2;
    float t = (pct - lo) / (hi - lo);
    return plot.bottom - (int)(t * (plot.bottom - plot.top) + 0.5f);
}

static int SeriesIndex(const ChartModel& model, const wchar_t* symbol) {
    if (!model.cache || !symbol || !symbol[0]) return -1;
    for (int i = 0; i < model.cache->count; ++i)
        if (!_wcsicmp(model.cache->series[i].symbol, symbol)) return i;
    return -1;
}

static COLORREF SeasonLineColor(const SeasonView& view, COLORREF tickerColor, int index) {
    if (view.curves[index].current) return tickerColor;
    int age = view.curveCount - 1 - index;
    if (!view.hasNow) ++age;
    // Age is counted back from the current season, so the lightest gray is always
    // the previous season and the darkest gray appears only with five seasons.
    if (age > kSeasonMax - 1) age = kSeasonMax - 1;
    float fade = 0.25f + 0.45f * (float)age / (float)(kSeasonMax - 1);
    return Blend(kMuted, kBg, fade);
}

static void DrawMovePanel(RenderState& rs, HDC hdc, int w, int panelW, const ChartModel& model) {
    rs.moveSymbolRc = {};
    if (panelW < 8) return;

    int left = w - panelW;
    int margin = DpiScale(4, rs.dpi);
    int rowH = rs.labelH > 0 ? rs.labelH : SeasonTextHeight(rs.dpi);
    int moveH = MovePanelHeight(rs.dpi, rowH);
    RECT buttons = ButtonClusterRect(w, moveH, rs.dpi);

    HPEN split = CreatePen(PS_SOLID, 1, kBorder);
    HGDIOBJ oldPen = SelectObject(hdc, split);
    MoveToEx(hdc, left, 0, NULL);
    LineTo(hdc, left, moveH);
    LineTo(hdc, w, moveH);
    SelectObject(hdc, oldPen);
    DeleteObject(split);

    rs.moveSymbolRc = {left + margin, buttons.top, buttons.left - margin, buttons.bottom};
    const wchar_t* symbol = model.moveSymbol && model.moveSymbol[0] ? model.moveSymbol : L"—";
    const int index = SeriesIndex(model, model.moveSymbol);
    const COLORREF color = index >= 0 ? SeriesColor(model, index) : kMuted;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    SelectObject(hdc, rs.fontSmall);
    DrawTextW(hdc, symbol, -1, &rs.moveSymbolRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const QuoteSeries* series = index >= 0 ? &model.cache->series[index] : nullptr;
    MoveView view{};
    if (series) MoveBuild(*series, &view);

    RECT num{left + margin, buttons.bottom + DpiScale(2, rs.dpi), w - margin,
             buttons.bottom + DpiScale(2, rs.dpi) + rowH};
    wchar_t line[128];
    if (view.ok) {
        wchar_t last[24], change[24];
        FormatPrice(view.last, last, 24);
        FormatPrice(fabsf(view.change), change, 24);
        swprintf_s(line, L"%s  %s%s  %+.2f%%", last, view.change < 0 ? L"-" : L"+", change, view.pct);
    } else {
        wcscpy_s(line, series && !series->ok ? L"N/A" : L"—");
    }
    SetTextColor(hdc, view.ok ? color : kMuted);
    DrawTextW(hdc, line, -1, &num, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    int barH = 3;
    RECT bar{left + margin, num.bottom + DpiScale(2, rs.dpi), w - margin,
             num.bottom + DpiScale(2, rs.dpi) + barH};
    HBRUSH track = CreateSolidBrush(kGrid);
    FillRect(hdc, &bar, track);
    DeleteObject(track);
    if (view.ok) {
        auto xAt = [&](float price) -> int {
            if (view.hi == view.lo) return (bar.left + bar.right) / 2;
            float t = (price - view.lo) / (view.hi - view.lo);
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            int x = bar.left + (int)(t * (bar.right - bar.left) + 0.5f);
            if (x >= bar.right) x = bar.right - 1;
            if (x < bar.left) x = bar.left;
            return x;
        };
        int refX = xAt(view.ref);
        int lastX = xAt(view.last);
        COLORREF edge = BorderColor(color);
        int span = lastX - refX;
        int dir = span >= 0 ? 1 : -1;
        int steps = span >= 0 ? span : -span;
        for (int i = 0; i <= steps; i++) {
            float t = steps > 0 ? (float)i / (float)steps : 1.0f;
            int x = refX + i * dir;
            COLORREF border = Blend(kGrid, edge, t);
            SetPixelV(hdc, x, bar.top, border);
            SetPixelV(hdc, x, bar.top + 1, Blend(kGrid, color, t));
            SetPixelV(hdc, x, bar.top + 2, border);
        }
        RECT start{refX, bar.top - 1, refX + 1, bar.top + 4};
        HBRUSH white = CreateSolidBrush(kText);
        FillRect(hdc, &start, white);
        DeleteObject(white);
    }
}

static void DrawRewardLine(HDC hdc, RECT rc, const RewardLine& line) {
    int x = rc.left;
    for (int i = 0; i < line.count; i++) {
        if (x >= rc.right) break;
        SetTextColor(hdc, line.spans[i].name ? kText : kMuted);
        RECT span = rc;
        span.left = x;
        DrawTextW(hdc, line.spans[i].text, -1, &span, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, line.spans[i].text, (int)wcslen(line.spans[i].text), &sz);
        x += sz.cx;
    }
}

static void DrawRewardPanel(RenderState& rs, HDC hdc, int w, int top, int panelW,
                            const ChartModel& model) {
    if (panelW < 8) return;
    int left = w - panelW;
    int margin = DpiScale(4, rs.dpi);
    int rowH = rs.labelH > 0 ? rs.labelH : SeasonTextHeight(rs.dpi);
    int rewardH = kRewardLines * rowH;

    HPEN split = CreatePen(PS_SOLID, 1, kBorder);
    HGDIOBJ oldPen = SelectObject(hdc, split);
    MoveToEx(hdc, left, top, NULL);
    LineTo(hdc, left, top + rewardH);
    LineTo(hdc, w, top + rewardH);
    SelectObject(hdc, oldPen);
    DeleteObject(split);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, rs.fontSmall);
    if (!model.reward || !model.reward->lineCount) {
        RECT rc{left + margin, top, w - margin, top + rowH};
        SetTextColor(hdc, kMuted);
        DrawTextW(hdc, model.rewardLoading ? L"Loading" : L"No tape", -1, &rc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    for (int i = 0; i < model.reward->lineCount && i < kRewardLines; i++) {
        RECT rc{left + margin, top + i * rowH, w - margin, top + (i + 1) * rowH};
        DrawRewardLine(hdc, rc, model.reward->lines[i]);
    }
}

static void DrawSeasonPanel(RenderState& rs, HDC hdc, int w, int h, int top, int panelW,
                            const ChartModel& model) {
    rs.seasonSymbolRc = {};
    rs.seasonYearsRc = {};
    if (panelW < 8 || h - top < SeasonPanelMinHeight(rs.dpi)) return;

    int left = w - panelW;
    int panelH = h;
    HPEN split = CreatePen(PS_SOLID, 1, kBorder);
    HGDIOBJ oldPen = SelectObject(hdc, split);
    MoveToEx(hdc, left, top, NULL);
    LineTo(hdc, left, panelH);
    SelectObject(hdc, oldPen);
    DeleteObject(split);

    int margin = DpiScale(4, rs.dpi);
    int bottomMargin = DpiScale(2, rs.dpi);
    int rowH = rs.labelH > 0 ? rs.labelH : SeasonTextHeight(rs.dpi);
    int headTop = top + DpiScale(2, rs.dpi);
    SelectObject(hdc, rs.fontSmall);
    SIZE pctSz{};
    GetTextExtentPoint32W(hdc, L"+0000%", 6, &pctSz);
    int pctLeft = w - margin - pctSz.cx;
    int graphRight = pctLeft - margin;
    RECT head{left + margin, headTop, graphRight, headTop + rowH};
    wchar_t yearsText[8];
    swprintf_s(yearsText, L"%dy", model.seasonYears == 4 ? 4 : 1);
    SIZE yearsSz{};
    GetTextExtentPoint32W(hdc, yearsText, (int)wcslen(yearsText), &yearsSz);
    rs.seasonYearsRc = {head.right - yearsSz.cx, head.top, head.right, head.bottom};
    rs.seasonSymbolRc = {head.left, head.top, rs.seasonYearsRc.left - DpiScale(6, rs.dpi), head.bottom};

    const wchar_t* symbol = model.seasonSymbol && model.seasonSymbol[0]
        ? model.seasonSymbol
        : (model.season && model.season->symbol[0] ? model.season->symbol : L"—");
    const int index = SeriesIndex(model, symbol);
    const COLORREF tickerColor = index >= 0 ? SeriesColor(model, index) : kMuted;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, tickerColor);
    DrawTextW(hdc, symbol, -1, &rs.seasonSymbolRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SetTextColor(hdc, kMuted);
    DrawTextW(hdc, yearsText, -1, &rs.seasonYearsRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    int legendH = rowH;
    RECT chart{left + margin, head.bottom, graphRight, panelH - legendH - bottomMargin};
    if (chart.bottom - chart.top < rowH) chart.bottom = chart.top + rowH;
    if (chart.right - chart.left < 8 || chart.bottom - chart.top < 4) return;

    if (!model.seasonView || !model.seasonView->curveCount) {
        const wchar_t* msg = L"no ticker";
        if (model.seasonLoading) msg = L"loading";
        else if (model.season && model.season->error[0]) msg = model.season->error;
        else if (model.season && model.season->symbol[0]) msg = L"not enough history";
        SetTextColor(hdc, kMuted);
        SelectObject(hdc, rs.fontTiny);
        RECT status = chart;
        status.right = w - margin;
        DrawTextW(hdc, msg, -1, &status, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        return;
    }

    const SeasonView& view = *model.seasonView;
    if (view.lo < 0 && view.hi > 0) {
        int zero = SeasonY(0, view.lo, view.hi, chart);
        HPEN zeroPen = CreatePen(PS_SOLID, 1, kGrid);
        HGDIOBJ oldZero = SelectObject(hdc, zeroPen);
        MoveToEx(hdc, chart.left, zero, NULL);
        LineTo(hdc, chart.right, zero);
        SelectObject(hdc, oldZero);
        DeleteObject(zeroPen);
    }

    int span = view.spanDays > 1 ? view.spanDays - 1 : 1;
    for (int i = 0; i < view.curveCount; i++) {
        const SeasonCurve& curve = view.curves[i];
        COLORREF col = SeasonLineColor(view, tickerColor, i);
        HPEN pen = CreatePen(PS_SOLID, curve.current ? 2 : 1, col);
        HGDIOBJ old = SelectObject(hdc, pen);
        rs.points.resize(curve.count);
        for (int p = 0; p < curve.count; p++) {
            rs.points[p].x = chart.left + curve.day[p] * (chart.right - chart.left) / span;
            rs.points[p].y = SeasonY(curve.pct[p], view.lo, view.hi, chart);
        }
        if (curve.count == 1) SetPixelV(hdc, rs.points[0].x, rs.points[0].y, col);
        else Polyline(hdc, rs.points.data(), curve.count);
        SelectObject(hdc, old);
        DeleteObject(pen);
    }

    wchar_t hiText[48], nowText[48], loText[48];
    swprintf_s(hiText, L"%+.0f%%", view.rawHi);
    swprintf_s(loText, L"%+.0f%%", view.rawLo);
    if (view.hasNow) swprintf_s(nowText, L"%+.0f%%", view.nowPct);
    else wcscpy_s(nowText, L"");
    SelectObject(hdc, rs.fontSmall);
    // The percentage column is outside the plot. At minimum size it needs
    // all three rows even though the plot has header and legend padding.
    int pctTop = chart.top, pctBottom = chart.bottom;
    if (pctBottom - pctTop < 3 * rowH) {
        pctTop = top + rowH;
        pctBottom = panelH - rowH;
    }
    RECT hiRc{pctLeft, pctTop, w - margin, pctTop + rowH};
    RECT loRc{pctLeft, pctBottom - rowH, w - margin, pctBottom};
    int nowY = view.hasNow ? SeasonY(view.nowPct, view.lo, view.hi, chart) : (chart.top + chart.bottom) / 2;
    RECT nowRc{pctLeft, nowY - rowH / 2, w - margin, nowY - rowH / 2 + rowH};
    if (nowRc.top < hiRc.bottom) {
        nowRc.top = hiRc.bottom;
        nowRc.bottom = nowRc.top + rowH;
    }
    if (nowRc.bottom > loRc.top) {
        nowRc.bottom = loRc.top;
        nowRc.top = nowRc.bottom - rowH;
    }
    SetTextColor(hdc, kMuted);
    DrawTextW(hdc, hiText, -1, &hiRc, DT_RIGHT | DT_TOP | DT_SINGLELINE);
    DrawTextW(hdc, loText, -1, &loRc, DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);
    if (view.hasNow) {
        SetTextColor(hdc, tickerColor);
        DrawTextW(hdc, nowText, -1, &nowRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    RECT legend{chart.left, panelH - legendH - bottomMargin, chart.right, panelH - bottomMargin};
    int gap = DpiScale(8, rs.dpi);
    int xRight = legend.right;
    for (int i = view.curveCount - 1; i >= 0; i--) {
        wchar_t year[8];
        swprintf_s(year, L"%d", view.curves[i].startYear);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, year, (int)wcslen(year), &sz);
        int x = xRight - sz.cx;
        if (x < legend.left) break;
        SetTextColor(hdc, SeasonLineColor(view, tickerColor, i));
        TextOutW(hdc, x, legend.top, year, (int)wcslen(year));
        xRight = x - gap;
    }
}

void RenderPaint(RenderState& rs, HDC dest, const RECT& client, const ChartModel& model) {
    int w = client.right - client.left;
    int h = client.bottom - client.top;
    if (!EnsureBuffer(rs, dest, w, h)) return;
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
    int panelW = SeasonPanelWidth(rs.dpi);
    if (panelW > w) panelW = w;
    rs.plotRc.right = w - labelW - panelW;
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
    int groupCount = cache ? SessionsGroup(cache, groups, kMaxInstruments) : 0;
    SessionsBuildBlocks(cache, groups, groupCount, t0, t1, visMin, visMax, rs.sessions);

    HRGN clip = CreateRectRgn(rs.plotRc.left, rs.plotRc.top, rs.plotRc.right, rs.plotRc.bottom);
    SelectClipRgn(hdc, clip);

    rs.blocks.clear();
    for (const SessionBlock& b : rs.sessions) {
        int x0 = TimeToX(b.start < t0 ? t0 : b.start, t0, rs.plotRc);
        int x1 = TimeToX(b.end > t1 ? t1 : b.end, t0, rs.plotRc);
        if (x1 <= x0) x1 = x0 + 1;
        int y0 = rs.plotRc.top + (int)(b.yHigh / 1000.0f * (rs.plotRc.bottom - rs.plotRc.top) + 0.5f);
        int y1 = rs.plotRc.top + (int)(b.yLow / 1000.0f * (rs.plotRc.bottom - rs.plotRc.top) + 0.5f);
        if (y1 < y0) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (y1 - y0 < 2) { y0 -= 1; y1 += 1; }
        RECT rc{x0, y0, x1, y1};
        SetDCBrushColor(hdc, SessionColor(b.kind));
        FillRect(hdc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
        RECT visible{};
        if (IntersectRect(&visible, &rc, &rs.plotRc)) {
            BlockHit& hit = rs.blocks.emplace_back();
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

    const int primaryIndex = SeriesIndex(model, model.primary);
    if (cache) {
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < cache->count; i++) {
                bool isPrimary = i == primaryIndex;
                if (pass == 0 && isPrimary) continue;
                if (pass == 1 && !isPrimary) continue;
                if (!cache->series[i].ok || !visOk[i]) continue;
                DrawSeries(hdc, rs.points, cache->series[i], visMin[i], visMax[i], rs.plotRc, t0, t1,
                           SeriesColor(model, i), isPrimary, rs.dpi);
            }
        }
    }
    SelectClipRgn(hdc, NULL);
    DeleteObject(clip);

    rs.labelCount = 0;
    SetBkMode(hdc, TRANSPARENT);
    int labelTop = cache && cache->count > 0 ? LabelBottomMargin(rs.dpi) : heading;
    if (cache && cache->count > 0 && rs.plotRc.right + DpiScale(4, rs.dpi) < rs.addRc.right)
        labelTop = heading;
    int labelBottom = h - (cache && cache->count > 0 ? LabelBottomMargin(rs.dpi) : 0);
    if (labelBottom < labelTop) labelBottom = labelTop;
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
        int room = labelBottom - labelTop;
        int gap = (nPlace > 1 && room >= stack + (nPlace - 1) * wantGap) ? wantGap : 0;
        PackLabels(placed, prefer, heights, nPlace, labelTop, labelBottom, gap);
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < nPlace; i++) {
                bool primary = i == primaryIndex;
                if (pass == 0 && primary) continue;
                if (pass == 1 && !primary) continue;
                const QuoteSeries& s = cache->series[i];
                RECT rc{rs.plotRc.right + DpiScale(4, rs.dpi), placed[i],
                        w - panelW - DpiScale(4, rs.dpi), placed[i] + heights[i]};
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

    rs.moveSymbolRc = rs.seasonSymbolRc = rs.seasonYearsRc = {};
    if (cache && cache->count) {
        DrawMovePanel(rs, hdc, w, panelW, model);
        int moveH = MovePanelHeight(rs.dpi, rs.labelH);
        DrawRewardPanel(rs, hdc, w, moveH, panelW, model);
        DrawSeasonPanel(rs, hdc, w, h, moveH + kRewardLines * rs.labelH, panelW, model);
    }

    if (rs.hoverHitCount > 0) {
        wchar_t lines[kMaxHoverHits][96];
        int nTip = 0;
        int tipW = 0;
        SelectObject(hdc, rs.fontTiny);
        for (int i = 0; i < rs.hoverHitCount && nTip < kMaxHoverHits; i++) {
            int bi = rs.hoverHits[i];
            if (bi < 0 || bi >= (int)rs.blocks.size()) continue;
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
}
