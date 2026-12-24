#pragma once

#include "core/Document.hpp"
#include "core/Math.hpp"
#include "platform/ComPtr.hpp"
#include "render/GraphicsDevice.hpp"

namespace wkak {

struct CanvasLayout {
    static constexpr float kHeaderHeight = 38.0f;
    static constexpr float kButtonSize = 26.0f;
    static constexpr float kCornerRadius = 8.0f;  // Matches Win11 DWMWCP_ROUND

    Rect closeBtn{};
    Rect clearBtn{};
    Rect orbCenterRect{};

    static CanvasLayout Compute(float widthDip, float heightDip) noexcept {
        (void)heightDip;
        CanvasLayout l;
        const float btnY = (kHeaderHeight - kButtonSize) * 0.5f;
        l.closeBtn = {widthDip - 10.0f - kButtonSize, btnY, kButtonSize, kButtonSize};
        l.clearBtn = {l.closeBtn.x - 4.0f - kButtonSize, btnY, kButtonSize, kButtonSize};
        l.orbCenterRect = {10.0f, (kHeaderHeight - 20.0f) * 0.5f, 20.0f, 20.0f};
        return l;
    }
};

struct RenderState {
    const CardDocument* document = nullptr;
    ColorRGBA activeColor = ColorRGBA::FromHex(0x38BDF8);
    float activeWidth = 3.0f;
    Vec2 cursorPos{-100.0f, -100.0f};
    bool cursorInside = false;
    bool hoverClose = false;
    bool hoverClear = false;
    bool isDrawing = false;
    bool isErasing = false;
    float entranceAlpha = 1.0f;
    float entranceScale = 1.0f;
    float entranceOffsetY = 0.0f;
    float elapsedTime = 0.0f;
};

class CanvasRenderer {
public:
    bool Initialize(GraphicsDevice& gfx);
    void Shutdown() noexcept;

    void Render(GraphicsDevice& gfx, const RenderState& state);

private:
    void DrawCardBackdrop(ID2D1DeviceContext* ctx, float w, float h, float alpha);
    void DrawDotGrid(ID2D1DeviceContext* ctx, float w, float h, float alpha);
    void DrawHeader(ID2D1DeviceContext* ctx, const CanvasLayout& layout, const RenderState& state,
                    float w, float alpha);
    void DrawLivingOrbPlaceholder(ID2D1DeviceContext* ctx, const Vec2& center, const ColorRGBA& accent,
                                  float time, bool active, float alpha);
    void DrawStroke(ID2D1DeviceContext* ctx, ID2D1Factory1* factory, const Stroke& stroke, float alpha);
    void DrawCursorHalo(ID2D1DeviceContext* ctx, const RenderState& state, float alpha);
    void DrawFooterHints(ID2D1DeviceContext* ctx, float w, float h, const RenderState& state, float alpha);

    ComPtr<ID2D1SolidColorBrush> m_brush;
    ComPtr<ID2D1StrokeStyle> m_roundStroke;
    ComPtr<IDWriteTextFormat> m_titleFormat;
    ComPtr<IDWriteTextFormat> m_hintFormat;
    ComPtr<ID2D1Factory1> m_d2dFactory;
};

}  // namespace wkak