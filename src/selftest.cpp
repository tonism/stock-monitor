#include "common.h"
#include "config.h"
#include "quotes.h"
#include "render.h"
#include "snap.h"
#include "symbols.h"
#include "sessions.h"
#include "season.h"
#include "move.h"
#include "reward.h"
#include "trayicon.h"
#include <memory>

static int gFails;

static void Expect(bool cond, const wchar_t* msg) {
    if (cond) return;
    gFails++;
    fwprintf(stderr, L"FAIL %s\n", msg);
}

static void TestControls() {
    RenderState rs{};
    const UINT scales[] = {96, 120, 144, 192};
    const HudButton expected[] = {BTN_PIN, BTN_SNAP, BTN_MIN, BTN_CLOSE};
    for (UINT dpi : scales) {
        rs.dpi = dpi;
        int width = MinClientWidth(dpi, 100);
        RECT buttons = ButtonClusterRect(width, 300, dpi);
        int step = DpiScale(22, dpi);
        int y = buttons.top + step / 2;
        Expect(buttons.left > DpiScale(26, dpi), L"controls clear Add at minimum width");
        for (int i = 0; i < 4; ++i) {
            int x = buttons.left + i * step;
            Expect(HitButton(rs, width, 300, x, y) == expected[i] &&
                   HitButton(rs, width, 300, x + step - 1, y) == expected[i],
                   L"Pin, Snap, Minimize, Close hit zones");
        }
        Expect(HitButton(rs, width, 300, buttons.right, y) == BTN_NONE, L"button boundary");
        Expect(HeadingHeight(dpi) == buttons.bottom + buttons.top,
               L"empty heading keeps equal space above and below the buttons");
        RECT add{DpiScale(4, dpi), DpiScale(4, dpi),
                 DpiScale(4, dpi) + step, DpiScale(4, dpi) + step};
        RECT addBg = ButtonBackgroundRect(add, dpi);
        Expect(addBg.left >= add.left && addBg.top >= add.top &&
               addBg.right <= add.right && addBg.bottom <= add.bottom &&
               addBg.right - addBg.left == addBg.bottom - addBg.top,
               L"Add background stays inside the button");
        RECT prev{};
        for (int i = 0; i < 4; ++i) {
            RECT cell{buttons.left + i * step, buttons.top,
                      buttons.left + (i + 1) * step, buttons.bottom};
            RECT bg = ButtonBackgroundRect(cell, dpi);
            Expect(bg.left >= cell.left && bg.top >= cell.top &&
                   bg.right <= cell.right && bg.bottom <= cell.bottom &&
                   bg.right - bg.left == addBg.right - addBg.left &&
                   bg.bottom - bg.top == addBg.bottom - addBg.top,
                   L"window button backgrounds match Add and stay inside");
            if (i > 0)
                Expect(bg.left > prev.right, L"button backgrounds do not overlap");
            prev = bg;
        }
        Expect(addBg.right < buttons.left, L"Add background stays clear of the window buttons");
    }

    RenderState fonts{};
    RenderInit(&fonts, 96);
    auto cache = std::make_unique<QuoteCache>();
    Expect(MinClientHeight(fonts, cache.get(), L"") == HeadingHeight(96),
           L"empty watchlist minimum is the heading line");
    cache->count = 2;
    wcscpy_s(cache->series[0].symbol, L"BTC-USD");
    wcscpy_s(cache->series[1].symbol, L"MSTR");
    int stacked = DpiScale(2, 96) + fonts.labelH + fonts.labelBoldH + DpiScale(2, 96);
    if (stacked < HeadingHeight(96)) stacked = HeadingHeight(96);
    int panelMin = MovePanelHeight(96, fonts.labelH) + kRewardLines * fonts.labelH +
                   SeasonPanelMinHeight(96);
    int twoMin = stacked > panelMin ? stacked : panelMin;
    Expect(MinClientHeight(fonts, cache.get(), L"MSTR") == twoMin,
           L"minimum height fits both the label stack and dashboard");

    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    int paintW = 320;
    int paintH = HeadingHeight(96);
    HBITMAP bmp = CreateCompatibleBitmap(screen, 1200, 800);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    RECT client{0, 0, paintW, paintH};
    ChartModel model{};
    RECT buttons = ButtonClusterRect(paintW, paintH, 96);
    int minX = buttons.left + 2 * 22 + 11;
    int minY = buttons.top + 14;
    fonts.hoverWindow = false;
    fonts.hoverBtn = BTN_NONE;
    RenderPaint(fonts, dc, client, model);
    COLORREF idle = GetPixel(dc, minX, minY);
    fonts.hoverWindow = true;
    RenderPaint(fonts, dc, client, model);
    COLORREF hovered = GetPixel(dc, minX, minY);
    Expect(idle == hovered && idle != kText, L"window hover keeps button colour unchanged");
    Expect(GetPixel(dc, 0, 0) == kBorder && GetPixel(dc, paintW / 2, 0) == kBorder &&
           GetPixel(dc, 0, paintH / 2) == kBorder && GetPixel(dc, paintW - 1, paintH / 2) == kBorder &&
           GetPixel(dc, paintW / 2, paintH - 1) == kBorder && GetPixel(dc, 1, 1) == kBg,
           L"window edge is a 1px dark gray border");
    for (int i = 0; i < 2; ++i) {
        QuoteSeries& series = cache->series[i];
        series.ok = true;
        series.market = kMarketSession;
        series.prevClose = 10;
        series.barCount = 2;
        series.bars[0] = {3600, 10, 20, 10, 15};
        series.lastPrice = i == 0 ? 20.0f : 10.0f;
        series.bars[1] = {7200, 15, 20, 10, series.lastPrice};
    }
    model.cache = cache.get();
    model.now = 7200;
    model.moveSymbol = cache->series[0].symbol;
    model.seasonSymbol = cache->series[1].symbol;
    SeasonView season{};
    SeasonBuild(cache->series[1], 1, model.now, &season);
    model.seasonView = &season;
    RewardBook book{};
    for (auto& q : book.quotes) q.ok = true;
    book.quotes[Gold].week = 3;
    RewardView reward = RewardBuild(book);
    model.reward = &reward;
    for (UINT dpi : scales) {
        RenderSetDpi(&fonts, dpi);
        client = {0, 0, 1000, MinClientHeight(fonts, cache.get(), L"")};
        RenderPaint(fonts, dc, client, model);
        RECT symbol = fonts.seasonSymbolRc, years = fonts.seasonYearsRc;
        Expect(!IsRectEmpty(&symbol) && !IsRectEmpty(&years) &&
               HitSeason(fonts, years.left, years.top) == 2 &&
               HitMove(fonts, fonts.moveSymbolRc.left, fonts.moveSymbolRc.top),
               L"dashboard controls fit at minimum height");
        Expect(fonts.labels[0].rc.top == DpiScale(2, dpi) &&
               fonts.labels[1].rc.bottom == client.bottom - DpiScale(2, dpi),
               L"opposite chart endpoints keep their own labels");
        int x = fonts.moveSymbolRc.left;
        int y = fonts.moveSymbolRc.bottom + 2 * DpiScale(2, dpi) + fonts.labelH;
        int end = client.right - DpiScale(4, dpi) - 1;
        Expect(GetPixel(dc, x, y - 1) == kText && GetPixel(dc, x, y + 3) == kText &&
               GetPixel(dc, end, y + 1) == kLineColors[0] &&
               GetPixel(dc, end, y) == GetPixel(dc, end, y + 2) &&
               GetPixel(dc, end, y) != kLineColors[0] &&
               GetPixel(dc, x + 1, y + 1) != GetPixel(dc, end, y + 1),
               L"five-pixel white reference and faded three-pixel move at any DPI");
        client.bottom += 100;
        RenderPaint(fonts, dc, client, model);
        Expect(EqualRect(&symbol, &fonts.seasonSymbolRc) && EqualRect(&years, &fonts.seasonYearsRc),
               L"seasonal controls stay anchored on vertical resize");
    }
    GdiFlush();
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 12; ++i) RenderPaint(fonts, dc, client, model);
    GdiFlush();
    Expect(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= before,
           L"dashboard repaint releases GDI handles");
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    RenderShutdown(&fonts);
}

static void TestSnap() {
    SnapTargets targets;
    RECT work{-1920, 0, 0, 1040};
    RECT r{-1913, 730, -1513, 1030};
    int guides = targets.Adjust(r, 0, 200, 100, 96, &work);
    Expect(guides == (kGuideLeft | kGuideBottom) && r.left == -1920 && r.bottom == 1040 &&
           r.right - r.left == 400 && r.bottom - r.top == 300, L"desktop corner on secondary screen");

    targets.windows.push_back({0, 0, 891, 408});
    r = {8, 418, 708, 760};
    guides = targets.Adjust(r, 0, 200, 100, 96, nullptr);
    Expect(guides == (kGuideLeft | kGuideTop) && r.left == 0 && r.top == 408,
           L"align adjacent HUDs");
    r = {3000, 418, 3700, 760};
    Expect(targets.Adjust(r, 0, 200, 100, 96, nullptr) == 0 && r.top == 418,
           L"far window does not pull the HUD vertically");
    r = {100, 408, 980, 750};
    Expect(targets.Adjust(r, WMSZ_RIGHT, 200, 100, 96, nullptr) == kGuideRight &&
           r.left == 100 && r.right == 991, L"match width with left edge anchored");
    r = {14, 408, 895, 750};
    Expect(targets.Adjust(r, WMSZ_LEFT, 200, 100, 96, nullptr) == kGuideLeft &&
           r.left == 4 && r.right == 895, L"match width with right edge anchored");
    r = {699, 408, 900, 750};
    Expect(!targets.Adjust(r, WMSZ_RIGHT, 200, 100, 96, nullptr) && r.right == 900,
           L"reject snap below minimum width");
    r = {100, 200, 500, 400};
    Expect(targets.Adjust(r, WMSZ_BOTTOM, 200, 100, 96, nullptr) == kGuideBottom &&
           r.top == 200 && r.bottom == 408, L"resize height snaps to a nearby edge");
}

static void TestSettings() {
    wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{};
    DWORD len = GetTempPathW(MAX_PATH, dir);
    if (!len || len >= MAX_PATH || !GetTempFileNameW(dir, L"stm", 0, path)) {
        Expect(false, L"temporary INI for settings test");
        return;
    }
    Config saved{}, loaded{};
    ConfigLoad(&saved, path);
    Expect(saved.count == 3 && saved.snap && saved.topmost, L"new settings defaults");
    saved.x = -500; saved.y = 50; saved.w = 450; saved.h = 228;
    saved.snap = false;
    saved.colors[0] = RGB(3, 214, 75);
    wcscpy_s(saved.primary, saved.symbols[0]);
    ConfigSave(&saved);
    ConfigLoad(&loaded, path);
    Expect(loaded.hasPos && loaded.x == -500 && loaded.w == 450 &&
           !loaded.snap && loaded.topmost, L"independent toggle and screen settings");
    Expect(loaded.count == 3 && loaded.colors[0] == saved.colors[0] &&
           !wcscmp(loaded.primary, saved.primary), L"watchlist settings round trip");
    saved.seasonYears = 4;
    saved.seasonPlaced = true;
    wcscpy_s(saved.seasonSymbol, saved.symbols[0]);
    ConfigSave(&saved);
    ConfigLoad(&loaded, path);
    Expect(loaded.seasonYears == 4 && loaded.seasonPlaced &&
           !wcscmp(loaded.seasonSymbol, saved.symbols[0]), L"season panel settings round trip");
    wcscpy_s(saved.moveSymbol, saved.symbols[1]);
    ConfigSave(&saved);
    ConfigLoad(&loaded, path);
    Expect(!wcscmp(loaded.moveSymbol, saved.symbols[1]), L"daily move ticker round trip");
    wcscpy_s(loaded.seasonSymbol, loaded.moveSymbol);
    loaded.RetargetSymbol(1, L"NVDA");
    wcscpy_s(loaded.symbols[1], L"NVDA");
    Expect(!wcscmp(loaded.PanelSymbol(loaded.moveSymbol), L"NVDA") &&
           !wcscmp(loaded.PanelSymbol(loaded.seasonSymbol), L"NVDA"), L"both panels follow a rename");
    loaded.RetargetSymbol(1, L"");
    Expect(!loaded.moveSymbol[0] && !loaded.seasonSymbol[0] &&
           !wcscmp(loaded.PanelSymbol(loaded.seasonSymbol), loaded.primary),
           L"removed panel selections fall back to primary");
    saved.count = 0;
    saved.primary[0] = 0;
    ConfigSave(&saved);
    ConfigLoad(&loaded, path);
    Expect(loaded.count == 0 && !loaded.primary[0] && !loaded.snap, L"empty watchlist stays empty");
    DeleteFileW(path);
}

static void TestAutostart() {
    static const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static const wchar_t kRunValue[] = L"stock-monitor";
    wchar_t original[MAX_PATH * 2]{};
    DWORD type = 0, size = sizeof(original);
    bool had = false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        had = RegQueryValueExW(key, kRunValue, NULL, &type, (LPBYTE)original, &size) == ERROR_SUCCESS;
        RegCloseKey(key);
    }
    Expect(AutostartSet(true) && AutostartIsEnabled(), L"Start with Windows writes the Run key");
    Expect(AutostartSet(false) && !AutostartIsEnabled(), L"Start with Windows removes the Run key");
    if (had && RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(key, kRunValue, 0, type, (const BYTE*)original, size);
        RegCloseKey(key);
    }
    Expect(AutostartIsEnabled() == had, L"autostart test restores the previous Run value");
}

static void TestTray() {
    DWORD pixels[kTrayMaxSize * kTrayMaxSize]{};
    DWORD reference[24 * 24]{};
    TrayDrawPixels(24, true, 99.0f, reference);
    TrayDrawPixels(24, true, 99.9f, pixels);
    Expect(!memcmp(reference, pixels, sizeof(reference)), L"no early x2 before 100 percent");
    TrayDrawPixels(24, true, 100.0f, pixels);
    Expect(memcmp(reference, pixels, sizeof(reference)) != 0, L"x2 at 100 percent");
    TrayDrawPixels(24, true, 800.0f, reference);
    TrayDrawPixels(24, true, FLT_MAX, pixels);
    Expect(!memcmp(reference, pixels, sizeof(reference)), L"x9 cap");

    const int sizes[] = {16, 24, 32, kTrayMaxSize};
    const float samples[] = {0.4f, 3.2f, -19.0f, 100.0f, -200.0f};
    for (int size : sizes) {
        for (float pct : samples) {
            TrayDrawPixels(size, true, pct, pixels);
            bool clear = false, visible = false, valid = true;
            for (int i = 0; i < size * size; ++i) {
                DWORD p = pixels[i], a = p >> 24;
                DWORD r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
                if (p == 0) clear = true;
                if (r > a || g > a || b > a) valid = false;
                if (a < 80) continue;
                visible = true;
                if (fabsf(pct) < 1 ? (r != g || g != b) : (pct > 0 ? g <= r : r <= g))
                    valid = false;
            }
            Expect(clear && visible && valid, L"transparent tray with correct color and alpha");
            HICON icon = TrayMakeIcon(size, pixels);
            Expect(icon != nullptr, L"create tray icon");
            if (icon) Expect(DestroyIcon(icon) != FALSE, L"destroy tray icon");
        }
    }
    // Compare identical workloads after Windows has initialized each font and icon size.
    GdiFlush();
    HANDLE process = GetCurrentProcess();
    DWORD before = GetGuiResources(process, GR_GDIOBJECTS);
    DWORD beforeIcons = GetGuiResources(process, GR_USEROBJECTS);
    for (int pass = 0; pass < 3; ++pass) {
        for (int size : sizes) {
            for (float pct : samples) {
                TrayDrawPixels(size, true, pct, pixels);
                HICON icon = TrayMakeIcon(size, pixels);
                if (icon) DestroyIcon(icon);
            }
        }
        GdiFlush();
        DWORD after = GetGuiResources(process, GR_GDIOBJECTS);
        DWORD afterIcons = GetGuiResources(process, GR_USEROBJECTS);
        if (after > before || afterIcons > beforeIcons)
            fwprintf(stderr, L"Tray pass %d: GDI %lu -> %lu, USER %lu -> %lu\n",
                     pass + 1, before, after, beforeIcons, afterIcons);
        Expect(after <= before && afterIcons <= beforeIcons, L"tray redraws release native handles");
    }
}

static void TestQuotes() {
    wchar_t out[kSymbolCap];
    SymbolNormalize(L"btcusd", out, kSymbolCap);
    Expect(!_wcsicmp(out, L"BTC-USD"), L"alias BTCUSD");
    SymbolNormalize(L"xauusd", out, kSymbolCap);
    Expect(!_wcsicmp(out, L"GC=F"), L"alias XAUUSD");
    SymbolNormalize(L"vix", out, kSymbolCap);
    Expect(!_wcsicmp(out, L"^VIX"), L"alias VIX");
    Expect(SymbolValid(L"SPY"), L"valid SPY");
    Expect(!SymbolValid(L"bad ticker"), L"invalid ticker");
    SymbolNormalize(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ", out, kSymbolCap);
    Expect(!SymbolValid(out), L"oversize ticker is not silently truncated");

    const char* spy =
        "{\"chart\":{\"result\":[{\"meta\":{\"symbol\":\"SPY\",\"instrumentType\":\"ETF\","
        "\"exchangeTimezoneName\":\"America/New_York\",\"hasPrePostMarketData\":true,"
        "\"regularMarketPrice\":10.5,\"previousClose\":10.0,\"regularMarketChangePercent\":5.0,"
        "\"currentTradingPeriod\":{\"pre\":{\"start\":100,\"end\":200},"
        "\"regular\":{\"start\":200,\"end\":300},\"post\":{\"start\":300,\"end\":400}},"
        "\"tradingPeriods\":{\"pre\":[[{\"start\":100,\"end\":200}]],"
        "\"regular\":[[{\"start\":200,\"end\":300}]],"
        "\"post\":[[{\"start\":300,\"end\":400}]]}},"
        "\"timestamp\":[150,250,350],"
        "\"indicators\":{\"quote\":[{\"open\":[10,10.2,10.4],\"high\":[10.1,10.3,10.6],"
        "\"low\":[9.9,10.1,10.3],\"close\":[10.0,10.2,10.5]}]}}],\"error\":null}}";
    static QuoteSeries s, c, lon, have, recent, hole;
    s = {};
    c = {};
    lon = {};
    have = {};
    recent = {};
    hole = {};
    Expect(QuotesParseChart(spy, L"SPY", &s), L"parse SPY");
    Expect(s.ok && s.barCount == 3, L"SPY bars");
    Expect(s.market == kMarketSession, L"SPY session market");
    Expect(!_wcsicmp(s.marketId, L"US"), L"SPY US market");
    Expect(s.periodCount >= 3, L"SPY periods");
    Expect(s.hasChange && fabsf(s.changePct - 5.0f) < 0.01f, L"SPY change");

    const char* btc =
        "{\"chart\":{\"result\":[{\"meta\":{\"symbol\":\"BTC-USD\",\"instrumentType\":\"CRYPTOCURRENCY\","
        "\"exchangeTimezoneName\":\"UTC\",\"hasPrePostMarketData\":false,"
        "\"regularMarketPrice\":100.0,\"previousClose\":80.0,\"regularMarketChangePercent\":25.0},"
        "\"timestamp\":[1000,4600],"
        "\"indicators\":{\"quote\":[{\"open\":[90,95],\"high\":[91,101],\"low\":[89,94],"
        "\"close\":[90,100]}]}}],\"error\":null}}";
    Expect(QuotesParseChart(btc, L"BTC-USD", &c), L"parse BTC");
    Expect(c.market == kMarketContinuous, L"BTC continuous");
    Expect(c.periodCount == 0, L"BTC no periods");
    float gapLo = 0, gapHi = 0;
    bool gapOk = false;
    SessionsVisibleRange(&c, 2000, 4000, &gapLo, &gapHi, &gapOk);
    Expect(gapOk && gapLo == 89 && gapHi == 101, L"closed gap keeps the prints on both sides");

    const char* lse =
        "{\"chart\":{\"result\":[{\"meta\":{\"symbol\":\"MST3.L\",\"instrumentType\":\"ETF\","
        "\"exchangeName\":\"LSE\",\"fullExchangeName\":\"LSE\","
        "\"exchangeTimezoneName\":\"Europe/London\",\"hasPrePostMarketData\":false,"
        "\"regularMarketPrice\":0.84,\"previousClose\":0.70,\"regularMarketChangePercent\":20.0,"
        "\"currentTradingPeriod\":{\"pre\":{\"start\":90,\"end\":100},"
        "\"regular\":{\"start\":100,\"end\":200},\"post\":{\"start\":200,\"end\":230}},"
        "\"tradingPeriods\":[[{\"start\":100,\"end\":200}],[{\"start\":300,\"end\":400}]]},"
        "\"timestamp\":[150,250,350],"
        "\"indicators\":{\"quote\":[{\"open\":[0.8,0.8,0.8],\"high\":[0.9,0.9,0.9],"
        "\"low\":[0.7,0.7,0.7],\"close\":[0.8,0.82,0.84]}]}}],\"error\":null}}";
    Expect(QuotesParseChart(lse, L"MST3.L", &lon), L"parse MST3.L");
    Expect(lon.market == kMarketSession, L"MST3.L session market");
    Expect(!_wcsicmp(lon.marketName, L"London"), L"MST3.L London name");
    Expect(lon.periodCount >= 4, L"MST3.L array periods");

    auto cache = std::make_unique<QuoteCache>();
    cache->count = 2;
    cache->series[0] = c;
    cache->series[1] = s;
    MarketGroup groups[4]{};
    int gn = SessionsGroup(cache.get(), groups, 4);
    Expect(gn == 1, L"only US group");
    Expect(groups[0].memberCount == 1, L"US members");

    float low[] = {0, 9}, high[] = {0, 11};
    std::vector<SessionBlock> blocks;
    SessionsBuildBlocks(cache.get(), groups, gn, 240, 260, low, high, blocks);
    Expect(blocks.size() == 1 && blocks[0].start == 200 && blocks[0].end == 300,
           L"partial session tooltip retains actual hours");

    auto batch = std::make_unique<QuoteCache>(*cache);
    cache->series[0] = s;
    cache->series[0].periods[0] = {200, 300, kSessRegular};
    cache->series[0].periodCount = 1;
    gn = SessionsGroup(cache.get(), groups, 4);
    SessionsBuildBlocks(cache.get(), groups, gn, 0, 500, low, high, blocks);
    Expect(blocks.size() == 3 && blocks[0].kind == kSessPre && blocks[2].kind == kSessPost,
           L"first listing cannot hide pre/post sessions or duplicate regular hours");
    cache->series[0] = c;
    const wchar_t changed[][kSymbolCap] = {L"MST3.L", L"BTC-USD"};
    cache->Sync(changed, 2);
    Expect(!cache->series[0].ok && cache->series[1].lastPrice == c.lastPrice,
           L"reorder preserves quotes by symbol");
    Expect(!cache->Merge(*batch) && !cache->series[0].ok, L"edits in flight require follow-up");
    batch->series[1] = lon;
    Expect(cache->Merge(*batch) && cache->series[0].lastPrice == lon.lastPrice,
           L"follow-up matches current watchlist");
    batch->series[1].ok = false;
    Expect(cache->Merge(*batch) && cache->series[0].stale &&
           cache->series[0].lastPrice == lon.lastPrice, L"failed request keeps last good price");
    cache->Sync(changed, 0);
    Expect(cache->Merge(*batch) && !cache->count, L"late response cannot restore removed symbols");

    Expect(QuotesParseChart("{\"chart\":{\"error\": null, \"timestamp\":[1,2 ],"
                            "\"quote\":[{\"close\":[null, 8 ]}]}}", L"A", &s) &&
           s.barCount == 1 && s.bars[0].t == 2 && s.lastPrice == 8, L"whitespace and null prices");
    Expect(!QuotesParseChart("{\"chart\":{\"timestamp\":[1],\"quote\":[{\"close\":[2]}]",
                             L"A", &s), L"reject truncated chart");
    Expect(!QuotesParseChart("{\"chart\":{\"timestamp\":[1,2],\"quote\":[{\"close\":[5]}]}}",
                             L"A", &s), L"reject mismatched timestamps and prices");
    Expect(!QuotesParseChart("{\"chart\":{\"timestamp\":[2,1],\"quote\":[{\"close\":[1,2]}]}}",
                             L"A", &s), L"reject unordered bars");
    Expect(!QuotesParseChart("{\"chart\":{\"timestamp\":[1,2],\"quote\":[{\"close\":[1,2],\"low\":[1]}]}}",
                             L"A", &s), L"reject misaligned optional price arrays");
    const char* afterHours =
        "{\"chart\":{\"instrumentType\":\"EQUITY\",\"hasPrePostMarketData\":true,"
        "\"regularMarketPrice\":100,\"regularMarketTime\":300,\"regularMarketChangePercent\":0,"
        "\"previousClose\":100,\"currentTradingPeriod\":{\"post\":{\"start\":300,\"end\":400}},"
        "\"timestamp\":[250,350],\"quote\":[{\"close\":[100,110]}]}}";
    Expect(QuotesParseChart(afterHours, L"TEST", &s) && s.lastPrice == 110 && s.priceTime == 350 &&
           s.hasChange && fabsf(s.changePct - 10) < 0.01f, L"after-hours quote agrees with line and tray");
    const char* preMarket =
        "{\"chart\":{\"instrumentType\":\"EQUITY\",\"hasPrePostMarketData\":true,"
        "\"regularMarketPrice\":100,\"regularMarketTime\":300,\"previousClose\":75,"
        "\"currentTradingPeriod\":{\"pre\":{\"start\":900,\"end\":1000}},"
        "\"timestamp\":[250,950],\"quote\":[{\"close\":[100,95]}]}}";
    Expect(QuotesParseChart(preMarket, L"TEST", &s) && s.prevClose == 100 && s.lastPrice == 95 &&
           s.hasChange && fabsf(s.changePct + 5) < 0.01f, L"premarket uses the most recent regular close");

    Expect(!wcscmp(QuotesHistoryRange(800), L"3mo"), L"short window uses 3mo");
    Expect(!wcscmp(QuotesHistoryRange(3000), L"6mo"), L"wide window uses 6mo");
    Expect(!wcscmp(QuotesHistoryRange(5000), L"1y"), L"very wide window uses 1y");
    Expect(!wcscmp(QuotesHistoryRange(9000), L"2y"), L"widest window uses 2y");

    have.ok = true;
    have.barCount = 2;
    have.bars[0] = {1000, 1, 1, 1, 1};
    have.bars[1] = {4600, 2, 2, 2, 2};
    have.lastPrice = 2;
    Expect(QuotesNeedsHistory(have, 3, 4600 + 3600), L"history shorter than the window");
    Expect(!QuotesNeedsHistory(have, 1, 4600 + 1800), L"history covers the window");
    wcscpy_s(have.historyRange, L"2y");
    Expect(!QuotesNeedsHistory(have, 9000, 4600 + 3600), L"widest stored range is not fetched again");
    have.historyRange[0] = 0;

    recent.ok = true;
    recent.partial = true;
    recent.barCount = 2;
    recent.bars[0] = {4600, 3, 3, 3, 3};
    recent.bars[1] = {8200, 4, 4, 4, 4};
    recent.lastPrice = 4.5f;
    Expect(QuotesMergeRecent(&have, &recent), L"recent bars overlap stored history");
    Expect(have.barCount == 3 && have.bars[1].close == 3 && have.bars[2].t == 8200 &&
           have.lastPrice == 4.5f, L"recent refresh updates and appends bars");
    recent.bars[1].t = 8250;
    Expect(QuotesMergeRecent(&have, &recent) && have.barCount == 3 && have.bars[2].t == 8250,
           L"provisional timestamps don't accumulate on each poll");
    recent.bars[1].t = 8230;
    Expect(QuotesMergeRecent(&have, &recent) && have.bars[2].t == 8250,
           L"older short responses cannot roll back the chart");
    have.priceTime = 8400;
    recent.bars[1].t = 8250;
    recent.priceTime = 8300;
    recent.lastPrice = 3;
    Expect(QuotesMergeRecent(&have, &recent) && have.lastPrice == 4.5f,
           L"older quote within the same candle cannot roll back the price");

    hole.ok = true;
    hole.partial = true;
    hole.barCount = 1;
    hole.bars[0] = {20000, 5, 5, 5, 5};
    Expect(!QuotesMergeRecent(&have, &hole) && have.barCount == 3 && have.lastPrice == 4.5f &&
           QuotesNeedsHistory(have, 1, 20000), L"gap preserves good history until a full fetch");
    have.historyGap = false;
    have.refreshedAt = 19900;
    Expect(QuotesMergeRecent(&have, &hole) && have.barCount == 4,
           L"normal reopening after a recently observed closure is not a gap");

    cache->count = batch->count = 1;
    cache->series[0] = {};
    batch->series[0] = {};
    wcscpy_s(cache->series[0].symbol, L"BAD");
    wcscpy_s(batch->series[0].symbol, L"BAD");
    Expect(cache->Merge(*batch) && !cache->series[0].ok,
           L"failed first request does not queue another batch");
    Expect(RefreshDue(1000, 0, false, 3600) && !RefreshDue(1299, 1000, false, 3600) &&
           RefreshDue(1300, 1000, false, 3600) && !RefreshDue(4599, 1000, true, 3600) &&
           RefreshDue(4600, 1000, true, 3600) && RefreshDue(900, 1000, true, 3600),
           L"slow feeds back off on failure, respect success interval and recover on clock rollback");
}

static void TestSeason() {
    Expect(SeasonStartYear(2026, 1) == 2026, L"one-year season starts in the same year");
    Expect(SeasonStartYear(2026, 4) == 2024, L"four-year season starts on the 4-year grid");
    Expect(SeasonStartYear(2024, 4) == 2024, L"four-year grid includes the start year");

    QuoteSeries bars{};
    bars.ok = true;
    auto add = [&](int year, int month, int day, float close) {
        Bar& b = bars.bars[bars.barCount++];
        b.t = SeasonUnixUtc(year, month, day);
        b.open = b.high = b.low = b.close = close;
    };
    add(2024, 1, 1, 100);
    add(2024, 2, 29, 900);
    add(2024, 3, 1, 104);
    add(2024, 7, 1, 110);
    add(2025, 1, 1, 120);
    add(2025, 7, 1, 108);
    add(2026, 1, 1, 130);
    add(2026, 3, 1, 143);
    SeasonView view{};
    SeasonBuild(bars, 1, SeasonUnixUtc(2026, 3, 2), &view);
    Expect(view.curveCount == 3 && view.curves[2].current && view.curves[2].startYear == 2026,
           L"one-year overlay keeps the latest seasons");
    Expect(view.curves[0].day[0] == view.curves[1].day[0] && view.curves[0].pct[0] == 0,
           L"seasons share the same day index and start at zero");
    Expect(view.curves[2].pct[view.curves[2].count - 1] > 9.0f,
           L"season percent is measured from that season's first close");
    Expect(view.hasNow && view.nowPct > 9.0f && view.rawHi >= view.nowPct && view.rawLo <= 0.0f,
           L"season view keeps the current percent and the raw high and low");
    Expect(view.curves[0].day[1] == view.curves[2].day[1] && view.rawHi < 11,
           L"leap day is skipped without shifting March or distorting the scale");

    SeasonBuild(bars, 4, SeasonUnixUtc(2026, 3, 2), &view);
    Expect(view.curveCount == 1 && view.curves[0].startYear == 2024 && view.curves[0].current,
           L"four-year overlay groups years on the same grid");
    Expect(view.curves[0].day[view.curves[0].count - 1] > 365,
           L"four-year day index continues into later years");

    RECT client{0, 0, 800, 200};
    int hours = PlotHours(client, 96, 100);
    Expect(hours == 800 - 100 - SeasonPanelWidth(96), L"hourly chart leaves room for the season panel");
    Expect(MinClientWidth(96, 100) >= 24 + 100 + SeasonPanelWidth(96),
           L"minimum width includes the season panel");
    Expect(SeasonPanelMinHeight(96) == 5 * SeasonTextHeight(96),
           L"season panel minimum height is five text rows");
    Expect(SeasonPanelWidth(96) > 5 * 20 + 3 * 4, L"season panel width fits five season names, margins, and percents");

    QuoteSeries many{};
    many.ok = true;
    for (int year = 2004; year <= 2026; year++) {
        Bar& a = many.bars[many.barCount++];
        a.t = SeasonUnixUtc(year, 1, 2);
        a.open = a.high = a.low = a.close = 100.0f + (float)(year - 2004);
        Bar& b = many.bars[many.barCount++];
        b.t = SeasonUnixUtc(year, 7, 1);
        b.open = b.high = b.low = b.close = a.close + 5.0f;
    }
    SeasonBuild(many, 1, SeasonUnixUtc(2026, 8, 1), &view);
    Expect(view.curveCount == 5 && view.curves[0].startYear == 2022 &&
           view.curves[4].startYear == 2026 && view.curves[4].current,
           L"overlay keeps the five newest seasons");
    SeasonBuild(many, 1, SeasonUnixUtc(2026, 1, 1), &view);
    Expect(!view.hasNow && view.curves[4].startYear == 2025 && !view.curves[4].current,
           L"no future data or false current line before the first session");
    SeasonBuild(many, 1, SeasonUnixUtc(2026, 1, 3), &view);
    Expect(view.hasNow && view.nowPct == 0 && view.curves[4].count == 1,
           L"first close starts a new season at zero");
}

static void TestMove() {
    QuoteSeries btc{};
    btc.ok = true;
    btc.market = kMarketContinuous;
    btc.lastPrice = 110;
    btc.barCount = 3;
    btc.bars[0] = {1000, 100, 100, 100, 100};
    btc.bars[1] = {1000 + 86400, 100, 120, 90, 105};
    btc.bars[2] = {1000 + 90000, 105, 112, 104, 110};
    MoveView view{};
    MoveBuild(btc, &view);
    Expect(view.ok && view.hours24 && fabsf(view.ref - 100) < 0.01f && fabsf(view.pct - 10) < 0.01f,
           L"24-hour move uses the price from one day earlier");
    Expect(view.lo <= 90.0f && view.hi >= 120.0f, L"24-hour bar covers the day's range");
    wcscpy_s(btc.marketId, L"CRYPTO");
    btc.hasChange = true;
    btc.changePct = 5;
    btc.stale = true;
    MoveBuild(btc, &view);
    Expect(view.ok && fabsf(view.pct - 5) < 0.01f && fabsf(view.ref - 110 / 1.05f) < 0.01f,
           L"crypto uses the quote's rolling return, even when refresh fails");

    QuoteSeries stock{};
    stock.ok = true;
    stock.market = kMarketSession;
    stock.lastPrice = 105;
    stock.prevClose = 100;
    stock.barCount = 2;
    stock.bars[0] = {SeasonUnixUtc(2026, 3, 2) + 3600, 101, 103, 99, 102};
    stock.bars[1] = {SeasonUnixUtc(2026, 3, 2) + 7200, 102, 106, 101, 105};
    MoveBuild(stock, &view);
    Expect(view.ok && !view.hours24 && fabsf(view.ref - 100) < 0.01f && fabsf(view.change - 5) < 0.01f,
           L"daily move uses the previous close");
    Expect(view.lo <= 99.0f && view.hi >= 106.0f, L"daily bar covers the session range");
    Expect(view.lo <= 100.0f && view.hi >= 100.0f, L"daily bar includes the previous close");

    QuoteSeries overnight{};
    overnight.ok = true;
    overnight.market = kMarketSession;
    overnight.lastPrice = 66;
    overnight.prevClose = 61;
    overnight.barCount = 3;
    overnight.bars[0] = {SeasonUnixUtc(2026, 3, 2) + 20 * 3600, 62, 63, 59, 62};
    overnight.bars[1] = {SeasonUnixUtc(2026, 3, 3) + 1 * 3600, 65, 67, 64, 66};
    overnight.bars[2] = {SeasonUnixUtc(2026, 3, 3) + 2 * 3600, 66, 66, 65, 66};
    MoveBuild(overnight, &view);
    Expect(view.ok && view.lo == 59 && view.hi == 67,
           L"daily bar keeps after-hours that cross midnight UTC");
    overnight.periods[0] = {overnight.bars[1].t, overnight.bars[2].t, kSessRegular};
    overnight.periods[1] = {overnight.bars[2].t, overnight.bars[2].t + 3600, kSessPost};
    overnight.periodCount = 2;
    MoveBuild(overnight, &view);
    Expect(view.ok && view.lo == 61 && view.hi == 67,
           L"calendar joins post to regular but excludes a nearby previous session");
}

static bool HasPrompt(const RewardView& view, const wchar_t* expected) {
    for (int i = 0; i < view.lineCount; ++i) {
        wchar_t text[64]{};
        const RewardLine& line = view.lines[i];
        for (int s = 0; s < line.count; ++s) wcscat_s(text, line.spans[s].text);
        if (!wcscmp(text, expected)) return true;
    }
    return false;
}

static void TestReward() {
    RewardBook quiet{};
    quiet.quotes[Stocks].ok = quiet.quotes[Gold].ok = true;
    Expect(!RewardBuild(quiet).lineCount, L"missing data cannot imply quiet markets");
    for (auto& q : quiet.quotes) q.ok = true;
    RewardView view = RewardBuild(quiet);
    Expect(view.lineCount == 1 && HasPrompt(view, L"Quiet tape"),
           L"quiet tape stays one short line");
    RewardBook partial = quiet;
    partial.quotes[Gold].ok = false;
    Expect(HasPrompt(RewardBuild(partial), L"Limited data"), L"quiet markets require full coverage");

    RewardBook bid = quiet;
    bid.quotes[Stocks].week = 2.9f;
    bid.quotes[Tech].week = 2.0f;
    bid.quotes[Europe].week = 3.1f;
    bid.quotes[Bitcoin].week = 4.9f;
    bid.quotes[Vix].week = -12;
    bid.quotes[Gold].week = -2.4f;
    view = RewardBuild(bid);
    Expect(view.lineCount == 3 && HasPrompt(view, L"Risk bid") &&
           HasPrompt(view, L"From Gold to Bitcoin") && HasPrompt(view, L"VIX falling"),
           L"broad bid, rotation and volatility");
    bool named = false, dotted = false;
    for (int i = 0; i < view.lineCount; i++) {
        for (int s = 0; s < view.lines[i].count; s++) {
            if (wcschr(view.lines[i].spans[s].text, L'.')) dotted = true;
            if (view.lines[i].spans[s].name) named = true;
        }
    }
    Expect(named && !dotted, L"reward names are marked and lines have no period");

    RewardBook sell = quiet;
    sell.quotes[Bitcoin].week = -7;
    Expect(HasPrompt(RewardBuild(sell), L"Bitcoin sold"), L"falling asset is not labeled leading");
    sell.quotes[Stocks].day = -3;
    sell.quotes[Vix].day = 14;
    view = RewardBuild(sell);
    Expect(HasPrompt(view, L"Stocks sold hard") && HasPrompt(view, L"VIX rising") &&
           !HasPrompt(view, L"Rest quiet"), L"multiple shocks are compared to their own bands");
    sell.quotes[Stocks].day = 0;
    Expect(HasPrompt(RewardBuild(sell), L"VIX surging"), L"VIX shocks are not described as buying");
    sell.quotes[Vix].day = 0;
    sell.quotes[Stocks].week = -3;
    sell.quotes[Tech].week = -1.5f;
    view = RewardBuild(sell);
    Expect(HasPrompt(view, L"Risk sold") && HasPrompt(view, L"Tech ahead of Stocks") &&
           view.lines[2].spans[0].name && view.lines[2].spans[2].name,
           L"relative strength in a falling market names both sides");

    QuoteSeries daily{};
    daily.ok = true;
    daily.barCount = 8;
    daily.lastPrice = 110;
    for (int i = 0; i < 8; ++i) {
        daily.bars[i].t = (10 + i) * 86400;
        daily.bars[i].close = 100.0f + i;
    }
    RewardQuote crypto = RewardFromSeries(daily, Bitcoin, 10);
    Expect(crypto.ok && fabsf(crypto.week - 10) < 0.01f &&
           !RewardFromSeries(daily, Bitcoin, 9).ok, L"common baseline includes weekends and rejects missing dates");
    daily.bars[0].close = 4.0f;
    daily.prevClose = 4.05f;
    daily.lastPrice = 4.10f;
    daily.hasChange = true;
    daily.changePct = 1.23f;
    RewardQuote yield = RewardFromSeries(daily, Yields, 10);
    Expect(yield.ok && fabsf(yield.week - 0.10f) < 0.001f && fabsf(yield.day - 0.05f) < 0.001f,
           L"yield thresholds use percentage points, not percent returns");
}

int RunSelfTest() {
    gFails = 0;
    TestControls();
    TestSnap();
    TestSettings();
    TestAutostart();
    TestTray();
    TestQuotes();
    TestSeason();
    TestMove();
    TestReward();
    return gFails ? 1 : 0;
}
