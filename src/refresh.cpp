#include "refresh.h"

void RefreshSlot::Launch(HWND recipient, UINT message, LPTHREAD_START_ROUTINE run, void* context) {
    target = recipient;
    notification = message;
    state = Fetching;
    HANDLE thread = CreateThread(nullptr, 0, run, context, 0, nullptr);
    if (thread) CloseHandle(thread);
    else state = Idle;
}

void RefreshSlot::Publish() {
    State expected = Fetching;
    if (state.compare_exchange_strong(expected, Ready) &&
        !PostMessageW(target, notification, 0, 0)) {
        expected = Ready;
        state.compare_exchange_strong(expected, Idle);
    }
}

void QuoteRefresh::Start(HWND recipient, const QuoteCache& cache, int visibleHours, int64_t unixNow,
                         bool historyOnly) {
    if (!recipient || !cache.count) return;
    if (state != Idle) {
        if (historyOnly) pendingHistory = true;
        return;
    }
    pendingHistory = false;
    fullBatch = !historyOnly;
    hours = visibleHours;
    now = unixNow;
    batch.count = 0;
    for (int i = 0; i < cache.count; ++i) {
        const bool history = QuotesNeedsHistory(cache.series[i], visibleHours, unixNow);
        if (historyOnly && !history) continue;
        QuoteSeries& request = batch.series[batch.count++];
        wcscpy_s(request.symbol, cache.series[i].symbol);
        request.partial = !history;
    }
    if (batch.count) Launch(recipient, kFetchMsg, Run, this);
}

DWORD WINAPI QuoteRefresh::Run(void* context) {
    auto& job = *static_cast<QuoteRefresh*>(context);
    const wchar_t* history = QuotesHistoryRange(job.hours);
    for (int i = 0; i < job.batch.count; ++i) {
        if (job.state == Stopped) return 0;
        QuoteSeries& series = job.batch.series[i];
        if (QuotesFetchOne(series.symbol, series.partial ? L"1d" : history, &series))
            series.refreshedAt = job.now;
    }
    job.Publish();
    return 0;
}

bool QuoteRefresh::Apply(HWND recipient, QuoteCache& cache, int visibleHours, int64_t unixNow) {
    if (state != Ready) return false;
    const bool covered = cache.Merge(batch);
    state = Idle;
    // Only a genuine gap or an edit/resize in flight merits a follow-up.
    // Failed requests wait for the minute timer, even on first launch.
    if (pendingHistory || (fullBatch && !covered))
        Start(recipient, cache, visibleHours, unixNow, true);
    return true;
}
