#include "platform/App.hpp"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wkak {

namespace {

constexpr wchar_t kMutexName[] = L"Local\\WoKak_SingleInstance_Mutex";
constexpr wchar_t kMsgClassName[] = L"WoKakMessageClass";
constexpr wchar_t kWakeMsgName[] = L"WoKak_WakeOverlay_Msg";

constexpr int kHotkeyToggleId = 1001;
constexpr UINT kTrayIconId = 2001;
constexpr UINT WM_WKAK_TRAY = WM_APP + 101;

constexpr UINT_PTR kMenuToggle = 3001;
constexpr UINT_PTR kMenuExit = 3002;

}  // namespace

bool App::Initialize(HINSTANCE hInstance) {
    m_wakeMsg = RegisterWindowMessageW(kWakeMsgName);
    m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    // Enforce single running instance; wake existing overlay if relaunched.
    m_instanceMutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (!m_instanceMutex) {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowExW(HWND_MESSAGE, nullptr, kMsgClassName, nullptr)) {
            PostMessageW(existing, m_wakeMsg, 0, 0);
        }
        CloseHandle(m_instanceMutex);
        m_instanceMutex = nullptr;
        return false;
    }

    if (!CreateMessageWindow(hInstance)) {
        Shutdown();
        return false;
    }

    if (!m_overlay.Create(hInstance)) {
        MessageBoxW(nullptr, L"Failed to initialize WoKak Direct3D11/DirectComposition surface.", L"WoKak",
                    MB_ICONERROR | MB_OK);
        Shutdown();
        return false;
    }

    m_hotkeyRegistered =
        RegisterHotKey(m_msgHwnd, kHotkeyToggleId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE) != FALSE;

    RegisterTrayIcon();

    if (!m_hotkeyRegistered && m_trayAdded) {
        NOTIFYICONDATAW tip{};
        tip.cbSize = sizeof(tip);
        tip.hWnd = m_msgHwnd;
        tip.uID = kTrayIconId;
        tip.uFlags = NIF_INFO;
        tip.dwInfoFlags = NIIF_WARNING;
        wcscpy_s(tip.szInfoTitle, L"WoKak");
        wcscpy_s(tip.szInfo, L"Ctrl+Alt+Space is used by another app. Click the tray icon to open WoKak.");
        Shell_NotifyIconW(NIM_MODIFY, &tip);
    }

    // Pop the card once on first launch so the user sees instant visual confirmation.
    m_overlay.ShowAtCursor();
    return true;
}

int App::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void App::Shutdown() noexcept {
    m_overlay.Destroy();
    RemoveTrayIcon();
    if (m_hotkeyRegistered && m_msgHwnd) {
        UnregisterHotKey(m_msgHwnd, kHotkeyToggleId);
        m_hotkeyRegistered = false;
    }
    if (m_msgHwnd) {
        DestroyWindow(m_msgHwnd);
        m_msgHwnd = nullptr;
    }
    if (m_trayIcon) {
        DestroyIcon(m_trayIcon);
        m_trayIcon = nullptr;
    }
    if (m_instanceMutex) {
        CloseHandle(m_instanceMutex);
        m_instanceMutex = nullptr;
    }
}

bool App::CreateMessageWindow(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::StaticMsgWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kMsgClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    m_msgHwnd = CreateWindowExW(0, kMsgClassName, L"WoKakMsg", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                hInstance, this);
    return m_msgHwnd != nullptr;
}

bool App::RegisterTrayIcon() {
    if (!m_trayIcon) {
        m_trayIcon = CreateOrbTrayIcon();
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_msgHwnd;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_WKAK_TRAY;
    nid.hIcon = m_trayIcon ? m_trayIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"WoKak  (Ctrl+Alt+Space)");
    m_trayAdded = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    return m_trayAdded;
}

void App::RemoveTrayIcon() noexcept {
    if (!m_trayAdded || !m_msgHwnd) {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_msgHwnd;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    m_trayAdded = false;
}

HICON App::CreateOrbTrayIcon() const {
    constexpr int kSize = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize;  // top-down DIB
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP colorBmp = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits,
                                        nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!colorBmp || !bits) {
        if (colorBmp) DeleteObject(colorBmp);
        return nullptr;
    }

    auto* px = static_cast<uint32_t*>(bits);
    const float c = (kSize - 1) * 0.5f;
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const float dx = x - c;
            const float dy = y - c;
            const float dist = std::sqrt(dx * dx + dy * dy) / c;
            if (dist > 1.0f) {
                px[y * kSize + x] = 0x00000000u;
                continue;
            }
            // Anti-aliased electric-cyan orb with subtle specular catchlight.
            const float edgeA = std::clamp((1.0f - dist) * 6.0f, 0.0f, 1.0f);
            const float specDx = (x - 11.5f) / 7.0f;
            const float specDy = (y - 10.5f) / 7.0f;
            const float spec = std::clamp(1.0f - std::sqrt(specDx * specDx + specDy * specDy), 0.0f, 1.0f);
            const float core = std::clamp(1.0f - dist * 0.72f, 0.0f, 1.0f);

            const float r = std::clamp(0.14f + 0.14f * core + 0.72f * spec * spec, 0.0f, 1.0f);
            const float g = std::clamp(0.56f + 0.24f * core + 0.45f * spec * spec, 0.0f, 1.0f);
            const float b = std::clamp(0.86f + 0.12f * core + 0.14f * spec * spec, 0.0f, 1.0f);

            const uint32_t A = static_cast<uint32_t>(edgeA * 255.0f);
            const uint32_t R = static_cast<uint32_t>(r * 255.0f);
            const uint32_t G = static_cast<uint32_t>(g * 255.0f);
            const uint32_t B = static_cast<uint32_t>(b * 255.0f);
            px[y * kSize + x] = (A << 24) | (R << 16) | (G << 8) | B;
        }
    }

    HBITMAP maskBmp = CreateBitmap(kSize, kSize, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(colorBmp);
    if (maskBmp) DeleteObject(maskBmp);
    return icon;
}

void App::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    const wchar_t* toggleLabel =
        m_overlay.IsVisible() ? L"Hide WoKak\tCtrl+Alt+Space" : L"Open WoKak\tCtrl+Alt+Space";
    AppendMenuW(menu, MF_STRING, kMenuToggle, toggleLabel);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    POINT pt{};
    GetCursorPos(&pt);

    // Classic Win32 fix so clicking outside dismisses the tray popup menu properly.
    SetForegroundWindow(m_msgHwnd);
    const UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y,
                                      m_msgHwnd, nullptr);
    PostMessageW(m_msgHwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd == kMenuToggle) {
        m_overlay.ToggleAtCursor();
    } else if (cmd == kMenuExit) {
        PostQuitMessage(0);
    }
}

LRESULT CALLBACK App::StaticMsgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    App* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<App*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_msgHwnd = hwnd;
    } else {
        self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->MsgWndProc(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT App::MsgWndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == m_taskbarCreatedMsg && m_taskbarCreatedMsg != 0) {
        m_trayAdded = false;
        RegisterTrayIcon();
        return 0;
    }
    if (msg == m_wakeMsg && m_wakeMsg != 0) {
        m_overlay.ShowAtCursor();
        return 0;
    }

    switch (msg) {
        case WM_HOTKEY:
            if (wParam == kHotkeyToggleId) {
                m_overlay.ToggleAtCursor();
                return 0;
            }
            break;

        case WM_WKAK_TRAY:
            if (lParam == WM_LBUTTONUP) {
                m_overlay.ToggleAtCursor();
                return 0;
            }
            if (lParam == WM_RBUTTONUP) {
                ShowTrayMenu();
                return 0;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(m_msgHwnd, msg, wParam, lParam);
}

}  // namespace wkak