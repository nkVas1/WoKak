#pragma once

#include "platform/OverlayWindow.hpp"

#include <windows.h>

namespace wkak {

class App {
public:
    bool Initialize(HINSTANCE hInstance);
    int Run();
    void Shutdown() noexcept;

private:
    static LRESULT CALLBACK StaticMsgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT MsgWndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateMessageWindow(HINSTANCE hInstance);
    bool RegisterTrayIcon();
    void RemoveTrayIcon() noexcept;
    void ShowTrayMenu();
    HICON CreateOrbTrayIcon() const;

    HWND m_msgHwnd = nullptr;
    HANDLE m_instanceMutex = nullptr;
    HICON m_trayIcon = nullptr;
    UINT m_taskbarCreatedMsg = 0;
    UINT m_wakeMsg = 0;
    bool m_hotkeyRegistered = false;
    bool m_trayAdded = false;

    OverlayWindow m_overlay;
};

}  // namespace wkak