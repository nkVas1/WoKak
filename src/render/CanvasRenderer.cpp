#include "render/CanvasRenderer.hpp"

#include "core/InkBuilder.hpp"

#include <cmath>
#include <cstdio>
#include <cwchar>

namespace wkak {

namespace {

inline D2D1_COLOR_F ToD2D(const ColorRGBA& c, float alphaMul = 1.0f) noexcept {
    return D2D1::ColorF(c.r, c.g, c.b, Clamp(c.a * alphaMul, 0.0f, 1.0f));
}

inline D2D1_COLOR_F Hex(uint32_t rgb, float alpha = 1.0f) noexcept {
    return ToD2D(ColorRGBA::FromHex(rgb, alpha));
}

}  // namespace

bool CanvasRenderer::Initialize(GraphicsDevice& gfx) {
    auto* ctx = gfx.D2DContext();
    auto* dw = gfx.DWriteFactory();
    if (!ctx || !dw) {
        return false;
    }

    ID2D1Factory* rawFactory = nullptr;
    ctx->GetFactory(&rawFactory);
    if (!rawFactory) {
        return false;
    }
    rawFactory->QueryInterface(IID_PPV_ARGS(&m_d2dFactory));
    rawFactory->Release();
    if (!m_d2dFactory) {
        return false;
    }

    if (!CheckHr(ctx->CreateSolidColorBrush(Hex(0xFFFFFF), &m_brush), L"CreateSolidColorBrush")) {
        return false;
    }

    D2D1_STROKE_STYLE_PROPERTIES strokeProps{};
    strokeProps.startCap = D2D1_CAP_STYLE_ROUND;
    strokeProps.endCap = D2D1_CAP_STYLE_ROUND;
    strokeProps.dashCap = D2D1_CAP_STYLE_ROUND;
    strokeProps.lineJoin = D2D1_LINE_JOIN_ROUND;
    if (!CheckHr(m_d2dFactory->CreateStrokeStyle(strokeProps, nullptr, 0, &m_roundStroke),
                 L"CreateStrokeStyle")) {
        return false;
    }

    if (!CheckHr(dw->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"",
                                      &m_titleFormat),
                 L"CreateTextFormat(Title)")) {
        return false;
    }
    m_titleFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    if (!CheckHr(dw->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.0f, L"",
                                      &m_hintFormat),
                 L"CreateTextFormat(Hint)")) {
        return false;
    }
    m_hintFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Optional: falls back smoothly to vector orb if shader init ever fails.
    m_orbShader.Initialize(gfx);

    return true;
}

void CanvasRenderer::Shutdown() noexcept {
    m_orbShader.Shutdown();
    m_hintFormat.Reset();
    m_titleFormat.Reset();
    m_roundStroke.Reset();
    m_brush.Reset();
    m_d2dFactory.Reset();
}

void CanvasRenderer::Render(GraphicsDevice& gfx, const RenderState& state) {
    const float w = gfx.LogicalWidth();
    const float h = gfx.LogicalHeight();
    const CanvasLayout layout = CanvasLayout::Compute(w, h);

    // 1. Pre-pass: render native D3D11 raymarched 3D orb BEFORE Direct2D BeginDraw().
    if (m_orbShader.IsReady()) {
        Vec2 ptrDir{0.0f, 0.0f};
        if (state.cursorInside) {
            ptrDir.x = Clamp((state.cursorPos.x - layout.orbCenter.x) / std::max(120.0f, w * 0.5f), -1.0f, 1.0f);
            ptrDir.y = Clamp((layout.orbCenter.y - state.cursorPos.y) / std::max(120.0f, h * 0.5f), -1.0f, 1.0f);
        }
        const ColorRGBA orbTint = state.isErasing ? ColorRGBA::FromHex(0xFB7185) : state.activeColor;
        const float energy = state.orbEnergy + (state.isDrawing ? 0.55f : 0.0f) + (state.isErasing ? 0.75f : 0.0f);
        m_orbShader.Update(gfx, {state.elapsedTime, energy, ptrDir, orbTint});
    }

    if (!gfx.BeginDraw()) {
        return;
    }

    auto* ctx = gfx.D2DContext();
    const float alpha = Clamp(state.entranceAlpha, 0.0f, 1.0f);

    DrawCardBackdrop(ctx, w, h, 1.0f);

    const D2D1::Matrix3x2F springXform =
        D2D1::Matrix3x2F::Scale(state.entranceScale, state.entranceScale, D2D1::Point2F(w * 0.5f, h * 0.5f)) *
        D2D1::Matrix3x2F::Translation(0.0f, state.entranceOffsetY);
    ctx->SetTransform(springXform);

    DrawDotGrid(ctx, w, h, alpha);

    // Clip ink neatly below the header.
    const D2D1_RECT_F canvasClip = D2D1::RectF(0.0f, CanvasLayout::kHeaderHeight, w, h);
    ctx->PushAxisAlignedClip(canvasClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // Two-pass rendering: Highlighters sit cleanly UNDER crisp ink strokes!
    if (state.document) {
        for (const auto& stroke : state.document->Strokes()) {
            if (stroke.tool == ToolType::Highlighter) {
                DrawStroke(ctx, m_d2dFactory.Get(), stroke, true, alpha);
            }
        }
        if (state.document->HasActiveStroke() && state.document->ActiveStroke().tool == ToolType::Highlighter) {
            DrawStroke(ctx, m_d2dFactory.Get(), state.document->ActiveStroke(), false, alpha);
        }

        for (const auto& stroke : state.document->Strokes()) {
            if (stroke.tool != ToolType::Highlighter) {
                DrawStroke(ctx, m_d2dFactory.Get(), stroke, true, alpha);
            }
        }
        if (state.document->HasActiveStroke() && state.document->ActiveStroke().tool != ToolType::Highlighter) {
            DrawStroke(ctx, m_d2dFactory.Get(), state.document->ActiveStroke(), false, alpha);
        }
    }

    DrawCursorHalo(ctx, state, alpha);
    ctx->PopAxisAlignedClip();

    DrawHeader(ctx, layout, state, w, alpha);
    DrawFooterHints(ctx, w, h, state, alpha);

    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
    gfx.EndDraw();
}

void CanvasRenderer::DrawCardBackdrop(ID2D1DeviceContext* ctx, float w, float h, float alpha) {
    const D2D1_ROUNDED_RECT outer =
        D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, w, h), CanvasLayout::kCornerRadius, CanvasLayout::kCornerRadius);
    m_brush->SetColor(Hex(0x0D1017, 0.72f * alpha));
    ctx->FillRoundedRectangle(outer, m_brush.Get());

    const D2D1_ROUNDED_RECT rim = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f),
                                                    CanvasLayout::kCornerRadius, CanvasLayout::kCornerRadius);
    m_brush->SetColor(Hex(0xFFFFFF, 0.11f * alpha));
    ctx->DrawRoundedRectangle(rim, m_brush.Get(), 1.0f);

    m_brush->SetColor(Hex(0xFFFFFF, 0.06f * alpha));
    ctx->DrawLine(D2D1::Point2F(12.0f, CanvasLayout::kHeaderHeight),
                  D2D1::Point2F(w - 12.0f, CanvasLayout::kHeaderHeight), m_brush.Get(), 1.0f);
}

void CanvasRenderer::DrawDotGrid(ID2D1DeviceContext* ctx, float w, float h, float alpha) {
    constexpr float kSpacing = 24.0f;
    m_brush->SetColor(Hex(0xCBD5E1, 0.08f * alpha));
    for (float y = CanvasLayout::kHeaderHeight + kSpacing * 0.75f; y < h - 10.0f; y += kSpacing) {
        for (float x = kSpacing * 0.75f; x < w - 10.0f; x += kSpacing) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 1.05f, 1.05f), m_brush.Get());
        }
    }
}

void CanvasRenderer::DrawLivingOrb(ID2D1DeviceContext* ctx, const Vec2& center, const ColorRGBA& accent,
                                   float time, float energy, float alpha) {
    if (m_orbShader.IsReady() && m_orbShader.Bitmap()) {
        // Draw generous footprint so volumetric bloom spills softly across the glass bezel.
        constexpr float kHalfSize = 31.0f;
        const D2D1_RECT_F dst = D2D1::RectF(center.x - kHalfSize, center.y - kHalfSize,
                                            center.x + kHalfSize, center.y + kHalfSize);
        ctx->DrawBitmap(m_orbShader.Bitmap(), dst, alpha, D2D1_INTERPOLATION_MODE_LINEAR);
        return;
    }

    // Fallback vector glow if shader compilation is unavailable.
    const float breathe = 0.5f + 0.5f * std::sin(time * (2.3f + energy * 3.0f));
    m_brush->SetColor(ToD2D(accent, 0.24f * alpha));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), 11.0f + breathe * 1.5f, 11.0f + breathe * 1.5f),
                     m_brush.Get());
    m_brush->SetColor(ToD2D(accent, 0.95f * alpha));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), 6.0f, 6.0f), m_brush.Get());
}

void CanvasRenderer::DrawHeader(ID2D1DeviceContext* ctx, const CanvasLayout& layout, const RenderState& state,
                                float w, float alpha) {
    const ColorRGBA orbTint = state.isErasing ? ColorRGBA::FromHex(0xFB7185) : state.activeColor;
    DrawLivingOrb(ctx, layout.orbCenter, orbTint, state.elapsedTime, state.orbEnergy, alpha);

    // Wordmark.
    m_brush->SetColor(Hex(0xE2E8F0, 0.90f * alpha));
    ctx->DrawTextW(L"WoKak", 5, m_titleFormat.Get(),
                   D2D1::RectF(42.0f, 0.0f, 120.0f, CanvasLayout::kHeaderHeight), m_brush.Get());

    // Stroke count + active marker badge.
    wchar_t metaBuf[64]{};
    const size_t count = state.document ? state.document->Strokes().size() : 0;
    int metaLen = 0;
    if (state.activeTool == ToolType::Highlighter && count > 0) {
        metaLen = swprintf_s(metaBuf, L"MARK  ·  %zu", count);
    } else if (state.activeTool == ToolType::Highlighter) {
        metaLen = swprintf_s(metaBuf, L"MARK");
    } else if (count > 0) {
        metaLen = swprintf_s(metaBuf, L"%zu", count);
    }
    if (metaLen > 0) {
        m_brush->SetColor(state.activeTool == ToolType::Highlighter ? ToD2D(state.activeColor, 0.85f * alpha)
                                                                    : Hex(0x94A3B8, 0.65f * alpha));
        ctx->DrawTextW(metaBuf, static_cast<UINT32>(metaLen), m_hintFormat.Get(),
                       D2D1::RectF(96.0f, 0.0f, w - 90.0f, CanvasLayout::kHeaderHeight), m_brush.Get());
    }

    // Clear button.
    const D2D1_ROUNDED_RECT clearRect = D2D1::RoundedRect(
        D2D1::RectF(layout.clearBtn.x, layout.clearBtn.y, layout.clearBtn.Right(), layout.clearBtn.Bottom()),
        6.0f, 6.0f);
    if (state.hoverClear) {
        m_brush->SetColor(Hex(0xFFFFFF, 0.10f * alpha));
        ctx->FillRoundedRectangle(clearRect, m_brush.Get());
    }
    const float clx = layout.clearBtn.x + layout.clearBtn.w * 0.5f;
    const float cly = layout.clearBtn.y + layout.clearBtn.h * 0.5f;
    m_brush->SetColor(state.hoverClear ? Hex(0xF8FAFC, alpha) : Hex(0x94A3B8, 0.8f * alpha));
    ctx->DrawLine(D2D1::Point2F(clx - 5.0f, cly - 3.5f), D2D1::Point2F(clx + 5.0f, cly - 3.5f),
                  m_brush.Get(), 1.4f, m_roundStroke.Get());
    ctx->DrawLine(D2D1::Point2F(clx - 3.5f, cly - 3.5f), D2D1::Point2F(clx - 3.0f, cly + 5.0f),
                  m_brush.Get(), 1.3f, m_roundStroke.Get());
    ctx->DrawLine(D2D1::Point2F(clx + 3.5f, cly - 3.5f), D2D1::Point2F(clx + 3.0f, cly + 5.0f),
                  m_brush.Get(), 1.3f, m_roundStroke.Get());
    ctx->DrawLine(D2D1::Point2F(clx - 3.0f, cly + 5.0f), D2D1::Point2F(clx + 3.0f, cly + 5.0f),
                  m_brush.Get(), 1.3f, m_roundStroke.Get());

    // Close / Hide button.
    const D2D1_ROUNDED_RECT closeRect = D2D1::RoundedRect(
        D2D1::RectF(layout.closeBtn.x, layout.closeBtn.y, layout.closeBtn.Right(), layout.closeBtn.Bottom()),
        6.0f, 6.0f);
    if (state.hoverClose) {
        m_brush->SetColor(Hex(0xFB7185, 0.25f * alpha));
        ctx->FillRoundedRectangle(closeRect, m_brush.Get());
    }
    const float cx = layout.closeBtn.x + layout.closeBtn.w * 0.5f;
    const float cy = layout.closeBtn.y + layout.closeBtn.h * 0.5f;
    m_brush->SetColor(state.hoverClose ? Hex(0xFFE4E6, alpha) : Hex(0x94A3B8, 0.8f * alpha));
    ctx->DrawLine(D2D1::Point2F(cx - 4.5f, cy - 4.5f), D2D1::Point2F(cx + 4.5f, cy + 4.5f),
                  m_brush.Get(), 1.5f, m_roundStroke.Get());
    ctx->DrawLine(D2D1::Point2F(cx + 4.5f, cy - 4.5f), D2D1::Point2F(cx - 4.5f, cy + 4.5f),
                  m_brush.Get(), 1.5f, m_roundStroke.Get());
}

void CanvasRenderer::DrawStroke(ID2D1DeviceContext* ctx, ID2D1Factory1* factory, const Stroke& stroke,
                                bool isComplete, float alpha) {
    if (stroke.points.empty() || !factory) {
        return;
    }
    const bool isHighlighter = (stroke.tool == ToolType::Highlighter);
    const float toolAlpha = isHighlighter ? 0.28f : 1.0f;
    m_brush->SetColor(ToD2D(stroke.color, toolAlpha * alpha));

    if (stroke.points.size() == 1) {
        const float r = (isHighlighter ? stroke.baseWidth * 3.8f : stroke.baseWidth) * 0.5f;
        const auto& p = stroke.points[0].pos;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y), r, r), m_brush.Get());
        return;
    }

    const auto polygon = InkBuilder::BuildRibbonPolygon(stroke, isComplete);
    if (polygon.size() < 3) {
        return;
    }

    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) {
        return;
    }
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) {
        return;
    }

    // Winding fill prevents hollow bowtie holes when a thick ribbon overlaps itself.
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    sink->BeginFigure(D2D1::Point2F(polygon[0].x, polygon[0].y), D2D1_FIGURE_BEGIN_FILLED);
    for (size_t i = 1; i < polygon.size(); ++i) {
        sink->AddLine(D2D1::Point2F(polygon[i].x, polygon[i].y));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);

    if (SUCCEEDED(sink->Close())) {
        ctx->FillGeometry(geo.Get(), m_brush.Get());
    }
}

void CanvasRenderer::DrawCursorHalo(ID2D1DeviceContext* ctx, const RenderState& state, float alpha) {
    if (!state.cursorInside || state.cursorPos.y <= CanvasLayout::kHeaderHeight) {
        return;
    }
    if (state.isErasing) {
        m_brush->SetColor(Hex(0xFB7185, 0.72f * alpha));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(state.cursorPos.x, state.cursorPos.y), 14.0f, 14.0f),
                         m_brush.Get(), 1.3f);
        return;
    }
    const bool isHighlighter = (state.activeTool == ToolType::Highlighter);
    const float r = isHighlighter ? Clamp(state.activeWidth * 1.9f, 5.0f, 34.0f)
                                  : Clamp(state.activeWidth * 0.5f, 1.5f, 18.0f);
    m_brush->SetColor(ToD2D(state.activeColor, (state.isDrawing ? 0.35f : 0.65f) * alpha));
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(state.cursorPos.x, state.cursorPos.y), r + 3.0f, r + 3.0f),
                     m_brush.Get(), isHighlighter ? 1.5f : 1.1f);
}

void CanvasRenderer::DrawFooterHints(ID2D1DeviceContext* ctx, float w, float h, const RenderState& state,
                                     float alpha) {
    const float hintAlpha = (state.isDrawing || state.isErasing ? 0.14f : 0.52f) * alpha;
    wchar_t buf[160]{};
    const int n = swprintf_s(
        buf, L"LMB Draw  ·  RMB Erase  ·  H Marker  ·  1-4 Color  ·  [ ] %.0fpx  ·  Ctrl+Z Undo  ·  Esc Hide",
        state.activeWidth);
    if (n > 0) {
        m_brush->SetColor(Hex(0x94A3B8, hintAlpha));
        ctx->DrawTextW(buf, static_cast<UINT32>(n), m_hintFormat.Get(),
                       D2D1::RectF(14.0f, h - 26.0f, w - 14.0f, h - 6.0f), m_brush.Get());
    }
}

}  // namespace wkak