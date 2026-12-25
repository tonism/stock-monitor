#include "reward.h"
#include <initializer_list>
#include <memory>

// Indexed by RewardAsset. A zero shock band disables the single-day override.
static constexpr struct AssetRule {
    const wchar_t* symbol;
    const wchar_t* name;
    float dayBand, weekBand, shock;
} rules[] = {
    {L"SPY",      L"Stocks",  0.40f, 1.20f, 2.0f},
    {L"QQQ",      L"Tech",    0.40f, 1.20f, 0},
    {L"FEZ",      L"Europe",  0.40f, 1.20f, 0},
    {L"BTC-USD",  L"Bitcoin", 1.50f, 3.00f, 6.0f},
    {L"^VIX",     L"VIX",     3.00f, 8.00f, 12.0f},
    {L"^TNX",     L"Yields",  0.04f, 0.08f, 0},
    {L"DX-Y.NYB", L"Dollar",  0.25f, 0.60f, 0},
    {L"GC=F",     L"Gold",    0.40f, 1.20f, 2.5f},
    {L"BZ=F",     L"Oil",     1.50f, 3.00f, 5.0f}
};
static_assert(_countof(rules) == kRewardMax);

RewardQuote RewardFromSeries(const QuoteSeries& s, RewardAsset asset, int64_t baseDay) {
    if (!s.ok || s.barCount < 2 || !(s.lastPrice > 0)) return {};
    // Five SPY sessions, not five unrelated bar indices (Bitcoin trades weekends).
    int i = s.barCount - 2;
    while (i >= 0 && s.bars[i].t / 86400 > baseDay) --i;
    if (i < 0 || s.bars[i].t / 86400 != baseDay) return {};
    const float base = s.bars[i].close;
    const float prev = s.prevClose > 0 ? s.prevClose : s.bars[s.barCount - 2].close;
    if (!(base > 0) || !(prev > 0)) return {};
    float day = s.lastPrice - prev;
    float week = s.lastPrice - base;
    if (asset != Yields) {
        day = s.hasChange ? s.changePct : day / prev * 100;
        week = week / base * 100;
    }
    return {_finite(day) && _finite(week), day, week};
}

RewardView RewardBuild(const RewardBook& book) {
    RewardView view{};
    const auto& q = book.quotes;
    int ready = 0, shock = -1;
    float strongest = 0;
    for (int i = 0; i < kRewardMax; ++i) {
        if (!q[i].ok) continue;
        ++ready;
        if (!rules[i].shock) continue;
        const float score = fabsf(q[i].day) / rules[i].shock;
        if (score >= 1 && score > strongest) {
            strongest = score;
            shock = i;
        }
    }
    // A couple of surviving feeds aren't evidence about the whole market.
    if (!q[Stocks].ok || ready < 6) return view;
    auto append = [&](const RewardLine& line) {
        if (view.lineCount < kRewardLines) view.lines[view.lineCount++] = line;
    };
    auto prompt = [&](const wchar_t* text) {
        append({1, {{text, false}}});
    };
    auto named = [&](int asset, const wchar_t* text) {
        append({2, {{rules[asset].name, true}, {text, false}}});
    };
    auto relative = [&](int asset) {
        const wchar_t* direction = q[asset].week > q[Stocks].week ? L" ahead of " : L" lagging ";
        append({3, {{rules[asset].name, true}, {direction, false}, {rules[Stocks].name, true}}});
    };
    float move[kRewardMax]{};
    int active = 0;
    for (int i = 0; i < kRewardMax; ++i) {
        if (!q[i].ok) continue;
        float m = shock >= 0 ? q[i].day : q[i].week;
        if (fabsf(m) < (shock >= 0 ? rules[i].dayBand : rules[i].weekBand)) continue;
        move[i] = m;
        ++active;
    }
    if (!active) {
        prompt(ready == kRewardMax ? L"Quiet tape" : L"Limited data");
        return view;
    }
    if (shock >= 0) {
        if (shock == Vix) named(Vix, move[Vix] > 0 ? L" surging" : L" dropping");
        else named(shock, move[shock] > 0 ? L" bid hard" : L" sold hard");
        if (active == 1 && ready == kRewardMax) prompt(L"Rest quiet");
        else {
            for (int i : {Stocks, Bitcoin, Vix, Gold, Oil, Tech, Europe, Yields, Dollar}) {
                if (i == shock || !move[i]) continue;
                if (i == Vix || i == Yields) named(i, move[i] > 0 ? L" rising" : L" falling");
                else named(i, move[i] > 0 ? L" bid" : L" sold");
                if (view.lineCount == kRewardLines) break;
            }
        }
        return view;
    }

    int up = 0, down = 0;
    for (int i : {Stocks, Tech, Europe, Bitcoin}) {
        if (move[i] > 0) ++up;
        if (move[i] < 0) ++down;
    }
    if (up >= 3 || (move[Stocks] > 0 && move[Bitcoin] > 0 && !down)) prompt(L"Risk bid");
    else if (down >= 3 || (move[Stocks] < 0 && move[Bitcoin] < 0 && !up)) prompt(L"Risk sold");
    else if (up && down) prompt(L"Tape split");

    int bid = -1, sold = -1;
    float second = 0;
    for (int i : {Stocks, Bitcoin, Gold, Oil, Tech, Europe}) {
        if (move[i] > 0 && (bid < 0 || move[i] > move[bid])) {
            if (bid >= 0) second = move[bid];
            bid = i;
        } else if (move[i] > second) second = move[i];
        if (move[i] < 0 && (sold < 0 || move[i] < move[sold])) sold = i;
    }
    if (bid >= 0 && sold >= 0) {
        append({4, {{L"From ", false}, {rules[sold].name, true},
                    {L" to ", false}, {rules[bid].name, true}}});
    } else if (bid >= 0 && move[bid] >= 1.4f * second) named(bid, L" leading");
    else if (sold >= 0) named(sold, L" sold");
    else if (bid >= 0 && !view.lineCount) named(bid, L" bid");

    if (move[Vix]) named(Vix, move[Vix] > 0 ? L" rising" : L" falling");
    else if (move[Tech] && bid != Tech && sold != Tech && fabsf(q[Tech].week - q[Stocks].week) >= 1)
        relative(Tech);
    else if (move[Europe] && bid != Europe && sold != Europe && fabsf(q[Europe].week - q[Stocks].week) >= 1.2f)
        relative(Europe);
    else if (move[Yields]) named(Yields, move[Yields] > 0 ? L" rising" : L" falling");
    else if (move[Dollar]) named(Dollar, move[Dollar] > 0 ? L" bid" : L" sold");
    return view;
}

void RewardRefresh::Start(HWND recipient, int64_t unixNow) {
    if (!recipient || state != Idle) return;
    now = unixNow;
    Launch(recipient, kRewardMsg, Run, this);
}

DWORD WINAPI RewardRefresh::Run(void* context) {
    auto& job = *static_cast<RewardRefresh*>(context);
    auto series = std::make_unique<QuoteSeries>();
    RewardBook book{};
    int64_t baseDay = 0;
    for (int i = 0; i < kRewardMax; ++i) {
        if (job.state == Stopped) return 0;
        QuotesFetchDaily(rules[i].symbol, job.now - 21LL * 86400, job.now + 86400, series.get());
        if (i == Stocks) {
            if (!series->ok || series->barCount < 6) break;
            baseDay = series->bars[series->barCount - 6].t / 86400;
        }
        book.quotes[i] = RewardFromSeries(*series, static_cast<RewardAsset>(i), baseDay);
    }
    job.result = RewardBuild(book);
    job.Publish();
    return 0;
}

bool RewardRefresh::Apply(RewardView& view) {
    if (state != Ready) return false;
    view = result;
    state = Idle;
    return true;
}
