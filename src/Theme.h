#pragma once

#include <windows.h>
#include <string>

namespace theme {

// Dark palette
constexpr COLORREF kBg = RGB(15, 17, 23);
constexpr COLORREF kPanel = RGB(23, 26, 35);
constexpr COLORREF kRow = RGB(25, 29, 39);
constexpr COLORREF kRowHover = RGB(30, 35, 47);
constexpr COLORREF kBorder = RGB(44, 51, 66);
constexpr COLORREF kBorderHover = RGB(68, 80, 106);
constexpr COLORREF kText = RGB(230, 234, 242);
constexpr COLORREF kTextDim = RGB(140, 150, 168);
constexpr COLORREF kTextMuted = RGB(100, 110, 128);
constexpr COLORREF kAccent = RGB(76, 141, 255);
constexpr COLORREF kAccentHover = RGB(105, 160, 255);
constexpr COLORREF kAccentPressed = RGB(58, 118, 230);
constexpr COLORREF kSuccess = RGB(63, 185, 80);
constexpr COLORREF kWarning = RGB(210, 153, 34);
constexpr COLORREF kError = RGB(248, 81, 73);
constexpr COLORREF kTrackBg = RGB(55, 63, 82);
constexpr COLORREF kControlBg = RGB(32, 37, 50);
constexpr COLORREF kControlHover = RGB(42, 49, 66);
constexpr COLORREF kControlPressed = RGB(26, 30, 41);

int DpiForWindow(HWND hwnd);
HFONT CreateFontPt(int dpi, int tenthsOfPoint, int weight, const wchar_t* face = L"Microsoft YaHei UI");
HBRUSH Brush(COLORREF color);
void FillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF border, int borderWidth);
void DrawTextEllipsis(HDC dc, const std::wstring& text, const RECT& rc, COLORREF color, HFONT font, UINT format);
void EnableDarkTitleBar(HWND hwnd);

} // namespace theme
