#include "SettingsDialog.h"

#include "Resource.h"
#include "Theme.h"
#include "Utils.h"

#include <commctrl.h>
#include <cwchar>

const wchar_t* SettingsDialog::ClassName() {
    return L"WindowOpacity.SettingsDialog";
}

void SettingsDialog::RegisterClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &SettingsDialog::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = theme::Brush(theme::kBg);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc)) {
        (void)GetLastError();
    }
}

int SettingsDialog::S(int value) const {
    return MulDiv(value, dpi_, 96);
}

bool SettingsDialog::ShowModal(HWND parent, ConfigManager& config, int dpi) {
    config_ = &config;
    dpi_ = dpi > 0 ? dpi : 96;
    accepted_ = false;

    RegisterClass(GetModuleHandleW(nullptr));

    const int width = S(500);
    const int height = S(640);
    RECT parentRect{};
    GetWindowRect(parent, &parentRect);
    const int x = parentRect.left + ((parentRect.right - parentRect.left) - width) / 2;
    const int y = parentRect.top + ((parentRect.bottom - parentRect.top) - height) / 2;

    EnableWindow(parent, FALSE);
    hwnd_ = CreateWindowExW(
        WS_EX_DLGMODALFRAME, ClassName(), L"设置",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, width, height, parent, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        EnableWindow(parent, TRUE);
        return false;
    }
    theme::EnableDarkTitleBar(hwnd_);
    SetForegroundWindow(hwnd_);
    if (chkAuto_) SetFocus(chkAuto_);

    MSG msg{};
    while (IsWindow(hwnd_)) {
        const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (got < 0) break;

        const bool fromDialog = (msg.hwnd == hwnd_ || (hwnd_ && IsChild(hwnd_, msg.hwnd)));
        if (fromDialog && msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                Cancel();
                continue;
            }
            if (msg.wParam == VK_RETURN) {
                ApplyAndClose();
                continue;
            }
            if (msg.wParam == VK_TAB) {
                const bool reverse = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                FocusNextTabStop(reverse);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (IsWindow(parent)) {
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }
    return accepted_;
}

void SettingsDialog::CreateControls() {
    font_ = theme::CreateFontPt(dpi_, 95, FW_NORMAL);
    fontBold_ = theme::CreateFontPt(dpi_, 100, FW_SEMIBOLD);

    auto createStatic = [this](int id, const wchar_t* text, HFONT font, DWORD style) -> HWND {
        HWND h = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | style,
                                 0, 0, 10, 10, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return h;
    };
    auto createCheck = [this](int id, const wchar_t* text, bool checked) -> HWND {
        HWND h = CreateWindowExW(0, L"BUTTON", text,
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 0, 0, 10, 10, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        if (h) {
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
            SendMessageW(h, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        return h;
    };

    const AppConfig& cfg = config_->Config();

    chkAuto_ = createCheck(IDC_CHK_AUTO_REFRESH, L"启用自动刷新（SetWinEventHook + 定时 EnumWindows 扫描）", cfg.autoRefresh);
    lblInterval_ = createStatic(IDC_LBL_INTERVAL, L"扫描间隔（毫秒，500 ~ 60000）", font_, SS_LEFT | SS_CENTERIMAGE);
    editInterval_ = CreateWindowExW(0, L"EDIT", std::to_wstring(cfg.refreshIntervalMs).c_str(),
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_LEFT,
                                    0, 0, 10, 10, hwnd_,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_INTERVAL)),
                                    GetModuleHandleW(nullptr), nullptr);
    if (editInterval_) {
        SendMessageW(editInterval_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        SendMessageW(editInterval_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    }
    chkTray_ = createCheck(IDC_CHK_TRAY, L"启用系统托盘图标", cfg.trayEnabled);
    chkRestore_ = createCheck(IDC_CHK_RESTORE_EXIT, L"退出程序时恢复本次修改过的窗口", cfg.restoreOnExit);
    chkAutoStart_ = createCheck(IDC_CHK_AUTOSTART, L"开机启动（登录 Windows 时自动运行）", cfg.autoStart);

    const std::wstring noteText = L"配置文件：" + config_->ConfigPath() +
                                  L"\n部分窗口可能因权限、UWP 或 Layered 属性无法无损恢复，原因会显示在窗口中。";
    lblNote_ = createStatic(IDC_LBL_NOTE, noteText.c_str(), font_, SS_LEFT);

    // Taskbar quick control settings
    const TaskbarPopupConfig& tp = cfg.taskbarPopup;
    lblTaskbarSection_ = createStatic(IDC_LBL_TASKBAR_SECTION, L"任务栏右键快捷控制", fontBold_, SS_LEFT | SS_CENTERIMAGE);
    chkTaskbarEnabled_ = createCheck(IDC_CHK_TASKBAR_ENABLED, L"启用任务栏右键快捷控制", tp.enabled);
    chkTaskbarAutoClose_ = createCheck(IDC_CHK_TASKBAR_AUTOCLOSE, L"点击面板外部时自动关闭浮动面板", tp.autoClose);
    chkTaskbarShowPresets_ = createCheck(IDC_CHK_TASKBAR_SHOWPRESETS, L"在浮动面板中显示快捷透明度预设（25% / 50% / 75% / 100%）", tp.showPresets);
    chkTaskbarShowHint_ = createCheck(IDC_CHK_TASKBAR_SHOWHINT, L"任务栏图标识别失败时显示提示", tp.showFailureHint);

    positionValue_ = tp.position;
    defaultPreset_ = tp.defaultPreset;

    lblPosition_ = createStatic(IDC_LBL_POSITION, L"面板显示位置", font_, SS_LEFT | SS_CENTERIMAGE);
    btnPosition_.Create(hwnd_, IDC_BTN_POSITION, L"", ButtonStyle::Secondary, dpi_);
    btnPosition_.SetBackground(theme::kBg);
    btnPosition_.SetFont(font_);
    UpdatePositionButtonText();

    lblPreset_ = createStatic(IDC_LBL_PRESET, L"默认透明度预设", font_, SS_LEFT | SS_CENTERIMAGE);
    btnPreset_.Create(hwnd_, IDC_BTN_PRESET, L"", ButtonStyle::Secondary, dpi_);
    btnPreset_.SetBackground(theme::kBg);
    btnPreset_.SetFont(font_);
    UpdatePresetButtonText();

    btnCancel_.Create(hwnd_, IDC_BTN_CANCEL, L"取消", ButtonStyle::Secondary, dpi_);
    btnCancel_.SetBackground(theme::kBg);
    btnCancel_.SetFont(font_);
    btnOk_.Create(hwnd_, IDC_BTN_OK, L"保存", ButtonStyle::Primary, dpi_);
    btnOk_.SetBackground(theme::kBg);
    btnOk_.SetFont(font_);
}

void SettingsDialog::UpdatePositionButtonText() {
    const std::wstring text = (positionValue_ == L"near_menu") ? L"右键菜单附近" : L"鼠标附近";
    if (btnPosition_.Hwnd()) btnPosition_.SetText(text);
}

void SettingsDialog::UpdatePresetButtonText() {
    const std::wstring text = std::to_wstring(defaultPreset_) + L"%";
    if (btnPreset_.Hwnd()) btnPreset_.SetText(text);
}

void SettingsDialog::Layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int margin = S(24);
    int y = S(18);
    const int contentW = w - margin * 2;

    if (chkAuto_) MoveWindow(chkAuto_, margin, y, contentW, S(24), TRUE);
    y += S(36);

    if (lblInterval_) MoveWindow(lblInterval_, margin, y, contentW - S(120), S(26), TRUE);
    if (editInterval_) MoveWindow(editInterval_, w - margin - S(100), y, S(100), S(26), TRUE);
    y += S(38);

    if (chkTray_) MoveWindow(chkTray_, margin, y, contentW, S(24), TRUE);
    y += S(30);

    if (chkRestore_) MoveWindow(chkRestore_, margin, y, contentW, S(24), TRUE);
    y += S(30);

    if (chkAutoStart_) MoveWindow(chkAutoStart_, margin, y, contentW, S(24), TRUE);
    y += S(38);

    if (lblTaskbarSection_) MoveWindow(lblTaskbarSection_, margin, y, contentW, S(22), TRUE);
    y += S(30);

    if (chkTaskbarEnabled_) MoveWindow(chkTaskbarEnabled_, margin, y, contentW, S(24), TRUE);
    y += S(30);

    if (chkTaskbarAutoClose_) MoveWindow(chkTaskbarAutoClose_, margin, y, contentW, S(24), TRUE);
    y += S(30);

    if (chkTaskbarShowPresets_) MoveWindow(chkTaskbarShowPresets_, margin, y, contentW, S(24), TRUE);
    y += S(30);

    if (chkTaskbarShowHint_) MoveWindow(chkTaskbarShowHint_, margin, y, contentW, S(24), TRUE);
    y += S(38);

    const int optionW = S(180);
    if (lblPosition_) MoveWindow(lblPosition_, margin, y, contentW - optionW - S(12), S(28), TRUE);
    if (btnPosition_.Hwnd()) btnPosition_.Move(w - margin - optionW, y, optionW, S(28));
    y += S(38);

    if (lblPreset_) MoveWindow(lblPreset_, margin, y, contentW - optionW - S(12), S(28), TRUE);
    if (btnPreset_.Hwnd()) btnPreset_.Move(w - margin - optionW, y, optionW, S(28));
    y += S(40);

    const int noteH = S(44);
    if (lblNote_) MoveWindow(lblNote_, margin, y, contentW, noteH, TRUE);

    const int btnW = S(90);
    const int btnH = S(34);
    const int btnY = h - margin - btnH;
    if (btnOk_.Hwnd()) btnOk_.Move(w - margin - btnW, btnY, btnW, btnH);
    if (btnCancel_.Hwnd()) btnCancel_.Move(w - margin - btnW - S(10) - btnW, btnY, btnW, btnH);
}

void SettingsDialog::FocusNextTabStop(bool reverse) {
    HWND controls[] = {chkAuto_, editInterval_, chkTray_, chkRestore_, chkAutoStart_,
                       chkTaskbarEnabled_, chkTaskbarAutoClose_, chkTaskbarShowPresets_, chkTaskbarShowHint_,
                       btnPosition_.Hwnd(), btnPreset_.Hwnd(), btnCancel_.Hwnd(), btnOk_.Hwnd()};
    const int count = static_cast<int>(sizeof(controls) / sizeof(controls[0]));
    HWND focus = GetFocus();
    int index = -1;
    for (int i = 0; i < count; ++i) {
        if (controls[i] == focus && controls[i] != nullptr) {
            index = i;
            break;
        }
    }
    int next = 0;
    if (index >= 0) {
        next = reverse ? (index - 1 + count) % count : (index + 1) % count;
    } else {
        next = reverse ? count - 1 : 0;
    }
    if (controls[next] && IsWindow(controls[next])) {
        SetFocus(controls[next]);
    }
}

void SettingsDialog::ApplyAndClose() {
    if (!hwnd_ || !config_) return;
    wchar_t buffer[32] = {};
    if (editInterval_) GetWindowTextW(editInterval_, buffer, 32);
    wchar_t* end = nullptr;
    const long value = std::wcstol(buffer, &end, 10);
    if (end == buffer || value < 500 || value > 60000) {
        MessageBoxW(hwnd_, L"扫描间隔必须在 500 到 60000 毫秒之间。", L"设置", MB_OK | MB_ICONWARNING);
        if (editInterval_) SetFocus(editInterval_);
        return;
    }

    AppConfig& cfg = config_->MutableConfig();
    cfg.autoRefresh = chkAuto_ && SendMessageW(chkAuto_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.refreshIntervalMs = static_cast<int>(value);
    cfg.trayEnabled = chkTray_ && SendMessageW(chkTray_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.restoreOnExit = chkRestore_ && SendMessageW(chkRestore_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.autoStart = chkAutoStart_ && SendMessageW(chkAutoStart_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.taskbarPopup.enabled = chkTaskbarEnabled_ && SendMessageW(chkTaskbarEnabled_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.taskbarPopup.autoClose = chkTaskbarAutoClose_ && SendMessageW(chkTaskbarAutoClose_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.taskbarPopup.showPresets = chkTaskbarShowPresets_ && SendMessageW(chkTaskbarShowPresets_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.taskbarPopup.showFailureHint = chkTaskbarShowHint_ && SendMessageW(chkTaskbarShowHint_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.taskbarPopup.position = (positionValue_ == L"near_menu") ? L"near_menu" : L"near_cursor";
    cfg.taskbarPopup.defaultPreset = defaultPreset_;
    if (!utils::SetRunAtStartup(cfg.autoStart)) {
        MessageBoxW(hwnd_, L"写入开机启动项（HKCU\\...\\Run）失败，请检查系统权限。",
                    L"设置", MB_OK | MB_ICONWARNING);
    }
    config_->Save();
    accepted_ = true;
    DestroyWindow(hwnd_);
}

void SettingsDialog::Cancel() {
    if (hwnd_) DestroyWindow(hwnd_);
}

LRESULT CALLBACK SettingsDialog::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SettingsDialog* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<SettingsDialog*>(cs->lpCreateParams);
        if (!self) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT SettingsDialog::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCREATE:
        return TRUE;
    case WM_CREATE:
        CreateControls();
        Layout();
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_CLOSE:
        Cancel();
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        const int code = HIWORD(wp);
        if (code == BN_CLICKED) {
            if (id == IDC_BTN_OK) {
                ApplyAndClose();
                return 0;
            }
            if (id == IDC_BTN_CANCEL) {
                Cancel();
                return 0;
            }
            if (id == IDC_BTN_POSITION) {
                positionValue_ = (positionValue_ == L"near_menu") ? L"near_cursor" : L"near_menu";
                UpdatePositionButtonText();
                return 0;
            }
            if (id == IDC_BTN_PRESET) {
                if (defaultPreset_ == 25) defaultPreset_ = 50;
                else if (defaultPreset_ == 50) defaultPreset_ = 75;
                else if (defaultPreset_ == 75) defaultPreset_ = 100;
                else defaultPreset_ = 25;
                UpdatePresetButtonText();
                return 0;
            }
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kBg);
        if (reinterpret_cast<HWND>(lp) == lblNote_ || reinterpret_cast<HWND>(lp) == lblInterval_) {
            SetTextColor(dc, theme::kTextDim);
        } else {
            SetTextColor(dc, theme::kText);
        }
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kBg));
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kBg);
        SetTextColor(dc, theme::kText);
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kBg));
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kControlBg);
        SetTextColor(dc, theme::kText);
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kControlBg));
    }
    case WM_DESTROY:
        if (font_) {
            DeleteObject(font_);
            font_ = nullptr;
        }
        if (fontBold_) {
            DeleteObject(fontBold_);
            fontBold_ = nullptr;
        }
        return 0;
    case WM_NCDESTROY:
        hwnd_ = nullptr;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
