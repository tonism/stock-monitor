#pragma once
#include "quotes.h"
#include <vector>

struct MarketGroup {
    wchar_t id[32];
    wchar_t name[24];
    MarketKind kind;
    int members[kMaxInstruments];
    int memberCount;
};

struct SessionBlock {
    int group;
    SessionKind kind;
    int64_t start, end;
    float yHigh, yLow;
};

int SessionsGroup(const QuoteCache* cache, MarketGroup* groups, int maxGroups);
void SessionsBuildBlocks(const QuoteCache* cache, const MarketGroup* groups, int groupCount,
                         int64_t t0, int64_t t1, const float* visMin, const float* visMax,
                         std::vector<SessionBlock>& out);
bool SessionsBarInWindow(const Bar* bar, int64_t t0, int64_t t1);
void SessionsVisibleRange(const QuoteSeries* s, int64_t t0, int64_t t1, float* lo, float* hi, bool* ok);
