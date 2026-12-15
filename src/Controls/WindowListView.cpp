#include "Controls/WindowListView.h"

#include "Theme.h"
#include "Utils.h"

#include <windowsx.h>

#include <algorithm>
#include <cstddef>
#include <unordered_map>

WindowListView::~WindowListView() {
    Destroy();
}

const wchar_t* WindowListView::ClassName() {
    return L"WindowOpacity.WindowList";
}

void WindowListView::RegisterClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &WindowListView::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc)) {
        (void)GetLastError();
    }
}

bool WindowListView::Create(HWND parent, RowListener* listener, int dpi,
                            HFONT rowTitleFont, HFONT rowMetaFont, HFONT buttonFont) {
    listener_ = listener;
    dpi_ = dpi > 0 ? dpi : 96;
    rowTitleFont_ = rowTitleFont;
    rowMetaFont_ = rowMetaFont;
    buttonFont_ = buttonFont;
    hwnd_ = CreateWindowExW(
        0, ClassName(), L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(0)),
        GetModuleHandleW(nullptr), this);
    return hwnd_ != nullptr;
}

void WindowListView::Destroy() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    rows_.clear();
}

void WindowListView::SetFonts(int dpi, HFONT rowTitleFont, HFONT rowMetaFont, HFONT buttonFont) {
    dpi_ = dpi > 0 ? dpi : 96;
    rowTitleFont_ = rowTitleFont;
    rowMetaFont_ = rowMetaFont;
    buttonFont_ = buttonFont;
    for (auto& row : rows_) {
        row->SetFonts(dpi_, rowTitleFont_, rowMetaFont_, buttonFont_);
    }
    Layout();
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

int WindowListView::RowHeight() const {
    return MulDiv(78, dpi_, 96);
}

int WindowListView::PadTop() const {
    return MulDiv(4, dpi_, 96);
}

int WindowListView::PadBottom() const {
    return MulDiv(10, dpi_, 96);
}

int WindowListView::ContentHeight(int visibleCount) const {
    return PadTop() + visibleCount * RowHeight() + PadBottom();
}

int WindowListView::MaxScroll(int clientHeight, int visibleCount) const {
    const int content = ContentHeight(visibleCount);
    return std::max(0, content - clientHeight);
}

bool WindowListView::MatchesFilter(const RowData& data) const {
    if (filter_.empty()) return true;
    return utils::ContainsIgnoreCase(data.title, filter_) ||
           utils::ContainsIgnoreCase(data.processName, filter_) ||
           utils::ContainsIgnoreCase(data.className, filter_) ||
           utils::ContainsIgnoreCase(data.processPath, filter_);
}

size_t WindowListView::VisibleCount() const {
    size_t count = 0;
    for (const auto& row : rows_) {
        if (MatchesFilter(row->Data())) ++count;
    }
    return count;
}

bool WindowListView::IsDraggingSlider() const {
    HWND capture = GetCapture();
    if (!capture || !hwnd_) return false;
    HWND current = capture;
    while (current && current != hwnd_) {
        current = GetParent(current);
    }
    return current == hwnd_;
}

RowData WindowListView::BuildNewRowData(const ScannedWindow& s, WindowStateManager& manager, bool selfElevated) {
    RowData rd;
    rd.hwnd = s.hwnd;
    rd.pid = s.pid;
    rd.startTime = s.processStartTime;
    rd.processPath = s.processPath;
    rd.processName = s.processName;
    rd.className = s.className;
    rd.title = s.title;
    rd.hasTitle = s.hasTitle;
    rd.visible = s.visible;
    rd.minimized = s.minimized;
    rd.cloaked = s.cloaked;
    rd.isUWP = s.isUWP;
    rd.isShellWindow = s.isShellWindow;
    rd.isElevated = s.isElevated;
    rd.needsAdmin = s.isElevated && !selfElevated;
    rd.controlsDisabled = rd.needsAdmin;
    const RiskInfo risk = manager.Inspect(s.hwnd);
    rd.originallyLayered = risk.originallyLayered;
    rd.layeredRisk = risk.lossyRestore;
    rd.percent = manager.ReadCurrentPercent(s.hwnd);
    rd.modified = false;
    rd.configAttempted = false;
    rd.icon = LoadWindowIcon(s.hwnd, s.processPath);
    return rd;
}

bool WindowListView::RowsSameInstance(const RowData& row, const ScannedWindow& s) {
    if (row.hwnd != s.hwnd) return false;
    if (row.pid != s.pid) return false;
    if (row.className != s.className) return false;
    if (row.startTime != 0 && s.processStartTime != 0 && row.startTime != s.processStartTime) return false;
    return true;
}

bool WindowListView::UpdateRowFromScan(WindowRow* row, const ScannedWindow& s,
                                       WindowStateManager& manager, bool selfElevated) {
    RowData& d = row->MutableData();
    bool changed = false;

    auto setStr = [&changed](std::wstring& field, const std::wstring& value) {
        if (field != value) {
            field = value;
            changed = true;
        }
    };
    auto setBool = [&changed](bool& field, bool value) {
        if (field != value) {
            field = value;
            changed = true;
        }
    };

    setStr(d.processPath, s.processPath);
    setStr(d.processName, s.processName);
    setStr(d.title, s.title);
    setBool(d.hasTitle, s.hasTitle);
    setBool(d.visible, s.visible);
    setBool(d.minimized, s.minimized);
    setBool(d.cloaked, s.cloaked);
    setBool(d.isUWP, s.isUWP);
    setBool(d.isShellWindow, s.isShellWindow);
    setBool(d.isElevated, s.isElevated);

    const bool needsAdmin = s.isElevated && !selfElevated;
    setBool(d.needsAdmin, needsAdmin);
    setBool(d.controlsDisabled, needsAdmin);

    const RiskInfo risk = manager.Inspect(s.hwnd);
    setBool(d.originallyLayered, risk.originallyLayered);
    setBool(d.layeredRisk, risk.lossyRestore);

    const bool modified = manager.IsModified(s.hwnd, s.pid, s.processStartTime);
    setBool(d.modified, modified);
    if (modified) {
        const int applied = manager.GetAppliedPercent(s.hwnd, s.pid, s.processStartTime);
        if (applied >= 0 && applied != d.percent) {
            d.percent = applied;
            changed = true;
        }
    }

    if (changed) {
        row->RefreshFromData();
    }
    return changed;
}

void WindowListView::ApplyScan(const std::vector<ScannedWindow>& scanned,
                               WindowStateManager& manager, bool selfElevated) {
    if (!hwnd_) return;
    manager.PruneDeadWindows();

    std::unordered_map<HWND, size_t> byHwnd;
    byHwnd.reserve(rows_.size());
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i]->Data().hwnd) {
            byHwnd[rows_[i]->Data().hwnd] = i;
        }
    }

    std::vector<bool> matched(rows_.size(), false);

    for (const auto& s : scanned) {
        size_t existingIndex = static_cast<size_t>(-1);
        auto it = byHwnd.find(s.hwnd);
        if (it != byHwnd.end()) {
            const size_t idx = it->second;
            if (!matched[idx] && RowsSameInstance(rows_[idx]->Data(), s)) {
                existingIndex = idx;
            }
        }

        if (existingIndex != static_cast<size_t>(-1)) {
            matched[existingIndex] = true;
            UpdateRowFromScan(rows_[existingIndex].get(), s, manager, selfElevated);
        } else {
            RowData rd = BuildNewRowData(s, manager, selfElevated);
            auto row = std::make_unique<WindowRow>();
            if (row->Create(hwnd_, this, dpi_, rowTitleFont_, rowMetaFont_, buttonFont_, rd)) {
                rows_.push_back(std::move(row));
                matched.push_back(true);
            } else {
                // WindowRow::Create cleans up the icon on failure.
                rd.icon = nullptr;
            }
        }
    }

    // Remove rows whose window no longer exists (or whose HWND was reused).
    for (size_t i = rows_.size(); i > 0; --i) {
        const size_t idx = i - 1;
        if (idx < matched.size() && !matched[idx]) {
            rows_[idx]->Destroy();
            rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(idx));
        }
    }

    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void WindowListView::SetFilter(const std::wstring& filter) {
    filter_ = utils::ToLower(filter);
    if (!hwnd_) return;
    scrollY_ = 0;
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void WindowListView::UpdateScrollInfo() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int clientH = rc.bottom - rc.top;
    const int visible = static_cast<int>(VisibleCount());
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    const int contentH = ContentHeight(visible);
    si.nMax = contentH > 0 ? contentH - 1 : 0;
    si.nPage = clientH > 0 ? static_cast<UINT>(clientH) : 1;
    si.nPos = scrollY_;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
}

void WindowListView::Layout() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int clientW = rc.right - rc.left;
    const int clientH = rc.bottom - rc.top;
    if (clientW <= 0 || clientH <= 0) return;

    const int visible = static_cast<int>(VisibleCount());
    const int maxScroll = MaxScroll(clientH, visible);
    scrollY_ = std::clamp(scrollY_, 0, maxScroll);

    const int rowH = RowHeight();
    int index = 0;
    for (auto& row : rows_) {
        if (!MatchesFilter(row->Data())) {
            row->Place(0, 0, clientW, rowH, false);
            continue;
        }
        const int y = PadTop() + index * rowH - scrollY_;
        row->Place(0, y, clientW, rowH, true);
        ++index;
    }
    UpdateScrollInfo();
}

void WindowListView::HandleScroll(int scrollCode, HWND /*scrollBar*/) {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int clientH = rc.bottom - rc.top;
    const int visible = static_cast<int>(VisibleCount());
    const int maxScroll = MaxScroll(clientH, visible);
    const int oldScroll = scrollY_;

    switch (scrollCode) {
    case SB_LINEUP:
        scrollY_ -= MulDiv(40, dpi_, 96);
        break;
    case SB_LINEDOWN:
        scrollY_ += MulDiv(40, dpi_, 96);
        break;
    case SB_PAGEUP:
        scrollY_ -= clientH * 9 / 10;
        break;
    case SB_PAGEDOWN:
        scrollY_ += clientH * 9 / 10;
        break;
    case SB_TOP:
        scrollY_ = 0;
        break;
    case SB_BOTTOM:
        scrollY_ = maxScroll;
        break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_TRACKPOS;
        if (GetScrollInfo(hwnd_, SB_VERT, &si)) {
            scrollY_ = si.nTrackPos;
        }
        break;
    }
    default:
        break;
    }

    scrollY_ = std::clamp(scrollY_, 0, maxScroll);
    if (scrollY_ != oldScroll) {
        Layout();
    }
}

void WindowListView::Paint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(dc, &rc, theme::Brush(theme::kBg));

    if (VisibleCount() == 0 && rc.bottom > rc.top) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme::kTextMuted);
        const HGDIOBJ oldFont = rowMetaFont_ ? SelectObject(dc, rowMetaFont_) : nullptr;
        RECT tr = rc;
        tr.top += MulDiv(48, dpi_, 96);
        const wchar_t* text = filter_.empty() ? L"未发现顶层窗口" : L"没有匹配的窗口";
        DrawTextW(dc, text, -1, &tr, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        if (oldFont) SelectObject(dc, oldFont);
    }
    EndPaint(hwnd, &ps);
}

void WindowListView::OnRowOpacityChanged(WindowRow* row, int percent) {
    if (listener_) listener_->OnRowOpacityChanged(row, percent);
}

void WindowListView::OnRowRestoreRequested(WindowRow* row) {
    if (listener_) listener_->OnRowRestoreRequested(row);
}

LRESULT CALLBACK WindowListView::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WindowListView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<WindowListView*>(cs->lpCreateParams);
        if (!self) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WindowListView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT WindowListView::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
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
    case WM_SIZE:
        Layout();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_VSCROLL:
        HandleScroll(LOWORD(wp), reinterpret_cast<HWND>(lp));
        return 0;
    case WM_MOUSEWHEEL: {
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (delta == 0) return 0;
        const int step = RowHeight() * 2;
        const int move = -(delta * step) / WHEEL_DELTA;
        const int oldScroll = scrollY_;
        scrollY_ += move;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int maxScroll = MaxScroll(rc.bottom - rc.top, static_cast<int>(VisibleCount()));
        scrollY_ = std::clamp(scrollY_, 0, maxScroll);
        if (scrollY_ != oldScroll) {
            Layout();
        }
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
