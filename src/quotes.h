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
    bool hasChange;
    float lastPrice;
    float prevClose;
    float changePct;
    wchar_t error[80];
    int barCount;
    Bar bars[kMaxBars];
    int periodCount;
    Period periods[kMaxPeriods];
};

struct QuoteCache {
    int count;
    QuoteSeries series[kMaxInstruments];

    void Sync(const wchar_t symbols[][kSymbolCap], int symbolCount);
    // False if the current watchlist contains symbols not in this request.
    bool Merge(const QuoteCache& fetched);
};

bool QuotesParseChart(const char* json, const wchar_t* symbol, QuoteSeries* out);
bool QuotesFetchOne(const wchar_t* symbol, QuoteSeries* out);
void QuotesCopyKeepOld(QuoteSeries* dst, const QuoteSeries* fetched);
