#pragma once
#include "refresh.h"

static const int kSeasonMax = 5;
static const int kSeasonSpan = 4 * 365;

struct SeasonCurve {
    int startYear;
    bool current;
    int count;
    int day[kSeasonSpan];
    float pct[kSeasonSpan];
};

struct SeasonView {
    int years;
    int spanDays;
    int curveCount;
    SeasonCurve curves[kSeasonMax];
    float lo;
    float hi;
    float rawLo;
    float rawHi;
    float nowPct;
    bool hasNow;
};

int SeasonTextHeight(UINT dpi);
int SeasonPanelWidth(UINT dpi);
int SeasonPanelMinHeight(UINT dpi);
int SeasonStartYear(int year, int years);
int64_t SeasonUnixUtc(int year, int month, int day);
void SeasonBuild(const QuoteSeries& bars, int years, int64_t now, SeasonView* view);

class SeasonRefresh : public RefreshSlot {
public:
    void Start(HWND recipient, const wchar_t* symbol, int64_t now);
    bool Apply(QuoteSeries& series, const wchar_t* selected);

private:
    static DWORD WINAPI Run(void* context);
    int64_t now = 0;
    QuoteSeries batch{};
};
