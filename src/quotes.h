#pragma once
#include "common.h"

enum MarketKind {
    kMarketUnknown = 0,
    kMarketContinuous,
    kMarketSession
};

enum SessionKind {
    kSessPre = 0,
    kSessRegular,
    kSessPost
};

struct Bar {
    int64_t t;
    float open, high, low, close;
};

struct Period {
    int64_t start, end;
    SessionKind kind;
};

struct QuoteSeries {
    wchar_t symbol[kSymbolCap];
    wchar_t marketId[32];
    wchar_t marketName[24];
    MarketKind market;
    bool ok;
    bool stale;
    bool partial;
    bool historyGap;
    bool hasChange;
    int64_t priceTime;    // observation time, distinct from the request time
    int64_t refreshedAt;
    float lastPrice;
    float prevClose;
    float changePct;
    wchar_t error[80];
    wchar_t historyRange[8];
    int barCount;
    Bar bars[kMaxBars];
    int periodCount;
    Period periods[kMaxPeriods];
};

struct QuoteCache {
    int count;
    QuoteSeries series[kMaxInstruments];

    void Sync(const wchar_t symbols[][kSymbolCap], int symbolCount);
    // False for missing symbols or an actual gap, not a failed request.
    bool Merge(const QuoteCache& fetched);
};

bool QuotesParseChart(const char* json, const wchar_t* symbol, QuoteSeries* out);
const wchar_t* QuotesHistoryRange(int hours);
bool QuotesNeedsHistory(const QuoteSeries& series, int hours, int64_t now);
bool QuotesFetchOne(const wchar_t* symbol, const wchar_t* range, QuoteSeries* out);
bool QuotesFetchDaily(const wchar_t* symbol, int64_t from, int64_t to, QuoteSeries* out);
void QuotesCopyKeepOld(QuoteSeries* dst, const QuoteSeries* fetched);
// Returns false when the short update does not overlap the stored bars.
bool QuotesMergeRecent(QuoteSeries* dst, const QuoteSeries* fetched);
