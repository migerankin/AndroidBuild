#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct ResolvedWindow {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    uint64_t startTime = 0;
    std::wstring processPath;
    std::wstring processName;
    std::wstring className;
    std::wstring title;
    bool hasTitle = false;
    bool isElevated = false;
};

struct ResolvedApp {
    bool ok = false;
    DWORD pid = 0;
    uint64_t startTime = 0;
    std::wstring processPath;
    std::wstring processName;
    std::wstring applicationName;
    std::vector<ResolvedWindow> windows;
    std::wstring failureReason;
};

struct TaskbarResolveContext {
    HWND taskbarHwnd = nullptr;
    RECT taskbarRect{};
    bool horizontal = true;
    POINT clickPoint{};
    bool hasMenuRect = false;
    RECT menuRect{};
};

class TaskbarAppResolver {
public:
    TaskbarAppResolver();
    ~TaskbarAppResolver();

    TaskbarAppResolver(const TaskbarAppResolver&) = delete;
    TaskbarAppResolver& operator=(const TaskbarAppResolver&) = delete;

    ResolvedApp Resolve(const TaskbarResolveContext& context);
    void ClearCache();

private:
    struct CachedMatch {
        DWORD pid = 0;
        uint64_t startTime = 0;
        ULONGLONG tick = 0;
    };

    bool EnsureAutomation();
    void ReleaseAutomation();

    void* automation_ = nullptr;
    std::unordered_map<std::wstring, CachedMatch> cache_;
    std::unordered_map<std::wstring, std::wstring> descriptionCache_;
};
