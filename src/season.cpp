#include "season.h"
#include <time.h>

static HFONT SeasonMeasureFont(UINT dpi) {
    return CreateFontW(-DpiScale(11, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

struct PanelMetrics {
    UINT dpi;
    int rowHeight, width;
};

static PanelMetrics MeasurePanel(UINT dpi) {
    // The HUD moves between monitors, but its fonts don't change on each paint.
    static PanelMetrics metrics{};
    if (metrics.dpi == dpi && metrics.rowHeight) return metrics;
    HFONT font = SeasonMeasureFont(dpi);
    HDC hdc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(hdc, font);
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, L"2024", 4, &sz);
    SIZE pct{};
    GetTextExtentPoint32W(hdc, L"+0000%", 6, &pct);
    SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);
    DeleteObject(font);
    int gap = DpiScale(8, dpi);
    int margin = DpiScale(4, dpi);
    int names = 5 * sz.cx + 4 * gap;
    metrics = {dpi, tm.tmHeight > 0 ? (int)tm.tmHeight : DpiScale(16, dpi),
               margin + names + margin + (int)pct.cx + margin};
    return metrics;
}

int SeasonTextHeight(UINT dpi) { return MeasurePanel(dpi).rowHeight; }
int SeasonPanelWidth(UINT dpi) { return MeasurePanel(dpi).width; }

int SeasonPanelMinHeight(UINT dpi) {
    return 5 * SeasonTextHeight(dpi);
}

int SeasonStartYear(int year, int years) {
    if (years < 2) return year;
    int rem = year % years;
    if (rem < 0) rem += years;
    return year - rem;
}

int64_t SeasonUnixUtc(int year, int month, int day) {
    tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    time_t unix = _mkgmtime(&t);
    return unix < 0 ? 0 : (int64_t)unix;
}

static bool UtcTm(int64_t unix, tm* out) {
    time_t t = (time_t)unix;
    return gmtime_s(out, &t) == 0;
}

static bool LeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static int DayInYear(const tm& t) {
    int yday = t.tm_yday;
    int year = t.tm_year + 1900;
    // Keep March aligned across leap and non-leap years.
    if (LeapYear(year) && yday >= 60) yday--;
    if (yday < 0) yday = 0;
    if (yday > 364) yday = 364;
    return yday;
}

static int DayInSeason(const tm& t, int startYear, int years) {
    int year = t.tm_year + 1900;
    int idx = (year - startYear) * 365 + DayInYear(t);
    int max = years * 365 - 1;
    if (idx < 0) return -1;
    if (idx > max) return max;
    return idx;
}

void SeasonBuild(const QuoteSeries& bars, int years, int64_t now, SeasonView* view) {
    *view = {};
    if (years != 1 && years != 4) years = 1;
    view->years = years;
    view->spanDays = years * 365;
    if (!bars.ok || bars.barCount < 2 || now <= 0) return;

    tm nowTm{};
    if (!UtcTm(now, &nowTm)) return;
    int currentStart = SeasonStartYear(nowTm.tm_year + 1900, years);

    // Quotes are chronological. Build directly into the last five curves.
    SeasonCurve* curve = nullptr;
    float base = 0;
    for (int i = 0; i < bars.barCount; i++) {
        const Bar& bar = bars.bars[i];
        if (bar.t > now) break;
        if (bar.t <= 0 || !(bar.close > 0) || !_finite(bar.close)) continue;
        tm t{};
        if (!UtcTm(bar.t, &t)) continue;
        if (t.tm_mon == 1 && t.tm_mday == 29) continue;
        int start = SeasonStartYear(t.tm_year + 1900, years);
        if (!curve || curve->startYear != start) {
            if (view->curveCount == kSeasonMax) {
                memmove(view->curves, view->curves + 1, sizeof(SeasonCurve) * (kSeasonMax - 1));
                --view->curveCount;
            }
            curve = &view->curves[view->curveCount++];
            curve->startYear = start;
            curve->current = start == currentStart;
            curve->count = 0;
            base = bar.close;
        }
        int day = DayInSeason(t, start, years);
        if (day < 0) continue;
        float pct = (bar.close / base - 1.0f) * 100.0f;
        if (!_finite(pct)) continue;
        if (curve->count && curve->day[curve->count - 1] == day) --curve->count;
        if (curve->count >= kSeasonSpan) continue;
        curve->day[curve->count] = day;
        curve->pct[curve->count++] = pct;
    }
    for (int i = 0; i < view->curveCount; i++) {
        const SeasonCurve& c = view->curves[i];
        for (int p = 0; p < c.count; p++) {
            if (c.pct[p] < view->lo) view->lo = c.pct[p];
            if (c.pct[p] > view->hi) view->hi = c.pct[p];
        }
        if (c.current && c.count > 0) {
            view->nowPct = c.pct[c.count - 1];
            view->hasNow = true;
        }
    }
    if (view->curveCount < 1) return;
    view->rawLo = view->lo;
    view->rawHi = view->hi;
    float pad = (view->hi - view->lo) * 0.08f;
    if (pad < 1.0f) pad = 1.0f;
    view->lo -= pad;
    view->hi += pad;
}

void SeasonRefresh::Start(HWND recipient, const wchar_t* symbol, int64_t unixNow) {
    if (!recipient || !symbol || !symbol[0] || state != Idle) return;
    now = unixNow;
    wcsncpy_s(batch.symbol, symbol, _TRUNCATE);
    Launch(recipient, kSeasonMsg, Run, this);
}

DWORD WINAPI SeasonRefresh::Run(void* context) {
    auto& job = *static_cast<SeasonRefresh*>(context);
    if (job.state == Stopped) return 0;
    // Five 4-year seasons need about twenty years of daily bars.
    int64_t from = job.now - 22LL * 366 * 86400;
    if (from < 0) from = 0;
    QuotesFetchDaily(job.batch.symbol, from, job.now + 86400, &job.batch);
    job.Publish();
    return 0;
}

bool SeasonRefresh::Apply(QuoteSeries& series, const wchar_t* selected) {
    if (state != Ready) return false;
    const bool matches = !_wcsicmp(batch.symbol, selected);
    if (matches) {
        if (_wcsicmp(series.symbol, selected)) series = batch;
        else QuotesCopyKeepOld(&series, &batch);
    }
    state = Idle;
    return matches;
}
