#include "Utils.h"

#include <dwmapi.h>
#include <tlhelp32.h>
#include <winver.h>

#include <cstdio>
#include <cwctype>
#include <vector>

namespace utils {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) {
        len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    }
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring ToLower(std::wstring s) {
    for (auto& ch : s) {
        ch = static_cast<wchar_t>(towlower(ch));
    }
    return s;
}

bool ContainsIgnoreCase(const std::wstring& haystack, const std::wstring& needleLower) {
    if (needleLower.empty()) return true;
    if (haystack.size() < needleLower.size()) return false;
    const size_t n = needleLower.size();
    for (size_t i = 0; i + n <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < n; ++j) {
            if (static_cast<wchar_t>(towlower(haystack[i + j])) != needleLower[j]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

std::wstring FileNameFromPath(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return path;
    return path.substr(pos + 1);
}

static std::wstring ProcessNameFromSnapshot(DWORD pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return L"";
    std::wstring result;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == pid) {
                result = pe.szExeFile;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return result;
}

std::wstring GetProcessPath(DWORD pid) {
    if (pid == 0) return L"";
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return L"";
    wchar_t buffer[32768] = {};
    DWORD size = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
    std::wstring result;
    if (QueryFullProcessImageNameW(h, 0, buffer, &size)) {
        result.assign(buffer, size);
    }
    CloseHandle(h);
    return result;
}

std::wstring GetProcessName(DWORD pid) {
    std::wstring path = GetProcessPath(pid);
    if (!path.empty()) {
        std::wstring name = FileNameFromPath(path);
        if (!name.empty()) return name;
    }
    std::wstring name = ProcessNameFromSnapshot(pid);
    if (!name.empty()) return name;
    return L"未知进程 (" + std::to_wstring(pid) + L")";
}

uint64_t GetProcessStartTime(DWORD pid) {
    if (pid == 0) return 0;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME createTime{}, exitTime{}, kernelTime{}, userTime{};
    uint64_t result = 0;
    if (GetProcessTimes(h, &createTime, &exitTime, &kernelTime, &userTime)) {
        ULARGE_INTEGER li{};
        li.LowPart = createTime.dwLowDateTime;
        li.HighPart = createTime.dwHighDateTime;
        result = li.QuadPart;
    }
    CloseHandle(h);
    return result;
}

static bool IsTokenElevated(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD length = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &length);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool IsProcessElevated(DWORD pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    const bool result = IsTokenElevated(h);
    CloseHandle(h);
    return result;
}

bool IsCurrentProcessElevated() {
    return IsTokenElevated(GetCurrentProcess());
}

std::wstring GetWindowTitle(HWND hwnd) {
    if (!IsWindow(hwnd)) return L"";
    wchar_t buffer[1024] = {};
    DWORD_PTR copied = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETTEXT, static_cast<WPARAM>(1023),
                             reinterpret_cast<LPARAM>(buffer),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 120, &copied)) {
        return L"";
    }
    if (copied == 0) return L"";
    buffer[1023] = L'\0';
    std::wstring s(buffer);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == L' ' || s[start] == L'\t' || s[start] == L'\r' || s[start] == L'\n')) {
        ++start;
    }
    if (start > 0) s.erase(0, start);
    return s;
}

std::wstring GetClassName(HWND hwnd) {
    if (!IsWindow(hwnd)) return L"";
    wchar_t buffer[256] = {};
    const int len = GetClassNameW(hwnd, buffer, 256);
    if (len <= 0) return L"";
    return std::wstring(buffer, static_cast<size_t>(len));
}

bool IsWindowCloaked(HWND hwnd, bool* cloaked) {
    if (cloaked) *cloaked = false;
    if (!IsWindow(hwnd)) return false;
    DWORD value = 0;
    const HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &value, sizeof(value));
    if (SUCCEEDED(hr)) {
        if (cloaked) *cloaked = (value != 0);
        return true;
    }
    return false;
}

std::wstring Win32ErrorText(DWORD err) {
    if (err == 0) return L"未知错误";
    LPWSTR buffer = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::wstring message;
    if (len > 0 && buffer) {
        message.assign(buffer, len);
        LocalFree(buffer);
    }
    while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' ')) {
        message.pop_back();
    }
    if (message.empty()) {
        message = L"错误码 " + std::to_wstring(err);
    } else {
        message += L" (错误码 " + std::to_wstring(err) + L")";
    }
    return message;
}

std::wstring MakeWindowIdentityKey(const std::wstring& processPath,
                                   const std::wstring& processName,
                                   const std::wstring& className,
                                   const std::wstring& title) {
    std::wstring process = ToLower(processPath.empty() ? processName : processPath);
    return process + L"|" + ToLower(className) + L"|" + ToLower(title);
}

bool SetRunAtStartup(bool enable) {
    constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr wchar_t kValueName[] = L"WindowOpacity";

    HKEY key = nullptr;
    LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
    if (result != ERROR_SUCCESS) {
        if (!enable) return true; // Nothing to delete.
        result = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                                 KEY_SET_VALUE, nullptr, &key, nullptr);
        if (result != ERROR_SUCCESS) return false;
    }

    bool ok = true;
    if (enable) {
        wchar_t exePath[MAX_PATH * 4] = {};
        const DWORD len = GetModuleFileNameW(nullptr, exePath,
                                             static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
        if (len == 0 || len >= sizeof(exePath) / sizeof(exePath[0])) {
            RegCloseKey(key);
            return false;
        }
        std::wstring command = L"\"";
        command.append(exePath, len);
        command += L"\"";
        const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
        ok = RegSetValueExW(key, kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(command.c_str()), bytes) == ERROR_SUCCESS;
    } else {
        result = RegDeleteValueW(key, kValueName);
        ok = (result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok;
}

std::wstring GetFileDescription(const std::wstring& path) {
    if (path.empty()) return L"";
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (size == 0) return L"";
    std::vector<BYTE> data(size, 0);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return L"";

    struct LangAndCodePage {
        WORD language;
        WORD codePage;
    };
    LangAndCodePage* translate = nullptr;
    UINT translateSize = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<LPVOID*>(&translate), &translateSize) ||
        !translate || translateSize < sizeof(LangAndCodePage)) {
        return L"";
    }

    wchar_t subBlock[128] = {};
    swprintf_s(subBlock, L"\\StringFileInfo\\%04x%04x\\FileDescription",
               translate[0].language, translate[0].codePage);
    wchar_t* description = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), subBlock,
                        reinterpret_cast<LPVOID*>(&description), &length) ||
        !description || length == 0) {
        return L"";
    }
    return std::wstring(description, length > 0 ? length - 1 : 0);
}

} // namespace utils
