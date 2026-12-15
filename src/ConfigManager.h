#pragma once

#include <string>
#include <unordered_map>

struct SavedWindowConfig {
    std::wstring key;
    std::wstring processName;
    std::wstring processPath;
    std::wstring className;
    std::wstring title;
    int opacity = 100; // 0 - 100
};

struct TaskbarPopupConfig {
    bool enabled = true;
    bool autoClose = true;
    bool showPresets = true;
    bool showFailureHint = true;
    std::wstring position = L"near_cursor"; // near_cursor | near_menu
    int defaultPreset = 100;                 // 25 | 50 | 75 | 100
};

struct AppConfig {
    bool autoRefresh = true;
    int refreshIntervalMs = 2000;
    bool trayEnabled = true;
    bool restoreOnExit = true;
    bool autoStart = false;
    TaskbarPopupConfig taskbarPopup;
    std::unordered_map<std::wstring, SavedWindowConfig> windows;
};

class ConfigManager {
public:
    ConfigManager();

    void Load();
    bool Save() const;

    const AppConfig& Config() const { return config_; }
    AppConfig& MutableConfig() { return config_; }
    const std::wstring& ConfigPath() const { return path_; }

    int GetWindowOpacity(const std::wstring& key) const;
    void SetWindowOpacity(const SavedWindowConfig& entry, int opacity);
    void RemoveWindowOpacity(const std::wstring& key);
    void ClearWindowOpacities();

private:
    void ResolvePath();

    AppConfig config_;
    std::wstring path_;
};
