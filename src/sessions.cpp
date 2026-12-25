#include "sessions.h"
#include <algorithm>
#include <tuple>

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

void SessionsBuildBlocks(const QuoteCache* cache, const MarketGroup* groups, int groupCount,
                         int64_t t0, int64_t t1, const float* visMin, const float* visMax,
                         std::vector<SessionBlock>& out) {
    out.clear();
    const int top = 0, bot = 1000;
    for (int g = 0; g < groupCount; g++) {
        const MarketGroup& mg = groups[g];
        if (mg.kind != kMarketSession || mg.memberCount == 0) continue;
        for (int m = 0; m < mg.memberCount; m++) {
            int idx = mg.members[m];
            const QuoteSeries& s = cache->series[idx];
            if (!s.ok || visMax[idx] < visMin[idx]) continue;
            float lo = visMin[idx], hi = visMax[idx];
            for (int p = 0; p < s.periodCount; p++) {
                const Period& per = s.periods[p];
                if (per.end <= t0 || per.start >= t1) continue;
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
                out.push_back({g, per.kind, per.start, per.end,
                               MapY(sHi, lo, hi, top, bot), MapY(sLo, lo, hi, top, bot)});
            }
        }
    }
    // Two listings can share a market but not its pre/post hours. Combine
    // only identical sessions, keeping actual (unclipped) times for hover.
    auto key = [](const SessionBlock& b) { return std::tie(b.group, b.start, b.end, b.kind); };
    std::sort(out.begin(), out.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    size_t n = 0;
    for (const SessionBlock& b : out) {
        if (n && key(out[n - 1]) == key(b)) {
            out[n - 1].yHigh = std::min(out[n - 1].yHigh, b.yHigh);
            out[n - 1].yLow = std::max(out[n - 1].yLow, b.yLow);
        } else out[n++] = b;
    }
    out.resize(n);
}
