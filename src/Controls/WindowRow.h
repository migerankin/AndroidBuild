#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "Controls/FlatButton.h"

class WindowRow;

class RowListener {
public:
    virtual ~RowListener() = default;
    virtual void OnRowOpacityChanged(WindowRow* row, int percent) = 0;
    virtual void OnRowRestoreRequested(WindowRow* row) = 0;
};

struct RowData {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    uint64_t startTime = 0;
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
    bool originallyLayered = false;
    bool layeredRisk = false;
    bool needsAdmin = false;
    bool modified = false;
    bool configAttempted = false;
    bool controlsDisabled = false;
    int percent = 100;
    std::wstring error;
    HICON icon = nullptr;

    std::wstring IdentityKey() const;
};

class WindowRow {
public:
    WindowRow() = default;
    ~WindowRow();

    WindowRow(const WindowRow&) = delete;
    WindowRow& operator=(const WindowRow&) = delete;

    bool Create(HWND parent, RowListener* listener, int dpi,
                HFONT titleFont, HFONT metaFont, HFONT buttonFont, const RowData& data);
    void Destroy();

    static void RegisterClass(HINSTANCE instance);
    static const wchar_t* ClassName();

    HWND Hwnd() const { return hwnd_; }
    const RowData& Data() const { return data_; }
    RowData& MutableData() { return data_; }

    void RefreshFromData();
    void Place(int x, int y, int w, int h, bool show);
    void SetFonts(int dpi, HFONT titleFont, HFONT metaFont, HFONT buttonFont);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void RelayoutChildren();
    void SyncControls();
    void Paint(HWND hwnd);
    void DrawTrackChannel(HDC dc);
    void HandleTrackScroll();
    void NotifyOpacity();
    std::wstring BuildMetaText() const;
    int S(int value) const;

    HWND hwnd_ = nullptr;
    RowListener* listener_ = nullptr;
    RowData data_;
    int dpi_ = 96;
    HFONT titleFont_ = nullptr;
    HFONT metaFont_ = nullptr;
    HFONT buttonFont_ = nullptr;

    HWND track_ = nullptr;
    FlatButton restoreButton_;

    RECT iconRect_{};
    RECT titleRect_{};
    RECT metaRect_{};
    RECT pctRect_{};

    bool hover_ = false;
    bool tracked_ = false;

    int laidX_ = -100000;
    int laidY_ = -100000;
    int laidW_ = -1;
    int laidH_ = -1;
    bool laidVisible_ = false;
};
