#include "ConfigManager.h"

#include "Utils.h"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

ConfigManager::ConfigManager() {
    ResolvePath();
}

void ConfigManager::ResolvePath() {
    wchar_t buffer[MAX_PATH * 4] = {};
    DWORD len = GetEnvironmentVariableW(L"APPDATA", buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
    std::wstring appData;
    if (len > 0 && len < static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]))) {
        appData.assign(buffer, len);
    }
    if (appData.empty()) {
        wchar_t profile[MAX_PATH * 4] = {};
        DWORD plen = GetEnvironmentVariableW(L"USERPROFILE", profile, static_cast<DWORD>(sizeof(profile) / sizeof(profile[0])));
        if (plen > 0) {
            appData.assign(profile, plen);
            appData += L"\\AppData\\Roaming";
        }
    }
    path_ = appData + L"\\WindowOpacity\\config.json";
}

void ConfigManager::Load() {
    config_ = AppConfig{};
    if (path_.empty()) return;

    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(path_), ec)) {
        return;
    }

    try {
        std::ifstream in(std::filesystem::path(path_), std::ios::binary);
        if (!in) return;
        nlohmann::json j;
        in >> j;
        if (!j.is_object()) return;

        config_.autoRefresh = j.value("autoRefresh", true);
        int interval = j.value("refreshIntervalMs", 2000);
        config_.refreshIntervalMs = std::clamp(interval, 500, 60000);
        config_.trayEnabled = j.value("trayEnabled", true);
        config_.restoreOnExit = j.value("restoreOnExit", true);
        config_.autoStart = j.value("autoStart", false);

        if (j.contains("taskbar_popup") && j["taskbar_popup"].is_object()) {
            const auto& tp = j["taskbar_popup"];
            config_.taskbarPopup.enabled = tp.value("enabled", true);
            config_.taskbarPopup.autoClose = tp.value("auto_close", true);
            config_.taskbarPopup.showPresets = tp.value("show_presets", true);
            config_.taskbarPopup.showFailureHint = tp.value("show_failure_hint", true);
            config_.taskbarPopup.position = utils::Utf8ToWide(tp.value("position", std::string("near_cursor")));
            if (config_.taskbarPopup.position != L"near_cursor" &&
                config_.taskbarPopup.position != L"near_menu") {
                config_.taskbarPopup.position = L"near_cursor";
            }
            int preset = tp.value("default_preset", 100);
            if (preset != 25 && preset != 50 && preset != 75 && preset != 100) preset = 100;
            config_.taskbarPopup.defaultPreset = preset;
        }

        if (j.contains("windows") && j["windows"].is_array()) {
            for (const auto& item : j["windows"]) {
                if (!item.is_object()) continue;
                SavedWindowConfig entry;
                entry.processName = utils::Utf8ToWide(item.value("processName", std::string()));
                entry.processPath = utils::Utf8ToWide(item.value("processPath", std::string()));
                entry.className = utils::Utf8ToWide(item.value("className", std::string()));
                entry.title = utils::Utf8ToWide(item.value("title", std::string()));
                int opacity = item.value("opacity", 100);
                opacity = std::clamp(opacity, 0, 100);
                entry.key = utils::Utf8ToWide(item.value("key", std::string()));
                if (entry.key.empty()) {
                    entry.key = utils::MakeWindowIdentityKey(entry.processPath, entry.processName,
                                                              entry.className, entry.title);
                }
                entry.opacity = opacity;
                if (!entry.key.empty()) {
                    config_.windows[entry.key] = entry;
                }
            }
        }
    } catch (const std::exception&) {
        config_ = AppConfig{};
    }
}

bool ConfigManager::Save() const {
    if (path_.empty()) return false;

    try {
        const std::filesystem::path filePath(path_);
        std::error_code ec;
        std::filesystem::create_directories(filePath.parent_path(), ec);

        nlohmann::json j;
        j["version"] = 1;
        j["autoRefresh"] = config_.autoRefresh;
        j["refreshIntervalMs"] = config_.refreshIntervalMs;
        j["trayEnabled"] = config_.trayEnabled;
        j["restoreOnExit"] = config_.restoreOnExit;
        j["autoStart"] = config_.autoStart;

        nlohmann::json tp;
        tp["enabled"] = config_.taskbarPopup.enabled;
        tp["auto_close"] = config_.taskbarPopup.autoClose;
        tp["show_presets"] = config_.taskbarPopup.showPresets;
        tp["position"] = utils::WideToUtf8(config_.taskbarPopup.position);
        tp["show_failure_hint"] = config_.taskbarPopup.showFailureHint;
        tp["default_preset"] = config_.taskbarPopup.defaultPreset;
        j["taskbar_popup"] = tp;

        nlohmann::json arr = nlohmann::json::array();
        for (const auto& kv : config_.windows) {
            const SavedWindowConfig& w = kv.second;
            nlohmann::json o;
            o["key"] = utils::WideToUtf8(w.key);
            o["processName"] = utils::WideToUtf8(w.processName);
            o["processPath"] = utils::WideToUtf8(w.processPath);
            o["className"] = utils::WideToUtf8(w.className);
            o["title"] = utils::WideToUtf8(w.title);
            o["opacity"] = w.opacity;
            arr.push_back(std::move(o));
        }
        j["windows"] = std::move(arr);

        const std::wstring tempPath = path_ + L".tmp";
        {
            std::ofstream out(std::filesystem::path(tempPath), std::ios::binary | std::ios::trunc);
            if (!out) return false;
            const std::string dumped = j.dump(2);
            out.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
            out.flush();
            if (!out) return false;
        }
        if (!MoveFileExW(tempPath.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tempPath.c_str());
            return false;
        }
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

int ConfigManager::GetWindowOpacity(const std::wstring& key) const {
    auto it = config_.windows.find(key);
    if (it == config_.windows.end()) return -1;
    return it->second.opacity;
}

void ConfigManager::SetWindowOpacity(const SavedWindowConfig& entry, int opacity) {
    if (entry.key.empty()) return;
    SavedWindowConfig stored = entry;
    stored.opacity = std::clamp(opacity, 0, 100);
    config_.windows[stored.key] = std::move(stored);
}

void ConfigManager::RemoveWindowOpacity(const std::wstring& key) {
    config_.windows.erase(key);
}

void ConfigManager::ClearWindowOpacities() {
    config_.windows.clear();
}
