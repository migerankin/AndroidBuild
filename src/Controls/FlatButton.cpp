#include "Controls/FlatButton.h"

#include "Theme.h"

#include <windowsx.h>

FlatButton::~FlatButton() {
    Destroy();
}

const wchar_t* FlatButton::ClassName() {
    return L"WindowOpacity.FlatButton";
}

void FlatButton::RegisterClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &FlatButton::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc)) {
        // Class may already be registered; ignore ERROR_CLASS_ALREADY_EXISTS.
        (void)GetLastError();
    }
}

int FlatButton::Scale(int value) const {
    return MulDiv(value, dpi_, 96);
}

bool FlatButton::Create(HWND parent, int controlId, const std::wstring& text, ButtonStyle style, int dpi) {
    Destroy();
    style_ = style;
    dpi_ = dpi > 0 ? dpi : 96;
    hwnd_ = CreateWindowExW(
        0, ClassName(), text.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS,
        0, 0, 10, 10, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)),
        GetModuleHandleW(nullptr), this);
    return hwnd_ != nullptr;
}

void FlatButton::Destroy() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void FlatButton::SetText(const std::wstring& text) {
    if (hwnd_) {
        SetWindowTextW(hwnd_, text.c_str());
    }
}

void FlatButton::SetStyle(ButtonStyle style) {
    if (style_ == style) return;
    style_ = style;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FlatButton::SetEnabled(bool enabled) {
    if (!hwnd_) return;
    if (enabled_ == enabled) return;
    EnableWindow(hwnd_, enabled ? TRUE : FALSE);
}

void FlatButton::SetFont(HFONT font) {
    font_ = font;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void FlatButton::SetBackground(COLORREF color) {
    bgColor_ = color;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void FlatButton::SetDpi(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void FlatButton::Move(int x, int y, int w, int h) {
    if (!hwnd_) return;
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    const int curW = rc.right - rc.left;
    const int curH = rc.bottom - rc.top;
    if (curW == w && curH == h) {
        POINT pt{rc.left, rc.top};
        HWND parent = GetParent(hwnd_);
        if (parent) ScreenToClient(parent, &pt);
        if (pt.x == x && pt.y == y) return;
    }
    SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void FlatButton::NotifyParent() {
    if (!hwnd_) return;
    HWND parent = GetParent(hwnd_);
    if (!parent) return;
    const int id = GetDlgCtrlID(hwnd_);
    SendMessageW(parent, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(hwnd_));
}

void FlatButton::Paint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    FillRect(dc, &rc, theme::Brush(bgColor_));

    COLORREF fill = theme::kControlBg;
    COLORREF border = theme::kBorder;
    COLORREF textColor = theme::kText;

    if (style_ == ButtonStyle::Primary) {
        fill = theme::kAccent;
        border = theme::kAccent;
        textColor = RGB(255, 255, 255);
        if (pressed_ && enabled_) {
            fill = theme::kAccentPressed;
            border = theme::kAccentPressed;
        } else if (hover_ && enabled_) {
            fill = theme::kAccentHover;
            border = theme::kAccentHover;
        }
    } else if (style_ == ButtonStyle::Danger) {
        fill = theme::kControlBg;
        border = RGB(120, 48, 48);
        textColor = theme::kError;
        if (pressed_ && enabled_) {
            fill = RGB(60, 28, 28);
        } else if (hover_ && enabled_) {
            fill = RGB(46, 30, 34);
            border = theme::kError;
        }
    } else {
        if (pressed_ && enabled_) {
            fill = theme::kControlPressed;
        } else if (hover_ && enabled_) {
            fill = theme::kControlHover;
            border = theme::kBorderHover;
        }
    }

    if (!enabled_) {
        fill = theme::kControlBg;
        border = theme::kBorder;
        textColor = theme::kTextMuted;
    }

    theme::FillRoundRect(dc, rc, Scale(6), fill, border, 1);

    wchar_t text[256] = {};
    GetWindowTextW(hwnd, text, 256);
    const HGDIOBJ oldFont = font_ ? SelectObject(dc, font_) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, textColor);
    RECT tr = rc;
    DrawTextW(dc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (oldFont) SelectObject(dc, oldFont);

    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK FlatButton::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FlatButton* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<FlatButton*>(cs->lpCreateParams);
        if (!self) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<FlatButton*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT FlatButton::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCREATE:
        return TRUE;
    case WM_NCDESTROY:
        hwnd_ = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        Paint(hwnd);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, enabled_ ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!tracked_) {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            tracked_ = true;
        }
        if (enabled_ && !hover_) {
            hover_ = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        tracked_ = false;
        if (hover_) {
            hover_ = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (GetCapture() != hwnd) pressed_ = false;
        return 0;
    case WM_LBUTTONDOWN:
        if (enabled_) {
            pressed_ = true;
            SetCapture(hwnd);
            SetFocus(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (pressed_) {
            const bool wasPressed = pressed_;
            pressed_ = false;
            if (GetCapture() == hwnd) ReleaseCapture();
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const bool inside = PtInRect(&rc, pt) != FALSE;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (wasPressed && inside && enabled_) {
                NotifyParent();
            }
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (pressed_) {
            pressed_ = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (enabled_ && (wp == VK_SPACE || wp == VK_RETURN)) {
            NotifyParent();
            return 0;
        }
        break;
    case WM_ENABLE:
        enabled_ = (wp != FALSE);
        if (!enabled_) {
            pressed_ = false;
            hover_ = false;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_SETTEXT: {
        const LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
        InvalidateRect(hwnd, nullptr, FALSE);
        return result;
    }
    case WM_GETDLGCODE:
        return DLGC_BUTTON | DLGC_WANTCHARS;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
