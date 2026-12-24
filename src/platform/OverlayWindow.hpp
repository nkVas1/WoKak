#pragma once

#include "core/Document.hpp"
#include "core/Math.hpp"
#include "render/CanvasRenderer.hpp"
#include "render/GraphicsDevice.hpp"

#include <windows.h>

#include <chrono>

namespace wkak {

class OverlayWindow {
public:
    bool Create(HINSTANCE hInstance);
    void Destroy() noexcept;

    void ToggleAtCursor();
    void ShowAtCursor();
    void Hide();

    [[nodiscard]] bool IsVisible() const noexcept;
    [[nodiscard]] HWND Handle() const noexcept { return m_hwnd; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void ApplyWindows11DwmAttributes();
    LRESULT HandleNcHitTest(LPARAM lParam) const;
    void HandleKeyDown(WPARAM vk);
    bool HandlePenPointerMessage(UINT msg, WPARAM wParam);
    void PulseOrb(float strength) noexcept;
    void UpdatePointerPosition(LPARAM lParam);
    void HandleTick();
    void RenderFrame();

    [[nodiscard]] Vec2 ClientPxToDip(LPARAM lParam) const noexcept;
    [[nodiscard]] Vec2 ScreenPxToDip(POINT pt) const noexcept;
    [[nodiscard]] float DpiScale() const noexcept { return m_dpi / 96.0f; }
    [[nodiscard]] float CurrentTimeSec() const noexcept;

    HWND m_hwnd = nullptr;
    float m_dpi = 96.0f;
    bool m_visible = false;

    GraphicsDevice m_gfx;
    CanvasRenderer m_renderer;
    CardDocument m_doc;

    ColorRGBA m_activeColor = ColorRGBA::FromHex(0x38BDF8);
    ToolType m_activeTool = ToolType::Ink;
    float m_activeWidth = 3.2f;

    Vec2 m_cursorPos{-100.0f, -100.0f};
    bool m_cursorInside = false;
    bool m_hoverClose = false;
    bool m_hoverClear = false;
    bool m_isDrawing = false;
    bool m_isErasing = false;
    bool m_trackingLeave = false;
    UINT32 m_activePenId = 0;

    Spring1D m_scaleSpring;
    Spring1D m_offsetYSpring;
    Spring1D m_alphaSpring;
    Spring1D m_orbEnergySpring;
    std::chrono::steady_clock::time_point m_startClock{};
    std::chrono::steady_clock::time_point m_lastTick{};
    float m_elapsedTime = 0.0f;
};

}  // namespace wkak