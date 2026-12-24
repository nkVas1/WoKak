#include "platform/OverlayWindow.hpp"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>

#ifndef DWMWA_TRANSITIONS_FORCEDISABLED
#define DWMWA_TRANSITIONS_FORCEDISABLED 3
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMSBT_TRANSIENTWINDOW
#define DWMSBT_TRANSIENTWINDOW 3
#endif

namespace wkak {

namespace {

constexpr wchar_t kOverlayClassName[] = L"WoKakOverlayClass";
constexpr UINT_PTR kAnimTimerId = 1;
constexpr float kDefaultWidthDip = 680.0f;
constexpr float kDefaultHeightDip = 440.0f;
constexpr float kMinWidthDip = 360.0f;
constexpr float kMinHeightDip = 260.0f;
constexpr float kEraseRadiusDip = 14.0f;

constexpr ColorRGBA kPalette[4] = {
    ColorRGBA::FromHex(0x38BDF8),  // 1: Electric Cyan
    ColorRGBA::FromHex(0xF1F5F9),  // 2: Crisp Snow
    ColorRGBA::FromHex(0xFB7185),  // 3: Sunset Coral
    ColorRGBA::FromHex(0xA3E635),  // 4: Acid Lime
};

}  // namespace

bool OverlayWindow::Create(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &OverlayWindow::StaticWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kOverlayClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    const DWORD style = WS_POPUP;

    m_hwnd = CreateWindowExW(exStyle, kOverlayClassName, L"WoKak", style, 100, 100,
                             static_cast<int>(kDefaultWidthDip), static_cast<int>(kDefaultHeightDip), nullptr,
                             nullptr, hInstance, this);
    if (!m_hwnd) {
        return false;
    }

    m_dpi = static_cast<float>(GetDpiForWindow(m_hwnd));
    SetWindowPos(m_hwnd, nullptr, 100, 100, static_cast<int>(kDefaultWidthDip * DpiScale()),
                 static_cast<int>(kDefaultHeightDip * DpiScale()), SWP_NOZORDER | SWP_NOACTIVATE);

    ApplyWindows11DwmAttributes();

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const uint32_t wPx = static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left));
    const uint32_t hPx = static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top));

    if (!m_gfx.Initialize(m_hwnd, wPx, hPx, m_dpi)) {
        Destroy();
        return false;
    }
    if (!m_renderer.Initialize(m_gfx)) {
        Destroy();
        return false;
    }

    m_scaleSpring = {1.0f, 0.0f, 1.0f, 440.0f, 27.0f};
    m_offsetYSpring = {0.0f, 0.0f, 0.0f, 460.0f, 29.0f};
    m_alphaSpring = {1.0f, 0.0f, 1.0f, 380.0f, 32.0f};
    m_orbEnergySpring = {0.0f, 0.0f, 0.0f, 180.0f, 16.0f};
    m_startClock = std::chrono::steady_clock::now();

    return true;
}

void OverlayWindow::Destroy() noexcept {
    if (m_hwnd) {
        KillTimer(m_hwnd, kAnimTimerId);
    }
    m_renderer.Shutdown();
    m_gfx.Shutdown();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_visible = false;
}

void OverlayWindow::ApplyWindows11DwmAttributes() {
    const BOOL darkMode = TRUE;
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

    const BOOL disableTransitions = TRUE;
    DwmSetWindowAttribute(m_hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disableTransitions,
                          sizeof(disableTransitions));

    const DWORD cornerPref = DWMWCP_ROUND;
    DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    const DWORD backdrop = DWMSBT_TRANSIENTWINDOW;
    DwmSetWindowAttribute(m_hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));

    const COLORREF borderColor = RGB(52, 58, 76);
    DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

    const MARGINS margins = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);
}

bool OverlayWindow::IsVisible() const noexcept {
    return m_visible && m_hwnd != nullptr && IsWindowVisible(m_hwnd);
}

void OverlayWindow::ToggleAtCursor() {
    if (IsVisible()) {
        Hide();
    } else {
        ShowAtCursor();
    }
}

void OverlayWindow::ShowAtCursor() {
    if (!m_hwnd) {
        return;
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR mon = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    RECT currentRc{};
    GetWindowRect(m_hwnd, &currentRc);
    const int winW = currentRc.right - currentRc.left;
    const int winH = currentRc.bottom - currentRc.top;

    constexpr int kMargin = 20;
    const int minX = mi.rcWork.left + kMargin;
    const int maxX = std::max(minX, static_cast<int>(mi.rcWork.right) - winW - kMargin);
    const int minY = mi.rcWork.top + kMargin;
    const int maxY = std::max(minY, static_cast<int>(mi.rcWork.bottom) - winH - kMargin);

    const int x = std::clamp(static_cast<int>(cursor.x) - winW / 2, minX, maxX);
    const int y = std::clamp(static_cast<int>(cursor.y) - winH / 3, minY, maxY);

    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, winW, winH, SWP_NOACTIVATE);

    m_scaleSpring.Snap(0.94f);
    m_scaleSpring.SetTarget(1.0f);
    m_offsetYSpring.Snap(14.0f);
    m_offsetYSpring.SetTarget(0.0f);
    m_alphaSpring.Snap(0.0f);
    m_alphaSpring.SetTarget(1.0f);
    PulseOrb(1.1f);

    m_lastTick = std::chrono::steady_clock::now();
    RenderFrame();

    m_visible = true;
    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_hwnd);
    SetTimer(m_hwnd, kAnimTimerId, 16, nullptr);
}

void OverlayWindow::Hide() {
    if (!m_hwnd) {
        return;
    }
    KillTimer(m_hwnd, kAnimTimerId);
    if (m_isDrawing) {
        m_doc.EndStroke();
        m_isDrawing = false;
    }
    if (m_isErasing) {
        m_doc.EndEraseSession();
        m_isErasing = false;
    }
    if (GetCapture() == m_hwnd) {
        ReleaseCapture();
    }
    m_activePenId = 0;
    m_visible = false;
    m_cursorInside = false;
    m_hoverClose = false;
    m_hoverClear = false;
    ShowWindow(m_hwnd, SW_HIDE);
}

void OverlayWindow::PulseOrb(float strength) noexcept {
    m_orbEnergySpring.value = std::max(m_orbEnergySpring.value, strength);
    m_orbEnergySpring.SetTarget(0.0f);
}

LRESULT CALLBACK OverlayWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->WndProc(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(m_hwnd, &ps);
            RenderFrame();
            EndPaint(m_hwnd, &ps);
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                const uint32_t w = LOWORD(lParam);
                const uint32_t h = HIWORD(lParam);
                if (w > 0 && h > 0) {
                    m_gfx.Resize(w, h, m_dpi);
                    RenderFrame();
                }
            }
            return 0;

        case WM_DPICHANGED: {
            m_dpi = static_cast<float>(HIWORD(wParam));
            const auto* prc = reinterpret_cast<const RECT*>(lParam);
            if (prc) {
                SetWindowPos(m_hwnd, nullptr, prc->left, prc->top, prc->right - prc->left,
                             prc->bottom - prc->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = static_cast<LONG>(kMinWidthDip * DpiScale());
            mmi->ptMinTrackSize.y = static_cast<LONG>(kMinHeightDip * DpiScale());
            return 0;
        }

        case WM_NCHITTEST:
            return HandleNcHitTest(lParam);

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                if (m_hoverClose || m_hoverClear || m_cursorPos.y <= CanvasLayout::kHeaderHeight) {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                }
                return TRUE;
            }
            break;

        // Native stylus/pen pressure (Surface Pen, Wacom, XP-Pen, etc.)
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
            if (HandlePenPointerMessage(msg, wParam)) {
                return 0;
            }
            break;

        case WM_MOUSEMOVE:
            if (m_activePenId != 0) {
                return 0;
            }
            UpdatePointerPosition(lParam);
            if (m_isDrawing) {
                m_doc.AppendStrokePoint(m_cursorPos, 1.0f, CurrentTimeSec());
            } else if (m_isErasing) {
                m_doc.EraseNear(m_cursorPos, kEraseRadiusDip);
            }
            RenderFrame();
            return 0;

        case WM_MOUSELEAVE:
            m_trackingLeave = false;
            m_cursorInside = false;
            m_hoverClose = false;
            m_hoverClear = false;
            RenderFrame();
            return 0;

        case WM_LBUTTONDOWN: {
            if (m_activePenId != 0) {
                return 0;
            }
            UpdatePointerPosition(lParam);
            if (m_hoverClose) {
                Hide();
                return 0;
            }
            if (m_hoverClear) {
                if (m_doc.Clear()) {
                    PulseOrb(1.8f);
                }
                RenderFrame();
                return 0;
            }
            if (m_cursorPos.y > CanvasLayout::kHeaderHeight && !m_isErasing) {
                SetCapture(m_hwnd);
                m_isDrawing = true;
                m_doc.BeginStroke(m_cursorPos, 1.0f, CurrentTimeSec(), m_activeColor, m_activeWidth,
                                  m_activeTool, false);
                RenderFrame();
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (m_activePenId != 0) {
                return 0;
            }
            if (m_isDrawing) {
                m_doc.EndStroke();
                m_isDrawing = false;
                if (GetCapture() == m_hwnd) {
                    ReleaseCapture();
                }
                RenderFrame();
            }
            return 0;

        case WM_RBUTTONDOWN:
            UpdatePointerPosition(lParam);
            if (m_cursorPos.y > CanvasLayout::kHeaderHeight && !m_isDrawing) {
                SetCapture(m_hwnd);
                m_isErasing = true;
                m_doc.BeginEraseSession();
                m_doc.EraseNear(m_cursorPos, kEraseRadiusDip);
                RenderFrame();
            }
            return 0;

        case WM_RBUTTONUP:
            if (m_isErasing) {
                m_doc.EndEraseSession();
                m_isErasing = false;
                if (GetCapture() == m_hwnd) {
                    ReleaseCapture();
                }
                RenderFrame();
            }
            return 0;

        case WM_MOUSEWHEEL: {
            const short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            const float step = (delta > 0) ? 0.8f : -0.8f;
            m_activeWidth = Clamp(m_activeWidth + step, 1.5f, 18.0f);
            PulseOrb(0.35f);
            RenderFrame();
            return 0;
        }

        case WM_KEYDOWN:
            HandleKeyDown(wParam);
            return 0;

        case WM_TIMER:
            if (wParam == kAnimTimerId) {
                HandleTick();
                return 0;
            }
            break;

        case WM_CLOSE:
            Hide();
            return 0;

        case WM_CAPTURECHANGED:
        case WM_POINTERCAPTURECHANGED:
            if (m_isDrawing) {
                m_doc.EndStroke();
                m_isDrawing = false;
            }
            if (m_isErasing) {
                m_doc.EndEraseSession();
                m_isErasing = false;
            }
            m_activePenId = 0;
            return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

bool OverlayWindow::HandlePenPointerMessage(UINT msg, WPARAM wParam) {
    const UINT32 pointerId = GET_POINTERID_WPARAM(wParam);
    POINTER_INPUT_TYPE type = PT_POINTER;
    if (!GetPointerType(pointerId, &type) || type != PT_PEN) {
        return false;  // Let mouse/touch flow through normal Win32 handlers.
    }

    POINTER_PEN_INFO penInfo{};
    if (!GetPointerPenInfo(pointerId, &penInfo)) {
        return false;
    }

    m_cursorInside = true;
    m_cursorPos = ScreenPxToDip(penInfo.pointerInfo.ptPixelLocation);
    const CanvasLayout layout = CanvasLayout::Compute(m_gfx.LogicalWidth(), m_gfx.LogicalHeight());
    m_hoverClose = layout.closeBtn.Contains(m_cursorPos);
    m_hoverClear = layout.clearBtn.Contains(m_cursorPos);

    const float pressure = Clamp(static_cast<float>(penInfo.pressure) / 1024.0f, 0.08f, 1.0f);
    const bool penEraser = ((penInfo.penFlags & (PEN_FLAG_ERASER | PEN_FLAG_INVERTED)) != 0);

    if (msg == WM_POINTERDOWN) {
        if (m_hoverClose) {
            Hide();
            return true;
        }
        if (m_hoverClear) {
            if (m_doc.Clear()) {
                PulseOrb(1.8f);
            }
            RenderFrame();
            return true;
        }
        if (m_cursorPos.y > CanvasLayout::kHeaderHeight) {
            m_activePenId = pointerId;
            if (penEraser) {
                m_isErasing = true;
                m_doc.BeginEraseSession();
                m_doc.EraseNear(m_cursorPos, kEraseRadiusDip);
            } else {
                m_isDrawing = true;
                m_doc.BeginStroke(m_cursorPos, pressure, CurrentTimeSec(), m_activeColor, m_activeWidth,
                                  m_activeTool, true);
            }
            RenderFrame();
            return true;
        }
        return false;
    }

    if (msg == WM_POINTERUPDATE) {
        if (m_activePenId == pointerId) {
            if (m_isDrawing) {
                m_doc.AppendStrokePoint(m_cursorPos, pressure, CurrentTimeSec());
            } else if (m_isErasing) {
                m_doc.EraseNear(m_cursorPos, kEraseRadiusDip);
            }
        }
        RenderFrame();
        return true;
    }

    if (msg == WM_POINTERUP && m_activePenId == pointerId) {
        if (m_isDrawing) {
            m_doc.EndStroke();
            m_isDrawing = false;
        }
        if (m_isErasing) {
            m_doc.EndEraseSession();
            m_isErasing = false;
        }
        m_activePenId = 0;
        RenderFrame();
        return true;
    }

    return false;
}

LRESULT OverlayWindow::HandleNcHitTest(LPARAM lParam) const {
    POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ScreenToClient(m_hwnd, &pt);

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    const int border = static_cast<int>(6.0f * DpiScale());

    const bool left = pt.x < border;
    const bool right = pt.x >= w - border;
    const bool top = pt.y < border;
    const bool bottom = pt.y >= h - border;

    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;

    const Vec2 dip{static_cast<float>(pt.x) / DpiScale(), static_cast<float>(pt.y) / DpiScale()};
    const CanvasLayout layout = CanvasLayout::Compute(m_gfx.LogicalWidth(), m_gfx.LogicalHeight());
    if (layout.closeBtn.Contains(dip) || layout.clearBtn.Contains(dip)) {
        return HTCLIENT;
    }
    if (dip.y <= CanvasLayout::kHeaderHeight) {
        return HTCAPTION;
    }
    return HTCLIENT;
}

void OverlayWindow::HandleKeyDown(WPARAM vk) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    if (vk == VK_ESCAPE) {
        Hide();
        return;
    }
    if (ctrl && vk == 'Z') {
        const bool ok = shift ? m_doc.Redo() : m_doc.Undo();
        if (ok) {
            PulseOrb(1.1f);
        }
        RenderFrame();
        return;
    }
    if (ctrl && vk == 'Y') {
        if (m_doc.Redo()) {
            PulseOrb(1.1f);
        }
        RenderFrame();
        return;
    }
    if (ctrl && vk == VK_DELETE) {
        if (m_doc.Clear()) {
            PulseOrb(1.8f);
        }
        RenderFrame();
        return;
    }
    if (vk == 'H') {
        m_activeTool = (m_activeTool == ToolType::Highlighter) ? ToolType::Ink : ToolType::Highlighter;
        PulseOrb(0.85f);
        RenderFrame();
        return;
    }
    if (vk >= '1' && vk <= '4') {
        m_activeColor = kPalette[vk - '1'];
        PulseOrb(0.95f);
        RenderFrame();
        return;
    }
    if (vk == VK_OEM_4) {  // '['
        m_activeWidth = Clamp(m_activeWidth - 1.0f, 1.5f, 18.0f);
        PulseOrb(0.35f);
        RenderFrame();
        return;
    }
    if (vk == VK_OEM_6) {  // ']'
        m_activeWidth = Clamp(m_activeWidth + 1.0f, 1.5f, 18.0f);
        PulseOrb(0.35f);
        RenderFrame();
        return;
    }
}

void OverlayWindow::UpdatePointerPosition(LPARAM lParam) {
    if (!m_trackingLeave) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = m_hwnd;
        TrackMouseEvent(&tme);
        m_trackingLeave = true;
    }
    m_cursorInside = true;
    m_cursorPos = ClientPxToDip(lParam);

    const CanvasLayout layout = CanvasLayout::Compute(m_gfx.LogicalWidth(), m_gfx.LogicalHeight());
    m_hoverClose = layout.closeBtn.Contains(m_cursorPos);
    m_hoverClear = layout.clearBtn.Contains(m_cursorPos);
}

void OverlayWindow::HandleTick() {
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - m_lastTick).count();
    m_lastTick = now;
    dt = Clamp(dt, 0.001f, 0.05f);

    m_elapsedTime += dt;
    m_scaleSpring.Step(dt);
    m_offsetYSpring.Step(dt);
    m_alphaSpring.Step(dt);
    m_orbEnergySpring.Step(dt);

    RenderFrame();
}

void OverlayWindow::RenderFrame() {
    if (!m_hwnd) {
        return;
    }
    RenderState state{};
    state.document = &m_doc;
    state.activeColor = m_activeColor;
    state.activeTool = m_activeTool;
    state.activeWidth = m_activeWidth;
    state.cursorPos = m_cursorPos;
    state.cursorInside = m_cursorInside;
    state.hoverClose = m_hoverClose;
    state.hoverClear = m_hoverClear;
    state.isDrawing = m_isDrawing;
    state.isErasing = m_isErasing;
    state.orbEnergy = std::max(0.0f, m_orbEnergySpring.value);
    state.entranceAlpha = m_alphaSpring.value;
    state.entranceScale = m_scaleSpring.value;
    state.entranceOffsetY = m_offsetYSpring.value;
    state.elapsedTime = m_elapsedTime;

    m_renderer.Render(m_gfx, state);
}

float OverlayWindow::CurrentTimeSec() const noexcept {
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - m_startClock).count();
}

Vec2 OverlayWindow::ClientPxToDip(LPARAM lParam) const noexcept {
    const float inv = 1.0f / DpiScale();
    return {static_cast<float>(GET_X_LPARAM(lParam)) * inv, static_cast<float>(GET_Y_LPARAM(lParam)) * inv};
}

Vec2 OverlayWindow::ScreenPxToDip(POINT pt) const noexcept {
    ScreenToClient(m_hwnd, &pt);
    const float inv = 1.0f / DpiScale();
    return {static_cast<float>(pt.x) * inv, static_cast<float>(pt.y) * inv};
}

}  // namespace wkak