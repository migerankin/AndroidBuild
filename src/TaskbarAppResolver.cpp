#include "TaskbarAppResolver.h"

#include "Utils.h"
#include "WindowEnumerator.h"

#include <objbase.h>
#include <oleauto.h>
#include <UIAutomation.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <set>
#include <utility>

namespace {

constexpr CONTROLTYPEID kControlButton = 50000;      // UIA_ButtonControlTypeId
constexpr CONTROLTYPEID kControlSplitButton = 50006;
constexpr CONTROLTYPEID kControlListItem = 50007;

struct UiaElementData {
    std::wstring name;
    std::wstring automationId;
    CONTROLTYPEID controlType = 0;
    RECT rect{};
    int processId = 0;
};

std::wstring Normalize(const std::wstring& input) {
    size_t begin = 0;
    size_t end = input.size();
    while (begin < end && iswspace(input[begin])) ++begin;
    while (end > begin && iswspace(input[end - 1])) --end;
    return utils::ToLower(input.substr(begin, end - begin));
}

std::wstring StripExe(const std::wstring& name) {
    if (name.size() > 4) {
        std::wstring tail = utils::ToLower(name.substr(name.size() - 4));
        if (tail == L".exe") return name.substr(0, name.size() - 4);
    }
    return name;
}

std::wstring StripGroupSuffix(std::wstring text) {
    size_t end = text.size();
    while (end > 0 && iswspace(text[end - 1])) --end;
    if (end >= 2 && text[end - 1] == L')') {
        const size_t open = text.rfind(L'(', end - 1);
        if (open != std::wstring::npos) {
            bool onlyDigits = true;
            bool hasDigit = false;
            for (size_t i = open + 1; i + 1 < end; ++i) {
                if (iswdigit(text[i])) {
                    hasDigit = true;
                } else if (!iswspace(text[i])) {
                    onlyDigits = false;
                    break;
                }
            }
            if (onlyDigits && hasDigit) {
                size_t cut = open;
                while (cut > 0 && iswspace(text[cut - 1])) --cut;
                text.resize(cut);
            }
        }
    }
    return text;
}

bool EndsWith(const std::wstring& text, const std::wstring& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool StartsWith(const std::wstring& text, const std::wstring& prefix) {
    return text.size() >= prefix.size() &&
           text.compare(0, prefix.size(), prefix) == 0;
}

bool RectMostlyInside(const RECT& rect, const RECT& container) {
    const long long w = static_cast<long long>(rect.right - rect.left);
    const long long h = static_cast<long long>(rect.bottom - rect.top);
    if (w <= 1 || h <= 1) return false;
    const long long il = std::max<long long>(rect.left, container.left);
    const long long it = std::max<long long>(rect.top, container.top);
    const long long ir = std::min<long long>(rect.right, container.right);
    const long long ib = std::min<long long>(rect.bottom, container.bottom);
    if (ir <= il || ib <= it) return false;
    const long long area = w * h;
    const long long inter = (ir - il) * (ib - it);
    return inter * 10 >= area * 6;
}

std::wstring TakeBstr(BSTR b) {
    if (!b) return L"";
    std::wstring result(b, SysStringLen(b));
    SysFreeString(b);
    return result;
}

bool ReadElement(IUIAutomationElement* element, UiaElementData& data) {
    if (!element) return false;
    RECT rc{};
    if (FAILED(element->get_CurrentBoundingRectangle(&rc))) return false;
    if (rc.right <= rc.left || rc.bottom <= rc.top) return false;

    CONTROLTYPEID controlType = 0;
    element->get_CurrentControlType(&controlType);

    BSTR b = nullptr;
    std::wstring name;
    if (SUCCEEDED(element->get_CurrentName(&b)) && b) {
        name = TakeBstr(b);
    }
    b = nullptr;
    std::wstring automationId;
    if (SUCCEEDED(element->get_CurrentAutomationId(&b)) && b) {
        automationId = TakeBstr(b);
    }

    int processId = 0;
    element->get_CurrentProcessId(&processId);

    data.name = std::move(name);
    data.automationId = std::move(automationId);
    data.controlType = controlType;
    data.rect = rc;
    data.processId = processId;
    return true;
}

bool TryGetTaskbarButtonAt(IUIAutomation* automation, IUIAutomationTreeWalker* walker,
                           POINT pt, const RECT& taskbarRect, UiaElementData& out) {
    if (!automation || !walker) return false;

    IUIAutomationElement* current = nullptr;
    if (FAILED(automation->ElementFromPoint(pt, &current)) || !current) return false;

    bool found = false;
    for (int depth = 0; depth < 8 && current; ++depth) {
        UiaElementData data;
        if (ReadElement(current, data)) {
            if (!RectMostlyInside(data.rect, taskbarRect)) {
                // Element is outside the taskbar (for example the native menu).
                break;
            }
            const bool buttonType = data.controlType == kControlButton ||
                                    data.controlType == kControlSplitButton ||
                                    data.controlType == kControlListItem;
            if (buttonType && (!data.name.empty() || !data.automationId.empty())) {
                out = std::move(data);
                found = true;
                break;
            }
        }

        IUIAutomationElement* parent = nullptr;
        const HRESULT hr = walker->GetParentElement(current, &parent);
        if (FAILED(hr) || !parent) {
            if (parent) parent->Release();
            parent = nullptr;
            break;
        }
        current->Release();
        current = parent;
    }
    if (current) current->Release();
    return found;
}

std::wstring GetDescriptionNormalized(const ScannedWindow& window,
                                      std::unordered_map<std::wstring, std::wstring>& cache) {
    if (window.processPath.empty()) return L"";
    const std::wstring key = utils::ToLower(window.processPath);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    const std::wstring desc = Normalize(utils::GetFileDescription(window.processPath));
    cache.emplace(key, desc);
    return desc;
}

ResolvedApp BuildResultFromPid(DWORD pid, const std::wstring& uiName,
                               const std::vector<ScannedWindow>& candidates) {
    ResolvedApp result;
    std::vector<const ScannedWindow*> windows;
    for (const auto& c : candidates) {
        if (c.pid == pid) windows.push_back(&c);
    }
    if (windows.empty()) return result;

    const std::wstring processName = windows.front()->processName;
    const std::wstring processLower = utils::ToLower(processName);
    if (processLower == L"applicationframehost.exe") {
        const std::wstring targetName = Normalize(uiName);
        const std::wstring targetStripped = StripGroupSuffix(targetName);
        std::vector<const ScannedWindow*> filtered;
        for (const auto* w : windows) {
            const std::wstring wt = Normalize(w->title);
            if (!wt.empty() && (wt == targetName || wt == targetStripped ||
                                EndsWith(wt, L" - " + targetName))) {
                filtered.push_back(w);
            }
        }
        if (filtered.empty()) {
            result.failureReason = L"无法区分同一宿主进程中的 UWP 窗口";
            return result;
        }
        windows.swap(filtered);
    }

    const ScannedWindow* first = windows.front();
    result.ok = true;
    result.pid = pid;
    result.startTime = first->processStartTime;
    result.processPath = first->processPath;
    result.processName = first->processName;
    if (processLower == L"applicationframehost.exe" && !uiName.empty()) {
        result.applicationName = uiName;
    } else {
        result.applicationName = StripExe(first->processName);
        if (result.applicationName.empty()) result.applicationName = uiName;
    }

    for (const ScannedWindow* w : windows) {
        ResolvedWindow rw;
        rw.hwnd = w->hwnd;
        rw.pid = w->pid;
        rw.startTime = w->processStartTime;
        rw.processPath = w->processPath;
        rw.processName = w->processName;
        rw.className = w->className;
        rw.title = w->title;
        rw.hasTitle = w->hasTitle;
        rw.isElevated = w->isElevated;
        result.windows.push_back(std::move(rw));
    }
    return result;
}

} // namespace

TaskbarAppResolver::TaskbarAppResolver() = default;

TaskbarAppResolver::~TaskbarAppResolver() {
    ReleaseAutomation();
}

void TaskbarAppResolver::ClearCache() {
    cache_.clear();
    descriptionCache_.clear();
}

bool TaskbarAppResolver::EnsureAutomation() {
    if (automation_) return true;
    IUIAutomation* automation = nullptr;
    const HRESULT hr = CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                        __uuidof(IUIAutomation),
                                        reinterpret_cast<void**>(&automation));
    if (FAILED(hr) || !automation) return false;
    automation_ = automation;
    return true;
}

void TaskbarAppResolver::ReleaseAutomation() {
    if (automation_) {
        auto* automation = reinterpret_cast<IUIAutomation*>(automation_);
        automation->Release();
        automation_ = nullptr;
    }
    cache_.clear();
    descriptionCache_.clear();
}

ResolvedApp TaskbarAppResolver::Resolve(const TaskbarResolveContext& ctx) {
    ResolvedApp result;
    if (!ctx.taskbarHwnd || !IsWindow(ctx.taskbarHwnd)) {
        result.failureReason = L"未找到任务栏窗口";
        return result;
    }
    if (!EnsureAutomation()) {
        result.failureReason = L"UI Automation 初始化失败，无法识别任务栏图标";
        return result;
    }
    auto* automation = reinterpret_cast<IUIAutomation*>(automation_);

    // Build candidate application windows (visible top-level app windows).
    std::vector<ScannedWindow> candidates;
    {
        const std::vector<ScannedWindow> scanned = EnumerateTopLevelWindows(GetCurrentProcessId());
        for (const auto& s : scanned) {
            if (!s.visible) continue;
            if (s.cloaked) continue;
            if (s.isShellWindow) continue;
            if (s.isToolWindow) continue;
            if (s.hasOwner && !s.isAppWindow) continue;
            candidates.push_back(s);
        }
    }
    if (candidates.empty()) {
        result.failureReason = L"未找到可管理的应用窗口";
        return result;
    }

    IUIAutomationTreeWalker* walker = nullptr;
    if (FAILED(automation->get_ControlViewWalker(&walker)) || !walker) {
        result.failureReason = L"无法初始化 UI Automation 树遍历器";
        return result;
    }

    const RECT tb = ctx.taskbarRect;
    std::vector<POINT> points;
    auto addPoint = [&points, &tb](long x, long y) {
        if (tb.right <= tb.left || tb.bottom <= tb.top) return;
        if (x < tb.left + 1) x = tb.left + 1;
        if (x > tb.right - 2) x = tb.right - 2;
        if (y < tb.top + 1) y = tb.top + 1;
        if (y > tb.bottom - 2) y = tb.bottom - 2;
        POINT p{x, y};
        for (const POINT& q : points) {
            if (q.x == p.x && q.y == p.y) return;
        }
        points.push_back(p);
    };
    addPoint(ctx.clickPoint.x, ctx.clickPoint.y);
    if (ctx.horizontal) {
        const long midY = tb.top + (tb.bottom - tb.top) / 2;
        addPoint(ctx.clickPoint.x, midY);
        if (ctx.hasMenuRect) {
            const long menuW = ctx.menuRect.right - ctx.menuRect.left;
            const long mx = ctx.menuRect.left + std::min<long>(24, std::max<long>(6, menuW / 2));
            addPoint(mx, midY);
        }
    } else {
        const long midX = tb.left + (tb.right - tb.left) / 2;
        addPoint(midX, ctx.clickPoint.y);
        if (ctx.hasMenuRect) {
            const long menuH = ctx.menuRect.bottom - ctx.menuRect.top;
            const long my = ctx.menuRect.top + std::min<long>(24, std::max<long>(6, menuH / 2));
            addPoint(midX, my);
        }
    }

    UiaElementData button;
    bool foundButton = false;
    for (const POINT& pt : points) {
        if (TryGetTaskbarButtonAt(automation, walker, pt, tb, button)) {
            foundButton = true;
            break;
        }
    }
    walker->Release();
    if (!foundButton) {
        result.failureReason = L"未能识别该位置对应的任务栏应用图标";
        return result;
    }

    const std::wstring cacheKey = Normalize(button.name) + L"|" + Normalize(button.automationId);
    const ULONGLONG now = GetTickCount64();
    auto cacheIt = cache_.find(cacheKey);
    if (cacheIt != cache_.end()) {
        const CachedMatch& cached = cacheIt->second;
        if (now >= cached.tick && (now - cached.tick) <= 15000) {
            bool exists = false;
            uint64_t startTime = 0;
            for (const auto& c : candidates) {
                if (c.pid == cached.pid) {
                    exists = true;
                    startTime = c.processStartTime;
                    break;
                }
            }
            const bool startOk = cached.startTime == 0 || startTime == 0 ||
                                 cached.startTime == startTime;
            if (exists && startOk) {
                ResolvedApp built = BuildResultFromPid(cached.pid, button.name, candidates);
                if (built.ok) return built;
            }
        }
        cache_.erase(cacheIt);
    }

    const std::wstring uiNorm = Normalize(button.name);
    const std::wstring uiStripped = StripGroupSuffix(uiNorm);
    std::vector<std::wstring> variants;
    if (!uiNorm.empty()) variants.push_back(uiNorm);
    if (!uiStripped.empty() && uiStripped != uiNorm) variants.push_back(uiStripped);

    // Matching priority (strict uniqueness at each level to avoid wrong matches):
    //  1. exact window title
    //  2. process name / exe base name / file description
    //  3. window title affix ("Title - AppName" / "AppName - Title")
    enum class MatchKind { None, ExactTitle, ProcessInfo, TitleAffix };
    auto collect = [&](MatchKind kind) {
        std::set<DWORD> pids;
        for (const auto& c : candidates) {
            const std::wstring wt = Normalize(c.title);
            const std::wstring pn = Normalize(c.processName);
            const std::wstring pnBase = Normalize(StripExe(c.processName));
            const std::wstring desc = GetDescriptionNormalized(c, descriptionCache_);
            for (const auto& variant : variants) {
                bool hit = false;
                if (kind == MatchKind::ExactTitle) {
                    hit = !wt.empty() && wt == variant;
                } else if (kind == MatchKind::ProcessInfo) {
                    hit = (pn == variant || pnBase == variant ||
                           (!desc.empty() && desc == variant));
                } else if (kind == MatchKind::TitleAffix) {
                    if (variant.size() >= 2 && !wt.empty()) {
                        hit = EndsWith(wt, L" - " + variant) || StartsWith(wt, variant + L" - ");
                    }
                }
                if (hit) {
                    pids.insert(c.pid);
                    break;
                }
            }
        }
        return pids;
    };

    std::set<DWORD> matchedPids;
    MatchKind usedKind = MatchKind::None;
    const MatchKind order[] = {MatchKind::ExactTitle, MatchKind::ProcessInfo, MatchKind::TitleAffix};
    for (MatchKind kind : order) {
        std::set<DWORD> pids = collect(kind);
        if (pids.empty()) continue;
        matchedPids = std::move(pids);
        usedKind = kind;
        break;
    }
    (void)usedKind;

    if (matchedPids.empty()) {
        if (button.name.empty()) {
            result.failureReason = L"无法识别任务栏图标对应的应用";
        } else {
            result.failureReason = L"无法可靠匹配任务栏图标“" + button.name + L"”对应的应用进程";
        }
        return result;
    }
    if (matchedPids.size() > 1) {
        result.failureReason = L"任务栏图标匹配到多个进程，已取消以避免错误匹配";
        return result;
    }

    const DWORD pid = *matchedPids.begin();
    ResolvedApp built = BuildResultFromPid(pid, button.name, candidates);
    if (!built.ok) {
        if (built.failureReason.empty()) built.failureReason = L"未找到该应用的可管理窗口";
        return built;
    }

    CachedMatch entry;
    entry.pid = pid;
    entry.startTime = built.startTime;
    entry.tick = now;
    if (cache_.size() > 64) cache_.clear();
    cache_[cacheKey] = entry;
    return built;
}
