#pragma once

#include <windows.h>
#include <shellapi.h>

#include <string>

#include "ConfigManager.h"
#include "Controls/FlatButton.h"
#include "Controls/WindowListView.h"
#include "Controls/WindowRow.h"
#include "OpacityController.h"
#include "OpacityPopup.h"
#include "TaskbarAppResolver.h"
#include "TaskbarMonitor.h"
#include "WindowStateManager.h"

class MainWindow : public RowListener, public PopupListener {
public:
    MainWindow(ConfigManager& config, WindowStateManager& state, OpacityController& controller);
    ~MainWindow() override;

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create(HINSTANCE instance, int nCmdShow);
    bool PreTranslate(MSG& msg);
    HWND Hwnd() const { return hwnd_; }
    static const wchar_t* ClassName();

    void OnRowOpacityChanged(WindowRow* row, int percent) override;
    void OnRowRestoreRequested(WindowRow* row) override;

    void OnPopupTargetChanged(HWND hwnd, DWORD pid, uint64_t startTime) override;
    void OnPopupConfigChanged() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static void RegisterWindowClass(HINSTANCE instance);

    bool OnCreate();
    void OnDestroy();
    void CloseApp();

    void CreateFonts();
    void ApplyFonts();
    void DestroyFonts();
    void RebuildFontsForDpi(int newDpi);
    void LayoutControls();
    void UpdateStats();
    void PerformScan();
    void RestoreAllWindows();
    void OpenSettings();
    void RequestSaveConfig();

    void AddTrayIcon();
    void RemoveTrayIcon();
    void HandleTrayMessage(LPARAM lParam);
    void HandleTrayCommand(UINT command);

    // Taskbar quick control
    void HandleTaskbarRightClick();
    void ResolveTaskbarPopup();
    void HandleGlobalMouseDown();
    bool FindNearbyTaskbarMenu(POINT clickPoint, RECT& menuRect) const;
    static WindowTarget TargetFromRowData(const RowData& data);

    HWND CreateStatic(int id, const std::wstring& text, DWORD style);
    int Scale(int value) const;

    ConfigManager& config_;
    WindowStateManager& state_;
    OpacityController& controller_;
    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    int dpi_ = 96;
    bool selfElevated_ = false;

    HFONT fontH1_ = nullptr;
    HFONT fontSub_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontRowTitle_ = nullptr;
    HFONT fontRowMeta_ = nullptr;
    HFONT fontButton_ = nullptr;

    HWND titleLabel_ = nullptr;
    HWND subtitleLabel_ = nullptr;
    HWND statsLabel_ = nullptr;
    HWND searchEdit_ = nullptr;
    FlatButton btnSettings_;
    FlatButton btnRefresh_;
    FlatButton btnRestoreAll_;
    WindowListView* list_ = nullptr;

    RECT searchBoxRect_{};
    std::wstring filterText_;
    std::wstring statsText_;

    HICON appIcon_ = nullptr;
    NOTIFYICONDATAW nid_{};
    bool trayAdded_ = false;

    HWINEVENTHOOK eventHookLifecycle_ = nullptr;
    HWINEVENTHOOK eventHookName_ = nullptr;
    UINT_PTR scanTimer_ = 0;
    UINT_PTR saveTimer_ = 0;
    bool exiting_ = false;
    bool settingsOpen_ = false;

    TaskbarMonitor taskbarMonitor_;
    TaskbarAppResolver taskbarResolver_;
    OpacityPopup* popup_ = nullptr;
    TaskbarClickInfo pendingTaskbarClick_{};
    TaskbarHitInfo pendingTaskbarHit_{};
    UINT_PTR taskbarResolveTimer_ = 0;
};
