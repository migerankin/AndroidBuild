#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct ScannedWindow {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    uint64_t processStartTime = 0;
    std::wstring processPath;
    std::wstring processName;
    std::wstring className;
    std::wstring title;
    bool hasTitle = false;
    bool visible = false;
    bool minimized = false;
    bool cloaked = false;
    bool isUWP = false;
    bool isShellWindow = false;
    bool isElevated = false;
    bool hasLayeredStyle = false;
    bool isToolWindow = false;
    bool hasOwner = false;
    bool isAppWindow = false;

    std::wstring IdentityKey() const;
};

std::vector<ScannedWindow> EnumerateTopLevelWindows(DWORD excludePid);
HICON LoadWindowIcon(HWND hwnd, const std::wstring& processPath);
