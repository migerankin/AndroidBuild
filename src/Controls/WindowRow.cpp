#include "Controls/WindowRow.h"

#include "Resource.h"
#include "Theme.h"
#include "Utils.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>

std::wstring RowData::IdentityKey() const {
    return utils::MakeWindowIdentityKey(processPath, processName, className, title);
}

WindowRow::~WindowRow() {
    Destroy();
    if (data_.icon) {
        DestroyIcon(data_.icon);
        data_.icon = nullptr;
    }
}

const wchar_t* WindowRow::ClassName() {
    return L"WindowOpacity.Row";
}

void WindowRow::RegisterClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &WindowRow::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc)) {
        (void)GetLastError();
    }
}

int WindowRow::S(int value) const {
    return MulDiv(value, dpi_, 96);
}

bool WindowRow::Create(HWND parent, RowListener* listener, int dpi,
                       HFONT titleFont, HFONT metaFont, HFONT buttonFont, const RowData& data) {
    listener_ = listener;
    dpi_ = dpi > 0 ? dpi : 96;
    titleFont_ = titleFont;
    metaFont_ = metaFont;
    buttonFont_ = buttonFont;
    data_ = data;

    hwnd_ = CreateWindowExW(
        0, ClassName(), L"",
        WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        hwnd_ = nullptr;
        track_ = nullptr;
        if (data_.icon) {
            DestroyIcon(data_.icon);
            data_.icon = nullptr;
        }
        return false;
    }

    track_ = CreateWindowExW(
        0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
        0, 0, 10, 10, hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_ROW_TRACKBAR)),
        GetModuleHandleW(nullptr), nullptr);
    if (track_) {
        SendMessageW(track_, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessageW(track_, TBM_SETPAGESIZE, 0, 10);
        SendMessageW(track_, TBM_SETPOS, TRUE, data_.percent);
        if (metaFont_) SendMessageW(track_, WM_SETFONT, reinterpret_cast<WPARAM>(metaFont_), TRUE);
    }

    restoreButton_.Create(hwnd_, IDC_ROW_RESTORE, L"恢复", ButtonStyle::Secondary, dpi_);
    restoreButton_.SetBackground(theme::kRow);
    restoreButton_.SetFont(buttonFont_);
    SyncControls();
    RelayoutChildren();
    return true;
}

void WindowRow::Destroy() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    track_ = nullptr;
}

void WindowRow::SetFonts(int dpi, HFONT titleFont, HFONT metaFont, HFONT buttonFont) {
    dpi_ = dpi > 0 ? dpi : 96;
    titleFont_ = titleFont;
    metaFont_ = metaFont;
    buttonFont_ = buttonFont;
    if (track_ && metaFont_) {
        SendMessageW(track_, WM_SETFONT, reinterpret_cast<WPARAM>(metaFont_), TRUE);
    }
    restoreButton_.SetDpi(dpi_);
    restoreButton_.SetFont(buttonFont_);
    RelayoutChildren();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void WindowRow::SyncControls() {
    if (track_) {
        const int current = static_cast<int>(SendMessageW(track_, TBM_GETPOS, 0, 0));
        if (current != data_.percent) {
            SendMessageW(track_, TBM_SETPOS, TRUE, data_.percent);
        }
        EnableWindow(track_, data_.controlsDisabled ? FALSE : TRUE);
    }
    restoreButton_.SetEnabled(data_.modified && !data_.controlsDisabled);
}

void WindowRow::RefreshFromData() {
    SyncControls();
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        InvalidateRect(hwnd_, &pctRect_, FALSE);
    }
    if (track_) {
        InvalidateRect(track_, nullptr, FALSE);
    }
}

void WindowRow::Place(int x, int y, int w, int h, bool show) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (!show) {
        if (laidVisible_) {
            ShowWindow(hwnd_, SW_HIDE);
            laidVisible_ = false;
        }
        return;
    }
    const bool geomChanged = (x != laidX_ || y != laidY_ || w != laidW_ || h != laidH_);
    if (geomChanged) {
        SetWindowPos(hwnd_, nullptr, x, y, w, h,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        laidX_ = x;
        laidY_ = y;
        laidW_ = w;
        laidH_ = h;
    }
    if (!laidVisible_) {
        ShowWindow(hwnd_, SW_SHOWNA);
        laidVisible_ = true;
    }
}

void WindowRow::RelayoutChildren() {
    if (!IsWindow(hwnd_)) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int iconSize = S(34);
    const int iconX = S(16);
    const int iconY = (h - iconSize) / 2;
    iconRect_ = {iconX, iconY, iconX + iconSize, iconY + iconSize};

    const int padX = S(14);
    const int btnW = S(74);
    const int btnH = S(30);
    const int btnX = w - padX - btnW;
    const int btnY = (h - btnH) / 2;
    restoreButton_.Move(btnX, btnY, btnW, btnH);

    const int pctW = S(46);
    const int pctRight = btnX - S(6);
    const int pctLeft = pctRight - pctW;

    const int trackH = S(26);
    int trackW = S(180);
    int trackX = pctLeft - S(6) - trackW;
    const int minTrackX = iconRect_.right + S(60);
    if (trackX < minTrackX) {
        trackX = minTrackX;
        trackW = std::max(S(60), pctLeft - S(8) - trackX);
    }
    const int trackY = (h - trackH) / 2;
    if (track_) {
        MoveWindow(track_, trackX, trackY, trackW, trackH, TRUE);
    }
    pctRect_ = {pctLeft, trackY, pctRight, trackY + trackH};

    const int textLeft = iconRect_.right + S(12);
    const int textRight = std::max(textLeft + S(40), trackX - S(12));
    titleRect_ = {textLeft, S(12), textRight, S(12) + S(22)};
    metaRect_ = {textLeft, S(37), textRight, S(37) + S(19)};
}

std::wstring WindowRow::BuildMetaText() const {
    std::wstring text = data_.processName.empty() ? L"未知进程" : data_.processName;
    auto append = [&text](const std::wstring& part) {
        if (part.empty()) return;
        text += L"  ·  ";
        text += part;
    };
    if (!data_.error.empty()) {
        append(L"错误：" + data_.error);
        return text;
    }
    if (!data_.hasTitle) append(L"无标题窗口");
    if (!data_.visible) append(L"已隐藏");
    if (data_.minimized) append(L"已最小化");
    if (data_.isUWP) append(L"UWP 窗口");
    if (data_.cloaked) append(L"DWM Cloaked");
    if (data_.needsAdmin) append(L"需要管理员权限（请以管理员身份运行）");
    if (data_.layeredRisk) append(L"原始 Layered 属性不可读，恢复可能不完整");
    if (data_.isShellWindow) append(L"系统外壳窗口");
    return text;
}

void WindowRow::Paint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right;
    const int h = rc.bottom;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return;
    }
    const HGDIOBJ oldBmp = SelectObject(mem, bmp);
    SetBkMode(mem, TRANSPARENT);

    FillRect(mem, &rc, theme::Brush(theme::kBg));

    RECT card{S(8), S(4), w - S(8), h - S(3)};
    if (card.right > card.left && card.bottom > card.top) {
        const COLORREF border = hover_ ? theme::kBorderHover : theme::kBorder;
        theme::FillRoundRect(mem, card, S(10), theme::kRow, border, 1);
    }

    if (data_.icon) {
        const int iw = iconRect_.right - iconRect_.left;
        const int ih = iconRect_.bottom - iconRect_.top;
        DrawIconEx(mem, iconRect_.left, iconRect_.top, data_.icon, iw, ih, 0, nullptr, DI_NORMAL);
    } else {
        theme::FillRoundRect(mem, iconRect_, S(6), theme::kControlBg, theme::kBorder, 1);
    }

    std::wstring title = data_.hasTitle ? data_.title : (data_.processName.empty() ? L"无标题窗口" : data_.processName);
    theme::DrawTextEllipsis(mem, title, titleRect_, theme::kText, titleFont_,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const std::wstring meta = BuildMetaText();
    COLORREF metaColor = theme::kTextDim;
    if (!data_.error.empty()) {
        metaColor = theme::kError;
    } else if (data_.needsAdmin || data_.layeredRisk || data_.isShellWindow) {
        metaColor = theme::kWarning;
    }
    theme::DrawTextEllipsis(mem, meta, metaRect_, metaColor, metaFont_,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Percentage text
    const std::wstring pctText = std::to_wstring(data_.percent) + L"%";
    COLORREF pctColor = theme::kTextDim;
    if (data_.controlsDisabled) {
        pctColor = theme::kTextMuted;
    } else if (data_.modified) {
        pctColor = theme::kAccent;
    }
    const HGDIOBJ oldFont = metaFont_ ? SelectObject(mem, metaFont_) : nullptr;
    SetTextColor(mem, pctColor);
    RECT pr = pctRect_;
    DrawTextW(mem, pctText.c_str(), -1, &pr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (oldFont) SelectObject(mem, oldFont);

    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);

    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void WindowRow::DrawTrackChannel(HDC dc) {
    if (!track_) return;
    RECT rc{};
    GetClientRect(track_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    FillRect(dc, &rc, theme::Brush(theme::kRow));

    const int barH = std::max(2, S(5));
    const int cy = h / 2;
    const int margin = S(7);
    const int left = margin;
    const int right = w - margin;
    if (right <= left) return;
    const int top = cy - barH / 2;
    const RECT bar{left, top, right, top + barH};
    const COLORREF trackColor = data_.controlsDisabled ? theme::kControlBg : theme::kTrackBg;
    theme::FillRoundRect(dc, bar, barH / 2, trackColor, 0, 0);

    double ratio = static_cast<double>(data_.percent) / 100.0;
    ratio = std::clamp(ratio, 0.0, 1.0);
    const int fillRight = left + static_cast<int>((right - left) * ratio + 0.5);
    if (fillRight > left + 1) {
        const COLORREF accent = data_.controlsDisabled ? theme::kTextMuted : theme::kAccent;
        if (fillRight - left >= barH) {
            const RECT fill{left, top, fillRight, top + barH};
            theme::FillRoundRect(dc, fill, barH / 2, accent, 0, 0);
        } else {
            const RECT fill{left, top, fillRight, top + barH};
            FillRect(dc, &fill, theme::Brush(accent));
        }
    }
}

void WindowRow::HandleTrackScroll() {
    if (!track_) return;
    if (data_.controlsDisabled) return;
    int pos = static_cast<int>(SendMessageW(track_, TBM_GETPOS, 0, 0));
    pos = std::clamp(pos, 0, 100);
    if (pos == data_.percent) return;
    data_.percent = pos;
    if (hwnd_) {
        InvalidateRect(hwnd_, &pctRect_, FALSE);
    }
    if (track_) {
        InvalidateRect(track_, nullptr, FALSE);
    }
    NotifyOpacity();
}

void WindowRow::NotifyOpacity() {
    if (listener_) {
        listener_->OnRowOpacityChanged(this, data_.percent);
    }
}

LRESULT CALLBACK WindowRow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WindowRow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<WindowRow*>(cs->lpCreateParams);
        if (!self) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WindowRow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT WindowRow::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCREATE:
        return TRUE;
    case WM_NCDESTROY:
        hwnd_ = nullptr;
        track_ = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_SIZE:
        RelayoutChildren();
        return 0;
    case WM_MOUSEMOVE: {
        if (!tracked_) {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            tracked_ = true;
        }
        if (!hover_) {
            hover_ = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracked_ = false;
        if (hover_) {
            hover_ = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL: {
        HWND parent = GetParent(hwnd);
        if (parent) {
            SendMessageW(parent, WM_MOUSEWHEEL, wp, lp);
        }
        return 0;
    }
    case WM_HSCROLL: {
        if (reinterpret_cast<HWND>(lp) == track_) {
            HandleTrackScroll();
            return 0;
        }
        break;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm && nm->hwndFrom == track_ && nm->code == NM_CUSTOMDRAW) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(nm);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYITEMDRAW;
            }
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                if (cd->dwItemSpec == TBCD_CHANNEL) {
                    DrawTrackChannel(cd->hdc);
                    return CDRF_SKIPDEFAULT;
                }
                if (cd->dwItemSpec == TBCD_TICS) {
                    return CDRF_SKIPDEFAULT;
                }
                return CDRF_DODEFAULT;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        const int code = HIWORD(wp);
        if (id == IDC_ROW_RESTORE && code == BN_CLICKED) {
            if (data_.modified && !data_.controlsDisabled && listener_) {
                listener_->OnRowRestoreRequested(this);
            }
            return 0;
        }
        break;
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
