#pragma once

#include <windows.h>
#include <string>

#include "ConfigManager.h"
#include "OpacityController.h"
#include "TaskbarAppResolver.h"

struct PopupImpl;

class PopupListener {
public:
    virtual ~PopupListener() = default;
    virtual void OnPopupTargetChanged(HWND hwnd, DWORD pid, uint64_t startTime) = 0;
    virtual void OnPopupConfigChanged() = 0;
};

class OpacityPopup {
public:
    OpacityPopup(OpacityController& controller, PopupListener* listener);
    ~OpacityPopup();

    OpacityPopup(const OpacityPopup&) = delete;
    OpacityPopup& operator=(const OpacityPopup&) = delete;

    bool Create(HINSTANCE instance);
    void Destroy();

    void ShowForApp(const ResolvedApp& app, POINT cursorPoint, bool hasMenuRect,
                    const RECT& menuRect, const TaskbarPopupConfig& cfg, int dpi);
    void ShowFailureHint(POINT cursorPoint, const std::wstring& reason, int dpi);
    void Hide();
    void HideHint();

    bool IsVisible() const;
    bool IsHintVisible() const;
    bool IsPointInside(POINT screenPoint) const;
    bool PreTranslateWheel(MSG& msg);

private:
    PopupImpl* impl_ = nullptr;
};
