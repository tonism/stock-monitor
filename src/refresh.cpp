#include "refresh.h"

void QuoteRefresh::Start(HWND recipient, const QuoteCache& cache) {
    if (!recipient || !cache.count || state != Idle) return;
    target = recipient;
    batch.count = cache.count;
    for (int i = 0; i < cache.count; ++i)
        wcscpy_s(batch.series[i].symbol, cache.series[i].symbol);

    state = Fetching;
    HANDLE thread = CreateThread(nullptr, 0, Run, this, 0, nullptr);
    if (thread) CloseHandle(thread);
    else state = Idle;
}

DWORD WINAPI QuoteRefresh::Run(void* context) {
    auto& job = *static_cast<QuoteRefresh*>(context);
    HWND recipient = job.target;
    for (int i = 0; i < job.batch.count; ++i) {
        if (job.state == Stopped) return 0;
        QuoteSeries& series = job.batch.series[i];
        QuotesFetchOne(series.symbol, &series);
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

bool QuoteRefresh::Apply(HWND recipient, QuoteCache& cache) {
    if (state != Ready) return false;
    bool covered = cache.Merge(batch);
    state = Idle;
    // One follow-up for any additions/renames during the previous request.
    if (!covered) Start(recipient, cache);
    return true;
}

void QuoteRefresh::Stop() {
    state = Stopped;
}
