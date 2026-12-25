#pragma once
#include "quotes.h"
#include <atomic>

// Slow feeds are checked by the minute timer. Back off after an error,
// but don't wait a full hour (or six) for connectivity to return.
inline bool RefreshDue(int64_t now, int64_t completed, bool success, int interval) {
    return !completed || now < completed || now - completed >= (success ? interval : 5 * 60);
}

// One process-lifetime slot per feed. The worker owns its batch until it
// publishes Ready. Only the UI thread applies a batch or starts another one.
class RefreshSlot {
public:
    bool Busy() const { return state == Fetching; }
    void Stop() { state = Stopped; }

protected:
    enum State { Idle, Fetching, Ready, Stopped };
    std::atomic<State> state{Idle};
    void Launch(HWND recipient, UINT message, LPTHREAD_START_ROUTINE run, void* context);
    void Publish();

private:
    HWND target = nullptr;
    UINT notification = 0;
};

class QuoteRefresh : public RefreshSlot {
public:
    void Start(HWND recipient, const QuoteCache& cache, int visibleHours, int64_t unixNow,
               bool historyOnly = false);
    bool Apply(HWND recipient, QuoteCache& cache, int visibleHours, int64_t unixNow);

private:
    static DWORD WINAPI Run(void* context);
    int hours = 0;
    int64_t now = 0;
    bool fullBatch = false;
    bool pendingHistory = false;
    QuoteCache batch{};
};
