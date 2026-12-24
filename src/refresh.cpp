#include "refresh.h"

void QuoteRefresh::Start(HWND recipient, const QuoteCache& cache, int visibleHours, int64_t unixNow) {
    if (!recipient || !cache.count || state != Idle) return;
    target = recipient;
    hours = visibleHours;
    now = unixNow;
    batch.count = cache.count;
    for (int i = 0; i < cache.count; ++i) {
        wcscpy_s(batch.series[i].symbol, cache.series[i].symbol);
        batch.series[i].partial = !forceFull && !QuotesNeedsHistory(cache.series[i], visibleHours, unixNow);
    }
    forceFull = false;

    state = Fetching;
    HANDLE thread = CreateThread(nullptr, 0, Run, this, 0, nullptr);
    if (thread) CloseHandle(thread);
    else state = Idle;
}

DWORD WINAPI QuoteRefresh::Run(void* context) {
    auto& job = *static_cast<QuoteRefresh*>(context);
    HWND recipient = job.target;
    const wchar_t* history = QuotesHistoryRange(job.hours);
    for (int i = 0; i < job.batch.count; ++i) {
        if (job.state == Stopped) return 0;
        QuoteSeries& series = job.batch.series[i];
        const bool recent = series.partial;
        wchar_t symbol[kSymbolCap];
        wcscpy_s(symbol, series.symbol);
        QuotesFetchOne(symbol, recent ? L"1d" : history, &series);
    }

    // Publish the complete batch before waking the UI. No pointers in the message.
    State expected = Fetching;
    if (job.state.compare_exchange_strong(expected, Ready) &&
        !PostMessageW(recipient, kFetchMsg, 0, 0)) {
        expected = Ready;
        job.state.compare_exchange_strong(expected, Idle);
    }
    return 0;
}

bool QuoteRefresh::Apply(HWND recipient, QuoteCache& cache, int visibleHours, int64_t unixNow) {
    if (state != Ready) return false;
    bool gap = false;
    for (int i = 0; i < batch.count; ++i) {
        const QuoteSeries& got = batch.series[i];
        if (!got.ok || !got.partial || got.barCount < 1) continue;
        for (int k = 0; k < cache.count; ++k) {
            const QuoteSeries& have = cache.series[k];
            if (_wcsicmp(have.symbol, got.symbol)) continue;
            if (have.ok && have.barCount > 0 &&
                got.bars[0].t > have.bars[have.barCount - 1].t + 3600)
                gap = true;
            break;
        }
    }
    bool covered = cache.Merge(batch);
    for (int i = 0; i < cache.count; ++i) {
        if (QuotesNeedsHistory(cache.series[i], visibleHours, unixNow)) gap = true;
    }
    state = Idle;
    if (!covered || gap) {
        forceFull = gap;
        Start(recipient, cache, visibleHours, unixNow);
    }
    return true;
}

void QuoteRefresh::Stop() {
    state = Stopped;
}
