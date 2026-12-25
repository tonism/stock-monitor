#pragma once
#include "common.h"

struct Config {
    int x, y, w, h;
    bool hasPos;
    bool topmost;
    bool snap;
    int count;
    wchar_t symbols[kMaxInstruments][kSymbolCap];
    COLORREF colors[kMaxInstruments];
    wchar_t primary[kSymbolCap];
    wchar_t seasonSymbol[kSymbolCap];
    wchar_t moveSymbol[kSymbolCap];
    int seasonYears;
    bool seasonPlaced;
    wchar_t iniPath[MAX_PATH];

    int FindSymbol(const wchar_t* symbol) const;
    const wchar_t* PanelSymbol(const wchar_t* selected) const;
    void RetargetSymbol(int index, const wchar_t* replacement);
};

void ConfigLoad(Config* c, const wchar_t* path = nullptr);
void ConfigSave(const Config* c);
bool AutostartIsEnabled();
bool AutostartSet(bool enable);
void ConfigDefaultRect(RECT* out, UINT dpi);
void ConfigClampRect(RECT* r);
int ConfigDefaultHeight(UINT dpi);
