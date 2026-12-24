#include "sessions.h"
#include <algorithm>

bool SessionsBarInWindow(const Bar* bar, int64_t t0, int64_t t1) {
    return bar->t >= t0 && bar->t <= t1 && _finite(bar->close);
}

static void IncludeBar(const Bar& b, float* lo, float* hi, bool* ok) {
    if (!_finite(b.close)) return;
    if (!*ok) {
        *lo = b.low;
        *hi = b.high;
        *ok = true;
        return;
    }
    if (b.low < *lo) *lo = b.low;
    if (b.high > *hi) *hi = b.high;
}

void SessionsVisibleRange(const QuoteSeries* s, int64_t t0, int64_t t1, float* lo, float* hi, bool* ok) {
    *ok = false;
    *lo = 0;
    *hi = 0;
    if (!s || !s->ok) return;
    int before = -1, after = -1;
    bool anyIn = false;
    for (int i = 0; i < s->barCount; i++) {
        const Bar& b = s->bars[i];
        if (b.t < t0) {
            before = i;
            continue;
        }
        if (b.t > t1) {
            after = i;
            break;
        }
        IncludeBar(b, lo, hi, ok);
        anyIn = true;
    }
    // A closed gap can leave the last print before the window and the next print after it.
    // The connecting line still crosses the plot, so those endpoints belong in the scale.
    if (before >= 0 && (anyIn || after >= 0)) IncludeBar(s->bars[before], lo, hi, ok);
    if (after >= 0 && (anyIn || before >= 0)) IncludeBar(s->bars[after], lo, hi, ok);
    if (*ok && *hi < *lo) {
        float t = *lo;
        *lo = *hi;
        *hi = t;
    }
}

int SessionsGroup(const QuoteCache* cache, MarketGroup* groups, int maxGroups) {
    int n = 0;
    for (int i = 0; i < cache->count; i++) {
        const QuoteSeries& s = cache->series[i];
        if (!s.ok || s.market != kMarketSession) continue;
        int g = -1;
        for (int k = 0; k < n; k++) {
            if (!_wcsicmp(groups[k].id, s.marketId)) { g = k; break; }
        }
        if (g < 0) {
            if (n >= maxGroups) continue;
            g = n++;
            groups[g] = {};
            wcsncpy_s(groups[g].id, s.marketId, _TRUNCATE);
            wcsncpy_s(groups[g].name, s.marketName, _TRUNCATE);
            groups[g].kind = s.market;
            groups[g].color = RGB(28, 28, 28);
        }
        if (groups[g].memberCount < kMaxInstruments)
            groups[g].members[groups[g].memberCount++] = i;
    }
    return n;
}

static float MapY(float price, float lo, float hi, int top, int bot) {
    if (!(hi > lo)) return (top + bot) * 0.5f;
    float t = (price - lo) / (hi - lo);
    t = ClampF(t, 0, 1);
    return bot - t * (bot - top);
}

int SessionsBuildBlocks(const QuoteCache* cache, const MarketGroup* groups, int groupCount,
                        int64_t t0, int64_t t1, const float* visMin, const float* visMax,
                        SessionBlock* out, int maxOut) {
    int n = 0;
    const int top = 0, bot = 1000;
    for (int g = 0; g < groupCount; g++) {
        const MarketGroup& mg = groups[g];
        if (mg.kind != kMarketSession || mg.memberCount == 0) continue;
        const QuoteSeries& lead = cache->series[mg.members[0]];
        for (int p = 0; p < lead.periodCount && n < maxOut; p++) {
            const Period& per = lead.periods[p];
            if (per.end <= t0 || per.start >= t1) continue;
            SessionBlock& b = out[n];
            b = {};
            b.group = g;
            b.kind = per.kind;
            // The renderer clips the block, but the tooltip needs actual market hours.
            b.start = per.start;
            b.end = per.end;
            bool any = false;
            float yHi = (float)bot, yLo = (float)top;
            for (int m = 0; m < mg.memberCount; m++) {
                int idx = mg.members[m];
                const QuoteSeries& s = cache->series[idx];
                if (!s.ok || visMax[idx] < visMin[idx]) continue;
                float lo = visMin[idx], hi = visMax[idx];
                // QuotesParseChart guarantees chronological order. Only visit this session.
                const Bar* end = s.bars + s.barCount;
                const Bar* bar = std::lower_bound(s.bars, end, per.start,
                    [](const Bar& b, int64_t start) { return b.t < start; });
                if (bar == end || bar->t >= per.end) continue;
                float sLo = bar->low, sHi = bar->high;
                for (++bar; bar != end && bar->t < per.end; ++bar) {
                    if (bar->low < sLo) sLo = bar->low;
                    if (bar->high > sHi) sHi = bar->high;
                }
                float mappedHi = MapY(sHi, lo, hi, top, bot);
                float mappedLo = MapY(sLo, lo, hi, top, bot);
                if (!any) {
                    yHi = mappedHi;
                    yLo = mappedLo;
                    any = true;
                } else {
                    if (mappedHi < yHi) yHi = mappedHi;
                    if (mappedLo > yLo) yLo = mappedLo;
                }
            }
            if (!any) continue;
            b.hasRange = true;
            b.yHigh = yHi;
            b.yLow = yLo;
            n++;
        }
    }
    return n;
}
