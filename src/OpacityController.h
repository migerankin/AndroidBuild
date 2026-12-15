#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

#include "ConfigManager.h"
#include "WindowStateManager.h"

struct WindowTarget {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    uint64_t startTime = 0;
    std::wstring processPath;
    std::wstring processName;
    std::wstring className;
    std::wstring title;

    std::wstring IdentityKey() const;
};

struct ControlResult {
    ApplyStatus status = ApplyStatus::Ok;
    DWORD error = 0;
    bool lossy = false;
    bool modified = false;
    int percent = 100;
    std::wstring message;
};

// Unified entry point for opacity changes used by both the main window and
// the taskbar quick-control popup.
class OpacityController {
public:
    OpacityController(ConfigManager& config, WindowStateManager& state);

    bool IsModified(const WindowTarget& target) const;
    int EffectivePercent(const WindowTarget& target) const;

    ControlResult Apply(const WindowTarget& target, int percent);
    ControlResult Restore(const WindowTarget& target);

    // Restores all modified windows (used on exit) but keeps saved config so
    // opacity can be restored on next launch.
    int RestoreAllForExit();

    WindowStateManager& State() { return state_; }
    ConfigManager& Config() { return config_; }

private:
    SavedWindowConfig MakeConfigEntry(const WindowTarget& target, int opacity) const;

    ConfigManager& config_;
    WindowStateManager& state_;
};
