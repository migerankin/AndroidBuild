#include "OpacityPopup.h"

#include "Resource.h"
#include "Theme.h"
#include "Utils.h"
#include "WindowEnumerator.h"
#include "Controls/FlatButton.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace {

constexpr wchar_t kPopupClassName[] = L"WindowOpacity.OpacityPopup";
constexpr wchar_t kListClassName[] = L"WindowOpacity.PopupList";
constexpr wchar_t kRowClassName[] = L"WindowOpacity.PopupRow";
constexpr wchar_t kHintClassName[] = L"WindowOpacity.OpacityHint";

constexpr int kLogicalWidth = 420;
constexpr int kLogicalHeaderH = 54;
constexpr int kLogicalRowH = 74;
constexpr int kLogicalFooterH = 50;

} // namespace

struct PopupRow {
    ResolvedWindow win;
    int percent = 100;
    bool modified = false;
    bool disabled = false;
    std::wstring error;
    HWND rowWnd = nullptr;
    HWND track = nullptr;
    PopupImpl* owner = nullptr;
    RECT titleRect{};
    RECT pctRect{};
    RECT trackRect{};
    RECT errorRect{};
    int laidX = -100000;
    int laidY = -100000;
    int laidW = -1;
    int laidH = -1;
    bool laidVisible = false;
};

struct PopupImpl {
    OpacityController& controller;
    PopupListener* listener = nullptr;
    HINSTANCE instance = nullptr;

    HWND hwnd = nullptr;
    HWND listWnd = nullptr;
    HWND hintHwnd = nullptr;

    int dpi = 96;
    int fontsDpi = 0;
    HFONT fontHeader = nullptr;
    HFONT fontRowTitle = nullptr;
    HFONT fontBody = nullptr;
    HFONT fontSmall = nullptr;
    HFONT fontButton = nullptr;

    FlatButton btnClose;
    FlatButton btnPreset25;
    FlatButton btnPreset50;
    FlatButton btnPreset75;
    FlatButton btnPreset100;
    FlatButton btnRestoreAll;

    std::vector<std::unique_ptr<PopupRow>> rows;
    int listScrollY = 0;
    DWORD lastPid = 0;

    HICON appIcon = nullptr;
    std::wstring appName;
    TaskbarPopupConfig cfg;
    bool appVisible = false;

    std::wstring hintText;

    PopupImpl(OpacityController& ctrl) : controller(ctrl) {}
};

namespace {

int S(const PopupImpl* impl, int value) {
    const int dpi = impl && impl->dpi > 0 ? impl->dpi : 96;
    return MulDiv(value, dpi, 96);
}

WindowTarget TargetOfRow(const PopupRow* row) {
    WindowTarget t;
    t.hwnd = row->win.hwnd;
    t.pid = row->win.pid;
    t.startTime = row->win.startTime;
    t.processPath = row->win.processPath;
    t.processName = row->win.processName;
    t.className = row->win.className;
    t.title = row->win.title;
    return t;
}

void RefreshRow(PopupRow* row) {
    if (!row) return;
    if (row->track) {
        const int current = static_cast<int>(SendMessageW(row->track, TBM_GETPOS, 0, 0));
        if (current != row->percent) {
            SendMessageW(row->track, TBM_SETPOS, TRUE, row->percent);
        }
        EnableWindow(row->track, row->disabled ? FALSE : TRUE);
        InvalidateRect(row->track, nullptr, FALSE);
    }
    if (row->rowWnd) InvalidateRect(row->rowWnd, nullptr, FALSE);
}

void EnsureFonts(PopupImpl* impl, int dpi) {
    if (!impl) return;
    if (dpi <= 0) dpi = 96;
    impl->dpi = dpi;
    if (impl->fontsDpi == dpi && impl->fontBody) return;

    HFONT oldHeader = impl->fontHeader;
    HFONT oldRowTitle = impl->fontRowTitle;
    HFONT oldBody = impl->fontBody;
    HFONT oldSmall = impl->fontSmall;
    HFONT oldButton = impl->fontButton;

    impl->fontHeader = theme::CreateFontPt(dpi, 110, FW_SEMIBOLD);
    impl->fontRowTitle = theme::CreateFontPt(dpi, 100, FW_SEMIBOLD);
    impl->fontBody = theme::CreateFontPt(dpi, 90, FW_NORMAL);
    impl->fontSmall = theme::CreateFontPt(dpi, 80, FW_NORMAL);
    impl->fontButton = theme::CreateFontPt(dpi, 90, FW_NORMAL);
    impl->fontsDpi = dpi;

    FlatButton* buttons[] = {&impl->btnClose, &impl->btnPreset25, &impl->btnPreset50,
                             &impl->btnPreset75, &impl->btnPreset100, &impl->btnRestoreAll};
    for (FlatButton* b : buttons) {
        if (!b->Hwnd()) continue;
        b->SetDpi(dpi);
        b->SetFont(impl->fontButton);
    }
    for (auto& row : impl->rows) {
        if (row->track) {
            SendMessageW(row->track, WM_SETFONT, reinterpret_cast<WPARAM>(impl->fontSmall), TRUE);
        }
        if (row->rowWnd) InvalidateRect(row->rowWnd, nullptr, TRUE);
    }
    if (impl->listWnd) InvalidateRect(impl->listWnd, nullptr, TRUE);
    if (impl->hwnd) InvalidateRect(impl->hwnd, nullptr, TRUE);
    if (impl->hintHwnd) InvalidateRect(impl->hintHwnd, nullptr, TRUE);

    HFONT oldFonts[] = {oldHeader, oldRowTitle, oldBody, oldSmall, oldButton};
    for (HFONT font : oldFonts) {
        if (font) DeleteObject(font);
    }
}

// ---------------- PopupRow ----------------

void LayoutRow(PopupRow* row) {
    if (!row || !row->rowWnd || !IsWindow(row->rowWnd)) return;
    PopupImpl* impl = row->owner;
    RECT rc{};
    GetClientRect(row->rowWnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int x0 = S(impl, 18);
    const int x1 = w - S(impl, 18);
    row->titleRect = {x0, S(impl, 6), x1, S(impl, 28)};
    const int pctW = S(impl, 42);
    row->pctRect = {x1 - pctW, S(impl, 29), x1, S(impl, 53)};
    int trackW = std::max(S(impl, 60), (x1 - pctW - S(impl, 8)) - x0);
    row->trackRect = {x0, S(impl, 29), x0 + trackW, S(impl, 53)};
    row->errorRect = {x0, S(impl, 54), x1, h - S(impl, 2)};
    if (row->track) {
        MoveWindow(row->track, row->trackRect.left, row->trackRect.top,
                   row->trackRect.right - row->trackRect.left,
                   row->trackRect.bottom - row->trackRect.top, TRUE);
    }
}

std::wstring RowTitleText(const PopupRow* row) {
    if (row->win.hasTitle && !row->win.title.empty()) return row->win.title;
    if (!row->win.processName.empty()) return row->win.processName + L"（无标题窗口）";
    return L"无标题窗口";
}

void PaintRowChannel(PopupRow* row, HDC dc) {
    if (!row || !row->track) return;
    RECT rc{};
    GetClientRect(row->track, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    PopupImpl* impl = row->owner;
    FillRect(dc, &rc, theme::Brush(theme::kRow));

    const int barH = std::max(2, S(impl, 5));
    const int cy = h / 2;
    const int margin = S(impl, 7);
    const int left = margin;
    const int right = w - margin;
    if (right <= left) return;
    const int top = cy - barH / 2;
    const RECT bar{left, top, right, top + barH};
    const COLORREF trackColor = row->disabled ? theme::kControlBg : theme::kTrackBg;
    theme::FillRoundRect(dc, bar, barH / 2, trackColor, 0, 0);

    double ratio = std::clamp(static_cast<double>(row->percent) / 100.0, 0.0, 1.0);
    const int fillRight = left + static_cast<int>((right - left) * ratio + 0.5);
    if (fillRight > left + 1) {
        const COLORREF accent = row->disabled ? theme::kTextMuted : theme::kAccent;
        if (fillRight - left >= barH) {
            const RECT fill{left, top, fillRight, top + barH};
            theme::FillRoundRect(dc, fill, barH / 2, accent, 0, 0);
        } else {
            const RECT fill{left, top, fillRight, top + barH};
            FillRect(dc, &fill, theme::Brush(accent));
        }
    }
}

void PaintRow(PopupRow* row) {
    if (!row || !row->rowWnd) return;
    PopupImpl* impl = row->owner;
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(row->rowWnd, &ps);
    RECT rc{};
    GetClientRect(row->rowWnd, &rc);
    const int w = rc.right;
    const int h = rc.bottom;
    if (w <= 0 || h <= 0) {
        EndPaint(row->rowWnd, &ps);
        return;
    }

    FillRect(dc, &rc, theme::Brush(theme::kBg));
    RECT card{S(impl, 8), S(impl, 3), w - S(impl, 8), h - S(impl, 3)};
    if (card.right > card.left && card.bottom > card.top) {
        theme::FillRoundRect(dc, card, S(impl, 9), theme::kRow, theme::kBorder, 1);
    }

    theme::DrawTextEllipsis(dc, RowTitleText(row), row->titleRect, theme::kText,
                            impl->fontRowTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const std::wstring pctText = std::to_wstring(row->percent) + L"%";
    COLORREF pctColor = theme::kTextDim;
    if (row->disabled) {
        pctColor = theme::kTextMuted;
    } else if (row->modified) {
        pctColor = theme::kAccent;
    }
    const HGDIOBJ oldFont = impl->fontBody ? SelectObject(dc, impl->fontBody) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, pctColor);
    RECT pr = row->pctRect;
    DrawTextW(dc, pctText.c_str(), -1, &pr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (oldFont) SelectObject(dc, oldFont);

    if (!row->error.empty()) {
        theme::DrawTextEllipsis(dc, row->error, row->errorRect,
                                row->disabled ? theme::kWarning : theme::kError,
                                impl->fontSmall, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    EndPaint(row->rowWnd, &ps);
}

void ApplyControlResult(PopupImpl* impl, PopupRow* row, const ControlResult& r);

void HandleRowSlider(PopupRow* row) {
    if (!row || !row->track) return;
    if (row->disabled) return;
    int pos = static_cast<int>(SendMessageW(row->track, TBM_GETPOS, 0, 0));
    pos = std::clamp(pos, 0, 100);
    if (pos == row->percent) return;
    row->percent = pos;
    if (row->rowWnd) InvalidateRect(row->rowWnd, &row->pctRect, FALSE);
    InvalidateRect(row->track, nullptr, FALSE);
    if (!row->owner) return;
    const ControlResult r = row->owner->controller.Apply(TargetOfRow(row), pos);
    ApplyControlResult(row->owner, row, r);
}

LRESULT CALLBACK RowWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PopupRow* row = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        row = static_cast<PopupRow*>(cs->lpCreateParams);
        if (!row) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(row));
        row->rowWnd = hwnd;
        return TRUE;
    }
    row = reinterpret_cast<PopupRow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!row) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_NCDESTROY:
        row->rowWnd = nullptr;
        row->track = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintRow(row);
        return 0;
    case WM_SIZE:
        LayoutRow(row);
        return 0;
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lp) == row->track) {
            HandleRowSlider(row);
            return 0;
        }
        break;
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm && nm->hwndFrom == row->track && nm->code == NM_CUSTOMDRAW) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(nm);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYITEMDRAW;
            }
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                if (cd->dwItemSpec == TBCD_CHANNEL) {
                    PaintRowChannel(row, cd->hdc);
                    return CDRF_SKIPDEFAULT;
                }
                if (cd->dwItemSpec == TBCD_TICS) return CDRF_SKIPDEFAULT;
                return CDRF_DODEFAULT;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_MOUSEWHEEL: {
        HWND parent = GetParent(hwnd);
        if (parent) SendMessageW(parent, WM_MOUSEWHEEL, wp, lp);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kRow);
        SetTextColor(dc, theme::kTextDim);
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kRow));
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kRow);
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kRow));
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------- Popup list ----------------

void LayoutList(PopupImpl* impl) {
    if (!impl || !impl->listWnd || !IsWindow(impl->listWnd)) return;
    RECT rc{};
    GetClientRect(impl->listWnd, &rc);
    const int clientW = rc.right - rc.left;
    const int clientH = rc.bottom - rc.top;
    if (clientW <= 0 || clientH <= 0) return;

    const int rowH = S(impl, kLogicalRowH);
    const int padTop = S(impl, 4);
    const int padBottom = S(impl, 4);
    const int count = static_cast<int>(impl->rows.size());
    const int contentH = padTop + count * rowH + padBottom;
    const int maxScroll = std::max(0, contentH - clientH);
    impl->listScrollY = std::clamp(impl->listScrollY, 0, maxScroll);

    for (int i = 0; i < count; ++i) {
        PopupRow* row = impl->rows[static_cast<size_t>(i)].get();
        if (!row->rowWnd || !IsWindow(row->rowWnd)) continue;
        const int y = padTop + i * rowH - impl->listScrollY;
        if (row->laidX != 0 || row->laidY != y || row->laidW != clientW || row->laidH != rowH) {
            SetWindowPos(row->rowWnd, nullptr, 0, y, clientW, rowH,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            row->laidX = 0;
            row->laidY = y;
            row->laidW = clientW;
            row->laidH = rowH;
        }
        if (!row->laidVisible) {
            ShowWindow(row->rowWnd, SW_SHOWNA);
            row->laidVisible = true;
        }
    }

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = contentH > 0 ? contentH - 1 : 0;
    si.nPage = clientH > 0 ? static_cast<UINT>(clientH) : 1;
    si.nPos = impl->listScrollY;
    SetScrollInfo(impl->listWnd, SB_VERT, &si, TRUE);
}

void HandleListWheel(PopupImpl* impl, WPARAM wp) {
    if (!impl || !impl->listWnd) return;
    const int delta = GET_WHEEL_DELTA_WPARAM(wp);
    if (delta == 0) return;
    RECT rc{};
    GetClientRect(impl->listWnd, &rc);
    const int clientH = rc.bottom - rc.top;
    const int rowH = S(impl, kLogicalRowH);
    const int contentH = S(impl, 4) + static_cast<int>(impl->rows.size()) * rowH + S(impl, 4);
    const int maxScroll = std::max(0, contentH - clientH);
    const int move = -(delta * rowH) / WHEEL_DELTA;
    impl->listScrollY = std::clamp(impl->listScrollY + move, 0, maxScroll);
    LayoutList(impl);
}

void HandleListVScroll(PopupImpl* impl, int code) {
    if (!impl || !impl->listWnd) return;
    RECT rc{};
    GetClientRect(impl->listWnd, &rc);
    const int clientH = rc.bottom - rc.top;
    const int rowH = S(impl, kLogicalRowH);
    const int contentH = S(impl, 4) + static_cast<int>(impl->rows.size()) * rowH + S(impl, 4);
    const int maxScroll = std::max(0, contentH - clientH);
    switch (code) {
    case SB_LINEUP:
        impl->listScrollY -= S(impl, 32);
        break;
    case SB_LINEDOWN:
        impl->listScrollY += S(impl, 32);
        break;
    case SB_PAGEUP:
        impl->listScrollY -= clientH * 9 / 10;
        break;
    case SB_PAGEDOWN:
        impl->listScrollY += clientH * 9 / 10;
        break;
    case SB_TOP:
        impl->listScrollY = 0;
        break;
    case SB_BOTTOM:
        impl->listScrollY = maxScroll;
        break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_TRACKPOS;
        if (GetScrollInfo(impl->listWnd, SB_VERT, &si)) {
            impl->listScrollY = si.nTrackPos;
        }
        break;
    }
    default:
        break;
    }
    impl->listScrollY = std::clamp(impl->listScrollY, 0, maxScroll);
    LayoutList(impl);
}

LRESULT CALLBACK ListWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PopupImpl* impl = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        impl = static_cast<PopupImpl*>(cs->lpCreateParams);
        if (!impl) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl));
        impl->listWnd = hwnd;
        return TRUE;
    }
    impl = reinterpret_cast<PopupImpl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_NCDESTROY:
        impl->listWnd = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, theme::Brush(theme::kBg));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        LayoutList(impl);
        return 0;
    case WM_VSCROLL:
        HandleListVScroll(impl, LOWORD(wp));
        return 0;
    case WM_MOUSEWHEEL:
        HandleListWheel(impl, wp);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------- Hint window ----------------

void PaintHint(PopupImpl* impl, HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    FillRect(dc, &rc, theme::Brush(theme::kBg));
    HPEN pen = CreatePen(PS_SOLID, 1, theme::kBorder);
    const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, 0, 0, rc.right, rc.bottom, S(impl, 16), S(impl, 16));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);

    RECT titleRect{S(impl, 14), S(impl, 10), rc.right - S(impl, 14), S(impl, 32)};
    theme::DrawTextEllipsis(dc, L"无法识别任务栏图标对应的应用", titleRect, theme::kWarning,
                            impl->fontRowTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT bodyRect{S(impl, 14), S(impl, 36), rc.right - S(impl, 14), rc.bottom - S(impl, 10)};
    if (impl->fontBody) {
        const HGDIOBJ oldFont = SelectObject(dc, impl->fontBody);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme::kTextDim);
        DrawTextW(dc, impl->hintText.c_str(), -1, &bodyRect,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, oldFont);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK HintWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PopupImpl* impl = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        impl = static_cast<PopupImpl*>(cs->lpCreateParams);
        if (!impl) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl));
        impl->hintHwnd = hwnd;
        return TRUE;
    }
    impl = reinterpret_cast<PopupImpl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_NCDESTROY:
        impl->hintHwnd = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintHint(impl, hwnd);
        return 0;
    case WM_TIMER:
        if (wp == 1) {
            KillTimer(hwnd, 1);
            ShowWindow(hwnd, SW_HIDE);
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------- Popup main window ----------------

void ComputePopupSize(PopupImpl* impl, int rowCount, int& width, int& height) {
    const int visible = std::clamp(rowCount, 1, 3);
    width = S(impl, kLogicalWidth);
    height = S(impl, kLogicalHeaderH) + visible * S(impl, kLogicalRowH) +
             S(impl, 8) + S(impl, kLogicalFooterH);
}

void PaintPopup(PopupImpl* impl, HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    FillRect(dc, &rc, theme::Brush(theme::kBg));
    HPEN borderPen = CreatePen(PS_SOLID, 1, theme::kBorder);
    if (borderPen) {
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        const HGDIOBJ oldPen = SelectObject(dc, borderPen);
        RoundRect(dc, 0, 0, rc.right, rc.bottom, S(impl, 20), S(impl, 20));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(borderPen);
    }

    const int headerH = S(impl, kLogicalHeaderH);
    const int iconSize = S(impl, 28);
    const int iconX = S(impl, 14);
    const int iconY = (headerH - iconSize) / 2;
    if (impl->appIcon) {
        DrawIconEx(dc, iconX, iconY, impl->appIcon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    }

    const int closeSize = S(impl, 28);
    const int closeX = rc.right - S(impl, 14) - closeSize;
    RECT nameRect{iconX + iconSize + S(impl, 12), S(impl, 8), closeX - S(impl, 10), headerH - S(impl, 8)};
    theme::DrawTextEllipsis(dc, impl->appName, nameRect, theme::kText, impl->fontHeader,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const int visibleRows = std::clamp(static_cast<int>(impl->rows.size()), 1, 3);
    const int listH = visibleRows * S(impl, kLogicalRowH) + S(impl, 8);
    const int footerTop = headerH + listH;

    HPEN linePen = CreatePen(PS_SOLID, 1, theme::kBorder);
    if (linePen) {
        const HGDIOBJ oldPen = SelectObject(dc, linePen);
        MoveToEx(dc, S(impl, 14), headerH - 1, nullptr);
        LineTo(dc, rc.right - S(impl, 14), headerH - 1);
        MoveToEx(dc, S(impl, 14), footerTop, nullptr);
        LineTo(dc, rc.right - S(impl, 14), footerTop);
        SelectObject(dc, oldPen);
        DeleteObject(linePen);
    }
    EndPaint(hwnd, &ps);
}

void LayoutPopup(PopupImpl* impl) {
    if (!impl || !impl->hwnd || !IsWindow(impl->hwnd)) return;
    RECT rc{};
    GetClientRect(impl->hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int headerH = S(impl, kLogicalHeaderH);
    const int footerH = S(impl, kLogicalFooterH);
    const int rowH = S(impl, kLogicalRowH);
    const int visibleRows = std::clamp(static_cast<int>(impl->rows.size()), 1, 3);
    const int listH = visibleRows * rowH + S(impl, 8);
    (void)h;
    (void)footerH;

    if (impl->listWnd) {
        MoveWindow(impl->listWnd, 0, headerH, w, listH, TRUE);
    }

    const int closeSize = S(impl, 28);
    impl->btnClose.Move(w - S(impl, 14) - closeSize, S(impl, 13), closeSize, closeSize);

    const int footerTop = headerH + listH;
    const int btnH = S(impl, 28);
    const int btnY = footerTop + S(impl, 12);
    const int restoreW = S(impl, 104);
    impl->btnRestoreAll.Move(w - S(impl, 14) - restoreW, btnY, restoreW, btnH);

    const int presetW = S(impl, 58);
    const int gap = S(impl, 8);
    int presetX = S(impl, 14);
    FlatButton* presets[] = {&impl->btnPreset25, &impl->btnPreset50, &impl->btnPreset75, &impl->btnPreset100};
    for (FlatButton* b : presets) {
        if (impl->cfg.showPresets) {
            b->Move(presetX, btnY, presetW, btnH);
            presetX += presetW + gap;
            if (b->Hwnd()) ShowWindow(b->Hwnd(), SW_SHOWNA);
        } else {
            if (b->Hwnd()) ShowWindow(b->Hwnd(), SW_HIDE);
        }
    }
    if (impl->btnRestoreAll.Hwnd()) ShowWindow(impl->btnRestoreAll.Hwnd(), SW_SHOWNA);

    HRGN region = CreateRoundRectRgn(0, 0, w + 1, h + 1, S(impl, 20), S(impl, 20));
    if (region) {
        if (!SetWindowRgn(impl->hwnd, region, TRUE)) {
            DeleteObject(region);
        }
    }
    LayoutList(impl);
    InvalidateRect(impl->hwnd, nullptr, FALSE);
}

void UpdatePresetHighlight(PopupImpl* impl) {
    if (!impl) return;
    bool any = false;
    bool uniform = true;
    int common = -1;
    for (auto& row : impl->rows) {
        if (row->disabled) continue;
        any = true;
        if (common < 0) {
            common = row->percent;
        } else if (common != row->percent) {
            uniform = false;
        }
    }
    int highlight = -1;
    if (any && uniform) {
        highlight = common;
    } else if (any && !uniform) {
        highlight = impl->cfg.defaultPreset;
    }
    auto setStyle = [highlight](FlatButton& button, int value) {
        button.SetStyle(value == highlight ? ButtonStyle::Primary : ButtonStyle::Secondary);
    };
    setStyle(impl->btnPreset25, 25);
    setStyle(impl->btnPreset50, 50);
    setStyle(impl->btnPreset75, 75);
    setStyle(impl->btnPreset100, 100);
}

void ApplyControlResult(PopupImpl* impl, PopupRow* row, const ControlResult& r) {
    if (!impl || !row) return;
    if (r.status == ApplyStatus::Ok || r.status == ApplyStatus::Restored) {
        row->modified = r.modified;
        row->percent = r.percent;
        row->error = r.lossy ? r.message : L"";
        if (impl->listener) {
            impl->listener->OnPopupTargetChanged(row->win.hwnd, row->win.pid, row->win.startTime);
            impl->listener->OnPopupConfigChanged();
        }
    } else if (r.status == ApplyStatus::WindowGone) {
        row->modified = false;
        row->percent = 100;
        row->error = r.message.empty() ? L"窗口已销毁或句柄已被复用" : r.message;
        if (impl->listener) {
            impl->listener->OnPopupTargetChanged(row->win.hwnd, row->win.pid, row->win.startTime);
            impl->listener->OnPopupConfigChanged();
        }
    } else {
        row->modified = r.modified;
        row->percent = r.percent;
        row->error = r.message.empty() ? L"设置透明度失败" : r.message;
    }
    RefreshRow(row);
}

void UpdateRowState(PopupImpl* impl, PopupRow* row) {
    const bool selfElevated = utils::IsCurrentProcessElevated();
    row->disabled = row->win.isElevated && !selfElevated;
    const WindowTarget target = TargetOfRow(row);
    row->modified = impl->controller.IsModified(target);
    row->percent = impl->controller.EffectivePercent(target);
    if (row->disabled) {
        row->error = L"需要管理员权限（请以管理员身份运行）";
    } else if (row->error.rfind(L"需要管理员权限", 0) == 0) {
        row->error.clear();
    }
    RefreshRow(row);
}

PopupRow* CreateRow(PopupImpl* impl, const ResolvedWindow& window) {
    auto row = std::make_unique<PopupRow>();
    row->win = window;
    row->owner = impl;

    row->rowWnd = CreateWindowExW(0, kRowClassName, L"",
                                  WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                  0, 0, 10, 10, impl->listWnd, nullptr,
                                  impl->instance, row.get());
    if (!row->rowWnd) return nullptr;

    row->track = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
                                 WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                 0, 0, 10, 10, row->rowWnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_POPUP_ROW_TRACKBAR)),
                                 impl->instance, nullptr);
    if (row->track) {
        SendMessageW(row->track, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessageW(row->track, TBM_SETPAGESIZE, 0, 10);
        SendMessageW(row->track, TBM_SETPOS, TRUE, row->percent);
        if (impl->fontSmall) {
            SendMessageW(row->track, WM_SETFONT, reinterpret_cast<WPARAM>(impl->fontSmall), TRUE);
        }
    }
    PopupRow* raw = row.get();
    impl->rows.push_back(std::move(row));
    return raw;
}

void ReconcileRows(PopupImpl* impl, const ResolvedApp& app) {
    std::vector<bool> matched(impl->rows.size(), false);
    for (const auto& rw : app.windows) {
        size_t foundIndex = static_cast<size_t>(-1);
        for (size_t i = 0; i < impl->rows.size(); ++i) {
            if (matched[i]) continue;
            const PopupRow* r = impl->rows[i].get();
            if (r->win.hwnd == rw.hwnd && r->win.pid == rw.pid &&
                (r->win.startTime == rw.startTime || r->win.startTime == 0 || rw.startTime == 0)) {
                foundIndex = i;
                break;
            }
        }
        if (foundIndex != static_cast<size_t>(-1)) {
            matched[foundIndex] = true;
            PopupRow* r = impl->rows[foundIndex].get();
            r->win = rw;
            r->error.clear();
        } else {
            PopupRow* created = CreateRow(impl, rw);
            if (created) {
                created->error.clear();
                matched.push_back(true);
            }
        }
    }

    for (size_t i = impl->rows.size(); i > 0; --i) {
        const size_t idx = i - 1;
        if (idx < matched.size() && !matched[idx]) {
            PopupRow* r = impl->rows[idx].get();
            if (r->rowWnd && IsWindow(r->rowWnd)) DestroyWindow(r->rowWnd);
            impl->rows.erase(impl->rows.begin() + static_cast<std::ptrdiff_t>(idx));
        }
    }

    for (auto& row : impl->rows) {
        if (!row->disabled) row->error.clear();
        UpdateRowState(impl, row.get());
    }
}

void ClosePopupWindow(PopupImpl* impl) {
    if (!impl || !impl->hwnd) return;
    ShowWindow(impl->hwnd, SW_HIDE);
    impl->appVisible = false;
}

void ApplyPreset(PopupImpl* impl, int value) {
    if (!impl) return;
    for (auto& row : impl->rows) {
        if (row->disabled) continue;
        const ControlResult r = impl->controller.Apply(TargetOfRow(row.get()), value);
        ApplyControlResult(impl, row.get(), r);
    }
    UpdatePresetHighlight(impl);
}

void RestoreAllRows(PopupImpl* impl) {
    if (!impl) return;
    bool any = false;
    for (auto& row : impl->rows) {
        if (!row->modified) continue;
        any = true;
        const ControlResult r = impl->controller.Restore(TargetOfRow(row.get()));
        ApplyControlResult(impl, row.get(), r);
    }
    if (any && impl->listener) {
        impl->listener->OnPopupConfigChanged();
    }
    UpdatePresetHighlight(impl);
}

LRESULT CALLBACK PopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PopupImpl* impl = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        impl = static_cast<PopupImpl*>(cs->lpCreateParams);
        if (!impl) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl));
        impl->hwnd = hwnd;
        return TRUE;
    }
    impl = reinterpret_cast<PopupImpl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_NCDESTROY:
        impl->hwnd = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintPopup(impl, hwnd);
        return 0;
    case WM_SIZE:
        LayoutPopup(impl);
        return 0;
    case WM_MOUSEWHEEL:
        if (impl->listWnd) {
            SendMessageW(impl->listWnd, WM_MOUSEWHEEL, wp, lp);
        }
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        if (HIWORD(wp) == BN_CLICKED) {
            switch (id) {
            case IDC_POPUP_CLOSE:
                ClosePopupWindow(impl);
                return 0;
            case IDC_POPUP_PRESET_25:
                ApplyPreset(impl, 25);
                return 0;
            case IDC_POPUP_PRESET_50:
                ApplyPreset(impl, 50);
                return 0;
            case IDC_POPUP_PRESET_75:
                ApplyPreset(impl, 75);
                return 0;
            case IDC_POPUP_PRESET_100:
                ApplyPreset(impl, 100);
                return 0;
            case IDC_POPUP_RESTORE_ALL:
                RestoreAllRows(impl);
                return 0;
            default:
                break;
            }
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void RegisterWindowClass(HINSTANCE instance, const wchar_t* name, WNDPROC proc, HBRUSH background) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = background;
    wc.lpszClassName = name;
    if (!RegisterClassExW(&wc)) {
        (void)GetLastError();
    }
}

} // namespace

OpacityPopup::OpacityPopup(OpacityController& controller, PopupListener* listener)
    : impl_(new PopupImpl(controller)) {
    impl_->listener = listener;
}

OpacityPopup::~OpacityPopup() {
    Destroy();
}

bool OpacityPopup::Create(HINSTANCE instance) {
    if (!impl_) return false;
    impl_->instance = instance;

    RegisterWindowClass(instance, kPopupClassName, PopupWndProc, nullptr);
    RegisterWindowClass(instance, kListClassName, ListWndProc, nullptr);
    RegisterWindowClass(instance, kRowClassName, RowWndProc, nullptr);
    RegisterWindowClass(instance, kHintClassName, HintWndProc, nullptr);

    impl_->hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kPopupClassName, L"", WS_POPUP | WS_CLIPCHILDREN,
        0, 0, S(impl_, kLogicalWidth), S(impl_, 160), nullptr, nullptr, instance, impl_);
    if (!impl_->hwnd) return false;

    impl_->listWnd = CreateWindowExW(
        0, kListClassName, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        0, 0, 10, 10, impl_->hwnd, nullptr, instance, impl_);

    struct ButtonDef {
        FlatButton* button;
        int id;
        const wchar_t* text;
    };
    ButtonDef defs[] = {
        {&impl_->btnClose, IDC_POPUP_CLOSE, L"×"},
        {&impl_->btnPreset25, IDC_POPUP_PRESET_25, L"25%"},
        {&impl_->btnPreset50, IDC_POPUP_PRESET_50, L"50%"},
        {&impl_->btnPreset75, IDC_POPUP_PRESET_75, L"75%"},
        {&impl_->btnPreset100, IDC_POPUP_PRESET_100, L"100%"},
        {&impl_->btnRestoreAll, IDC_POPUP_RESTORE_ALL, L"全部恢复"},
    };
    for (const auto& def : defs) {
        def.button->Create(impl_->hwnd, def.id, def.text, ButtonStyle::Secondary, 96);
        def.button->SetBackground(theme::kBg);
    }
    EnsureFonts(impl_, 96);
    return true;
}

void OpacityPopup::Destroy() {
    if (!impl_) return;
    if (impl_->hintHwnd && IsWindow(impl_->hintHwnd)) {
        KillTimer(impl_->hintHwnd, 1);
        DestroyWindow(impl_->hintHwnd);
    }
    impl_->hintHwnd = nullptr;
    if (impl_->hwnd && IsWindow(impl_->hwnd)) {
        DestroyWindow(impl_->hwnd);
    }
    impl_->hwnd = nullptr;
    impl_->listWnd = nullptr;
    impl_->rows.clear();

    if (impl_->appIcon) {
        DestroyIcon(impl_->appIcon);
        impl_->appIcon = nullptr;
    }
    HFONT fonts[] = {impl_->fontHeader, impl_->fontRowTitle, impl_->fontBody,
                     impl_->fontSmall, impl_->fontButton};
    for (HFONT font : fonts) {
        if (font) DeleteObject(font);
    }
    impl_->fontHeader = impl_->fontRowTitle = impl_->fontBody = impl_->fontSmall = impl_->fontButton = nullptr;
    delete impl_;
    impl_ = nullptr;
}

void OpacityPopup::ShowForApp(const ResolvedApp& app, POINT cursorPoint, bool hasMenuRect,
                              const RECT& menuRect, const TaskbarPopupConfig& cfg, int dpi) {
    if (!impl_ || !impl_->hwnd || app.windows.empty()) return;
    HideHint();

    impl_->cfg = cfg;
    EnsureFonts(impl_, dpi);

    if (impl_->appIcon) {
        DestroyIcon(impl_->appIcon);
        impl_->appIcon = nullptr;
    }
    impl_->appIcon = LoadWindowIcon(app.windows.front().hwnd, app.processPath);
    impl_->appName = app.applicationName.empty() ? app.processName : app.applicationName;
    if (impl_->lastPid != app.pid) {
        impl_->listScrollY = 0;
        impl_->lastPid = app.pid;
    }

    ReconcileRows(impl_, app);
    if (impl_->rows.empty()) return;

    int width = 0;
    int height = 0;
    ComputePopupSize(impl_, static_cast<int>(impl_->rows.size()), width, height);

    HMONITOR monitor = MonitorFromPoint(cursorPoint, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT work{0, 0, 1920, 1080};
    if (GetMonitorInfoW(monitor, &mi)) work = mi.rcWork;

    int x = 0;
    int y = 0;
    const bool nearMenu = cfg.position == L"near_menu" && hasMenuRect;
    if (nearMenu) {
        x = menuRect.right + S(impl_, 6);
        y = menuRect.top;
        if (x + width > work.right) x = menuRect.left - width - S(impl_, 6);
        if (y + height > work.bottom) y = work.bottom - height;
    } else {
        x = cursorPoint.x + S(impl_, 16);
        y = cursorPoint.y - height / 2;
        if (x + width > work.right) x = cursorPoint.x - width - S(impl_, 16);
        if (y < work.top) y = work.top;
        if (y + height > work.bottom) y = work.bottom - height;
    }
    if (x < work.left) x = work.left;
    if (x + width > work.right) x = std::max(work.left, work.right - width);
    if (y < work.top) y = work.top;
    if (y + height > work.bottom) y = std::max(work.top, work.bottom - height);

    SetWindowPos(impl_->hwnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
    LayoutPopup(impl_);
    UpdatePresetHighlight(impl_);
    impl_->appVisible = true;
    ShowWindow(impl_->hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(impl_->hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    InvalidateRect(impl_->hwnd, nullptr, TRUE);
}

void OpacityPopup::ShowFailureHint(POINT cursorPoint, const std::wstring& reason, int dpi) {
    if (!impl_ || !impl_->instance) return;
    Hide();
    EnsureFonts(impl_, dpi);

    if (!impl_->hintHwnd || !IsWindow(impl_->hintHwnd)) {
        impl_->hintHwnd = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
            kHintClassName, L"", WS_POPUP,
            0, 0, 10, 10, nullptr, nullptr, impl_->instance, impl_);
    }
    if (!impl_->hintHwnd) return;

    impl_->hintText = reason.empty() ? L"无法可靠识别任务栏图标对应的应用" : reason;
    const int width = S(impl_, 360);
    const int height = S(impl_, 104);
    HMONITOR monitor = MonitorFromPoint(cursorPoint, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT work{0, 0, 1920, 1080};
    if (GetMonitorInfoW(monitor, &mi)) work = mi.rcWork;

    int x = cursorPoint.x + S(impl_, 16);
    int y = cursorPoint.y - height - S(impl_, 12);
    if (x + width > work.right) x = cursorPoint.x - width - S(impl_, 16);
    if (x < work.left) x = work.left;
    if (y < work.top) y = cursorPoint.y + S(impl_, 16);
    if (y + height > work.bottom) y = work.bottom - height;
    if (y < work.top) y = work.top;

    KillTimer(impl_->hintHwnd, 1);
    SetWindowPos(impl_->hintHwnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, S(impl_, 16), S(impl_, 16));
    if (region) {
        if (!SetWindowRgn(impl_->hintHwnd, region, TRUE)) DeleteObject(region);
    }
    InvalidateRect(impl_->hintHwnd, nullptr, TRUE);
    ShowWindow(impl_->hintHwnd, SW_SHOWNOACTIVATE);
    SetTimer(impl_->hintHwnd, 1, 3200, nullptr);
}

void OpacityPopup::Hide() {
    if (impl_) ClosePopupWindow(impl_);
}

void OpacityPopup::HideHint() {
    if (!impl_ || !impl_->hintHwnd) return;
    KillTimer(impl_->hintHwnd, 1);
    if (IsWindow(impl_->hintHwnd)) ShowWindow(impl_->hintHwnd, SW_HIDE);
}

bool OpacityPopup::IsVisible() const {
    return impl_ && impl_->hwnd && impl_->appVisible && IsWindowVisible(impl_->hwnd);
}

bool OpacityPopup::IsHintVisible() const {
    return impl_ && impl_->hintHwnd && IsWindowVisible(impl_->hintHwnd);
}

bool OpacityPopup::IsPointInside(POINT screenPoint) const {
    if (!impl_) return false;
    if (impl_->hwnd && IsWindowVisible(impl_->hwnd)) {
        RECT rc{};
        if (GetWindowRect(impl_->hwnd, &rc) && PtInRect(&rc, screenPoint)) return true;
    }
    if (impl_->hintHwnd && IsWindowVisible(impl_->hintHwnd)) {
        RECT rc{};
        if (GetWindowRect(impl_->hintHwnd, &rc) && PtInRect(&rc, screenPoint)) return true;
    }
    return false;
}

bool OpacityPopup::PreTranslateWheel(MSG& msg) {
    if (!impl_ || msg.message != WM_MOUSEWHEEL) return false;
    if (!impl_->hwnd || !IsWindowVisible(impl_->hwnd)) return false;
    const POINT pt{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
    RECT rc{};
    if (!GetWindowRect(impl_->hwnd, &rc) || !PtInRect(&rc, pt)) return false;
    SendMessageW(impl_->hwnd, WM_MOUSEWHEEL, msg.wParam, msg.lParam);
    return true;
}
