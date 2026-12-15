#include "TaskbarMonitor.h"

#include "Resource.h"

#include <string>

namespace {

TaskbarMonitor* g_monitor = nullptr;

bool IsTaskbarClass(const std::wstring& cls) {
    return cls == L"Shell_TrayWnd" || cls == L"Shell_SecondaryTrayWnd";
}

bool IsTrayClass(const std::wstring& cls) {
    return cls == L"TrayNotifyWnd" ||
           cls == L"TrayClockWClass" ||
           cls == L"TrayShowDesktopButtonWClass" ||
           cls == L"NotifyIconOverflowWindow" ||
           cls == L"TopLevelWindowForOverflowXamlIsland";
}

std::wstring ClassNameOf(HWND hwnd) {
    wchar_t buffer[128] = {};
    const int len = GetClassNameW(hwnd, buffer, 128);
    if (len <= 0) return L"";
    return std::wstring(buffer, static_cast<size_t>(len));
}

struct TaskbarSearch {
    POINT pt{};
    HWND found = nullptr;
};

BOOL CALLBACK EnumTaskbarProc(HWND hwnd, LPARAM lParam) {
    auto* search = reinterpret_cast<TaskbarSearch*>(lParam);
    if (!search || !IsWindowVisible(hwnd)) return TRUE;
    if (!IsTaskbarClass(ClassNameOf(hwnd))) return TRUE;
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    if (PtInRect(&rc, search->pt)) {
        search->found = hwnd;
        return FALSE;
    }
    return TRUE;
}

struct TrayChildSearch {
    POINT pt{};
    bool inTray = false;
};

BOOL CALLBACK EnumTrayChildProc(HWND hwnd, LPARAM lParam) {
    auto* search = reinterpret_cast<TrayChildSearch*>(lParam);
    if (!search || !IsWindowVisible(hwnd)) return TRUE;
    if (!IsTrayClass(ClassNameOf(hwnd))) return TRUE;
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    if (PtInRect(&rc, search->pt)) {
        search->inTray = true;
        return FALSE;
    }
    return TRUE;
}

} // namespace

TaskbarMonitor::~TaskbarMonitor() {
    SetEnabled(false, nullptr);
}

void TaskbarMonitor::SetEnabled(bool enabled, HWND targetHwnd) {
    target_ = targetHwnd;
    if (enabled) {
        g_monitor = this;
        if (!mouseHook_) {
            mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, &TaskbarMonitor::MouseProc,
                                           GetModuleHandleW(nullptr), 0);
        }
        if (!keyHook_) {
            keyHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &TaskbarMonitor::KeyboardProc,
                                         GetModuleHandleW(nullptr), 0);
        }
        enabled_ = (mouseHook_ != nullptr || keyHook_ != nullptr);
    } else {
        if (mouseHook_) {
            UnhookWindowsHookEx(mouseHook_);
            mouseHook_ = nullptr;
        }
        if (keyHook_) {
            UnhookWindowsHookEx(keyHook_);
            keyHook_ = nullptr;
        }
        if (g_monitor == this) g_monitor = nullptr;
        enabled_ = false;
        hasPendingRightClick_ = false;
        hasPendingMouseDown_ = false;
        pendingRightClick_.valid = false;
    }
}

bool TaskbarMonitor::TakeRightClickInfo(TaskbarClickInfo& out) {
    if (!hasPendingRightClick_) return false;
    out = pendingRightClick_;
    hasPendingRightClick_ = false;
    return true;
}

bool TaskbarMonitor::TakeMouseDownPoint(POINT& out) {
    if (!hasPendingMouseDown_) return false;
    out = pendingMouseDown_;
    hasPendingMouseDown_ = false;
    return true;
}

TaskbarHitInfo TaskbarMonitor::HitTest(const TaskbarClickInfo& click) {
    TaskbarHitInfo hit;
    if (!click.valid) return hit;

    HWND root = nullptr;
    HWND current = click.hwndUnderCursor;
    for (int i = 0; i < 24 && current; ++i) {
        if (IsTaskbarClass(ClassNameOf(current))) {
            root = current;
            break;
        }
        HWND parent = GetParent(current);
        if (!parent) break;
        current = parent;
    }

    // Windows 11 taskbar can be overlaid by a XAML island top-level window;
    // fall back to geometric hit testing against visible taskbar windows.
    if (!root) {
        TaskbarSearch search;
        search.pt = click.pt;
        EnumWindows(EnumTaskbarProc, reinterpret_cast<LPARAM>(&search));
        root = search.found;
    }
    if (!root) return hit;

    RECT rc{};
    if (!GetWindowRect(root, &rc)) return hit;
    if (!PtInRect(&rc, click.pt)) return hit;

    hit.onTaskbar = true;
    hit.taskbarHwnd = root;
    hit.taskbarRect = rc;
    hit.horizontal = (rc.right - rc.left) >= (rc.bottom - rc.top);

    HWND node = click.hwndUnderCursor;
    for (int i = 0; i < 24 && node; ++i) {
        if (IsTrayClass(ClassNameOf(node))) {
            hit.inTrayZone = true;
            break;
        }
        HWND parent = GetParent(node);
        if (!parent) break;
        node = parent;
    }
    if (!hit.inTrayZone) {
        TrayChildSearch search;
        search.pt = click.pt;
        EnumChildWindows(root, EnumTrayChildProc, reinterpret_cast<LPARAM>(&search));
        hit.inTrayZone = search.inTray;
    }
    return hit;
}

void TaskbarMonitor::OnMouse(WPARAM wp, const MSLLHOOKSTRUCT* info) {
    if (!info || !target_) return;

    if (wp == WM_RBUTTONDOWN) {
        pendingRightClick_.valid = true;
        pendingRightClick_.pt = info->pt;
        pendingRightClick_.hwndUnderCursor = WindowFromPoint(info->pt);
        pendingRightClick_.tick = GetTickCount64();
        hasPendingRightClick_ = true;
        PostMessageW(target_, WM_APP_TASKBAR_RCLICK, 0, 0);
    }

    if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN ||
        wp == WM_MBUTTONDOWN || wp == WM_XBUTTONDOWN) {
        pendingMouseDown_ = info->pt;
        hasPendingMouseDown_ = true;
        PostMessageW(target_, WM_APP_GLOBAL_MOUSEDOWN, 0, 0);
    }
}

void TaskbarMonitor::OnKey(WPARAM wp, const KBDLLHOOKSTRUCT* info) {
    if (!info || !target_) return;
    if (wp == WM_KEYDOWN && info->vkCode == VK_ESCAPE) {
        PostMessageW(target_, WM_APP_GLOBAL_ESCAPE, 0, 0);
    }
}

LRESULT CALLBACK TaskbarMonitor::MouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_monitor) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
        g_monitor->OnMouse(wp, info);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK TaskbarMonitor::KeyboardProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_monitor) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        g_monitor->OnKey(wp, info);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
