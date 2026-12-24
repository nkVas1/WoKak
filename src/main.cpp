#include "platform/App.hpp"

#include <objbase.h>
#include <windows.h>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR /*lpCmdLine*/, int /*nShowCmd*/) {
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(comHr)) {
        return 1;
    }

    int exitCode = 0;
    {
        wkak::App app;
        if (app.Initialize(hInstance)) {
            exitCode = app.Run();
            app.Shutdown();
        }
    }

    CoUninitialize();
    return exitCode;
}