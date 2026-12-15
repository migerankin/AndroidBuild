#include "Theme.h"

#include <dwmapi.h>
#include <unordered_map>

namespace theme {

int DpiForWindow(HWND hwnd) {
    UINT dpi = 96;
    if (hwnd) {
        dpi = GetDpiForWindow(hwnd);
    }
    if (dpi == 0) dpi = 96;
    return static_cast<int>(dpi);
}

HFONT CreateFontPt(int dpi, int tenthsOfPoint, int weight, const wchar_t* face) {
    const int height = -MulDiv(tenthsOfPoint, dpi, 720);
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

HBRUSH Brush(COLORREF color) {
    static std::unordered_map<COLORREF, HBRUSH> cache;
    auto it = cache.find(color);
    if (it != cache.end()) return it->second;
    HBRUSH brush = CreateSolidBrush(color);
    cache.emplace(color, brush);
    return brush;
}

void FillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF border, int borderWidth) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = (borderWidth > 0) ? CreatePen(PS_SOLID, borderWidth, border)
                                 : static_cast<HPEN>(GetStockObject(NULL_PEN));
    const HGDIOBJ oldBrush = SelectObject(dc, brush);
    const HGDIOBJ oldPen = SelectObject(dc, pen);
    const int diameter = radius * 2;
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, diameter, diameter);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
    if (borderWidth > 0 && pen) DeleteObject(pen);
}

void DrawTextEllipsis(HDC dc, const std::wstring& text, const RECT& rc, COLORREF color, HFONT font, UINT format) {
    if (text.empty()) return;
    const HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    const COLORREF oldColor = SetTextColor(dc, color);
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    RECT r = rc;
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r, format | DT_NOPREFIX);
    SetBkMode(dc, oldMode);
    SetTextColor(dc, oldColor);
    if (oldFont) SelectObject(dc, oldFont);
}

void EnableDarkTitleBar(HWND hwnd) {
    if (!hwnd) return;
    const BOOL dark = TRUE;
    constexpr DWORD kAttrDark = 20;          // DWMWA_USE_IMMERSIVE_DARK_MODE
    constexpr DWORD kAttrDarkOld = 19;       // Windows 10 1809
    constexpr DWORD kAttrCaptionColor = 35;  // Windows 11
    if (FAILED(DwmSetWindowAttribute(hwnd, kAttrDark, &dark, sizeof(dark)))) {
        DwmSetWindowAttribute(hwnd, kAttrDarkOld, &dark, sizeof(dark));
    }
    const COLORREF caption = kBg;
    DwmSetWindowAttribute(hwnd, kAttrCaptionColor, &caption, sizeof(caption));
    const COLORREF captionText = kText;
    constexpr DWORD kAttrTextColor = 36;     // DWMWA_TEXT_COLOR
    DwmSetWindowAttribute(hwnd, kAttrTextColor, &captionText, sizeof(captionText));
    const COLORREF borderColor = kBorder;
    constexpr DWORD kAttrBorderColor = 34;   // DWMWA_BORDER_COLOR
    DwmSetWindowAttribute(hwnd, kAttrBorderColor, &borderColor, sizeof(borderColor));
}

} // namespace theme
