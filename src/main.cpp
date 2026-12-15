#include <windows.h>
#include <commctrl.h>

#include "ConfigManager.h"
#include "MainWindow.h"
#include "WindowStateManager.h"

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, PWSTR /*lpCmdLine*/, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    ConfigManager config;
    config.Load();

    WindowStateManager state;
    MainWindow window(config, state);
    if (!window.Create(hInstance, nCmdShow)) {
        return 1;
    }

    MSG msg{};
    int exitCode = 0;
    for (;;) {
        const BOOL result = GetMessageW(&msg, nullptr, 0, 0);
        if (result == 0) {
            exitCode = static_cast<int>(msg.wParam);
            break;
        }
        if (result < 0) {
            exitCode = 1;
            break;
        }
        if (window.PreTranslate(msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return exitCode;
}
