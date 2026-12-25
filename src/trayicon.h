#pragma once
#include "common.h"

static const int kTrayMaxSize = 64;

bool TrayAdd(HWND hwnd, HICON icon, const wchar_t* tip);
void TrayRemove(HWND hwnd);
bool TrayUpdate(HWND hwnd, HICON icon, const wchar_t* tip);
int TrayIconSize();
void TrayDrawPixels(int size, bool has, float changePct, DWORD* px);
HICON TrayMakeIcon(int size, const DWORD* px);
void TrayShowMenu(HWND hwnd, bool visible, bool topmost, bool autostart);
