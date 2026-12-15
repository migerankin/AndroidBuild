#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

namespace utils {

std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring ToLower(std::wstring s);
bool ContainsIgnoreCase(const std::wstring& haystack, const std::wstring& needleLower);

std::wstring FileNameFromPath(const std::wstring& path);
std::wstring GetProcessPath(DWORD pid);
std::wstring GetProcessName(DWORD pid);
uint64_t GetProcessStartTime(DWORD pid);

bool IsProcessElevated(DWORD pid);
bool IsCurrentProcessElevated();

std::wstring GetWindowTitle(HWND hwnd);
std::wstring GetClassName(HWND hwnd);
bool IsWindowCloaked(HWND hwnd, bool* cloaked);

std::wstring Win32ErrorText(DWORD err);
std::wstring MakeWindowIdentityKey(const std::wstring& processPath,
                                   const std::wstring& processName,
                                   const std::wstring& className,
                                   const std::wstring& title);

// HKCU\Software\Microsoft\Windows\CurrentVersion\Run
bool SetRunAtStartup(bool enable);

// FileDescription from version info, e.g. "Notepad" / "Google Chrome".
std::wstring GetFileDescription(const std::wstring& path);

} // namespace utils
