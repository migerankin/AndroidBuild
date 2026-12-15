#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <unordered_map>

enum class ApplyStatus {
    Ok,
    Restored,
    AccessDenied,
    ApiError,
    WindowGone
};

struct ApplyResult {
    ApplyStatus status = ApplyStatus::Ok;
    DWORD error = 0;
    bool lossy = false;
    std::wstring message;
};

struct RiskInfo {
    bool originallyLayered = false;
    bool attrsKnown = false;
    bool lossyRestore = false;
    BYTE alpha = 255;
    DWORD flags = 0;
};

class WindowStateManager {
public:
    WindowStateManager();
    ~WindowStateManager() = default;

    RiskInfo Inspect(HWND hwnd) const;

    ApplyResult ApplyOpacity(HWND hwnd, DWORD pid, uint64_t processStartTime, int percent);
    ApplyResult RestoreWindow(HWND hwnd, DWORD pid, uint64_t processStartTime);
    int RestoreAll();

    bool IsModified(HWND hwnd, DWORD pid, uint64_t processStartTime) const;
    int GetAppliedPercent(HWND hwnd, DWORD pid, uint64_t processStartTime) const;
    int GetEffectivePercent(HWND hwnd, DWORD pid, uint64_t processStartTime) const;
    int ReadCurrentPercent(HWND hwnd) const;
    void PruneDeadWindows();

private:
    using GetLayeredWindowAttributesFn = BOOL(WINAPI*)(HWND, COLORREF*, BYTE*, DWORD*);

    struct Record {
        HWND hwnd = nullptr;
        DWORD pid = 0;
        uint64_t startTime = 0;
        std::wstring className;
        LONG_PTR originalExStyle = 0;
        bool originallyLayered = false;
        bool attrsKnown = false;
        COLORREF origColorKey = 0;
        BYTE origAlpha = 255;
        DWORD origFlags = 0;
        bool modified = false;
        bool layeredAddedByUs = false;
        BYTE appliedAlpha = 255;
        int appliedPercent = 100;
        bool lossy = false;
    };

    bool ReadLayeredAttributes(HWND hwnd, COLORREF& key, BYTE& alpha, DWORD& flags) const;
    bool RecordMatches(const Record& rec) const;
    ApplyResult RestoreRecord(std::unordered_map<HWND, Record>::iterator it);

    std::unordered_map<HWND, Record> records_;
    GetLayeredWindowAttributesFn getLayeredAttrs_ = nullptr;
};
