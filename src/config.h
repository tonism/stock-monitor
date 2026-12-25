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
    wchar_t iniPath[MAX_PATH];
};

void ConfigLoad(Config* c, const wchar_t* path = nullptr);
void ConfigSave(const Config* c);
void ConfigDefaultRect(RECT* out, UINT dpi);
void ConfigClampRect(RECT* r);
int ConfigDefaultHeight(UINT dpi);
