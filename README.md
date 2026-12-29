# stock-monitor

A small overlay chart for Windows 11 x64. It draws up to eight delayed Yahoo Finance quotes on one shared clock, with the latest price of each ticker on the right.

![stock-monitor HUD](docs/hud.png)

Run `stock-monitor.exe` as a normal user. The executable needs no separate C++ runtime. It requests chart data from Yahoo Finance and stores the watchlist and window settings on this PC.

## What it shows

Each ticker is its own line, scaled independently so the shapes stay readable when prices differ. One pixel is one clock hour, newest on the right, including nights and weekends. A wider window shows more history, up to two years. Closed hours do not invent bars; the last print connects to the next.

Regular, pre-market and after-hours sessions appear as grey blocks behind the lines. Tickers that share a market share one set of blocks. 24-hour markets such as `BTC-USD` have none. Hover a block for the market name, session and local hours.

The first run watches `BTC-USD`, `SPY` and `MSTR`. Click a price label to make that ticker the primary. The primary line has a darker border and is drawn on top; its label is bold. Click it again to clear the primary.

The tray icon shows the primary ticker's change, or the watchlist average when none is selected. The number is green or red, and grey under 1%. Hover for the exact value.

The right-hand panel has three parts:

- **Daily move.** The numbers show the latest price, the change and the percentage change. The white tick marks the previous close, or the 24-hour reference for continuous markets. Follow the colour from the tick to its brightest end for the latest price. The track covers the observed lows and highs, extended if necessary to include the reference. Click the ticker to cycle through the watchlist.
- **Market rewards.** Up to three short lines highlight which markets are rising or falling. `From Gold to Stocks` means gold fell while stocks rose. It does **not** measure money changing hands. The comparison normally starts five US trading sessions ago. A sharp one-day move can switch the whole comparison to daily changes. `Limited data` means some inputs are missing; `No tape` means there isn't enough data for a comparison.
- **Seasons.** Click the ticker to cycle independently. Click `1y` or `4y` to change the length. Up to five periods are overlaid, each measured from its first available daily close. Four-year periods start in years divisible by four. The current line uses the ticker colour; older lines are grey. The side values are the highest, current and lowest percentages.

## Data sources and limits

Yahoo publishes no public finance API. This app reads Yahoo Finance's chart feed, which is unofficial. Yahoo's Terms of Service restrict collecting data from its services by automated means without permission, and Yahoo Finance says not to redistribute its information. The app fetches quotes onto this PC for local display. It does not keep a price archive or offer a data feed. Check Yahoo's current terms before you rely on or share the quotes. Data may be delayed, missing or revised. Each request sends a symbol and time range to Yahoo. Price history stays in memory. A failed watchlist refresh keeps the last good prices, which can be out of date.

- **Watchlist:** startup requests hourly bars for 3, 6, 12 or 24 months according to window width. Each minute the app normally merges Yahoo's latest `1d` response, including extended hours when available. New symbols, wider windows and gaps can trigger a longer request for the affected tickers. The `1d` response is not a rolling 24-hour window. Crypto uses the provider's rolling change when available, with hourly history as a fallback.
- **Market rewards:** hourly, using daily data for `SPY`, `QQQ`, `FEZ`, `BTC-USD`, `^VIX`, `^TNX`, `DX-Y.NYB`, `GC=F` and `BZ=F`. These are proxies, not the entire market. The comparison requires `SPY` and at least five other feeds with a matching baseline date. Changes in the US 10-year yield are measured in percentage points.
- **Seasons:** up to 22 years of daily bars on ticker change and every six hours. Dates use UTC, with February 29 omitted to keep March aligned. Switching between `1y` and `4y` reuses the same download.

Yahoo symbols work as-is, including suffixes such as `QDVE.DE`. A few common names are mapped: `VIX`, `SPX`, `BTCUSD`, `GOLD`, `WTI` and similar.

## Use

- Drag the background to move the window.
- Drag an edge or corner to change the size. The minimum height fits the price labels and the three panels. With no tickers, the panels disappear and the window can shrink to the button row.
- **Add** opens a ticker field and a colour box. Press **Add** again or Escape to close it. Enter confirms. The watchlist holds at most eight symbols.
- Click a price label to toggle the primary. Hold a label to edit its symbol or colour. Right-click a label to remove it.
- The buttons in the top-right corner pin the window on top, snap it while moving or resizing, hide the window, or quit. The app stays in the notification area.
- Left-click the tray icon to show the window.
- Right-click the tray icon for Show/Hide, Always on top, Start with Windows, Reset position, and Quit.

Snap is on by default. While you move or resize, the window snaps to other windows and to the desktop work area. Start with Windows is off until you turn it on.

The window, watchlist and panel selections are saved in `stock-monitor.ini` next to the exe. If that folder is not writable, the file goes in `%APPDATA%\stock-monitor\`.

## Build

Install Visual Studio 2022 Build Tools with MSVC x64 and the Windows SDK, plus CMake 3.21 or newer. Close any running copy from `build` before rebuilding.

```bat
build.cmd
```

That configures, builds Release and runs the self-test. The executable is written to `build\stock-monitor.exe`.

```bat
build\stock-monitor.exe --self-test
```

`--self-test` runs the same checks as CTest and returns 0 on success. It uses in-memory quotes and offscreen drawing, so it does not need the network.

A build without the self-test, for a release executable:

```bat
cmake -S . -B build\pkg -A x64 -DBUILD_TESTING=OFF
cmake --build build\pkg --config Release
cmake --install build\pkg --config Release --prefix build\pkg\stage
```

Distribute only `stock-monitor.exe` and `LICENSE` from a clean staging directory. Running the app in that directory can create a personal `stock-monitor.ini` alongside them. The Windows executable is unsigned.

## Code layout

`main.cpp` owns the window and applies completed updates on the UI thread. `refresh.cpp` coordinates independent watchlist, seasonal and reward workers, with at most one request batch in flight per feed. `quotes.cpp` fetches, parses and merges chart data.

`sessions.cpp`, `move.cpp`, `season.cpp` and `reward.cpp` derive the session blocks, daily move, seasonal curves and market prompts. `render.cpp` draws the HUD, `trayicon.cpp` draws the tray percentage and `snap.cpp` handles window alignment.
