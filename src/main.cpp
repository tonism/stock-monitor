#include "common.h"
#include "config.h"
#include "quotes.h"
#include "refresh.h"
#include "render.h"
#include "snap.h"
#include "symbols.h"
#include "trayicon.h"

#ifdef STOCK_MONITOR_SELFTEST
int RunSelfTest();
#endif

struct App {
    HWND hwnd;
    HWND addWnd;
    HWND addEdit;
    HWND addSwatch;
    COLORREF addColor;
    int editIndex;
    int pressLabel;
    bool pressLong;
    Config cfg;
    QuoteCache cache;
    RenderState render;
    HICON trayIcon;
    UINT dpi;
    UINT taskbarCreated;
    bool trayAdded;
    int minW;
    int minH;
    SnapTargets snapTargets;
    DWORD trayPx[kTrayMaxSize * kTrayMaxSize];
    int traySize;
    wchar_t lastTip[128];
    float trayChange;
    bool trayHas;
};

static App g;
static QuoteRefresh gRefresh;

static int64_t UnixNow() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (int64_t)(u.QuadPart / 10000000ULL - 11644473600ULL);
}

static void ApplyLayered(HWND hwnd) {
    LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    ex |= WS_EX_LAYERED;
    ex &= ~WS_EX_TOOLWINDOW;
    ex &= ~WS_EX_TRANSPARENT;
    if (g.cfg.topmost) ex |= WS_EX_TOPMOST;
    else ex &= ~WS_EX_TOPMOST;
    SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
    SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
}

static void ApplyTopmost(HWND hwnd) {
    SetWindowPos(hwnd, g.cfg.topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void SaveSoon() {
    SetTimer(g.hwnd, kTimerSave, 400, NULL);
}

static void CaptureRect() {
    // A minimized window reports the offscreen icon coordinates, not its restore bounds.
    RECT r{};
    if (!g.hwnd || IsIconic(g.hwnd) || IsZoomed(g.hwnd) ||
        !GetWindowRect(g.hwnd, &r) || IsRectEmpty(&r)) return;
    g.cfg.hasPos = true;
    g.cfg.x = r.left;
    g.cfg.y = r.top;
    g.cfg.w = r.right - r.left;
    g.cfg.h = r.bottom - r.top;
}

static void ComputeTray(float* change, bool* has, wchar_t* tip, int tipCap) {
    *has = false;
    *change = 0;
    if (g.cfg.primary[0]) {
        for (int i = 0; i < g.cache.count; i++) {
            const QuoteSeries& s = g.cache.series[i];
            if (_wcsicmp(s.symbol, g.cfg.primary)) continue;
            if (s.ok && s.hasChange) {
                *has = true;
                *change = s.changePct;
                swprintf_s(tip, tipCap, L"%s %+.2f%%", s.symbol, s.changePct);
                return;
            }
        }
        wcsncpy_s(tip, tipCap, L"stock-monitor", _TRUNCATE);
        return;
    }
    float sum = 0;
    int n = 0;
    for (int i = 0; i < g.cache.count; i++) {
        const QuoteSeries& s = g.cache.series[i];
        if (s.ok && s.hasChange) {
            sum += s.changePct;
            n++;
        }
    }
    if (n > 0) {
        *has = true;
        *change = sum / n;
        swprintf_s(tip, tipCap, L"Watchlist avg %+.2f%%", *change);
    } else {
        wcsncpy_s(tip, tipCap, L"stock-monitor", _TRUNCATE);
    }
}

static void RefreshTray() {
    if (!g.hwnd) return;
    wchar_t tip[128];
    ComputeTray(&g.trayChange, &g.trayHas, tip, 128);
    int size = TrayIconSize();
    static DWORD px[kTrayMaxSize * kTrayMaxSize];
    TrayDrawPixels(size, g.trayHas, g.trayChange, px);
    bool iconChanged = size != g.traySize || memcmp(px, g.trayPx, (size_t)size * size * sizeof(DWORD)) != 0;
    bool tipChanged = wcscmp(tip, g.lastTip) != 0;
    if (g.trayAdded && !iconChanged && !tipChanged) return;
    HICON icon = g.trayIcon;
    if (iconChanged) {
        HICON next = TrayMakeIcon(size, px);
        if (!next) return;
        if (g.trayIcon) DestroyIcon(g.trayIcon);
        g.trayIcon = next;
        memcpy(g.trayPx, px, (size_t)size * size * sizeof(DWORD));
        g.traySize = size;
        icon = next;
    }
    if (g.trayAdded) g.trayAdded = TrayUpdate(g.hwnd, iconChanged ? icon : nullptr, tip);
    if (!g.trayAdded) g.trayAdded = TrayAdd(g.hwnd, g.trayIcon, tip);
    wcsncpy_s(g.lastTip, tip, _TRUNCATE);
}

static int VisibleHours() {
    RECT cr{};
    if (g.hwnd) GetClientRect(g.hwnd, &cr);
    return PlotHours(cr, g.dpi, g.render.labelColW);
}

static void StartRefresh() {
    if (g.hwnd) gRefresh.Start(g.hwnd, g.cache, VisibleHours(), UnixNow());
}

static void SyncMinSize();

static void WatchlistChanged(bool fetch) {
    g.cache.Sync(g.cfg.symbols, g.cfg.count);
    g.render.hoverHitCount = 0;
    ConfigSave(&g.cfg);
    RefreshTray();
    SyncMinSize();
    InvalidateRect(g.hwnd, NULL, FALSE);
    if (fetch) StartRefresh();
}

static void RaiseHud() {
    if (IsIconic(g.hwnd)) ShowWindow(g.hwnd, SW_RESTORE);
    else ShowWindow(g.hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(g.hwnd, g.cfg.topmost ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void ResetPosition() {
    RECT r;
    ConfigDefaultRect(&r, g.dpi);
    SetWindowPos(g.hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    CaptureRect();
    SaveSoon();
}

static void ToggleTopmost() {
    g.cfg.topmost = !g.cfg.topmost;
    g.render.topmost = g.cfg.topmost;
    ApplyTopmost(g.hwnd);
    SaveSoon();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void ToggleSnap() {
    g.cfg.snap = !g.cfg.snap;
    g.render.snap = g.cfg.snap;
    if (!g.cfg.snap) g.render.snapGuide = 0;
    SaveSoon();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void ApplySnap(RECT& bounds, UINT edge) {
    if (!g.cfg.snap) return;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR monitor = MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST);
    const RECT* work = GetMonitorInfoW(monitor, &mi) ? &mi.rcWork : nullptr;
    int guides = g.snapTargets.Adjust(bounds, edge, g.minW, g.minH, g.dpi, work);
    if (guides != g.render.snapGuide) {
        g.render.snapGuide = guides;
        InvalidateRect(g.hwnd, NULL, FALSE);
    }
}

static void CloseAdd() {
    if (g.addWnd) DestroyWindow(g.addWnd);
    g.addWnd = nullptr;
    g.addEdit = nullptr;
    g.addSwatch = nullptr;
    g.editIndex = -1;
}

static void PickAddColor() {
    static COLORREF custom[16]{};
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g.addWnd ? g.addWnd : g.hwnd;
    cc.rgbResult = g.addColor;
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        g.addColor = cc.rgbResult;
        if (g.addSwatch) InvalidateRect(g.addSwatch, NULL, TRUE);
    }
}

static void CommitAdd() {
    if (!g.addEdit) return;
    wchar_t raw[64]{}, norm[kSymbolCap];
    SendMessageW(g.addEdit, WM_GETTEXT, 64, (LPARAM)raw);
    SymbolNormalize(raw, norm, kSymbolCap);
    int edit = g.editIndex;
    COLORREF color = g.addColor;
    CloseAdd();
    if (!SymbolValid(norm)) return;
    bool needsFetch = true;
    if (edit >= 0) {
        if (edit >= g.cfg.count) return;
        for (int i = 0; i < g.cfg.count; i++) {
            if (i != edit && !_wcsicmp(g.cfg.symbols[i], norm)) return;
        }
        needsFetch = _wcsicmp(g.cfg.symbols[edit], norm) != 0;
        if (g.cfg.primary[0] && !_wcsicmp(g.cfg.primary, g.cfg.symbols[edit]))
            wcsncpy_s(g.cfg.primary, norm, _TRUNCATE);
        wcsncpy_s(g.cfg.symbols[edit], norm, _TRUNCATE);
        g.cfg.colors[edit] = color;
    } else {
        if (g.cfg.count >= kMaxInstruments) return;
        for (int i = 0; i < g.cfg.count; i++)
            if (!_wcsicmp(g.cfg.symbols[i], norm)) return;
        wcsncpy_s(g.cfg.symbols[g.cfg.count], norm, _TRUNCATE);
        g.cfg.colors[g.cfg.count] = color;
        g.cfg.count++;
    }
    WatchlistChanged(needsFetch);
}

static LRESULT CALLBACK SwatchProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH br = CreateSolidBrush(g.addColor);
        FillRect(hdc, &rc, br);
        DeleteObject(br);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(80, 80, 80));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        PickAddColor();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK AddProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_COMMAND && HIWORD(wParam) == EN_CHANGE) return 0;
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) { CloseAdd(); return 0; }
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) { CommitAdd(); return 0; }
    if (msg == WM_CLOSE) { CloseAdd(); return 0; }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static WNDPROC gEditPrev;

static LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) { CommitAdd(); return 0; }
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) { CloseAdd(); return 0; }
    if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) return 0;
    return CallWindowProcW(gEditPrev, hwnd, msg, wParam, lParam);
}

static void OpenInstrumentEditor(int index) {
    if (index < 0 && g.cfg.count >= kMaxInstruments) return;
    if (g.addWnd) {
        SetForegroundWindow(g.addWnd);
        return;
    }
    g.editIndex = index;
    if (index >= 0 && index < g.cfg.count) {
        g.addColor = g.cfg.colors[index];
    } else {
        g.addColor = kLineColors[g.cfg.count < kMaxInstruments ? g.cfg.count : 0];
    }
    RECT wr;
    GetWindowRect(g.hwnd, &wr);
    int w = DpiScale(210, g.dpi);
    int h = DpiScale(28, g.dpi);
    int sw = DpiScale(20, g.dpi);
    int x = wr.left;
    int y = wr.top - h - 4;
    if (y < 0) y = wr.bottom + 4;
    g.addWnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kAddClass,
                               index >= 0 ? L"Edit" : L"Add",
                               WS_POPUP | WS_BORDER, x, y, w, h,
                               g.hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!g.addWnd) return;
    g.addSwatch = CreateWindowExW(0, L"StockMonitorSwatch", L"", WS_CHILD | WS_VISIBLE,
                                  4, 4, sw, h - 8, g.addWnd, NULL, GetModuleHandleW(NULL), NULL);
    g.addEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                8 + sw, 4, w - sw - 14, h - 8, g.addWnd, NULL, GetModuleHandleW(NULL), NULL);
    SendMessageW(g.addEdit, WM_SETFONT, (WPARAM)g.render.fontName, TRUE);
    if (index >= 0 && index < g.cfg.count)
        SendMessageW(g.addEdit, WM_SETTEXT, 0, (LPARAM)g.cfg.symbols[index]);
    gEditPrev = (WNDPROC)SetWindowLongPtrW(g.addEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    ShowWindow(g.addWnd, SW_SHOW);
    SetForegroundWindow(g.addWnd);
    SetFocus(g.addEdit);
    SendMessageW(g.addEdit, EM_SETSEL, 0, -1);
}

static void OpenAdd() {
    OpenInstrumentEditor(-1);
}

static void TogglePrimary(int index) {
    if (index < 0 || index >= g.cfg.count) return;
    if (g.cfg.primary[0] && !_wcsicmp(g.cfg.primary, g.cfg.symbols[index]))
        g.cfg.primary[0] = 0;
    else
        wcsncpy_s(g.cfg.primary, g.cfg.symbols[index], _TRUNCATE);
    ConfigSave(&g.cfg);
    RefreshTray();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void RemoveInstrument(int index) {
    if (index < 0 || index >= g.cfg.count) return;
    if (g.editIndex == index) CloseAdd();
    else if (g.editIndex > index) --g.editIndex;
    if (g.cfg.primary[0] && !_wcsicmp(g.cfg.primary, g.cfg.symbols[index]))
        g.cfg.primary[0] = 0;
    for (int i = index; i < g.cfg.count - 1; i++) {
        wcscpy_s(g.cfg.symbols[i], g.cfg.symbols[i + 1]);
        g.cfg.colors[i] = g.cfg.colors[i + 1];
    }
    g.cfg.count--;
    WatchlistChanged(false);
}

static LRESULT HitTest(HWND hwnd, int x, int y) {
    RECT wr;
    GetWindowRect(hwnd, &wr);
    POINT pt{x, y};
    ScreenToClient(hwnd, &pt);
    RECT cr;
    GetClientRect(hwnd, &cr);
    if (HitButton(g.render, cr.right, cr.bottom, pt.x, pt.y) != BTN_NONE) return HTCLIENT;
    if (HitLabel(g.render, pt.x, pt.y) >= 0) return HTCLIENT;
    int border = DpiScale(6, g.dpi);
    bool left = x < wr.left + border;
    bool right = x >= wr.right - border;
    bool top = y < wr.top + border;
    bool bottom = y >= wr.bottom - border;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;
    return HTCLIENT;
}

static void SyncMinSize() {
    int nextW = MinClientWidth(g.dpi, g.render.labelColW);
    int nextH = MinClientHeight(g.render, &g.cache, g.cfg.primary);
    if (nextW < 1) nextW = 1;
    if (nextH < 1) nextH = 1;
    g.minW = nextW;
    g.minH = nextH;
    if (!g.hwnd) return;
    RECT cr;
    GetClientRect(g.hwnd, &cr);
    if (cr.right >= g.minW && cr.bottom >= g.minH) return;
    RECT wr;
    GetWindowRect(g.hwnd, &wr);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    if (cr.right < g.minW) w += g.minW - cr.right;
    if (cr.bottom < g.minH) h += g.minH - cr.bottom;
    SetWindowPos(g.hwnd, NULL, wr.left, wr.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT cr;
    GetClientRect(hwnd, &cr);
    ChartModel model{};
    model.cache = &g.cache;
    model.colors = g.cfg.colors;
    model.primary = g.cfg.primary;
    model.now = UnixNow();
    if (hdc && g.render.dpi) RenderPaint(g.render, hdc, cr, model);
    EndPaint(hwnd, &ps);
    SyncMinSize();
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g.taskbarCreated && g.taskbarCreated) {
        g.trayAdded = false;
        RefreshTray();
        return 0;
    }
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wParam) {
            if (IsZoomed(hwnd)) {
                NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lParam;
                MONITORINFO mi;
                memset(&mi, 0, sizeof(mi));
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi))
                    p->rgrc[0] = mi.rcWork;
            }
            return 0;
        }
        break;
    case WM_NCACTIVATE:
        return TRUE;
    case WM_NCPAINT:
        return 0;
    case WM_NCHITTEST:
        return HitTest(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
    case WM_GETMINMAXINFO: {
        DefWindowProcW(hwnd, msg, wParam, lParam);
        MINMAXINFO* mm = (MINMAXINFO*)lParam;
        mm->ptMinTrackSize.x = g.minW > 0 ? g.minW : MinClientWidth(g.dpi, g.render.labelColW);
        mm->ptMinTrackSize.y = g.minH > 0 ? g.minH : HeadingHeight(g.dpi);
        return 0;
    }
    case WM_DPICHANGED: {
        g.dpi = HIWORD(wParam);
        RenderSetDpi(&g.render, g.dpi);
        g.minW = MinClientWidth(g.dpi, g.render.labelColW);
        g.minH = MinClientHeight(g.render, &g.cache, g.cfg.primary);
        RECT* rec = (RECT*)lParam;
        int h = rec->bottom - rec->top;
        if (h < g.minH) h = g.minH;
        SetWindowPos(hwnd, NULL, rec->left, rec->top, rec->right - rec->left, h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        if (g.cfg.snap) g.snapTargets.Capture();
        return 0;
    case WM_MOVING: {
        ApplySnap(*reinterpret_cast<RECT*>(lParam), 0);
        return TRUE;
    }
    case WM_SIZING: {
        RECT* r = (RECT*)lParam;
        ApplySnap(*r, static_cast<UINT>(wParam));
        if (r->right - r->left < g.minW) {
            if (wParam == WMSZ_LEFT || wParam == WMSZ_TOPLEFT || wParam == WMSZ_BOTTOMLEFT)
                r->left = r->right - g.minW;
            else
                r->right = r->left + g.minW;
        }
        if (r->bottom - r->top < g.minH) {
            if (wParam == WMSZ_TOP || wParam == WMSZ_TOPLEFT || wParam == WMSZ_TOPRIGHT)
                r->top = r->bottom - g.minH;
            else
                r->bottom = r->top + g.minH;
        }
        return TRUE;
    }
    case WM_WINDOWPOSCHANGING: {
        WINDOWPOS* wp = (WINDOWPOS*)lParam;
        if (!(wp->flags & SWP_NOSIZE)) {
            if (wp->cx < g.minW) wp->cx = g.minW;
            if (g.minH > 0 && wp->cy < g.minH) wp->cy = g.minH;
        }
        break;
    }
    case WM_EXITSIZEMOVE:
        g.render.snapGuide = 0;
        CaptureRect();
        SaveSoon();
        InvalidateRect(hwnd, NULL, FALSE);
        StartRefresh();
        return 0;
    case WM_TIMER:
        if (wParam == kTimerRefresh) StartRefresh();
        else if (wParam == kTimerSave) {
            KillTimer(hwnd, kTimerSave);
            CaptureRect();
            ConfigSave(&g.cfg);
        } else if (wParam == kTimerLongPress) {
            KillTimer(hwnd, kTimerLongPress);
            if (g.pressLabel >= 0) {
                g.pressLong = true;
                if (GetCapture() == hwnd) ReleaseCapture();
                OpenInstrumentEditor(g.pressLabel);
            }
        }
        return 0;
    case kFetchMsg:
        if (gRefresh.Apply(hwnd, g.cache, VisibleHours(), UnixNow())) {
            RefreshTray();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_NCMOUSEMOVE:
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
        if (!g.render.hoverWindow) {
            g.render.hoverWindow = true;
        }
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (msg == WM_NCMOUSEMOVE) ScreenToClient(hwnd, &pt);
        RECT cr; GetClientRect(hwnd, &cr);
        HudButton b = HitButton(g.render, cr.right, cr.bottom, pt.x, pt.y);
        int lab = HitLabel(g.render, pt.x, pt.y);
        int hits[kMaxHoverHits];
        int hitCount = HitBlocks(g.render, pt.x, pt.y, hits, kMaxHoverHits);
        g.render.hoverX = pt.x;
        g.render.hoverY = pt.y;
        bool hitsChanged = hitCount != g.render.hoverHitCount;
        if (!hitsChanged) {
            for (int i = 0; i < hitCount; i++)
                if (hits[i] != g.render.hoverHits[i]) hitsChanged = true;
        }
        if (b != g.render.hoverBtn || lab != g.render.hoverLabel || hitsChanged) {
            g.render.hoverBtn = b;
            g.render.hoverLabel = lab;
            g.render.hoverHitCount = hitCount;
            for (int i = 0; i < hitCount; i++) g.render.hoverHits[i] = hits[i];
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (hitCount > 0) {
            InvalidateRect(hwnd, NULL, FALSE);
        }
        if (msg == WM_NCMOUSEMOVE) break;
        return 0;
    }
    case WM_NCMOUSELEAVE:
    case WM_MOUSELEAVE: {
        POINT sp{};
        GetCursorPos(&sp);
        RECT wr{};
        GetWindowRect(hwnd, &wr);
        if (PtInRect(&wr, sp)) return 0;
        g.render.hoverWindow = false;
        g.render.hoverBtn = BTN_NONE;
        g.render.hoverLabel = -1;
        g.render.hoverHitCount = 0;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE && g.addWnd) {
            CloseAdd();
            return 0;
        }
        break;
    case WM_LBUTTONDOWN: {
        RECT cr; GetClientRect(hwnd, &cr);
        int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        if (HitButton(g.render, cr.right, cr.bottom, x, y) != BTN_NONE) return 0;
        int lab = HitLabel(g.render, x, y);
        if (lab >= 0) {
            g.pressLabel = lab;
            g.pressLong = false;
            SetCapture(hwnd);
            SetTimer(hwnd, kTimerLongPress, 500, NULL);
            return 0;
        }
        if (HitButton(g.render, cr.right, cr.bottom, x, y) == BTN_NONE) {
            POINT sp{};
            GetCursorPos(&sp);
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(sp.x, sp.y));
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        RECT cr; GetClientRect(hwnd, &cr);
        int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        KillTimer(hwnd, kTimerLongPress);
        if (GetCapture() == hwnd) ReleaseCapture();
        if (g.pressLong) {
            g.pressLong = false;
            g.pressLabel = -1;
            return 0;
        }
        HudButton b = HitButton(g.render, cr.right, cr.bottom, x, y);
        if (b == BTN_SNAP) ToggleSnap();
        else if (b == BTN_PIN) ToggleTopmost();
        else if (b == BTN_MIN) ShowWindow(hwnd, SW_MINIMIZE);
        else if (b == BTN_CLOSE) DestroyWindow(hwnd);
        else if (b == BTN_ADD) {
            if (g.addWnd) CloseAdd();
            else OpenAdd();
        }
        else {
            int lab = HitLabel(g.render, x, y);
            if (lab >= 0) TogglePrimary(lab);
        }
        g.pressLabel = -1;
        return 0;
    }
    case WM_RBUTTONUP: {
        int lab = HitLabel(g.render, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (lab >= 0) RemoveInstrument(lab);
        return 0;
    }
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case kTrayMsg:
        if (lParam == WM_LBUTTONUP) RaiseHud();
        else if (lParam == WM_RBUTTONUP)
            TrayShowMenu(hwnd, IsWindowVisible(hwnd) != FALSE, g.cfg.topmost);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_SHOWHIDE:
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            else RaiseHud();
            break;
        case IDM_TOPMOST: ToggleTopmost(); break;
        case IDM_RESETPOS: ResetPosition(); break;
        case IDM_QUIT: DestroyWindow(hwnd); break;
        }
        return 0;
    case WM_DESTROY:
        gRefresh.Stop();
        KillTimer(hwnd, kTimerRefresh);
        CloseAdd();
        CaptureRect();
        ConfigSave(&g.cfg);
        if (g.trayAdded) TrayRemove(hwnd);
        if (g.trayIcon) DestroyIcon(g.trayIcon);
        RenderShutdown(&g.render);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
#ifdef STOCK_MONITOR_SELFTEST
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 2 && !_wcsicmp(argv[1], L"--self-test")) {
        int rc = RunSelfTest();
        LocalFree(argv);
        return rc;
    }
    if (argv) LocalFree(argv);
#endif

    HANDLE mutex = CreateMutexW(NULL, FALSE, kMutexName);
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kWndClass, L"stock-monitor");
        if (existing) {
            ShowWindow(existing, SW_SHOWNOACTIVATE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    ConfigLoad(&g.cfg);
    g.cache.Sync(g.cfg.symbols, g.cfg.count);
    g.dpi = GetDpiForSystem();
    g.minW = MinClientWidth(g.dpi, 0);
    g.minH = HeadingHeight(g.dpi);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    // Resource 1 in stock-monitor.rc. Load exact sizes so Windows does not rescale one image.
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetricsForDpi(SM_CXICON, g.dpi),
                                 GetSystemMetricsForDpi(SM_CYICON, g.dpi), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                   GetSystemMetricsForDpi(SM_CXSMICON, g.dpi),
                                   GetSystemMetricsForDpi(SM_CYSMICON, g.dpi), LR_DEFAULTCOLOR);
    wc.lpszClassName = kWndClass;
    if (!RegisterClassExW(&wc)) {
        CloseHandle(mutex);
        return 1;
    }
    WNDCLASSEXW ac{};
    ac.cbSize = sizeof(ac);
    ac.lpfnWndProc = AddProc;
    ac.hInstance = inst;
    ac.hCursor = LoadCursor(NULL, IDC_ARROW);
    ac.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    ac.lpszClassName = kAddClass;
    RegisterClassExW(&ac);
    WNDCLASSEXW sc{};
    sc.cbSize = sizeof(sc);
    sc.lpfnWndProc = SwatchProc;
    sc.hInstance = inst;
    sc.hCursor = LoadCursor(NULL, IDC_HAND);
    sc.lpszClassName = L"StockMonitorSwatch";
    RegisterClassExW(&sc);
    g.editIndex = -1;
    g.pressLabel = -1;

    RECT r;
    if (g.cfg.hasPos) {
        r.left = g.cfg.x; r.top = g.cfg.y;
        r.right = r.left + g.cfg.w; r.bottom = r.top + g.cfg.h;
        ConfigClampRect(&r);
    } else {
        ConfigDefaultRect(&r, g.dpi);
    }

    DWORD style = WS_OVERLAPPEDWINDOW | WS_MINIMIZEBOX;
    DWORD ex = WS_EX_LAYERED | (g.cfg.topmost ? WS_EX_TOPMOST : 0);
    g.hwnd = CreateWindowExW(ex, kWndClass, L"stock-monitor", style,
                             r.left, r.top, r.right - r.left, r.bottom - r.top,
                             NULL, NULL, inst, NULL);
    if (!g.hwnd) {
        CloseHandle(mutex);
        return 1;
    }
    SetWindowPos(g.hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    g.dpi = GetDpiForWindow(g.hwnd);
    RenderInit(&g.render, g.dpi);
    g.minW = MinClientWidth(g.dpi, g.render.labelColW);
    g.minH = MinClientHeight(g.render, &g.cache, g.cfg.primary);
    if (!g.cfg.hasPos) {
        ConfigDefaultRect(&r, g.dpi);
        SetWindowPos(g.hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        GetWindowRect(g.hwnd, &r);
        int h = r.bottom - r.top;
        if (h < g.minH) h = g.minH;
        SetWindowPos(g.hwnd, NULL, r.left, r.top, r.right - r.left, h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    g.render.topmost = g.cfg.topmost;
    g.render.snap = g.cfg.snap;
    ApplyLayered(g.hwnd);
    ApplyTopmost(g.hwnd);

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    // Rounded corners make Windows fade this HUD when the other monitor sits above it.
    int corner = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(g.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    COLORREF border = kBorder;
    DwmSetWindowAttribute(g.hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));

    g.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    CaptureRect();
    RefreshTray();
    StartRefresh();
    ShowWindow(g.hwnd, SW_SHOWNOACTIVATE);
    if (!SetTimer(g.hwnd, kTimerRefresh, kRefreshMs, NULL)) {
        DestroyWindow(g.hwnd);
        CloseHandle(mutex);
        return 1;
    }

    MSG msg{};
    BOOL result;
    while ((result = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CloseHandle(mutex);
    return result == -1 ? 1 : (int)msg.wParam;
}
