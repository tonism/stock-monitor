#include "move.h"
#include "season.h"

int MovePanelHeight(UINT dpi, int rowH) {
    int buttons = DpiScale(4, dpi) + DpiScale(22, dpi);
    int row = rowH > 0 ? rowH : SeasonTextHeight(dpi);
    int bar = 5;
    return buttons + row + bar + DpiScale(8, dpi);
}

static void IncludeBar(MoveView* view, const Bar& bar) {
    if (bar.high > view->hi) view->hi = bar.high;
    if (bar.low < view->lo) view->lo = bar.low;
    if (bar.close > view->hi) view->hi = bar.close;
    if (bar.close < view->lo) view->lo = bar.close;
}

static int64_t SessionStart(const QuoteSeries& series, int64_t last) {
    // The calendar is sorted by start. Walk from post to regular to pre,
    // never across the break between two trading days.
    for (int i = series.periodCount - 1; i >= 0; --i) {
        const Period& p = series.periods[i];
        if (last < p.start || last > p.end) continue;
        while (i > 0 && series.periods[i - 1].end == series.periods[i].start &&
               series.periods[i - 1].kind < series.periods[i].kind) --i;
        return series.periods[i].start;
    }
    // A short reply sometimes has no exchange calendar.
    int i = series.barCount - 1;
    while (i > 0 && last - series.bars[i - 1].t < 86400 &&
           series.bars[i].t - series.bars[i - 1].t <= 6 * 3600) --i;
    return series.bars[i].t;
}

void MoveBuild(const QuoteSeries& series, MoveView* view) {
    *view = {};
    if (!series.ok || series.barCount < 1 || !(series.lastPrice > 0)) return;

    view->last = series.lastPrice;
    view->hours24 = series.market == kMarketContinuous;
    view->lo = view->hi = view->last;
    const int64_t last = series.bars[series.barCount - 1].t;
    int64_t from;
    if (view->hours24) {
        // Anchor the window to the observation, not the time of the next paint.
        from = (series.priceTime > 0 ? series.priceTime : last) - 86400;
        if (series.hasChange && !_wcsicmp(series.marketId, L"CRYPTO") && series.changePct > -100) {
            view->ref = view->last / (1.0f + series.changePct / 100.0f);
        } else {
            // Hourly candles are stamped at open. Don't use a close after the cutoff.
            int i = series.barCount - 1;
            while (i >= 0 && series.bars[i].t > from - 3600) --i;
            if (i < 0 || from - series.bars[i].t >= 7200) return;
            view->ref = series.bars[i].close;
        }
    } else {
        view->ref = series.prevClose;
        from = SessionStart(series, last);
    }

    for (int i = series.barCount - 1; i >= 0 && series.bars[i].t >= from; --i)
        IncludeBar(view, series.bars[i]);
    if (view->ref < view->lo) view->lo = view->ref;
    if (view->ref > view->hi) view->hi = view->ref;
    if (!(view->ref > 0) || !(view->hi >= view->lo)) return;
    view->change = view->last - view->ref;
    view->pct = (view->last / view->ref - 1.0f) * 100.0f;
    view->ok = _finite(view->pct) != 0;
}
