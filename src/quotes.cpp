#include "quotes.h"
#include <algorithm>
#include <memory>
#include <new>
#include <utility>
#include <winhttp.h>

// Preserve existing series by symbol, not by their former position in the watchlist.
// A full QuoteCache is several MiB, so don't build a second one on the UI stack.
void QuoteCache::Sync(const wchar_t symbols[][kSymbolCap], int symbolCount) {
    const int slots = count > symbolCount ? count : symbolCount;
    for (int i = count; i < slots; ++i) series[i].symbol[0] = 0;
    for (int i = 0; i < symbolCount; ++i) {
        for (int k = 0; k < slots; ++k) {
            if (_wcsicmp(series[k].symbol, symbols[i])) continue;
            if (k != i) std::swap(series[i], series[k]);
            break;
        }
    }
    count = symbolCount;
    for (int i = 0; i < count; ++i) {
        if (!_wcsicmp(series[i].symbol, symbols[i])) continue;
        series[i] = {};
        wcscpy_s(series[i].symbol, symbols[i]);
    }
}

bool QuoteCache::Merge(const QuoteCache& fetched) {
    bool covered = true;
    for (int i = 0; i < count; ++i) {
        int k = 0;
        while (k < fetched.count && _wcsicmp(series[i].symbol, fetched.series[k].symbol)) ++k;
        if (k == fetched.count) covered = false;
        else if (fetched.series[k].partial) {
            if (!QuotesMergeRecent(&series[i], &fetched.series[k])) covered = false;
        }
        else QuotesCopyKeepOld(&series[i], &fetched.series[k]);
    }
    return covered;
}

static const char* SkipWs(const char* p) {
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    return p;
}

static const char* FindKey(const char* json, const char* key) {
    char pat[80];
    _snprintf_s(pat, _TRUNCATE, "\"%s\"", key);
    const char* p = json;
    size_t n = strlen(pat);
    while ((p = strstr(p, pat)) != nullptr) {
        const char* after = SkipWs(p + n);
        if (*after == ':') return SkipWs(after + 1);
        p += n;
    }
    return nullptr;
}

static bool ParseI64(const char* p, int64_t* out, const char** end) {
    p = SkipWs(p);
    int sign = 1;
    if (*p == '-') { sign = -1; p++; }
    if (*p < '0' || *p > '9') return false;
    int64_t v = 0;
    while (*p >= '0' && *p <= '9') {
        if (v > (INT64_MAX - (*p - '0')) / 10) return false;
        v = v * 10 + (*p - '0');
        p++;
    }
    *out = v * sign;
    if (end) *end = p;
    return true;
}

static bool ParseF64(const char* p, double* out, const char** end) {
    p = SkipWs(p);
    char* stop = nullptr;
    double v = strtod(p, &stop);
    if (stop == p || !_finite(v) || fabs(v) > FLT_MAX) return false;
    *out = v;
    if (end) *end = stop;
    return true;
}

static bool ParseString(const char* p, char* out, int cap) {
    p = SkipWs(p);
    if (*p != '"') return false;
    p++;
    int n = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        if (n < cap - 1) out[n++] = *p;
        p++;
    }
    out[n] = 0;
    return *p == '"';
}

static void Utf8ToWide(const char* in, wchar_t* out, int cap) {
    if (!in || !out || cap <= 0) return;
    if (!MultiByteToWideChar(CP_UTF8, 0, in, -1, out, cap)) out[0] = 0;
}

// Keep nulls in their original slots so timestamps and prices stay aligned.
template<typename T, typename Number>
static int ParseArray(const char* p, T* out, int max, T missing,
                      bool (*parse)(const char*, Number*, const char**)) {
    p = SkipWs(p);
    if (*p != '[') return 0;
    p = SkipWs(p + 1);
    int n = 0;
    while (*p) {
        if (n == max) return 0;
        if (strncmp(p, "null", 4) == 0) {
            out[n++] = missing;
            p += 4;
        } else {
            Number value{};
            if (!parse(p, &value, &p)) return 0;
            out[n++] = static_cast<T>(value);
        }
        p = SkipWs(p);
        if (*p == ']') return n;
        if (*p != ',') return 0;
        p = SkipWs(p + 1);
    }
    return 0;
}

static const char* MatchBrace(const char* p, char open, char close) {
    if (*p != open) return nullptr;
    int depth = 0;
    bool inStr = false;
    for (; *p; p++) {
        if (inStr) {
            if (*p == '\\' && p[1]) { p++; continue; }
            if (*p == '"') inStr = false;
            continue;
        }
        if (*p == '"') { inStr = true; continue; }
        if (*p == open) depth++;
        else if (*p == close) {
            depth--;
            if (depth == 0) return p;
        }
    }
    return nullptr;
}

static void AddPeriod(QuoteSeries* out, int64_t start, int64_t end, SessionKind kind) {
    if (start <= 0 || end <= start) return;
    Period* first = out->periods;
    Period* last = first + out->periodCount;
    Period* at = std::lower_bound(first, last, start,
        [](const Period& p, int64_t t) { return p.start < t; });
    while (at != last && at->start == start) {
        if (at->kind == kind) {
            at->end = end;
            return;
        }
        ++at;
    }
    // Keep the newest schedules even when the HUD has run for months.
    if (out->periodCount == kMaxPeriods) {
        if (at == first) return;
        std::move(first + 1, at, first);
        --at;
    } else {
        std::move_backward(at, last, last + 1);
        ++out->periodCount;
    }
    *at = {start, end, kind};
}

static void ParsePeriodObject(const char* obj, const char* end, QuoteSeries* out, SessionKind kind) {
    char tmp[512];
    size_t n = (size_t)(end - obj + 1);
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
    memcpy(tmp, obj, n);
    tmp[n] = 0;
    const char* s = FindKey(tmp, "start");
    const char* e = FindKey(tmp, "end");
    int64_t start = 0, stop = 0;
    if (s && e && ParseI64(s, &start, nullptr) && ParseI64(e, &stop, nullptr))
        AddPeriod(out, start, stop, kind);
}

static void ParsePeriodDayArray(const char* p, QuoteSeries* out, SessionKind kind) {
    p = SkipWs(p);
    if (*p != '[') return;
    const char* end = MatchBrace(p, '[', ']');
    if (!end) return;
    const char* cur = p + 1;
    while (cur < end) {
        cur = SkipWs(cur);
        if (*cur == '{') {
            const char* objEnd = MatchBrace(cur, '{', '}');
            if (!objEnd) break;
            ParsePeriodObject(cur, objEnd, out, kind);
            cur = objEnd + 1;
        } else {
            cur++;
        }
    }
}

static void ParseTradingPeriodsObject(const char* p, QuoteSeries* out) {
    const char* end = MatchBrace(p, '{', '}');
    if (!end) return;
    char* buf = (char*)malloc((size_t)(end - p + 2));
    if (!buf) return;
    size_t n = (size_t)(end - p + 1);
    memcpy(buf, p, n);
    buf[n] = 0;
    const char* pre = FindKey(buf, "pre");
    const char* reg = FindKey(buf, "regular");
    const char* post = FindKey(buf, "post");
    if (pre) ParsePeriodDayArray(pre, out, kSessPre);
    if (reg) ParsePeriodDayArray(reg, out, kSessRegular);
    if (post) ParsePeriodDayArray(post, out, kSessPost);
    free(buf);
}

static void ParseTradingPeriodsArray(const char* p, QuoteSeries* out) {
    p = SkipWs(p);
    if (*p != '[') return;
    const char* end = MatchBrace(p, '[', ']');
    if (!end) return;
    const char* cur = p + 1;
    while (cur < end) {
        cur = SkipWs(cur);
        if (*cur == '[') {
            ParsePeriodDayArray(cur, out, kSessRegular);
            const char* dayEnd = MatchBrace(cur, '[', ']');
            if (!dayEnd) break;
            cur = dayEnd + 1;
        } else if (*cur == '{') {
            const char* objEnd = MatchBrace(cur, '{', '}');
            if (!objEnd) break;
            ParsePeriodObject(cur, objEnd, out, kSessRegular);
            cur = objEnd + 1;
        } else {
            cur++;
        }
    }
}

static void ParseCurrentPeriod(const char* json, QuoteSeries* out) {
    const char* cur = FindKey(json, "currentTradingPeriod");
    if (!cur || *cur != '{') return;
    const char* end = MatchBrace(cur, '{', '}');
    if (!end) return;
    char buf[1024];
    size_t n = (size_t)(end - cur + 1);
    if (n >= sizeof(buf)) return;
    memcpy(buf, cur, n);
    buf[n] = 0;
    const char* names[] = {"pre", "regular", "post"};
    SessionKind kinds[] = {kSessPre, kSessRegular, kSessPost};
    for (int i = 0; i < 3; i++) {
        const char* node = FindKey(buf, names[i]);
        if (!node || *node != '{') continue;
        const char* objEnd = MatchBrace(node, '{', '}');
        if (objEnd) ParsePeriodObject(node, objEnd, out, kinds[i]);
    }
}

static void ClassifyMarket(QuoteSeries* out, const char* type, const char* tz, bool hasPrePost) {
    out->market = kMarketSession;
    wcsncpy_s(out->marketId, L"MKT", _TRUNCATE);
    wcsncpy_s(out->marketName, L"MKT", _TRUNCATE);

    if (type && (!_stricmp(type, "CRYPTOCURRENCY") || !_stricmp(type, "CURRENCY"))) {
        out->market = kMarketContinuous;
        wcsncpy_s(out->marketId, !_stricmp(type, "CURRENCY") ? L"FX" : L"CRYPTO", _TRUNCATE);
        wcsncpy_s(out->marketName, out->marketId, _TRUNCATE);
        out->periodCount = 0;
        return;
    }

    bool usTz = tz && (!_stricmp(tz, "America/New_York") || !_stricmp(tz, "America/Chicago"));
    bool us = usTz || (hasPrePost && (!tz || !tz[0]));
    if (type && (!_stricmp(type, "EQUITY") || !_stricmp(type, "ETF") || !_stricmp(type, "INDEX")) && us) {
        wcsncpy_s(out->marketId, L"US", _TRUNCATE);
        wcsncpy_s(out->marketName, L"US market", _TRUNCATE);
        return;
    }
    if (type && !_stricmp(type, "FUTURE")) {
        wcsncpy_s(out->marketId, L"FUT", _TRUNCATE);
        wcsncpy_s(out->marketName, L"FUT", _TRUNCATE);
        if (tz && tz[0]) {
            wchar_t wide[32];
            Utf8ToWide(tz, wide, 32);
            _snwprintf_s(out->marketId, _TRUNCATE, L"FUT:%s", wide);
        }
        return;
    }
    if (tz && tz[0]) {
        Utf8ToWide(tz, out->marketId, 32);
        if (!_stricmp(tz, "Europe/London")) wcsncpy_s(out->marketName, L"London", _TRUNCATE);
        else if (!_stricmp(tz, "Europe/Berlin")) wcsncpy_s(out->marketName, L"Xetra", _TRUNCATE);
        else if (!_stricmp(tz, "Europe/Paris")) wcsncpy_s(out->marketName, L"Paris", _TRUNCATE);
        else {
            wcsncpy_s(out->marketName, out->marketId, _TRUNCATE);
            if (wcslen(out->marketName) > 8) out->marketName[8] = 0;
        }
    }
}

static void ApplyExchangeName(QuoteSeries* out, const char* exchange) {
    if (!exchange || !exchange[0] || out->market != kMarketSession) return;
    if (!_stricmp(exchange, "LSE") || !_stricmp(exchange, "LON")) {
        wcsncpy_s(out->marketId, L"LSE", _TRUNCATE);
        wcsncpy_s(out->marketName, L"London", _TRUNCATE);
    } else if (!_stricmp(exchange, "GER") || !_stricmp(exchange, "XETRA")) {
        wcsncpy_s(out->marketId, L"XETRA", _TRUNCATE);
        wcsncpy_s(out->marketName, L"Xetra", _TRUNCATE);
    }
}

bool QuotesParseChart(const char* json, const wchar_t* symbol, QuoteSeries* out) {
    *out = {};
    wcsncpy_s(out->symbol, symbol, _TRUNCATE);
    const char* chart = json ? FindKey(json, "chart") : nullptr;
    if (!chart || !MatchBrace(chart, '{', '}')) {
        wcsncpy_s(out->error, L"bad json", _TRUNCATE);
        return false;
    }
    const char* error = FindKey(chart, "error");
    if (error && strncmp(error, "null", 4) != 0) {
        const char* err = FindKey(json, "description");
        char desc[80]{};
        if (err) ParseString(err, desc, 80);
        Utf8ToWide(desc[0] ? desc : "yahoo error", out->error, 80);
        return false;
    }

    char type[40]{}, tz[64]{}, exchange[24]{};
    const char* t = FindKey(json, "instrumentType");
    const char* z = FindKey(json, "exchangeTimezoneName");
    const char* ex = FindKey(json, "fullExchangeName");
    if (!ex) ex = FindKey(json, "exchangeName");
    if (t) ParseString(t, type, 40);
    if (z) ParseString(z, tz, 64);
    if (ex) ParseString(ex, exchange, 24);
    bool hasPrePost = false;
    const char* hpp = FindKey(json, "hasPrePostMarketData");
    if (hpp && !_strnicmp(hpp, "true", 4)) hasPrePost = true;

    const char* ts = FindKey(json, "timestamp");
    const char* quote = FindKey(chart, "quote");
    if (!ts || !quote) {
        wcsncpy_s(out->error, L"no bars", _TRUNCATE);
        return false;
    }
    const char* closeK = FindKey(quote, "close");
    const char* highK = FindKey(quote, "high");
    const char* lowK = FindKey(quote, "low");
    const char* openK = FindKey(quote, "open");
    if (!closeK) {
        wcsncpy_s(out->error, L"no close", _TRUNCATE);
        return false;
    }

    // Yahoo supplies parallel arrays. Keep the scratch space off the worker
    // stack and release it together on every parse failure.
    struct ChartArrays {
        int64_t stamps[kMaxBars];
        float closes[kMaxBars], highs[kMaxBars], lows[kMaxBars], opens[kMaxBars];
    };
    std::unique_ptr<ChartArrays> arrays(new (std::nothrow) ChartArrays);
    if (!arrays) {
        wcsncpy_s(out->error, L"out of memory", _TRUNCATE);
        return false;
    }
    auto& [stamps, closes, highs, lows, opens] = *arrays;
    int ns = ParseArray(ts, stamps, kMaxBars, int64_t{0}, ParseI64);
    int nc = ParseArray(closeK, closes, kMaxBars, NAN, ParseF64);
    int nh = highK ? ParseArray(highK, highs, kMaxBars, NAN, ParseF64) : 0;
    int nl = lowK ? ParseArray(lowK, lows, kMaxBars, NAN, ParseF64) : 0;
    int no = openK ? ParseArray(openK, opens, kMaxBars, NAN, ParseF64) : 0;
    if (ns != nc || (highK && nh != ns) || (lowK && nl != ns) || (openK && no != ns)) {
        wcsncpy_s(out->error, L"mismatched bars", _TRUNCATE);
        return false;
    }
    for (int i = 0; i < ns; i++) {
        if (stamps[i] <= 0 || !_finite(closes[i])) continue;
        if (out->barCount && stamps[i] < out->bars[out->barCount - 1].t) {
            wcsncpy_s(out->error, L"unordered bars", _TRUNCATE);
            return false;
        }
        Bar& b = out->bars[out->barCount++];
        b.t = stamps[i];
        b.close = closes[i];
        b.high = (i < nh && _finite(highs[i])) ? highs[i] : closes[i];
        b.low = (i < nl && _finite(lows[i])) ? lows[i] : closes[i];
        b.open = (i < no && _finite(opens[i])) ? opens[i] : closes[i];
        if (b.high < b.close) b.high = b.close;
        if (b.low > b.close) b.low = b.close;
    }
    if (out->barCount == 0) {
        wcsncpy_s(out->error, L"empty", _TRUNCATE);
        return false;
    }

    const char* px = FindKey(json, "regularMarketPrice");
    const char* stamp = FindKey(json, "regularMarketTime");
    const char* prev = FindKey(json, "previousClose");
    const char* chg = FindKey(json, "regularMarketChangePercent");
    double v = 0;
    const Bar& latest = out->bars[out->barCount - 1];
    if (px && ParseF64(px, &v, nullptr)) {
        out->lastPrice = (float)v;
        if (stamp) ParseI64(stamp, &out->priceTime, nullptr);
    } else out->lastPrice = latest.close;
    if (out->priceTime <= 0) out->priceTime = latest.t;
    if (prev && ParseF64(prev, &v, nullptr)) out->prevClose = (float)v;

    ClassifyMarket(out, type, tz, hasPrePost);
    ApplyExchangeName(out, exchange);
    bool extended = false;
    if (out->market == kMarketSession) {
        const char* tp = FindKey(json, "tradingPeriods");
        if (tp && *tp == '{') ParseTradingPeriodsObject(tp, out);
        else if (tp && *tp == '[') ParseTradingPeriodsArray(tp, out);
        ParseCurrentPeriod(json, out);
        // The regular quote can be hours older than the chart's last print.
        // Before the open, that regular quote is the previous close.
        if (hasPrePost && latest.t > out->priceTime) {
            for (int i = out->periodCount - 1; i >= 0; --i) {
                const Period& p = out->periods[i];
                if (latest.t < p.start || latest.t >= p.end) continue;
                if (p.kind == kSessRegular) break;
                if (p.kind == kSessPre) out->prevClose = out->lastPrice;
                out->lastPrice = latest.close;
                out->priceTime = latest.t;
                extended = true;
                break;
            }
        }
    }
    if (!extended && chg && ParseF64(chg, &v, nullptr)) {
        out->changePct = (float)v;
        out->hasChange = true;
    } else if (out->prevClose > 0 && _wcsicmp(out->marketId, L"CRYPTO")) {
        // Crypto's calendar close is not a 24-hour reference.
        out->changePct = (out->lastPrice - out->prevClose) / out->prevClose * 100.0f;
        out->hasChange = _finite(out->changePct) != 0;
    }
    out->ok = true;
    out->stale = false;
    out->error[0] = 0;
    return true;
}

static bool HttpGet(const wchar_t* host, const wchar_t* path, char** body) {
    *body = nullptr;
    HINTERNET ses = WinHttpOpen(L"stock-monitor/1.2.0",
                                WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 8000, 8000, 8000, 12000);
    HINTERNET con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!con) { WinHttpCloseHandle(ses); return false; }
    HINTERNET req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) {
        WinHttpCloseHandle(con);
        WinHttpCloseHandle(ses);
        return false;
    }
#ifdef WINHTTP_OPTION_DECOMPRESSION
    DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif
    BOOL ok = WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(req, NULL);
    DWORD status = 0, slen = sizeof(status);
    if (ok) {
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) ok = FALSE;
    }
    char* buf = nullptr;
    DWORD used = 0, cap = 0;
    // Two years of hourly bars stays within a few MiB, even decoded.
    constexpr DWORD maxBody = 8 * 1024 * 1024;
    while (ok) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) { ok = FALSE; break; }
        if (avail == 0) break;
        if (avail > maxBody - used) { ok = FALSE; break; }
        if (used + avail + 1 > cap) {
            DWORD ncap = cap ? cap * 2 : 65536;
            while (ncap < used + avail + 1) ncap *= 2;
            if (ncap > maxBody + 1) ncap = maxBody + 1;
            char* nbuf = (char*)realloc(buf, ncap);
            if (!nbuf) { ok = FALSE; break; }
            buf = nbuf;
            cap = ncap;
        }
        DWORD got = 0;
        if (!WinHttpReadData(req, buf + used, avail, &got)) { ok = FALSE; break; }
        if (!got) break;
        used += got;
    }
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    if (!ok || !used) {
        free(buf);
        return false;
    }
    buf[used] = 0;
    *body = buf;
    return true;
}

static void UrlEncodeSymbol(const wchar_t* symbol, wchar_t* out, int cap) {
    int n = 0;
    for (const wchar_t* p = symbol; *p && n < cap - 4; p++) {
        wchar_t c = *p;
        if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'.' || c == L'_') {
            out[n++] = c;
        } else if (c == L'^') {
            out[n++] = L'%'; out[n++] = L'5'; out[n++] = L'E';
        } else if (c == L'=') {
            out[n++] = L'%'; out[n++] = L'3'; out[n++] = L'D';
        } else {
            out[n++] = c;
        }
    }
    out[n] = 0;
}

const wchar_t* QuotesHistoryRange(int hours) {
    if (hours <= 90 * 24) return L"3mo";
    if (hours <= 180 * 24) return L"6mo";
    if (hours <= 365 * 24) return L"1y";
    return L"2y";
}

static int HistoryRank(const wchar_t* range) {
    if (!range || !range[0]) return 0;
    if (!_wcsicmp(range, L"3mo")) return 1;
    if (!_wcsicmp(range, L"6mo")) return 2;
    if (!_wcsicmp(range, L"1y")) return 3;
    if (!_wcsicmp(range, L"2y")) return 4;
    return 0;
}

bool QuotesNeedsHistory(const QuoteSeries& series, int hours, int64_t now) {
    if (!series.ok || series.historyGap || series.barCount < 1 || hours < 1) return true;
    if (now - series.bars[0].t >= (int64_t)hours * 3600) return false;
    return HistoryRank(series.historyRange) < HistoryRank(QuotesHistoryRange(hours));
}

static bool FetchChart(const wchar_t* symbol, const wchar_t* path, QuoteSeries* out) {
    // Callers may pass out->symbol, which the parser clears along with the old bars.
    wchar_t keep[kSymbolCap];
    wcsncpy_s(keep, symbol, _TRUNCATE);
    char* body = nullptr;
    if (!HttpGet(L"query1.finance.yahoo.com", path, &body) &&
        !HttpGet(L"query2.finance.yahoo.com", path, &body)) {
        *out = {};
        wcscpy_s(out->symbol, keep);
        wcsncpy_s(out->error, L"fetch failed", _TRUNCATE);
        return false;
    }
    bool ok = QuotesParseChart(body, keep, out);
    free(body);
    return ok;
}

bool QuotesFetchOne(const wchar_t* symbol, const wchar_t* range, QuoteSeries* out) {
    wchar_t enc[3 * kSymbolCap + 1], path[256];
    UrlEncodeSymbol(symbol, enc, _countof(enc));
    _snwprintf_s(path, _TRUNCATE,
                 L"/v8/finance/chart/%s?interval=60m&range=%s&includePrePost=true",
                 enc, range && range[0] ? range : L"3mo");
    bool ok = FetchChart(symbol, path, out);
    if (ok && range && !_wcsicmp(range, L"1d")) out->partial = true;
    else if (ok) wcsncpy_s(out->historyRange, range && range[0] ? range : L"3mo", _TRUNCATE);
    return ok;
}

bool QuotesFetchDaily(const wchar_t* symbol, int64_t from, int64_t to, QuoteSeries* out) {
    if (to <= from) to = from + 86400;
    wchar_t enc[3 * kSymbolCap + 1], path[320];
    UrlEncodeSymbol(symbol, enc, _countof(enc));
    _snwprintf_s(path, _TRUNCATE,
                 L"/v8/finance/chart/%s?interval=1d&period1=%lld&period2=%lld",
                 enc, (long long)from, (long long)to);
    return FetchChart(symbol, path, out);
}

void QuotesCopyKeepOld(QuoteSeries* dst, const QuoteSeries* fetched) {
    if (fetched->ok) {
        *dst = *fetched;
        dst->partial = false;
        return;
    }
    if (dst->ok) {
        dst->stale = true;
        wcsncpy_s(dst->error, fetched->error[0] ? fetched->error : L"fetch failed", _TRUNCATE);
        return;
    }
    *dst = *fetched;
}

static void CopyQuoteMeta(QuoteSeries* dst, const QuoteSeries* src) {
    if (src->market != kMarketUnknown && _wcsicmp(src->marketId, L"MKT")) {
        dst->market = src->market;
        wcsncpy_s(dst->marketId, src->marketId, _TRUNCATE);
        wcsncpy_s(dst->marketName, src->marketName, _TRUNCATE);
    }
    dst->lastPrice = src->lastPrice;
    if (src->prevClose > 0 || src->priceTime / 86400 != dst->priceTime / 86400)
        dst->prevClose = src->prevClose;
    dst->priceTime = src->priceTime;
    dst->refreshedAt = src->refreshedAt;
    dst->changePct = src->changePct;
    dst->hasChange = src->hasChange;
    dst->ok = true;
    dst->stale = false;
    dst->partial = false;
    dst->error[0] = 0;
}

bool QuotesMergeRecent(QuoteSeries* dst, const QuoteSeries* fetched) {
    if (!fetched->ok) {
        QuotesCopyKeepOld(dst, fetched);
        return true;
    }
    if (!dst->ok || dst->barCount < 1) {
        *dst = *fetched;
        dst->partial = false;
        return true;
    }

    const int64_t newest = dst->bars[dst->barCount - 1].t;
    if (!fetched->barCount || fetched->bars[fetched->barCount - 1].t < newest ||
        (fetched->priceTime && fetched->priceTime < dst->priceTime)) return true;
    // A freshly polled closed market can reopen hours after the last print.
    // A real outage must be repaired before appending, even if that repair fails.
    if (fetched->bars[0].t > std::max(newest, dst->refreshedAt) + 3600) {
        dst->historyGap = true;
        return false;
    }
    // Yahoo moves the provisional last timestamp on each poll. Replace the
    // overlapping slice as a unit so minute samples don't displace hourly bars.
    int prefix = dst->barCount;
    while (prefix && dst->bars[prefix - 1].t >= fetched->bars[0].t) --prefix;
    const int drop = std::max(0, prefix + fetched->barCount - kMaxBars);
    prefix -= drop;
    if (drop) memmove(dst->bars, dst->bars + drop, sizeof(Bar) * prefix);
    memcpy(dst->bars + prefix, fetched->bars, sizeof(Bar) * fetched->barCount);
    dst->barCount = prefix + fetched->barCount;
    CopyQuoteMeta(dst, fetched);
    for (int i = 0; i < fetched->periodCount; i++)
        AddPeriod(dst, fetched->periods[i].start, fetched->periods[i].end, fetched->periods[i].kind);
    return true;
}
