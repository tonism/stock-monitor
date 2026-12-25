#include "trayicon.h"

int TrayIconSize() {
    return ClampInt(GetSystemMetrics(SM_CXSMICON), 16, kTrayMaxSize);
}

static HFONT TrayFont(int px, int weight, int width, const wchar_t* face) {
    return CreateFontW(-px, width, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

static void TrayFormat(bool has, float changePct, wchar_t* sign, wchar_t* mark, wchar_t* num,
                       int numCap, wchar_t* suffix, COLORREF* color) {
    sign[0] = 0;
    mark[0] = 0;
    suffix[0] = 0;
    wcsncpy_s(num, numCap, L"--", _TRUNCATE);
    *color = RGB(150, 150, 150);
    if (!has || !_finite(changePct)) return;

    float mag = fabsf(changePct);
    bool neg = changePct < 0.0f;
    sign[0] = neg ? L'-' : L'+';
    sign[1] = 0;

    if (mag < 1.0f) *color = RGB(150, 150, 150);
    else if (neg) *color = RGB(220, 72, 72);
    else *color = RGB(62, 196, 96);

    if (mag >= 100.0f) {
        int mult = mag >= 800.0f ? 9 : 1 + (int)mag / 100;
        mark[0] = L'x';
        mark[1] = 0;
        swprintf_s(num, numCap, L"%d", mult);
        return;
    }

    suffix[0] = L'%';
    suffix[1] = 0;
    if (mag < 10.0f) {
        float rounded = floorf(mag * 10.0f + 0.5f) / 10.0f;
        if (rounded >= 10.0f) {
            wcsncpy_s(num, numCap, L"10", _TRUNCATE);
        } else {
            swprintf_s(num, numCap, L"%.1f", rounded);
        }
    } else {
        // Rounding must not switch to a multiple before the actual 100% threshold.
        swprintf_s(num, numCap, L"%d", ClampInt((int)(mag + 0.5f), 10, 99));
    }
}

struct InkBox {
    int left, right, advance;
    int top, bottom; // distances above and below the baseline
};

static InkBox MeasureInk(HDC hdc, HFONT font, const wchar_t* text) {
    InkBox ink{};
    if (!*text) return ink;
    HGDIOBJ old = SelectObject(hdc, font);
    MAT2 mat{};
    mat.eM11.value = 1;
    mat.eM22.value = 1;
    for (const wchar_t* p = text; *p; p++) {
        GLYPHMETRICS gm{};
        if (GetGlyphOutlineW(hdc, *p, GGO_METRICS, &gm, 0, NULL, &mat) == GDI_ERROR) {
            SIZE sz{};
            TEXTMETRICW tm{};
            GetTextExtentPoint32W(hdc, text, (int)wcslen(text), &sz);
            GetTextMetricsW(hdc, &tm);
            ink = {0, (int)sz.cx, (int)sz.cx, (int)tm.tmAscent, (int)tm.tmDescent};
            break;
        }
        int left = ink.advance + gm.gmptGlyphOrigin.x;
        int right = left + (int)gm.gmBlackBoxX;
        int top = gm.gmptGlyphOrigin.y;
        int bottom = (int)gm.gmBlackBoxY - top;
        if (p == text || left < ink.left) ink.left = left;
        if (p == text || right > ink.right) ink.right = right;
        if (p == text || top > ink.top) ink.top = top;
        if (p == text || bottom > ink.bottom) ink.bottom = bottom;
        ink.advance += gm.gmCellIncX;
    }
    SelectObject(hdc, old);
    return ink;
}

struct TrayLayout {
    InkBox sign, mark, number, suffix;
    int left, width, height;

    void FitNumber(const InkBox& digits) {
        number = digits;
        height = digits.top + digits.bottom;
        int pen = 0, right = 0;
        left = digits.left;
        const InkBox* parts[] = {&sign, &mark, &number, &suffix};
        for (const InkBox* part : parts) {
            if (!part->advance) continue;
            if (!pen || pen + part->left < left) left = pen + part->left;
            if (pen + part->right > right) right = pen + part->right;
            pen += part->advance;
        }
        width = right - left;
    }
};

static HFONT MakeNumFont(int px, int width) {
    if (width <= 0) {
        width = px * 48 / 100;
        if (width < 4) width = 4;
    }
    return TrayFont(px, FW_BOLD, width, L"Bahnschrift Condensed");
}

static HFONT MakeSignFont(int numPx) {
    int signPx = numPx * 46 / 100;
    if (signPx < 7) signPx = 7;
    int signCellW = signPx * 42 / 100;
    if (signCellW < 3) signCellW = 3;
    return TrayFont(signPx, FW_NORMAL, signCellW, L"Bahnschrift Condensed");
}

static HFONT MakeSufFont(int numPx) {
    int sufPx = numPx * 42 / 100;
    if (sufPx < 6) sufPx = 6;
    int sufCellW = sufPx * 40 / 100;
    if (sufCellW < 3) sufCellW = 3;
    return TrayFont(sufPx, FW_NORMAL, sufCellW, L"Bahnschrift Condensed");
}

void TrayDrawPixels(int size, bool has, float changePct, DWORD* px) {
    wchar_t sign[2], mark[2], num[8], suffix[2];
    COLORREF color;
    TrayFormat(has, changePct, sign, mark, num, 8, suffix, &color);

    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC hdc = CreateCompatibleDC(NULL);
    if (!bmp || !hdc || !bits) {
        if (hdc) DeleteDC(hdc);
        if (bmp) DeleteObject(bmp);
        memset(px, 0, (size_t)size * size * sizeof(DWORD));
        return;
    }
    HGDIOBJ oldBmp = SelectObject(hdc, bmp);
    memset(bits, 0, (size_t)size * size * 4);

    HFONT numFont = NULL;
    HFONT signFont = NULL;
    HFONT sufFont = NULL;
    TrayLayout layout{};
    int numPx = size * 2;
    for (;; --numPx) {
        if (numFont) DeleteObject(numFont);
        if (signFont) DeleteObject(signFont);
        if (sufFont) DeleteObject(sufFont);
        numFont = MakeNumFont(numPx, 0);
        signFont = MakeSignFont(numPx);
        sufFont = MakeSufFont(numPx);
        layout.sign = MeasureInk(hdc, signFont, sign);
        layout.mark = MeasureInk(hdc, sufFont, mark);
        layout.suffix = MeasureInk(hdc, sufFont, suffix);
        layout.FitNumber(MeasureInk(hdc, numFont, num));
        if ((layout.width <= size && layout.height <= size) || numPx <= 7) break;
    }

    int slack = size - layout.width;
    int numAdv = layout.number.advance;
    if (slack > 0 && numAdv > 0) {
        TEXTMETRICW tm{};
        HGDIOBJ old = SelectObject(hdc, numFont);
        GetTextMetricsW(hdc, &tm);
        SelectObject(hdc, old);
        int avg = tm.tmAveCharWidth;
        if (avg < 1) avg = 1;
        int stretched = avg * (numAdv + slack) / numAdv;
        HFONT wide = MakeNumFont(numPx, stretched);
        if (wide) {
            TrayLayout candidate = layout;
            candidate.FitNumber(MeasureInk(hdc, wide, num));
            if (candidate.width > layout.width && candidate.width <= size && candidate.height <= size) {
                DeleteObject(numFont);
                numFont = wide;
                layout = candidate;
            } else DeleteObject(wide);
        }
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    SetTextAlign(hdc, TA_LEFT | TA_BASELINE);
    int x = (size - layout.width) / 2 - layout.left;
    int baseline = (size - layout.height) / 2 + layout.number.top;
    int bottom = baseline + layout.number.bottom;
    int center = baseline - (layout.number.top - layout.number.bottom) / 2;
    auto draw = [&](HFONT font, const wchar_t* text, const InkBox& ink, int y) {
        if (!*text) return;
        HGDIOBJ old = SelectObject(hdc, font);
        TextOutW(hdc, x, y, text, (int)wcslen(text));
        SelectObject(hdc, old);
        x += ink.advance;
    };
    draw(signFont, sign, layout.sign, center + (layout.sign.top - layout.sign.bottom) / 2);
    draw(sufFont, mark, layout.mark, bottom - layout.mark.bottom);
    draw(numFont, num, layout.number, baseline);
    draw(sufFont, suffix, layout.suffix, bottom - layout.suffix.bottom);

    // GDI may batch TextOut calls. Finish them before reading the DIB directly.
    GdiFlush();
    DWORD* src = (DWORD*)bits;
    int cr = GetRValue(color);
    int cg = GetGValue(color);
    int cb = GetBValue(color);
    for (int i = 0; i < size * size; i++) {
        DWORD p = src[i];
        int a = (int)((p >> 16) & 255);
        int gch = (int)((p >> 8) & 255);
        int bch = (int)(p & 255);
        if (gch > a) a = gch;
        if (bch > a) a = bch;
        if (a <= 0) {
            px[i] = 0;
            continue;
        }
        int r = cr * a / 255;
        int g = cg * a / 255;
        int b = cb * a / 255;
        px[i] = ((DWORD)a << 24) | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
    }

    SelectObject(hdc, oldBmp);
    if (numFont) DeleteObject(numFont);
    if (signFont) DeleteObject(signFont);
    if (sufFont) DeleteObject(sufFont);
    DeleteDC(hdc);
    DeleteObject(bmp);
}

HICON TrayMakeIcon(int size, const DWORD* px) {
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP color = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!color) return NULL;
    if (!bits) { DeleteObject(color); return NULL; }
    memcpy(bits, px, (size_t)size * size * sizeof(DWORD));

    int maskStride = ((size + 15) / 16) * 2;
    BYTE maskBits[((kTrayMaxSize + 15) / 16) * 2 * kTrayMaxSize];
    memset(maskBits, 0xFF, (size_t)maskStride * size);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if ((px[y * size + x] >> 24) == 0) continue;
            maskBits[y * maskStride + (x / 8)] &= (BYTE)~(0x80 >> (x % 8));
        }
    }
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits);
    if (!mask) { DeleteObject(color); return NULL; }
    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

static void FillNid(NOTIFYICONDATAW* nid, HWND hwnd, HICON icon, const wchar_t* tip) {
    memset(nid, 0, sizeof(*nid));
    nid->cbSize = sizeof(*nid);
    nid->hWnd = hwnd;
    nid->uID = 1;
    nid->uFlags = NIF_MESSAGE | NIF_TIP;
    if (icon) nid->uFlags |= NIF_ICON;
    nid->uCallbackMessage = kTrayMsg;
    nid->hIcon = icon;
    if (tip) wcsncpy_s(nid->szTip, tip, _TRUNCATE);
}

bool TrayAdd(HWND hwnd, HICON icon, const wchar_t* tip) {
    NOTIFYICONDATAW nid;
    FillNid(&nid, hwnd, icon, tip);
    return Shell_NotifyIconW(NIM_ADD, &nid) == TRUE;
}

void TrayRemove(HWND hwnd) {
    NOTIFYICONDATAW nid;
    FillNid(&nid, hwnd, NULL, NULL);
    nid.uFlags = 0;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

bool TrayUpdate(HWND hwnd, HICON icon, const wchar_t* tip) {
    NOTIFYICONDATAW nid;
    FillNid(&nid, hwnd, icon, tip);
    return Shell_NotifyIconW(NIM_MODIFY, &nid) == TRUE;
}

void TrayShowMenu(HWND hwnd, bool visible, bool topmost, bool autostart) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_SHOWHIDE, visible ? L"Hide" : L"Show");
    AppendMenuW(menu, MF_STRING | (topmost ? MF_CHECKED : 0), IDM_TOPMOST, L"Always on top");
    AppendMenuW(menu, MF_STRING | (autostart ? MF_CHECKED : 0), IDM_AUTOSTART, L"Start with Windows");
    AppendMenuW(menu, MF_STRING, IDM_RESETPOS, L"Reset position");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, IDM_QUIT, L"Quit");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);
}
