# stock-monitor

A small overlay chart for Windows 11 x64. It draws up to eight delayed Yahoo Finance quotes on one shared clock, with the latest price of each ticker on the right.

![stock-monitor HUD](docs/hud.png)

Run `stock-monitor.exe` as a normal user. The executable needs no separate C++ runtime. It requests hourly chart data from Yahoo Finance and stores the watchlist and window settings on this PC.

## What it shows

Each ticker is its own line, scaled independently so the shapes stay readable when prices differ. One pixel is one clock hour, newest on the right, including nights and weekends. A wider window shows more history, up to two years. Closed hours do not invent bars; the last print connects to the next.

Regular, pre-market and after-hours sessions appear as grey blocks behind the lines. Tickers that share a market share one set of blocks. 24-hour markets such as `BTC-USD` have none. Hover a block for the market name, session and local hours.

The first run watches `BTC-USD`, `SPY` and `MSTR`. Click a price label to make that ticker the primary. The primary line has a darker border and is drawn on top; its label is bold. Click it again to clear the primary.

The tray icon shows the primary ticker's change, or the watchlist average when none is selected. The number is green or red, and grey under 1%. Hover for the exact value.

## Data sources and limits

Quotes come from Yahoo Finance's public chart feed, including pre-market and after-hours prints when Yahoo provides them. The feed is delayed and unofficial. Startup downloads the history the window needs. After that, each minute refreshes only the last day and merges it. A failed refresh keeps the last good prices.

Yahoo symbols work as-is, including suffixes such as `QDVE.DE`. A few common names are mapped: `VIX`, `SPX`, `BTCUSD`, `GOLD`, `WTI` and similar.

## Use

- Drag the background to move the window.
- Drag an edge or corner to change the size. Width changes the history length. Height can grow without a maximum. With no tickers, the minimum height leaves the same space above and below the window buttons. Each ticker adds one text line, and the last label keeps a small margin above the bottom edge.
- **Add** opens a ticker field and a colour box. Press **Add** again or Escape to close it. Enter confirms. The watchlist holds at most eight symbols.
- Click a price label to toggle the primary. Hold a label to edit its symbol or colour. Right-click a label to remove it.
- The buttons in the top-right corner pin the window on top, snap it while moving or resizing, hide it to the taskbar, or quit.
- Left-click the tray icon to show the window.
- Right-click the tray icon for Show/Hide, Always on top, Reset position, and Quit.

Snap is on by default. While you move or resize, the window snaps to other windows and to the desktop work area.

Position, size, pin, snap and the watchlist are saved in `stock-monitor.ini` next to the exe. If that folder is not writable, the file goes in `%APPDATA%\stock-monitor\`.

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
cmake --install build\pkg --prefix build\pkg\stage
```

## Code layout

`quotes.cpp` downloads and parses the hourly charts. `sessions.cpp` turns exchange hours into the grey blocks. `refresh.cpp` runs one background fetch at a time. `main.cpp` owns the window, watchlist and tray. `render.cpp` draws the chart; `trayicon.cpp` draws the live percentage. `snap.cpp` lines the window up with other windows and the desktop.
