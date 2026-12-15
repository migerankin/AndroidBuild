#include <windows.h>
#include <commctrl.h>
#include <objbase.h>

#include "ConfigManager.h"
#include "MainWindow.h"
#include "OpacityController.h"
#include "WindowStateManager.h"

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, PWSTR /*lpCmdLine*/, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInitialized = SUCCEEDED(comHr);

    int exitCode = 1;
    {
        ConfigManager config;
        config.Load();

        WindowStateManager state;
        OpacityController controller(config, state);
        MainWindow window(config, state, controller);
        if (window.Create(hInstance, nCmdShow)) {
            MSG msg{};
            exitCode = 0;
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
        }
    }

    if (comInitialized) CoUninitialize();
    return exitCode;
}
