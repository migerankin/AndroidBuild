#include "MainWindow.h"

#include "OpacityPopup.h"
#include "Resource.h"
#include "SettingsDialog.h"
#include "Theme.h"
#include "Utils.h"
#include "WindowEnumerator.h"

#include <windowsx.h>
#include <commctrl.h>

#include <algorithm>
#include <atomic>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace {

constexpr UINT_PTR kTimerScan = 1;
constexpr UINT_PTR kTimerSave = 2;
constexpr UINT_PTR kTimerTaskbar = 3;
constexpr wchar_t kMainClassName[] = L"WindowOpacity.MainWindow";

struct NearbyMenuSearch {
    POINT pt{};
    RECT best{};
    long long bestDist = -1;
};

BOOL CALLBACK EnumMenuProc(HWND hwnd, LPARAM lParam) {
    auto* search = reinterpret_cast<NearbyMenuSearch*>(lParam);
    if (!search || !IsWindowVisible(hwnd)) return TRUE;
    wchar_t cls[64] = {};
    const int len = GetClassNameW(hwnd, cls, 64);
    if (len <= 0 || lstrcmpW(cls, L"#32768") != 0) return TRUE;
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    if (rc.right - rc.left < 20 || rc.bottom - rc.top < 20) return TRUE;

    long long dx = 0;
    long long dy = 0;
    if (search->pt.x < rc.left) dx = rc.left - search->pt.x;
    else if (search->pt.x > rc.right) dx = search->pt.x - rc.right;
    if (search->pt.y < rc.top) dy = rc.top - search->pt.y;
    else if (search->pt.y > rc.bottom) dy = search->pt.y - rc.bottom;
    const long long dist = dx * dx + dy * dy;
    if (dist > 600LL * 600LL) return TRUE;
    if (search->bestDist < 0 || dist < search->bestDist) {
        search->bestDist = dist;
        search->best = rc;
    }
    return TRUE;
}

std::atomic<HWND> g_eventTarget{nullptr};
std::atomic<ULONGLONG> g_lastEventTick{0};

void CALLBACK WinEventProc(HWINEVENTHOOK /*hook*/, DWORD event, HWND /*hwnd*/,
                           LONG idObject, LONG idChild, DWORD /*thread*/, DWORD /*time*/) {
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_DESTROY &&
        event != EVENT_OBJECT_SHOW && event != EVENT_OBJECT_HIDE &&
        event != EVENT_OBJECT_NAMECHANGE) {
        return;
    }
    HWND target = g_eventTarget.load();
    if (!target) return;

    const ULONGLONG now = GetTickCount64();
    const ULONGLONG last = g_lastEventTick.load();
    if (now >= last && (now - last) < 250) return;
    g_lastEventTick.store(now);

    // Never touch UI here: hand off to the main window thread via PostMessage.
    PostMessageW(target, WM_APP_WINDOW_EVENT, 0, 0);
}

} // namespace

const wchar_t* MainWindow::ClassName() {
    return kMainClassName;
}

MainWindow::MainWindow(ConfigManager& config, WindowStateManager& state, OpacityController& controller)
    : config_(config), state_(state), controller_(controller) {}

MainWindow::~MainWindow() {
    if (taskbarResolveTimer_ && hwnd_) {
        KillTimer(hwnd_, kTimerTaskbar);
        taskbarResolveTimer_ = 0;
    }
    taskbarMonitor_.SetEnabled(false, nullptr);
    if (popup_) {
        popup_->Destroy();
        delete popup_;
        popup_ = nullptr;
    }
    if (eventHookLifecycle_) {
        UnhookWinEvent(eventHookLifecycle_);
        eventHookLifecycle_ = nullptr;
    }
    if (eventHookName_) {
        UnhookWinEvent(eventHookName_);
        eventHookName_ = nullptr;
    }
    g_eventTarget.store(nullptr);
    RemoveTrayIcon();
    if (list_) {
        list_->Destroy();
        delete list_;
        list_ = nullptr;
    }
    DestroyFonts();
}

int MainWindow::Scale(int value) const {
    return MulDiv(value, dpi_, 96);
}

void MainWindow::RegisterWindowClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::WndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = theme::Brush(theme::kBg);
    wc.lpszClassName = kMainClassName;
    if (!RegisterClassExW(&wc)) {
        (void)GetLastError();
    }
}

bool MainWindow::Create(HINSTANCE instance, int nCmdShow) {
    instance_ = instance;
    selfElevated_ = utils::IsCurrentProcessElevated();

    RegisterWindowClass(instance);
    FlatButton::RegisterClass(instance);
    WindowRow::RegisterClass(instance);
    WindowListView::RegisterClass(instance);
    SettingsDialog::RegisterClass(instance);

    const UINT sysDpi = GetDpiForSystem();
    dpi_ = sysDpi ? static_cast<int>(sysDpi) : 96;

    const int width = Scale(1080);
    const int height = Scale(720);
    hwnd_ = CreateWindowExW(
        0, kMainClassName, L"WindowOpacity",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height,
        nullptr, nullptr, instance, this);
    if (!hwnd_) {
        DestroyFonts();
        return false;
    }
    theme::EnableDarkTitleBar(hwnd_);
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

void MainWindow::CreateFonts() {
    fontH1_ = theme::CreateFontPt(dpi_, 170, FW_SEMIBOLD);
    fontSub_ = theme::CreateFontPt(dpi_, 90, FW_NORMAL);
    fontBody_ = theme::CreateFontPt(dpi_, 95, FW_NORMAL);
    fontRowTitle_ = theme::CreateFontPt(dpi_, 100, FW_SEMIBOLD);
    fontRowMeta_ = theme::CreateFontPt(dpi_, 88, FW_NORMAL);
    fontButton_ = theme::CreateFontPt(dpi_, 95, FW_NORMAL);
}

void MainWindow::ApplyFonts() {
    if (titleLabel_) SendMessageW(titleLabel_, WM_SETFONT, reinterpret_cast<WPARAM>(fontH1_), TRUE);
    if (subtitleLabel_) SendMessageW(subtitleLabel_, WM_SETFONT, reinterpret_cast<WPARAM>(fontSub_), TRUE);
    if (statsLabel_) SendMessageW(statsLabel_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
    if (searchEdit_) SendMessageW(searchEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
    btnSettings_.SetFont(fontButton_);
    btnRefresh_.SetFont(fontButton_);
    btnRestoreAll_.SetFont(fontButton_);
    if (list_) {
        list_->SetFonts(dpi_, fontRowTitle_, fontRowMeta_, fontButton_);
    }
}

void MainWindow::DestroyFonts() {
    HFONT fonts[] = {fontH1_, fontSub_, fontBody_, fontRowTitle_, fontRowMeta_, fontButton_};
    for (HFONT font : fonts) {
        if (font) DeleteObject(font);
    }
    fontH1_ = fontSub_ = fontBody_ = fontRowTitle_ = fontRowMeta_ = fontButton_ = nullptr;
}

void MainWindow::RebuildFontsForDpi(int newDpi) {
    HFONT oldH1 = fontH1_;
    HFONT oldSub = fontSub_;
    HFONT oldBody = fontBody_;
    HFONT oldRowTitle = fontRowTitle_;
    HFONT oldRowMeta = fontRowMeta_;
    HFONT oldButton = fontButton_;
    fontH1_ = fontSub_ = fontBody_ = fontRowTitle_ = fontRowMeta_ = fontButton_ = nullptr;

    dpi_ = newDpi > 0 ? newDpi : 96;
    CreateFonts();
    ApplyFonts();

    HFONT oldFonts[] = {oldH1, oldSub, oldBody, oldRowTitle, oldRowMeta, oldButton};
    for (HFONT font : oldFonts) {
        if (font) DeleteObject(font);
    }
}

HWND MainWindow::CreateStatic(int id, const std::wstring& text, DWORD style) {
    return CreateWindowExW(
        0, L"STATIC", text.c_str(),
        WS_CHILD | WS_VISIBLE | SS_NOPREFIX | style,
        0, 0, 10, 10, hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
}

bool MainWindow::OnCreate() {
    g_eventTarget.store(hwnd_);
    g_lastEventTick.store(0);

    // Keep the HKCU Run entry in sync with the saved configuration.
    utils::SetRunAtStartup(config_.Config().autoStart);

    appIcon_ = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!appIcon_) appIcon_ = LoadIconW(nullptr, IDI_APPLICATION);
    if (appIcon_) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(appIcon_));
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(appIcon_));
    }

    CreateFonts();

    titleLabel_ = CreateStatic(IDC_STATIC_TITLE, L"WindowOpacity", SS_LEFT | SS_CENTERIMAGE);
    subtitleLabel_ = CreateStatic(IDC_STATIC_SUBTITLE, L"独立管理每个顶层窗口的透明度", SS_LEFT | SS_CENTERIMAGE);
    statsLabel_ = CreateStatic(IDC_STATIC_STATS, L"窗口总数：0    已调整：0", SS_LEFT | SS_CENTERIMAGE);

    searchEdit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 10, 10, hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_EDIT)),
        instance_, nullptr);
    if (searchEdit_) {
        SendMessageW(searchEdit_, EM_SETCUEBANNER, FALSE,
                     reinterpret_cast<LPARAM>(L"搜索窗口标题、进程名或窗口类"));
    }

    btnSettings_.Create(hwnd_, IDC_BTN_SETTINGS, L"设置", ButtonStyle::Secondary, dpi_);
    btnSettings_.SetBackground(theme::kBg);
    btnRefresh_.Create(hwnd_, IDC_BTN_REFRESH, L"手动刷新", ButtonStyle::Secondary, dpi_);
    btnRefresh_.SetBackground(theme::kBg);
    btnRestoreAll_.Create(hwnd_, IDC_BTN_RESTORE_ALL, L"全部恢复", ButtonStyle::Secondary, dpi_);
    btnRestoreAll_.SetBackground(theme::kBg);

    list_ = new WindowListView();
    if (!list_->Create(hwnd_, this, dpi_, fontRowTitle_, fontRowMeta_, fontButton_)) {
        delete list_;
        list_ = nullptr;
        return false;
    }

    ApplyFonts();
    LayoutControls();

    popup_ = new OpacityPopup(controller_, this);
    if (!popup_->Create(instance_)) {
        delete popup_;
        popup_ = nullptr;
    }
    if (config_.Config().taskbarPopup.enabled && popup_) {
        taskbarMonitor_.SetEnabled(true, hwnd_);
    }

    // Lifecycle range: create / destroy / show / hide.
    eventHookLifecycle_ = SetWinEventHook(
        EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE,
        nullptr, WinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    // Title changes only.
    eventHookName_ = SetWinEventHook(
        EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE,
        nullptr, WinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    if (config_.Config().autoRefresh) {
        scanTimer_ = SetTimer(hwnd_, kTimerScan,
                              static_cast<UINT>(config_.Config().refreshIntervalMs), nullptr);
    }
    if (config_.Config().trayEnabled) {
        AddTrayIcon();
    }

    PerformScan();
    return true;
}

void MainWindow::OnDestroy() {
    g_eventTarget.store(nullptr);
    if (taskbarResolveTimer_ && hwnd_) {
        KillTimer(hwnd_, kTimerTaskbar);
        taskbarResolveTimer_ = 0;
    }
    taskbarMonitor_.SetEnabled(false, nullptr);
    if (popup_) {
        popup_->Destroy();
        delete popup_;
        popup_ = nullptr;
    }
    if (!exiting_) {
        if (config_.Config().restoreOnExit) {
            controller_.RestoreAllForExit();
        }
        config_.Save();
    }
    if (eventHookLifecycle_) {
        UnhookWinEvent(eventHookLifecycle_);
        eventHookLifecycle_ = nullptr;
    }
    if (eventHookName_) {
        UnhookWinEvent(eventHookName_);
        eventHookName_ = nullptr;
    }
    RemoveTrayIcon();
    if (list_) {
        list_->Destroy();
        delete list_;
        list_ = nullptr;
    }
    DestroyFonts();
    hwnd_ = nullptr;
    PostQuitMessage(0);
}

void MainWindow::CloseApp() {
    if (exiting_) return;
    exiting_ = true;
    if (scanTimer_) {
        KillTimer(hwnd_, kTimerScan);
        scanTimer_ = 0;
    }
    if (saveTimer_) {
        KillTimer(hwnd_, kTimerSave);
        saveTimer_ = 0;
    }
    if (taskbarResolveTimer_ && hwnd_) {
        KillTimer(hwnd_, kTimerTaskbar);
        taskbarResolveTimer_ = 0;
    }
    taskbarMonitor_.SetEnabled(false, nullptr);
    if (popup_) {
        popup_->Destroy();
        delete popup_;
        popup_ = nullptr;
    }
    if (config_.Config().restoreOnExit) {
        controller_.RestoreAllForExit();
    }
    config_.Save();
    if (list_) {
        list_->Destroy();
        delete list_;
        list_ = nullptr;
    }
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
}

void MainWindow::LayoutControls() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int margin = Scale(24);

    if (titleLabel_) MoveWindow(titleLabel_, margin, Scale(16), Scale(460), Scale(34), TRUE);
    if (subtitleLabel_) MoveWindow(subtitleLabel_, margin + Scale(1), Scale(50), Scale(560), Scale(20), TRUE);
    btnSettings_.Move(w - margin - Scale(92), Scale(22), Scale(92), Scale(32));

    const int toolbarY = Scale(84);
    const int searchW = Scale(320);
    const int searchH = Scale(34);
    searchBoxRect_ = {margin, toolbarY, margin + searchW, toolbarY + searchH};
    if (searchEdit_) {
        MoveWindow(searchEdit_,
                   searchBoxRect_.left + Scale(12), searchBoxRect_.top + Scale(6),
                   searchW - Scale(24), searchH - Scale(12), TRUE);
    }

    const int btnW = Scale(96);
    const int btnH = Scale(34);
    const int restoreX = w - margin - btnW;
    btnRestoreAll_.Move(restoreX, toolbarY, btnW, btnH);
    const int refreshX = restoreX - Scale(10) - btnW;
    btnRefresh_.Move(refreshX, toolbarY, btnW, btnH);

    if (statsLabel_) {
        const int statsX = searchBoxRect_.right + Scale(16);
        const int statsW = std::max(Scale(40), refreshX - Scale(16) - statsX);
        MoveWindow(statsLabel_, statsX, toolbarY, statsW, btnH, TRUE);
    }

    const int listTop = Scale(132);
    const int listX = Scale(16);
    const int listW = std::max(Scale(100), w - Scale(32));
    const int listH = std::max(Scale(80), h - listTop - Scale(14));
    if (list_ && list_->Hwnd()) {
        MoveWindow(list_->Hwnd(), listX, listTop, listW, listH, TRUE);
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
}

WindowTarget MainWindow::TargetFromRowData(const RowData& data) {
    WindowTarget target;
    target.hwnd = data.hwnd;
    target.pid = data.pid;
    target.startTime = data.startTime;
    target.processPath = data.processPath;
    target.processName = data.processName;
    target.className = data.className;
    target.title = data.title;
    return target;
}

void MainWindow::UpdateStats() {
    if (!list_ || !statsLabel_) return;
    size_t total = list_->Rows().size();
    size_t adjusted = 0;
    for (const auto& row : list_->Rows()) {
        if (row->Data().modified) ++adjusted;
    }
    const std::wstring text = L"窗口总数：" + std::to_wstring(total) +
                              L"    已调整：" + std::to_wstring(adjusted);
    if (text != statsText_) {
        statsText_ = text;
        SetWindowTextW(statsLabel_, text.c_str());
    }

    if (trayAdded_) {
        const std::wstring tip = L"WindowOpacity - 已调整 " + std::to_wstring(adjusted) + L" 个窗口";
        if (lstrcmpW(nid_.szTip, tip.c_str()) != 0) {
            lstrcpynW(nid_.szTip, tip.c_str(), static_cast<int>(sizeof(nid_.szTip) / sizeof(nid_.szTip[0])));
            Shell_NotifyIconW(NIM_MODIFY, &nid_);
        }
    }
}

void MainWindow::PerformScan() {
    if (!hwnd_ || exiting_ || !list_) return;
    if (list_->IsDraggingSlider()) return;

    const std::vector<ScannedWindow> scanned = EnumerateTopLevelWindows(GetCurrentProcessId());
    list_->ApplyScan(scanned, state_, selfElevated_);

    // Apply persisted opacity once for each newly discovered window instance.
    for (auto& up : list_->Rows()) {
        WindowRow* row = up.get();
        RowData& d = row->MutableData();
        if (d.configAttempted) continue;
        d.configAttempted = true;

        const int saved = config_.GetWindowOpacity(d.IdentityKey());
        if (saved < 0) continue;
        if (saved >= 100 && !d.originallyLayered) continue;
        if (d.needsAdmin) continue;

        const ControlResult res = controller_.Apply(TargetFromRowData(d), saved);
        if (res.status == ApplyStatus::Ok || res.status == ApplyStatus::Restored) {
            d.modified = res.modified;
            d.percent = res.percent;
            if (!res.lossy) d.error.clear();
            row->RefreshFromData();
        } else if (res.status == ApplyStatus::WindowGone) {
            // Window disappeared; the next scan will drop the row.
        } else {
            d.error = res.message;
            row->RefreshFromData();
        }
    }

    UpdateStats();
}

void MainWindow::OnRowOpacityChanged(WindowRow* row, int percent) {
    if (!row) return;
    RowData& d = row->MutableData();
    const ControlResult res = controller_.Apply(TargetFromRowData(d), percent);

    if (res.status == ApplyStatus::Ok || res.status == ApplyStatus::Restored) {
        d.modified = res.modified;
        d.percent = res.percent;
        if (!res.lossy) d.error.clear();
        row->RefreshFromData();
        UpdateStats();
        RequestSaveConfig();
    } else if (res.status == ApplyStatus::WindowGone) {
        d.error = res.message.empty() ? L"窗口已销毁或句柄已被复用" : res.message;
        d.modified = false;
        d.percent = 100;
        row->RefreshFromData();
        UpdateStats();
        PostMessageW(hwnd_, WM_APP_WINDOW_EVENT, 0, 1);
    } else {
        d.error = res.message.empty() ? L"设置透明度失败" : res.message;
        d.modified = res.modified;
        d.percent = res.percent;
        row->RefreshFromData();
        UpdateStats();
    }
}

void MainWindow::OnRowRestoreRequested(WindowRow* row) {
    if (!row) return;
    RowData& d = row->MutableData();
    const ControlResult res = controller_.Restore(TargetFromRowData(d));

    if (res.status == ApplyStatus::Restored) {
        d.modified = res.modified;
        d.percent = res.percent;
        d.error = res.lossy ? res.message : L"";
        row->RefreshFromData();
        UpdateStats();
        RequestSaveConfig();
    } else if (res.status == ApplyStatus::WindowGone) {
        d.modified = false;
        d.percent = 100;
        d.error = res.message.empty() ? L"窗口已销毁或句柄已被复用" : res.message;
        row->RefreshFromData();
        UpdateStats();
        RequestSaveConfig();
        PostMessageW(hwnd_, WM_APP_WINDOW_EVENT, 0, 1);
    } else {
        d.error = res.message.empty() ? L"恢复窗口透明度失败" : res.message;
        d.modified = res.modified;
        d.percent = res.percent;
        row->RefreshFromData();
    }
}

void MainWindow::RestoreAllWindows() {
    if (!list_) return;
    bool anyChanged = false;
    for (auto& up : list_->Rows()) {
        WindowRow* row = up.get();
        RowData& d = row->MutableData();
        if (!d.modified) continue;

        const ControlResult res = controller_.Restore(TargetFromRowData(d));
        if (res.status == ApplyStatus::Restored) {
            d.modified = res.modified;
            d.percent = res.percent;
            d.error = res.lossy ? res.message : L"";
            row->RefreshFromData();
            anyChanged = true;
        } else if (res.status == ApplyStatus::WindowGone) {
            d.modified = false;
            d.percent = 100;
            d.error = res.message.empty() ? L"窗口已销毁或句柄已被复用" : res.message;
            row->RefreshFromData();
            anyChanged = true;
        } else {
            d.error = res.message.empty() ? L"恢复窗口透明度失败" : res.message;
            d.modified = res.modified;
            d.percent = res.percent;
            row->RefreshFromData();
        }
    }
    if (anyChanged) {
        UpdateStats();
        RequestSaveConfig();
    }
}

void MainWindow::OnPopupTargetChanged(HWND hwnd, DWORD pid, uint64_t startTime) {
    if (!list_) return;
    for (auto& up : list_->Rows()) {
        RowData& d = up->MutableData();
        if (d.hwnd != hwnd || d.pid != pid) continue;
        if (startTime != 0 && d.startTime != 0 && d.startTime != startTime) continue;
        d.modified = state_.IsModified(hwnd, pid, startTime);
        const int effective = state_.GetEffectivePercent(hwnd, pid, startTime);
        d.percent = effective >= 0 ? effective : 100;
        d.error.clear();
        up->RefreshFromData();
    }
    UpdateStats();
}

void MainWindow::OnPopupConfigChanged() {
    RequestSaveConfig();
}

void MainWindow::OpenSettings() {
    const bool oldAuto = config_.Config().autoRefresh;
    const int oldInterval = config_.Config().refreshIntervalMs;
    const bool oldTray = config_.Config().trayEnabled;
    const bool oldTaskbar = config_.Config().taskbarPopup.enabled;

    if (popup_) {
        popup_->Hide();
        popup_->HideHint();
    }

    SettingsDialog dialog;
    settingsOpen_ = true;
    const bool accepted = dialog.ShowModal(hwnd_, config_, dpi_);
    settingsOpen_ = false;
    if (!accepted) return;

    const AppConfig& cfg = config_.Config();
    if (cfg.autoRefresh != oldAuto || cfg.refreshIntervalMs != oldInterval) {
        if (scanTimer_) {
            KillTimer(hwnd_, kTimerScan);
            scanTimer_ = 0;
        }
        if (cfg.autoRefresh) {
            scanTimer_ = SetTimer(hwnd_, kTimerScan, static_cast<UINT>(cfg.refreshIntervalMs), nullptr);
            PerformScan();
        }
    }
    if (cfg.trayEnabled != oldTray) {
        if (cfg.trayEnabled) {
            AddTrayIcon();
        } else {
            RemoveTrayIcon();
        }
    }
    if (cfg.taskbarPopup.enabled != oldTaskbar) {
        if (cfg.taskbarPopup.enabled && popup_) {
            taskbarMonitor_.SetEnabled(true, hwnd_);
        } else {
            taskbarMonitor_.SetEnabled(false, hwnd_);
            if (popup_) {
                popup_->Hide();
                popup_->HideHint();
            }
        }
    }
    config_.Save();
}

void MainWindow::HandleTaskbarRightClick() {
    if (!popup_ || exiting_ || settingsOpen_) return;
    if (!config_.Config().taskbarPopup.enabled) return;

    TaskbarClickInfo click;
    if (!taskbarMonitor_.TakeRightClickInfo(click) || !click.valid) return;

    const TaskbarHitInfo hit = TaskbarMonitor::HitTest(click);
    if (!hit.onTaskbar || hit.inTrayZone) return;

    pendingTaskbarClick_ = click;
    pendingTaskbarHit_ = hit;
    if (taskbarResolveTimer_) {
        KillTimer(hwnd_, kTimerTaskbar);
        taskbarResolveTimer_ = 0;
    }
    taskbarResolveTimer_ = SetTimer(hwnd_, kTimerTaskbar, 120, nullptr);
}

bool MainWindow::FindNearbyTaskbarMenu(POINT clickPoint, RECT& menuRect) const {
    NearbyMenuSearch search;
    search.pt = clickPoint;
    EnumWindows(EnumMenuProc, reinterpret_cast<LPARAM>(&search));
    if (search.bestDist < 0) return false;
    menuRect = search.best;
    return true;
}

void MainWindow::ResolveTaskbarPopup() {
    if (!popup_ || exiting_) return;
    if (!config_.Config().taskbarPopup.enabled) return;

    const TaskbarClickInfo click = pendingTaskbarClick_;
    const TaskbarHitInfo hit = pendingTaskbarHit_;
    if (!hit.onTaskbar) return;

    RECT menuRect{};
    const bool hasMenu = FindNearbyTaskbarMenu(click.pt, menuRect);

    TaskbarResolveContext ctx;
    ctx.taskbarHwnd = hit.taskbarHwnd;
    ctx.taskbarRect = hit.taskbarRect;
    ctx.horizontal = hit.horizontal;
    ctx.clickPoint = click.pt;
    ctx.hasMenuRect = hasMenu;
    ctx.menuRect = menuRect;

    const ResolvedApp app = taskbarResolver_.Resolve(ctx);
    const int dpi = theme::DpiForWindow(hit.taskbarHwnd);
    if (!app.ok) {
        popup_->Hide();
        if (config_.Config().taskbarPopup.showFailureHint) {
            popup_->ShowFailureHint(click.pt, app.failureReason, dpi);
        }
        return;
    }
    popup_->ShowForApp(app, click.pt, hasMenu, menuRect, config_.Config().taskbarPopup, dpi);
}

void MainWindow::HandleGlobalMouseDown() {
    if (!popup_) return;
    POINT pt{};
    if (!taskbarMonitor_.TakeMouseDownPoint(pt)) return;
    if (popup_->IsHintVisible()) {
        popup_->HideHint();
    }
    if (popup_->IsVisible() && config_.Config().taskbarPopup.autoClose &&
        !popup_->IsPointInside(pt)) {
        popup_->Hide();
    }
}

void MainWindow::RequestSaveConfig() {
    if (!hwnd_) return;
    if (saveTimer_) KillTimer(hwnd_, kTimerSave);
    saveTimer_ = SetTimer(hwnd_, kTimerSave, 500, nullptr);
}

void MainWindow::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;
    ZeroMemory(&nid_, sizeof(nid_));
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_APP_TRAY_ICON;
    nid_.hIcon = appIcon_ ? appIcon_ : LoadIconW(nullptr, IDI_APPLICATION);
    lstrcpynW(nid_.szTip, L"WindowOpacity", static_cast<int>(sizeof(nid_.szTip) / sizeof(nid_.szTip[0])));
    if (Shell_NotifyIconW(NIM_ADD, &nid_)) {
        trayAdded_ = true;
        UpdateStats();
    }
}

void MainWindow::RemoveTrayIcon() {
    if (!trayAdded_) return;
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    trayAdded_ = false;
}

void MainWindow::HandleTrayMessage(LPARAM lParam) {
    switch (LOWORD(lParam)) {
    case WM_RBUTTONUP:
    case WM_CONTEXTMENU: {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        const bool shown = IsWindowVisible(hwnd_) && !IsIconic(hwnd_);
        AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW, shown ? L"隐藏主窗口" : L"显示主窗口");
        AppendMenuW(menu, MF_STRING, IDM_TRAY_RESTORE_ALL, L"全部恢复");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"退出");
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd_);
        const UINT command = TrackPopupMenu(
            menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
        DestroyMenu(menu);
        PostMessageW(hwnd_, WM_NULL, 0, 0);
        if (command) HandleTrayCommand(command);
        break;
    }
    case WM_LBUTTONDBLCLK:
        HandleTrayCommand(IDM_TRAY_SHOW);
        break;
    default:
        break;
    }
}

void MainWindow::HandleTrayCommand(UINT command) {
    switch (command) {
    case IDM_TRAY_SHOW:
        if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
            ShowWindow(hwnd_, SW_HIDE);
        } else {
            ShowWindow(hwnd_, SW_SHOW);
            if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
            SetForegroundWindow(hwnd_);
        }
        break;
    case IDM_TRAY_RESTORE_ALL:
        RestoreAllWindows();
        break;
    case IDM_TRAY_EXIT:
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        break;
    default:
        break;
    }
}

bool MainWindow::PreTranslate(MSG& msg) {
    if (msg.message == WM_MOUSEWHEEL && list_ && list_->Hwnd() &&
        IsWindowVisible(list_->Hwnd())) {
        POINT pt{GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
        RECT wr{};
        GetWindowRect(list_->Hwnd(), &wr);
        if (PtInRect(&wr, pt)) {
            SendMessageW(list_->Hwnd(), WM_MOUSEWHEEL, msg.wParam, msg.lParam);
            return true;
        }
    }
    if (popup_ && popup_->PreTranslateWheel(msg)) {
        return true;
    }
    return false;
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        if (!self) return FALSE;
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCREATE:
        return TRUE;
    case WM_CREATE:
        return OnCreate() ? 0 : -1;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_ERASEBKGND: {
        HDC dc = reinterpret_cast<HDC>(wp);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, theme::Brush(theme::kBg));
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        if (searchBoxRect_.right > searchBoxRect_.left) {
            theme::FillRoundRect(dc, searchBoxRect_, Scale(8), theme::kControlBg, theme::kBorder, 1);
        }
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int lineY = Scale(70);
        HPEN pen = CreatePen(PS_SOLID, 1, theme::kBorder);
        if (pen) {
            const HGDIOBJ oldPen = SelectObject(dc, pen);
            MoveToEx(dc, Scale(24), lineY, nullptr);
            LineTo(dc, rc.right - Scale(24), lineY);
            SelectObject(dc, oldPen);
            DeleteObject(pen);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            LayoutControls();
        }
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        if (mmi) {
            mmi->ptMinTrackSize.x = Scale(880);
            mmi->ptMinTrackSize.y = Scale(600);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        const int newDpi = static_cast<int>(HIWORD(wp));
        if (newDpi > 0 && newDpi != dpi_) {
            RebuildFontsForDpi(newDpi);
        }
        const RECT* suggested = reinterpret_cast<const RECT*>(lp);
        if (suggested) {
            SetWindowPos(hwnd, nullptr,
                         suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        LayoutControls();
        return 0;
    }
    case WM_TIMER:
        if (wp == kTimerScan) {
            if (config_.Config().autoRefresh) {
                PerformScan();
            }
        } else if (wp == kTimerSave) {
            if (saveTimer_) {
                KillTimer(hwnd, kTimerSave);
                saveTimer_ = 0;
            }
            config_.Save();
        } else if (wp == kTimerTaskbar) {
            if (taskbarResolveTimer_) {
                KillTimer(hwnd, kTimerTaskbar);
                taskbarResolveTimer_ = 0;
            }
            ResolveTaskbarPopup();
        }
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        const int code = HIWORD(wp);
        if (id == IDC_SEARCH_EDIT && code == EN_CHANGE) {
            wchar_t buffer[256] = {};
            const int len = GetWindowTextW(searchEdit_, buffer, 256);
            const std::wstring text = (len > 0) ? std::wstring(buffer, static_cast<size_t>(len)) : L"";
            if (text != filterText_) {
                filterText_ = text;
                if (list_) list_->SetFilter(filterText_);
            }
            return 0;
        }
        if (code == BN_CLICKED) {
            if (id == IDC_BTN_SETTINGS) {
                OpenSettings();
                return 0;
            }
            if (id == IDC_BTN_REFRESH) {
                PerformScan();
                return 0;
            }
            if (id == IDC_BTN_RESTORE_ALL) {
                RestoreAllWindows();
                return 0;
            }
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp);
        HWND control = reinterpret_cast<HWND>(lp);
        SetBkColor(dc, theme::kBg);
        if (control == subtitleLabel_ || control == statsLabel_) {
            SetTextColor(dc, theme::kTextDim);
        } else {
            SetTextColor(dc, theme::kText);
        }
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kBg));
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, theme::kControlBg);
        SetTextColor(dc, theme::kText);
        return reinterpret_cast<LRESULT>(theme::Brush(theme::kControlBg));
    }
    case WM_APP_TRAY_ICON:
        HandleTrayMessage(lp);
        return 0;
    case WM_APP_WINDOW_EVENT:
        if (lp == 1 || config_.Config().autoRefresh) {
            PerformScan();
        }
        return 0;
    case WM_APP_TASKBAR_RCLICK:
        HandleTaskbarRightClick();
        return 0;
    case WM_APP_GLOBAL_MOUSEDOWN:
        HandleGlobalMouseDown();
        return 0;
    case WM_APP_GLOBAL_ESCAPE:
        if (popup_) {
            popup_->Hide();
            popup_->HideHint();
        }
        return 0;
    case WM_CLOSE:
        CloseApp();
        return 0;
    case WM_DESTROY:
        OnDestroy();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
