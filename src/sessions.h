#pragma once
#include "quotes.h"

struct MarketGroup {
    wchar_t id[32];
    wchar_t name[24];
    MarketKind kind;
    int members[kMaxInstruments];
    int memberCount;
    COLORREF color;
};

struct SessionBlock {
    int group;
    SessionKind kind;
    int64_t start, end;
    float yHigh, yLow;
    bool hasRange;
};

int SessionsGroup(const QuoteCache* cache, MarketGroup* groups, int maxGroups);
int SessionsBuildBlocks(const QuoteCache* cache, const MarketGroup* groups, int groupCount,
                        int64_t t0, int64_t t1, const float* visMin, const float* visMax,
                        SessionBlock* out, int maxOut);
bool SessionsBarInWindow(const Bar* bar, int64_t t0, int64_t t1);
void SessionsVisibleRange(const QuoteSeries* s, int64_t t0, int64_t t1, float* lo, float* hi, bool* ok);
