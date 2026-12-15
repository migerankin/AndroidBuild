#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "Controls/WindowRow.h"
#include "WindowEnumerator.h"
#include "WindowStateManager.h"

class WindowListView : public RowListener {
public:
    WindowListView() = default;
    ~WindowListView() override;

    WindowListView(const WindowListView&) = delete;
    WindowListView& operator=(const WindowListView&) = delete;

    bool Create(HWND parent, RowListener* listener, int dpi,
                HFONT rowTitleFont, HFONT rowMetaFont, HFONT buttonFont);
    void Destroy();

    static void RegisterClass(HINSTANCE instance);
    static const wchar_t* ClassName();

    HWND Hwnd() const { return hwnd_; }
    void SetListener(RowListener* listener) { listener_ = listener; }
    void SetFonts(int dpi, HFONT rowTitleFont, HFONT rowMetaFont, HFONT buttonFont);

    void ApplyScan(const std::vector<ScannedWindow>& scanned,
                   WindowStateManager& manager, bool selfElevated);
    void SetFilter(const std::wstring& filter);
    void Layout();

    std::vector<std::unique_ptr<WindowRow>>& Rows() { return rows_; }
    size_t VisibleCount() const;
    bool IsDraggingSlider() const;

    void OnRowOpacityChanged(WindowRow* row, int percent) override;
    void OnRowRestoreRequested(WindowRow* row) override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void Paint(HWND hwnd);
    void UpdateScrollInfo();
    void HandleScroll(int scrollCode, HWND scrollBar);
    bool MatchesFilter(const RowData& data) const;
    int RowHeight() const;
    int PadTop() const;
    int PadBottom() const;
    int ContentHeight(int visibleCount) const;
    int MaxScroll(int clientHeight, int visibleCount) const;

    static RowData BuildNewRowData(const ScannedWindow& s, WindowStateManager& manager, bool selfElevated);
    static bool RowsSameInstance(const RowData& row, const ScannedWindow& s);
    static bool UpdateRowFromScan(WindowRow* row, const ScannedWindow& s,
                                  WindowStateManager& manager, bool selfElevated);

    HWND hwnd_ = nullptr;
    RowListener* listener_ = nullptr;
    int dpi_ = 96;
    HFONT rowTitleFont_ = nullptr;
    HFONT rowMetaFont_ = nullptr;
    HFONT buttonFont_ = nullptr;
    std::vector<std::unique_ptr<WindowRow>> rows_;
    int scrollY_ = 0;
    std::wstring filter_;
};
