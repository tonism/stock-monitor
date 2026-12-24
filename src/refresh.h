#pragma once
#include "quotes.h"
#include <atomic>

// One process-lifetime worker slot. Only the UI thread touches the displayed cache.
class QuoteRefresh {
public:
    void Start(HWND recipient, const QuoteCache& cache, int visibleHours, int64_t unixNow);
    bool Apply(HWND recipient, QuoteCache& cache, int visibleHours, int64_t unixNow);
    void Stop();

private:
    static DWORD WINAPI Run(void* context);
    enum State { Idle, Fetching, Ready, Stopped };
    std::atomic<State> state{Idle};
    HWND target = nullptr;
    int hours = 0;
    int64_t now = 0;
    bool forceFull = false;
    QuoteCache batch{};
};
