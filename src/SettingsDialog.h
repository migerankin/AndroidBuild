#pragma once

#include <windows.h>

#include <string>

#include "ConfigManager.h"
#include "Controls/FlatButton.h"

class SettingsDialog {
public:
    SettingsDialog() = default;
    ~SettingsDialog() = default;

    static void RegisterClass(HINSTANCE instance);
    static const wchar_t* ClassName();

    bool ShowModal(HWND parent, ConfigManager& config, int dpi);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void CreateControls();
    void Layout();
    void FocusNextTabStop(bool reverse);
    void ApplyAndClose();
    void Cancel();
    void UpdatePositionButtonText();
    void UpdatePresetButtonText();
    int S(int value) const;

    HWND hwnd_ = nullptr;
    ConfigManager* config_ = nullptr;
    int dpi_ = 96;
    HFONT font_ = nullptr;
    HFONT fontBold_ = nullptr;

    HWND chkAuto_ = nullptr;
    HWND lblInterval_ = nullptr;
    HWND editInterval_ = nullptr;
    HWND chkTray_ = nullptr;
    HWND chkRestore_ = nullptr;
    HWND chkAutoStart_ = nullptr;
    HWND lblNote_ = nullptr;

    HWND lblTaskbarSection_ = nullptr;
    HWND chkTaskbarEnabled_ = nullptr;
    HWND chkTaskbarAutoClose_ = nullptr;
    HWND chkTaskbarShowPresets_ = nullptr;
    HWND chkTaskbarShowHint_ = nullptr;
    HWND lblPosition_ = nullptr;
    FlatButton btnPosition_;
    HWND lblPreset_ = nullptr;
    FlatButton btnPreset_;
    std::wstring positionValue_ = L"near_cursor";
    int defaultPreset_ = 100;

    FlatButton btnOk_;
    FlatButton btnCancel_;
    bool accepted_ = false;
};
