#include "OpacityController.h"

#include "Utils.h"

std::wstring WindowTarget::IdentityKey() const {
    return utils::MakeWindowIdentityKey(processPath, processName, className, title);
}

OpacityController::OpacityController(ConfigManager& config, WindowStateManager& state)
    : config_(config), state_(state) {}

bool OpacityController::IsModified(const WindowTarget& target) const {
    return state_.IsModified(target.hwnd, target.pid, target.startTime);
}

int OpacityController::EffectivePercent(const WindowTarget& target) const {
    const int percent = state_.GetEffectivePercent(target.hwnd, target.pid, target.startTime);
    return percent >= 0 ? percent : 100;
}

SavedWindowConfig OpacityController::MakeConfigEntry(const WindowTarget& target, int opacity) const {
    SavedWindowConfig entry;
    entry.key = target.IdentityKey();
    entry.processName = target.processName;
    entry.processPath = target.processPath;
    entry.className = target.className;
    entry.title = target.title;
    entry.opacity = opacity;
    return entry;
}

ControlResult OpacityController::Apply(const WindowTarget& target, int percent) {
    ControlResult out;
    const ApplyResult r = state_.ApplyOpacity(target.hwnd, target.pid, target.startTime, percent);
    out.status = r.status;
    out.error = r.error;
    out.lossy = r.lossy;
    out.message = r.message;

    if (r.status == ApplyStatus::Ok || r.status == ApplyStatus::Restored) {
        out.modified = state_.IsModified(target.hwnd, target.pid, target.startTime);
        if (r.status == ApplyStatus::Restored) {
            out.percent = 100;
        } else {
            const int applied = state_.GetAppliedPercent(target.hwnd, target.pid, target.startTime);
            out.percent = applied >= 0 ? applied : percent;
        }
        if (out.modified) {
            config_.SetWindowOpacity(MakeConfigEntry(target, out.percent), out.percent);
        } else {
            config_.RemoveWindowOpacity(target.IdentityKey());
        }
    } else if (r.status == ApplyStatus::WindowGone) {
        out.modified = false;
        out.percent = 100;
        config_.RemoveWindowOpacity(target.IdentityKey());
    } else {
        out.modified = state_.IsModified(target.hwnd, target.pid, target.startTime);
        const int effective = state_.GetEffectivePercent(target.hwnd, target.pid, target.startTime);
        out.percent = effective >= 0 ? effective : 100;
    }
    return out;
}

ControlResult OpacityController::Restore(const WindowTarget& target) {
    ControlResult out;
    const ApplyResult r = state_.RestoreWindow(target.hwnd, target.pid, target.startTime);
    out.status = r.status;
    out.error = r.error;
    out.lossy = r.lossy;
    out.message = r.message;

    if (r.status == ApplyStatus::Restored) {
        out.modified = false;
        out.percent = state_.ReadCurrentPercent(target.hwnd);
        config_.RemoveWindowOpacity(target.IdentityKey());
    } else if (r.status == ApplyStatus::WindowGone) {
        out.modified = false;
        out.percent = 100;
        config_.RemoveWindowOpacity(target.IdentityKey());
    } else {
        out.modified = state_.IsModified(target.hwnd, target.pid, target.startTime);
        const int effective = state_.GetEffectivePercent(target.hwnd, target.pid, target.startTime);
        out.percent = effective >= 0 ? effective : 100;
    }
    return out;
}

int OpacityController::RestoreAllForExit() {
    return state_.RestoreAll();
}
