#pragma once
#include "refresh.h"

enum RewardAsset {
    Stocks, Tech, Europe, Bitcoin, Vix, Yields, Dollar, Gold, Oil, kRewardMax
};
static const int kRewardLines = 3;

struct RewardQuote {
    bool ok;
    float day, week; // percent returns, or percentage-point changes for yields
};

struct RewardSpan {
    const wchar_t* text; // static prompt or asset name
    bool name;
};

struct RewardLine {
    int count;
    RewardSpan spans[4];
};

struct RewardView {
    int lineCount;
    RewardLine lines[kRewardLines];
};

struct RewardBook {
    RewardQuote quotes[kRewardMax];
};

RewardQuote RewardFromSeries(const QuoteSeries& series, RewardAsset asset, int64_t baseDay);
RewardView RewardBuild(const RewardBook& book);

class RewardRefresh : public RefreshSlot {
public:
    void Start(HWND recipient, int64_t now);
    bool Apply(RewardView& view);

private:
    static DWORD WINAPI Run(void* context);
    int64_t now = 0;
    RewardView result{};
};
