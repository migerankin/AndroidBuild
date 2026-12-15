#pragma once

#include <windows.h>
#include <string>

enum class ButtonStyle {
    Secondary,
    Primary,
    Danger
};

class FlatButton {
public:
    FlatButton() = default;
    ~FlatButton();

    FlatButton(const FlatButton&) = delete;
    FlatButton& operator=(const FlatButton&) = delete;

    bool Create(HWND parent, int controlId, const std::wstring& text, ButtonStyle style, int dpi);
    void Destroy();

    HWND Hwnd() const { return hwnd_; }
    void SetText(const std::wstring& text);
    void SetStyle(ButtonStyle style);
    void SetEnabled(bool enabled);
    void SetFont(HFONT font);
    void SetBackground(COLORREF color);
    void SetDpi(int dpi);
    void Move(int x, int y, int w, int h);

    static void RegisterClass(HINSTANCE instance);
    static const wchar_t* ClassName();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void Paint(HWND hwnd);
    void NotifyParent();
    int Scale(int value) const;

    HWND hwnd_ = nullptr;
    ButtonStyle style_ = ButtonStyle::Secondary;
    int dpi_ = 96;
    bool hover_ = false;
    bool pressed_ = false;
    bool tracked_ = false;
    bool enabled_ = true;
    HFONT font_ = nullptr;
    COLORREF bgColor_ = RGB(15, 17, 23);
};
