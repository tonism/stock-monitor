#include "config.h"
#include "season.h"
#include "symbols.h"
#include <shlobj.h>
#include <limits.h>

static const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t kRunValue[] = L"stock-monitor";

int ConfigDefaultHeight(UINT dpi) {
    return DpiScale(228, dpi);
}

static bool CanStoreSettings(const wchar_t* dir, const wchar_t* path) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) return false;
        CloseHandle(file);
        return true;
    }
    wchar_t probe[MAX_PATH];
    if (_snwprintf_s(probe, _TRUNCATE, L"%s\\stock-monitor-%lu.tmp", dir, GetCurrentProcessId()) < 0)
        return false;
    HANDLE h = CreateFileW(probe, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

static void ConfigResolveIniPath(Config* c) {
    wchar_t dir[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH);
    wchar_t* slash = n && n < MAX_PATH ? wcsrchr(dir, L'\\') : nullptr;
    if (slash) {
        *slash = 0;
        if (_snwprintf_s(c->iniPath, _TRUNCATE, L"%s\\stock-monitor.ini", dir) >= 0 &&
            CanStoreSettings(dir, c->iniPath)) return;
    }
    wchar_t appdata[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, appdata))) {
        wchar_t folder[MAX_PATH];
        if (_snwprintf_s(folder, _TRUNCATE, L"%s\\stock-monitor", appdata) >= 0 &&
            _snwprintf_s(c->iniPath, _TRUNCATE, L"%s\\stock-monitor.ini", folder) >= 0) {
            CreateDirectoryW(folder, NULL);
            return;
        }
    }
    c->iniPath[0] = 0;
}

void ConfigDefaultRect(RECT* out, UINT dpi) {
    int w = DpiScale(560, dpi) + SeasonPanelWidth(dpi);
    int h = ConfigDefaultHeight(dpi);
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int margin = DpiScale(12, dpi);
    out->right = work.right - margin;
    out->left = out->right - w;
    out->bottom = work.bottom - margin;
    out->top = out->bottom - h;
}

void ConfigClampRect(RECT* r) {
    int w = r->right - r->left;
    int h = r->bottom - r->top;
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromRect(r, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(mon, &mi)) {
        ConfigDefaultRect(r, GetDpiForSystem());
        return;
    }
    RECT work = mi.rcWork;
    w = ClampInt(w, 1, work.right - work.left);
    h = ClampInt(h, 1, work.bottom - work.top);
    r->left = ClampInt(r->left, work.left, work.right - w);
    r->top = ClampInt(r->top, work.top, work.bottom - h);
    r->right = r->left + w;
    r->bottom = r->top + h;
}

static int IniInt(const wchar_t* path, const wchar_t* sec, const wchar_t* key, int def) {
    return GetPrivateProfileIntW(sec, key, def, path);
}

int Config::FindSymbol(const wchar_t* symbol) const {
    for (int i = 0; i < count; ++i)
        if (!_wcsicmp(symbols[i], symbol)) return i;
    return -1;
}

const wchar_t* Config::PanelSymbol(const wchar_t* selected) const {
    if (FindSymbol(selected) >= 0) return selected;
    if (FindSymbol(primary) >= 0) return primary;
    return count ? symbols[0] : L"";
}

void Config::RetargetSymbol(int index, const wchar_t* replacement) {
    wchar_t* selections[] = {primary, moveSymbol, seasonSymbol};
    for (auto* selected : selections) {
        if (!_wcsicmp(selected, symbols[index]))
            wcscpy_s(selected, kSymbolCap, replacement);
    }
}

static void DefaultWatchlist(Config* c) {
    c->count = 3;
    wcsncpy_s(c->symbols[0], L"BTC-USD", _TRUNCATE);
    wcsncpy_s(c->symbols[1], L"SPY", _TRUNCATE);
    wcsncpy_s(c->symbols[2], L"MSTR", _TRUNCATE);
    for (int i = 0; i < kMaxInstruments; i++) c->colors[i] = kLineColors[i];
    c->primary[0] = 0;
}

static COLORREF ParseColor(const wchar_t* text, COLORREF fallback) {
    if (!text || !text[0]) return fallback;
    unsigned v = 0;
    if (swscanf_s(text, L"%x", &v) != 1) return fallback;
    return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
}

void ConfigLoad(Config* c, const wchar_t* path) {
    *c = {};
    c->topmost = true;
    c->snap = true;
    c->seasonYears = 1;
    DefaultWatchlist(c);
    if (path) wcsncpy_s(c->iniPath, path, _TRUNCATE);
    else ConfigResolveIniPath(c);
    if (!*c->iniPath || GetFileAttributesW(c->iniPath) == INVALID_FILE_ATTRIBUTES) return;

    int x = IniInt(c->iniPath, L"window", L"x", INT_MIN);
    int y = IniInt(c->iniPath, L"window", L"y", INT_MIN);
    int w = IniInt(c->iniPath, L"window", L"w", 0);
    int h = IniInt(c->iniPath, L"window", L"h", 0);
    if (x != INT_MIN && y != INT_MIN && w > 0 && h > 0 && x <= INT_MAX - w && y <= INT_MAX - h) {
        c->hasPos = true;
        c->x = x;
        c->y = y;
        c->w = w;
        c->h = h;
    }
    c->topmost = IniInt(c->iniPath, L"window", L"topmost", 1) != 0;
    c->snap = IniInt(c->iniPath, L"window", L"snap", 1) != 0;

    wchar_t buf[512];
    // A missing key means first run; an explicit empty list means the user removed all tickers.
    GetPrivateProfileStringW(L"watch", L"symbols", L"\x01", buf, 512, c->iniPath);
    if (buf[0] != L'\x01') {
        const bool empty = !buf[0];
        c->count = 0;
        wchar_t* ctx = nullptr;
        for (wchar_t* tok = wcstok_s(buf, L",;", &ctx); tok && c->count < kMaxInstruments;
             tok = wcstok_s(nullptr, L",;", &ctx)) {
            wchar_t norm[kSymbolCap];
            SymbolNormalize(tok, norm, kSymbolCap);
            if (!SymbolValid(norm)) continue;
            if (c->FindSymbol(norm) >= 0) continue;
            wcsncpy_s(c->symbols[c->count++], norm, _TRUNCATE);
        }
        if (!empty && c->count == 0) DefaultWatchlist(c);
    }

    GetPrivateProfileStringW(L"watch", L"colors", L"", buf, 512, c->iniPath);
    if (buf[0]) {
        int i = 0;
        wchar_t* ctx = nullptr;
        for (wchar_t* tok = wcstok_s(buf, L",;", &ctx); tok && i < c->count;
             tok = wcstok_s(nullptr, L",;", &ctx), i++) {
            c->colors[i] = ParseColor(tok, kLineColors[i]);
        }
    }

    int years = IniInt(c->iniPath, L"season", L"years", 1);
    c->seasonYears = years == 4 ? 4 : 1;
    c->seasonPlaced = IniInt(c->iniPath, L"season", L"placed", 0) != 0;
    auto loadSelection = [&](const wchar_t* section, const wchar_t* key, wchar_t* selected) {
        GetPrivateProfileStringW(section, key, L"", buf, _countof(buf), c->iniPath);
        SymbolNormalize(buf, selected, kSymbolCap);
        if (c->FindSymbol(selected) < 0) selected[0] = 0;
    };
    loadSelection(L"season", L"symbol", c->seasonSymbol);
    loadSelection(L"move", L"symbol", c->moveSymbol);
    loadSelection(L"watch", L"primary", c->primary);
}

static void IniWrite(const wchar_t* path, const wchar_t* sec, const wchar_t* key, const wchar_t* val) {
    WritePrivateProfileStringW(sec, key, val, path);
}

void ConfigSave(const Config* c) {
    if (!*c->iniPath) return;
    wchar_t buf[64];
    swprintf_s(buf, L"%d", c->x); IniWrite(c->iniPath, L"window", L"x", buf);
    swprintf_s(buf, L"%d", c->y); IniWrite(c->iniPath, L"window", L"y", buf);
    swprintf_s(buf, L"%d", c->w); IniWrite(c->iniPath, L"window", L"w", buf);
    swprintf_s(buf, L"%d", c->h); IniWrite(c->iniPath, L"window", L"h", buf);
    IniWrite(c->iniPath, L"window", L"topmost", c->topmost ? L"1" : L"0");
    IniWrite(c->iniPath, L"window", L"snap", c->snap ? L"1" : L"0");

    wchar_t list[512]{};
    for (int i = 0; i < c->count; i++) {
        if (i) wcscat_s(list, L",");
        wcscat_s(list, c->symbols[i]);
    }
    IniWrite(c->iniPath, L"watch", L"symbols", list);
    IniWrite(c->iniPath, L"watch", L"primary", c->primary);
    IniWrite(c->iniPath, L"season", L"symbol", c->seasonSymbol);
    IniWrite(c->iniPath, L"move", L"symbol", c->moveSymbol);
    swprintf_s(buf, L"%d", c->seasonYears == 4 ? 4 : 1);
    IniWrite(c->iniPath, L"season", L"years", buf);
    IniWrite(c->iniPath, L"season", L"placed", c->seasonPlaced ? L"1" : L"0");

    wchar_t cols[256]{};
    for (int i = 0; i < c->count; i++) {
        wchar_t one[16];
        swprintf_s(one, L"%s%02X%02X%02X", i ? L"," : L"",
                   GetRValue(c->colors[i]), GetGValue(c->colors[i]), GetBValue(c->colors[i]));
        wcscat_s(cols, one);
    }
    IniWrite(c->iniPath, L"watch", L"colors", cols);
}

bool AutostartIsEnabled() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    wchar_t val[MAX_PATH * 2];
    DWORD type = 0, size = sizeof(val);
    LONG rc = RegQueryValueExW(key, kRunValue, NULL, &type, (LPBYTE)val, &size);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ);
}

bool AutostartSet(bool enable) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return false;
    LONG rc;
    if (enable) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
        if (!n || n >= MAX_PATH) {
            RegCloseKey(key);
            return false;
        }
        wchar_t quoted[MAX_PATH + 4];
        swprintf_s(quoted, L"\"%s\"", path);
        rc = RegSetValueExW(key, kRunValue, 0, REG_SZ, (const BYTE*)quoted,
                            (DWORD)((wcslen(quoted) + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, kRunValue);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}
