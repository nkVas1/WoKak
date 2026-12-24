#include "render/CanvasRenderer.hpp"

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

    return true;
}

void CanvasRenderer::Shutdown() noexcept {
    m_hintFormat.Reset();
    m_titleFormat.Reset();
    m_roundStroke.Reset();
    m_brush.Reset();
    m_d2dFactory.Reset();
}

void CanvasRenderer::Render(GraphicsDevice& gfx, const RenderState& state) {
    if (!gfx.BeginDraw()) {
        return;
    }

    auto* ctx = gfx.D2DContext();
    const float w = gfx.LogicalWidth();
    const float h = gfx.LogicalHeight();
    const float alpha = Clamp(state.entranceAlpha, 0.0f, 1.0f);
    const CanvasLayout layout = CanvasLayout::Compute(w, h);

    // Card tint remains full-window to match native DWM acrylic corners cleanly.
    DrawCardBackdrop(ctx, w, h, 1.0f);

    // Spring-animated interior layer (instant zero-flicker summon feel).
    const D2D1::Matrix3x2F springXform =
        D2D1::Matrix3x2F::Scale(state.entranceScale, state.entranceScale, D2D1::Point2F(w * 0.5f, h * 0.5f)) *
        D2D1::Matrix3x2F::Translation(0.0f, state.entranceOffsetY);
    ctx->SetTransform(springXform);

    DrawDotGrid(ctx, w, h, alpha);

    // Clip ink neatly below the top bar.
    const D2D1_RECT_F canvasClip = D2D1::RectF(0.0f, CanvasLayout::kHeaderHeight, w, h);
    ctx->PushAxisAlignedClip(canvasClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    if (state.document) {
        for (const auto& stroke : state.document->Strokes()) {
            DrawStroke(ctx, m_d2dFactory.Get(), stroke, alpha);
        }
        if (state.document->HasActiveStroke()) {
            DrawStroke(ctx, m_d2dFactory.Get(), state.document->ActiveStroke(), alpha);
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
    // Translucent dark obsidian tint layered above Win11 Desktop Acrylic.
    // Keeps high legibility even if Transparency Effects are disabled in OS settings.
    const D2D1_ROUNDED_RECT outer =
        D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, w, h), CanvasLayout::kCornerRadius, CanvasLayout::kCornerRadius);
    m_brush->SetColor(Hex(0x0D1017, 0.72f * alpha));
    ctx->FillRoundedRectangle(outer, m_brush.Get());

    // Subtle specular rim highlight.
    const D2D1_ROUNDED_RECT rim = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f),
                                                    CanvasLayout::kCornerRadius, CanvasLayout::kCornerRadius);
    m_brush->SetColor(Hex(0xFFFFFF, 0.11f * alpha));
    ctx->DrawRoundedRectangle(rim, m_brush.Get(), 1.0f);

    // Faint hairline under the invisible drag header.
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

void CanvasRenderer::DrawLivingOrbPlaceholder(ID2D1DeviceContext* ctx, const Vec2& center,
                                              const ColorRGBA& accent, float time, bool active, float alpha) {
    // Temporary GPU vector glow (upgraded to 3D raymarched HLSL Living Core shader in Commit 05).
    const float breathe = 0.5f + 0.5f * std::sin(time * (active ? 6.0f : 2.3f));
    const float outerR = (active ? 11.5f : 9.5f) + breathe * 1.8f;

    m_brush->SetColor(ToD2D(accent, (active ? 0.30f : 0.18f) * alpha));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), outerR, outerR), m_brush.Get());

    m_brush->SetColor(ToD2D(accent, 0.95f * alpha));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y), 5.6f + breathe * 0.4f, 5.6f + breathe * 0.4f),
                     m_brush.Get());

    // Specular jewel catchlight.
    m_brush->SetColor(Hex(0xFFFFFF, 0.75f * alpha));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x - 1.9f, center.y - 1.9f), 1.7f, 1.7f), m_brush.Get());
}

void CanvasRenderer::DrawHeader(ID2D1DeviceContext* ctx, const CanvasLayout& layout, const RenderState& state,
                                float w, float alpha) {
    const Vec2 orbCenter{
        layout.orbCenterRect.x + layout.orbCenterRect.w * 0.5f,
        layout.orbCenterRect.y + layout.orbCenterRect.h * 0.5f,
    };
    DrawLivingOrbPlaceholder(ctx, orbCenter, state.activeColor, state.elapsedTime,
                             state.isDrawing || state.isErasing, alpha);

    // Wordmark.
    m_brush->SetColor(Hex(0xE2E8F0, 0.88f * alpha));
    ctx->DrawTextW(L"WoKak", 5, m_titleFormat.Get(),
                   D2D1::RectF(36.0f, 0.0f, 120.0f, CanvasLayout::kHeaderHeight), m_brush.Get());

    // Tiny stroke count badge.
    if (state.document && !state.document->Strokes().empty()) {
        wchar_t countBuf[32]{};
        const int n = swprintf_s(countBuf, L"%zu", state.document->Strokes().size());
        m_brush->SetColor(Hex(0x94A3B8, 0.65f * alpha));
        ctx->DrawTextW(countBuf, static_cast<UINT32>(n), m_hintFormat.Get(),
                       D2D1::RectF(90.0f, 0.0f, w - 90.0f, CanvasLayout::kHeaderHeight), m_brush.Get());
    }

    // Clear button (trash-like X/sweep icon).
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
                                float alpha) {
    if (stroke.points.empty() || !factory) {
        return;
    }
    const float toolAlpha = (stroke.tool == ToolType::Highlighter) ? 0.35f : 1.0f;
    m_brush->SetColor(ToD2D(stroke.color, toolAlpha * alpha));

    if (stroke.points.size() == 1) {
        const float r = stroke.baseWidth * 0.5f;
        const auto& p = stroke.points[0].pos;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y), r, r), m_brush.Get());
        return;
    }

    if (stroke.points.size() == 2) {
        const auto& a = stroke.points[0].pos;
        const auto& b = stroke.points[1].pos;
        ctx->DrawLine(D2D1::Point2F(a.x, a.y), D2D1::Point2F(b.x, b.y), m_brush.Get(), stroke.baseWidth,
                      m_roundStroke.Get());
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

    const auto& pts = stroke.points;
    sink->BeginFigure(D2D1::Point2F(pts[0].pos.x, pts[0].pos.y), D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        const Vec2 mid = (pts[i].pos + pts[i + 1].pos) * 0.5f;
        sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(
            D2D1::Point2F(pts[i].pos.x, pts[i].pos.y), D2D1::Point2F(mid.x, mid.y)));
    }
    const auto& last = pts.back().pos;
    sink->AddLine(D2D1::Point2F(last.x, last.y));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);

    if (SUCCEEDED(sink->Close())) {
        ctx->DrawGeometry(geo.Get(), m_brush.Get(), stroke.baseWidth, m_roundStroke.Get());
    }
}

void CanvasRenderer::DrawCursorHalo(ID2D1DeviceContext* ctx, const RenderState& state, float alpha) {
    if (!state.cursorInside || state.cursorPos.y <= CanvasLayout::kHeaderHeight) {
        return;
    }
    if (state.isErasing) {
        m_brush->SetColor(Hex(0xFB7185, 0.70f * alpha));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(state.cursorPos.x, state.cursorPos.y), 14.0f, 14.0f),
                         m_brush.Get(), 1.25f);
        return;
    }
    const float r = Clamp(state.activeWidth * 0.5f, 1.5f, 18.0f);
    m_brush->SetColor(ToD2D(state.activeColor, (state.isDrawing ? 0.35f : 0.65f) * alpha));
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(state.cursorPos.x, state.cursorPos.y), r + 3.0f, r + 3.0f),
                     m_brush.Get(), 1.1f);
}

void CanvasRenderer::DrawFooterHints(ID2D1DeviceContext* ctx, float w, float h, const RenderState& state,
                                     float alpha) {
    // Fade hints back while actively drawing so canvas stays distraction-free.
    const float hintAlpha = (state.isDrawing || state.isErasing ? 0.16f : 0.52f) * alpha;
    wchar_t buf[128]{};
    const int n = swprintf_s(buf, L"LMB Draw  ·  RMB Erase  ·  1-4 Color  ·  [ ] %.0fpx  ·  Ctrl+Z Undo  ·  Esc Hide",
                             state.activeWidth);
    m_brush->SetColor(Hex(0x94A3B8, hintAlpha));
    ctx->DrawTextW(buf, static_cast<UINT32>(n), m_hintFormat.Get(),
                   D2D1::RectF(14.0f, h - 26.0f, w - 14.0f, h - 6.0f), m_brush.Get());
}

}  // namespace wkak