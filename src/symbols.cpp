#include "symbols.h"

static void TrimCopy(const wchar_t* in, wchar_t* out, int cap) {
    while (*in == L' ' || *in == L'\t') in++;
    size_t n = wcslen(in);
    while (n && (in[n - 1] == L' ' || in[n - 1] == L'\t')) --n;
    if (n >= (size_t)cap) n = 0;
    for (size_t i = 0; i < n; ++i) {
        wchar_t c = in[i];
        if (c >= L'a' && c <= L'z') c = (wchar_t)(c - L'a' + L'A');
        out[i] = c;
    }
    out[n] = 0;
}

void SymbolNormalize(const wchar_t* in, wchar_t* out, int cap) {
    wchar_t tmp[64];
    TrimCopy(in ? in : L"", tmp, 64);
    const wchar_t* mapped = tmp;
    if (!_wcsicmp(tmp, L"BTCUSD") || !_wcsicmp(tmp, L"BTC-USD") || !_wcsicmp(tmp, L"XBTUSD"))
        mapped = L"BTC-USD";
    else if (!_wcsicmp(tmp, L"ETHUSD") || !_wcsicmp(tmp, L"ETH-USD"))
        mapped = L"ETH-USD";
    else if (!_wcsicmp(tmp, L"XAUUSD") || !_wcsicmp(tmp, L"GOLD"))
        mapped = L"GC=F";
    else if (!_wcsicmp(tmp, L"XAGUSD") || !_wcsicmp(tmp, L"SILVER"))
        mapped = L"SI=F";
    else if (!_wcsicmp(tmp, L"US10Y") || !_wcsicmp(tmp, L"TNX") || !_wcsicmp(tmp, L"^TNX"))
        mapped = L"^TNX";
    else if (!_wcsicmp(tmp, L"DXY") || !_wcsicmp(tmp, L"DX-Y.NYB"))
        mapped = L"DX-Y.NYB";
    else if (!_wcsicmp(tmp, L"VIX") || !_wcsicmp(tmp, L"^VIX"))
        mapped = L"^VIX";
    else if (!_wcsicmp(tmp, L"SPX") || !_wcsicmp(tmp, L"^GSPC") || !_wcsicmp(tmp, L"SP500"))
        mapped = L"^GSPC";
    else if (!_wcsicmp(tmp, L"POILBR") || !_wcsicmp(tmp, L"BRENT") || !_wcsicmp(tmp, L"BZ=F"))
        mapped = L"BZ=F";
    else if (!_wcsicmp(tmp, L"WTI") || !_wcsicmp(tmp, L"CL=F") || !_wcsicmp(tmp, L"USOIL"))
        mapped = L"CL=F";
    // Never silently subscribe to a different symbol by truncating an oversized input.
    if (wcslen(mapped) >= (size_t)cap) out[0] = 0;
    else wcscpy_s(out, cap, mapped);
}

bool SymbolValid(const wchar_t* symbol) {
    if (!symbol || !*symbol) return false;
    int n = 0;
    for (const wchar_t* p = symbol; *p; p++, n++) {
        wchar_t c = *p;
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
                  c == L'-' || c == L'.' || c == L'=' || c == L'^';
        if (!ok) return false;
    }
    return n > 0 && n < kSymbolCap;
}
