#include "WindowEnumerator.h"

#include "Utils.h"

#include <shellapi.h>

#include <algorithm>
#include <wchar.h>

#ifndef ICON_SMALL2
#define ICON_SMALL2 2
#endif

std::wstring ScannedWindow::IdentityKey() const {
    return utils::MakeWindowIdentityKey(processPath, processName, className, title);
}

namespace {

struct EnumContext {
    DWORD excludePid = 0;
    std::vector<ScannedWindow> items;
};

bool IsShellWindowClass(const std::wstring& className) {
    return className == L"Progman" ||
           className == L"WorkerW" ||
           className == L"Shell_TrayWnd" ||
           className == L"Shell_SecondaryTrayWnd";
}

BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumContext*>(lParam);
    if (!ctx || !IsWindow(hwnd)) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == ctx->excludePid) return TRUE;

    ScannedWindow item;
    item.hwnd = hwnd;
    item.pid = pid;
    item.processStartTime = utils::GetProcessStartTime(pid);
    item.processPath = utils::GetProcessPath(pid);
    item.processName = utils::GetProcessName(pid);
    item.className = utils::GetClassName(hwnd);
    item.title = utils::GetWindowTitle(hwnd);
    item.hasTitle = !item.title.empty();
    item.visible = IsWindowVisible(hwnd) != FALSE;
    item.minimized = IsIconic(hwnd) != FALSE;

    bool cloaked = false;
    if (utils::IsWindowCloaked(hwnd, &cloaked)) {
        item.cloaked = cloaked;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    item.hasLayeredStyle = (exStyle & WS_EX_LAYERED) != 0;
    item.isToolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
    item.isAppWindow = (exStyle & WS_EX_APPWINDOW) != 0;
    item.hasOwner = GetWindow(hwnd, GW_OWNER) != nullptr;
    item.isShellWindow = IsShellWindowClass(item.className);
    item.isUWP = item.className == L"ApplicationFrameWindow" ||
                 item.className == L"Windows.UI.Core.CoreWindow" ||
                 _wcsicmp(item.processName.c_str(), L"ApplicationFrameHost.exe") == 0;
    item.isElevated = utils::IsProcessElevated(pid);

    ctx->items.push_back(std::move(item));
    return TRUE;
}

} // namespace

std::vector<ScannedWindow> EnumerateTopLevelWindows(DWORD excludePid) {
    EnumContext ctx;
    ctx.excludePid = excludePid;
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&ctx));

    // Put visible / titled windows first for the initial list ordering.
    std::stable_sort(ctx.items.begin(), ctx.items.end(),
                     [](const ScannedWindow& a, const ScannedWindow& b) {
                         const int sa = (a.visible ? 0 : 2) + (a.hasTitle ? 0 : 1);
                         const int sb = (b.visible ? 0 : 2) + (b.hasTitle ? 0 : 1);
                         if (sa != sb) return sa < sb;
                         const int pc = _wcsicmp(a.processName.c_str(), b.processName.c_str());
                         if (pc != 0) return pc < 0;
                         const int tc = _wcsicmp(a.title.c_str(), b.title.c_str());
                         if (tc != 0) return tc < 0;
                         return reinterpret_cast<ULONG_PTR>(a.hwnd) < reinterpret_cast<ULONG_PTR>(b.hwnd);
                     });
    return ctx.items;
}

HICON LoadWindowIcon(HWND hwnd, const std::wstring& processPath) {
    auto getIconMessage = [hwnd](WPARAM which) -> HICON {
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(hwnd, WM_GETICON, which, 0,
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &result) &&
            result != 0) {
            return reinterpret_cast<HICON>(result);
        }
        return nullptr;
    };

    HICON raw = getIconMessage(ICON_SMALL2);
    if (!raw) raw = getIconMessage(ICON_SMALL);
    if (!raw) raw = getIconMessage(ICON_BIG);

    HICON icon = nullptr;
    if (raw) icon = CopyIcon(raw);
    if (!icon) {
        HICON classIcon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICONSM));
        if (!classIcon) classIcon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
        if (classIcon) icon = CopyIcon(classIcon);
    }
    if (!icon && !processPath.empty()) {
        SHFILEINFOW sfi{};
        if (SHGetFileInfoW(processPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON) &&
            sfi.hIcon) {
            icon = sfi.hIcon;
        }
    }
    if (!icon) {
        icon = CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
    }
    return icon;
}
