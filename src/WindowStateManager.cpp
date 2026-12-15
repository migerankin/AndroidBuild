#include "WindowStateManager.h"

#include "Utils.h"

#include <algorithm>
#include <vector>

namespace {

int ClampPercent(int percent) {
    if (percent < 0) return 0;
    if (percent > 100) return 100;
    return percent;
}

BYTE PercentToAlpha(int percent) {
    return static_cast<BYTE>((percent * 255 + 50) / 100);
}

int AlphaToPercent(BYTE alpha) {
    return (static_cast<int>(alpha) * 100 + 127) / 255;
}

} // namespace

WindowStateManager::WindowStateManager() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        FARPROC proc = GetProcAddress(user32, "GetLayeredWindowAttributes");
        if (proc) {
            getLayeredAttrs_ = reinterpret_cast<GetLayeredWindowAttributesFn>(proc);
        }
    }
}

bool WindowStateManager::ReadLayeredAttributes(HWND hwnd, COLORREF& key, BYTE& alpha, DWORD& flags) const {
    if (!getLayeredAttrs_ || !IsWindow(hwnd)) return false;
    key = 0;
    alpha = 255;
    flags = 0;
    return getLayeredAttrs_(hwnd, &key, &alpha, &flags) != FALSE;
}

RiskInfo WindowStateManager::Inspect(HWND hwnd) const {
    RiskInfo info;
    if (!IsWindow(hwnd)) return info;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    info.originallyLayered = (ex & WS_EX_LAYERED) != 0;
    if (info.originallyLayered) {
        COLORREF key = 0;
        BYTE alpha = 255;
        DWORD flags = 0;
        info.attrsKnown = ReadLayeredAttributes(hwnd, key, alpha, flags);
        if (info.attrsKnown) {
            info.alpha = alpha;
            info.flags = flags;
            if ((flags & (LWA_ALPHA | LWA_COLORKEY)) == 0) {
                // No attributes set: likely UpdateLayeredWindow or unknown state.
                info.lossyRestore = true;
            }
        } else {
            info.lossyRestore = true;
        }
    }
    return info;
}

bool WindowStateManager::RecordMatches(const Record& rec) const {
    if (!rec.hwnd || !IsWindow(rec.hwnd)) return false;
    DWORD actualPid = 0;
    GetWindowThreadProcessId(rec.hwnd, &actualPid);
    if (actualPid != rec.pid) return false;
    if (rec.startTime != 0) {
        const uint64_t currentStart = utils::GetProcessStartTime(rec.pid);
        if (currentStart != 0 && currentStart != rec.startTime) return false;
    }
    if (!rec.className.empty() && utils::GetClassName(rec.hwnd) != rec.className) {
        return false; // HWND reused by a different window class
    }
    return true;
}

ApplyResult WindowStateManager::ApplyOpacity(HWND hwnd, DWORD pid, uint64_t startTime, int percent) {
    percent = ClampPercent(percent);
    ApplyResult res;

    if (!IsWindow(hwnd)) {
        res.status = ApplyStatus::WindowGone;
        res.message = L"窗口已销毁";
        return res;
    }
    DWORD actualPid = 0;
    GetWindowThreadProcessId(hwnd, &actualPid);
    if (actualPid != pid) {
        res.status = ApplyStatus::WindowGone;
        res.message = L"窗口已销毁或句柄已被复用";
        return res;
    }
    if (startTime != 0) {
        const uint64_t currentStart = utils::GetProcessStartTime(pid);
        if (currentStart != 0 && currentStart != startTime) {
            res.status = ApplyStatus::WindowGone;
            res.message = L"进程已退出或 PID 已被复用";
            return res;
        }
    }

    const std::wstring currentClass = utils::GetClassName(hwnd);
    auto it = records_.find(hwnd);
    if (it != records_.end()) {
        const Record& existing = it->second;
        const bool same = existing.pid == pid &&
                          existing.className == currentClass &&
                          (existing.startTime == 0 || startTime == 0 || existing.startTime == startTime);
        if (!same || !RecordMatches(existing)) {
            records_.erase(it);
            it = records_.end();
        }
    }

    if (it == records_.end()) {
        Record rec;
        rec.hwnd = hwnd;
        rec.pid = pid;
        rec.startTime = startTime;
        rec.className = currentClass;

        SetLastError(0);
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (ex == 0 && GetLastError() != 0) {
            const DWORD err = GetLastError();
            res.status = ApplyStatus::ApiError;
            res.error = err;
            res.message = L"无法读取窗口样式: " + utils::Win32ErrorText(err);
            return res;
        }
        rec.originalExStyle = ex;
        rec.originallyLayered = (ex & WS_EX_LAYERED) != 0;

        if (rec.originallyLayered) {
            COLORREF key = 0;
            BYTE alpha = 255;
            DWORD flags = 0;
            rec.attrsKnown = ReadLayeredAttributes(hwnd, key, alpha, flags);
            if (rec.attrsKnown) {
                rec.origColorKey = key;
                rec.origAlpha = alpha;
                rec.origFlags = flags;
                if ((flags & (LWA_ALPHA | LWA_COLORKEY)) == 0) {
                    rec.lossy = true;
                }
            } else {
                rec.origColorKey = 0;
                rec.origAlpha = 255;
                rec.origFlags = 0;
                rec.lossy = true;
            }
        } else {
            rec.attrsKnown = true;
            rec.origAlpha = 255;
            rec.origFlags = 0;
            // Not layered, 100% means nothing to change.
            if (percent >= 100) {
                res.status = ApplyStatus::Ok;
                return res;
            }
        }

        it = records_.emplace(hwnd, rec).first;
    }

    Record& rec = it->second;

    if (!rec.originallyLayered && percent >= 100) {
        ApplyResult restored = RestoreRecord(it);
        if (restored.status == ApplyStatus::Restored) {
            res.status = ApplyStatus::Ok;
            res.message = restored.message;
            res.lossy = restored.lossy;
        } else {
            res = restored;
        }
        return res;
    }

    SetLastError(0);
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex == 0 && GetLastError() != 0) {
        const DWORD err = GetLastError();
        res.status = ApplyStatus::ApiError;
        res.error = err;
        res.message = L"无法读取窗口样式: " + utils::Win32ErrorText(err);
        if (!rec.modified) records_.erase(it);
        return res;
    }

    if (!(ex & WS_EX_LAYERED)) {
        SetLastError(0);
        const LONG_PTR prev = SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        if (prev == 0 && GetLastError() != 0) {
            const DWORD err = GetLastError();
            res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
            res.error = err;
            if (err == ERROR_ACCESS_DENIED) {
                res.message = L"权限不足，无法修改该窗口的样式（目标窗口可能以管理员权限运行）";
            } else {
                res.message = L"设置窗口样式失败: " + utils::Win32ErrorText(err);
            }
            if (!rec.modified) records_.erase(it);
            return res;
        }
        rec.layeredAddedByUs = true;
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }

    const BYTE alpha = PercentToAlpha(percent);
    COLORREF key = 0;
    DWORD flags = LWA_ALPHA;
    if (rec.originallyLayered && rec.attrsKnown) {
        key = rec.origColorKey;
        flags = rec.origFlags | LWA_ALPHA;
    }

    if (!SetLayeredWindowAttributes(hwnd, key, alpha, flags)) {
        const DWORD err = GetLastError();
        if (rec.layeredAddedByUs && !rec.modified) {
            SetLastError(0);
            const LONG_PTR curEx = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (curEx & WS_EX_LAYERED) {
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, curEx & ~WS_EX_LAYERED);
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                             SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            }
            records_.erase(it);
        }
        res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
        res.error = err;
        if (err == ERROR_ACCESS_DENIED) {
            res.message = L"权限不足，无法设置窗口透明度（目标窗口可能以管理员权限运行）";
        } else {
            res.message = L"设置窗口透明度失败: " + utils::Win32ErrorText(err);
        }
        return res;
    }

    rec.modified = true;
    rec.appliedAlpha = alpha;
    rec.appliedPercent = percent;

    res.status = ApplyStatus::Ok;
    if (rec.lossy) {
        res.lossy = true;
        res.message = L"该窗口原始 Layered 属性不可读，恢复时可能无法完全还原";
    }
    return res;
}

ApplyResult WindowStateManager::RestoreRecord(std::unordered_map<HWND, Record>::iterator it) {
    Record rec = it->second;
    HWND hwnd = rec.hwnd;
    ApplyResult res;
    res.status = ApplyStatus::Restored;

    if (!RecordMatches(rec)) {
        records_.erase(it);
        res.status = ApplyStatus::WindowGone;
        res.message = L"窗口已销毁或句柄已被复用";
        return res;
    }

    SetLastError(0);
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex == 0 && GetLastError() != 0) {
        const DWORD err = GetLastError();
        res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
        res.error = err;
        res.message = L"无法读取窗口样式: " + utils::Win32ErrorText(err);
        return res;
    }

    if (rec.originallyLayered) {
        if (!(ex & WS_EX_LAYERED)) {
            SetLastError(0);
            const LONG_PTR prev = SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
            if (prev == 0 && GetLastError() != 0) {
                const DWORD err = GetLastError();
                res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
                res.error = err;
                res.message = L"恢复窗口 Layered 样式失败: " + utils::Win32ErrorText(err);
                return res;
            }
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }

        if (rec.attrsKnown && !rec.lossy) {
            if (!SetLayeredWindowAttributes(hwnd, rec.origColorKey, rec.origAlpha, rec.origFlags)) {
                const DWORD err = GetLastError();
                res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
                res.error = err;
                res.message = L"恢复原始 Layered 属性失败: " + utils::Win32ErrorText(err);
                return res;
            }
        } else {
            // Original attributes unknown: best effort make the window opaque.
            if (!SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA)) {
                const DWORD err = GetLastError();
                res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
                res.error = err;
                res.message = L"原始 Layered 属性未知，尽力恢复失败: " + utils::Win32ErrorText(err);
                return res;
            }
            res.lossy = true;
            res.message = L"已恢复为不透明（原始 Layered 属性不可读，恢复可能不完整）";
        }
    } else {
        if (ex & WS_EX_LAYERED) {
            SetLastError(0);
            const LONG_PTR prev = SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
            if (prev == 0 && GetLastError() != 0) {
                const DWORD err = GetLastError();
                res.status = (err == ERROR_ACCESS_DENIED) ? ApplyStatus::AccessDenied : ApplyStatus::ApiError;
                res.error = err;
                res.message = L"恢复窗口样式失败: " + utils::Win32ErrorText(err);
                return res;
            }
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    }

    records_.erase(it);
    return res;
}

ApplyResult WindowStateManager::RestoreWindow(HWND hwnd, DWORD pid, uint64_t startTime) {
    ApplyResult res;
    auto it = records_.find(hwnd);
    if (it == records_.end()) {
        res.status = ApplyStatus::Restored;
        return res;
    }
    const Record& rec = it->second;
    if (rec.pid != pid ||
        (startTime != 0 && rec.startTime != 0 && rec.startTime != startTime) ||
        !IsWindow(hwnd)) {
        records_.erase(it);
        res.status = ApplyStatus::WindowGone;
        res.message = L"窗口已销毁或句柄已被复用";
        return res;
    }
    res = RestoreRecord(it);
    if (res.status == ApplyStatus::WindowGone) {
        res.message = L"窗口已销毁或句柄已被复用";
    }
    return res;
}

int WindowStateManager::RestoreAll() {
    std::vector<HWND> keys;
    keys.reserve(records_.size());
    for (const auto& kv : records_) keys.push_back(kv.first);
    int restored = 0;
    for (HWND hwnd : keys) {
        auto it = records_.find(hwnd);
        if (it == records_.end()) continue;
        ApplyResult r = RestoreRecord(it);
        if (r.status == ApplyStatus::Restored) ++restored;
    }
    return restored;
}

bool WindowStateManager::IsModified(HWND hwnd, DWORD pid, uint64_t startTime) const {
    auto it = records_.find(hwnd);
    if (it == records_.end()) return false;
    const Record& r = it->second;
    if (r.pid != pid) return false;
    if (startTime != 0 && r.startTime != 0 && r.startTime != startTime) return false;
    return RecordMatches(r) && r.modified;
}

int WindowStateManager::GetAppliedPercent(HWND hwnd, DWORD pid, uint64_t startTime) const {
    auto it = records_.find(hwnd);
    if (it == records_.end()) return -1;
    const Record& r = it->second;
    if (r.pid != pid) return -1;
    if (startTime != 0 && r.startTime != 0 && r.startTime != startTime) return -1;
    if (!RecordMatches(r) || !r.modified) return -1;
    return r.appliedPercent;
}

int WindowStateManager::ReadCurrentPercent(HWND hwnd) const {
    if (!IsWindow(hwnd)) return 100;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) return 100;
    COLORREF key = 0;
    BYTE alpha = 255;
    DWORD flags = 0;
    if (!ReadLayeredAttributes(hwnd, key, alpha, flags)) return 100;
    if ((flags & LWA_ALPHA) == 0) return 100;
    return AlphaToPercent(alpha);
}

int WindowStateManager::GetEffectivePercent(HWND hwnd, DWORD pid, uint64_t startTime) const {
    const int applied = GetAppliedPercent(hwnd, pid, startTime);
    if (applied >= 0) return applied;
    return ReadCurrentPercent(hwnd);
}

void WindowStateManager::PruneDeadWindows() {
    for (auto it = records_.begin(); it != records_.end();) {
        if (!RecordMatches(it->second)) {
            it = records_.erase(it);
        } else {
            ++it;
        }
    }
}
