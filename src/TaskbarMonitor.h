#pragma once

#include <windows.h>

struct TaskbarClickInfo {
    bool valid = false;
    POINT pt{};
    HWND hwndUnderCursor = nullptr;
    ULONGLONG tick = 0;
};

struct TaskbarHitInfo {
    bool onTaskbar = false;
    HWND taskbarHwnd = nullptr;
    RECT taskbarRect{};
    bool horizontal = true;
    bool inTrayZone = false;
};

// Low-overhead global mouse/keyboard hook monitor. Every hook callback only
// records lightweight info and posts a message to the main window thread.
class TaskbarMonitor {
public:
    TaskbarMonitor() = default;
    ~TaskbarMonitor();

    TaskbarMonitor(const TaskbarMonitor&) = delete;
    TaskbarMonitor& operator=(const TaskbarMonitor&) = delete;

    void SetEnabled(bool enabled, HWND targetHwnd);
    bool IsEnabled() const { return enabled_; }

    bool TakeRightClickInfo(TaskbarClickInfo& out);
    bool TakeMouseDownPoint(POINT& out);

    static TaskbarHitInfo HitTest(const TaskbarClickInfo& click);

private:
    static LRESULT CALLBACK MouseProc(int code, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK KeyboardProc(int code, WPARAM wp, LPARAM lp);
    void OnMouse(WPARAM wp, const MSLLHOOKSTRUCT* info);
    void OnKey(WPARAM wp, const KBDLLHOOKSTRUCT* info);

    bool enabled_ = false;
    HWND target_ = nullptr;
    HHOOK mouseHook_ = nullptr;
    HHOOK keyHook_ = nullptr;

    TaskbarClickInfo pendingRightClick_{};
    bool hasPendingRightClick_ = false;
    POINT pendingMouseDown_{};
    bool hasPendingMouseDown_ = false;
};
