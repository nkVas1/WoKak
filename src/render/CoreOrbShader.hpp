#pragma once

#include "core/Math.hpp"
#include "platform/ComPtr.hpp"
#include "render/GraphicsDevice.hpp"

#include <d3d11.h>

namespace wkak {

struct OrbRenderParams {
    float time = 0.0f;
    float energy = 0.0f;       // 0.0 idle, ~0.8 drawing, 1.5+ burst on clear/undo/color switch
    Vec2 pointerDir{0.0f, 0.0f};
    ColorRGBA color = ColorRGBA::FromHex(0x38BDF8);
};

// Native Direct3D 11 raymarched 3D metaball + tilted ring shader rendered to a
// premultiplied GPU-resident texture shared zero-copy with Direct2D.
class CoreOrbShader {
public:
    static constexpr uint32_t kTextureSize = 128;

    bool Initialize(GraphicsDevice& gfx);
    void Shutdown() noexcept;

    // MUST be called before Direct2D BeginDraw() so D3D11/D2D1 never contend on targets.
    void Update(GraphicsDevice& gfx, const OrbRenderParams& params);

    [[nodiscard]] bool IsReady() const noexcept { return m_ready; }
    [[nodiscard]] ID2D1Bitmap1* Bitmap() const noexcept { return m_d2dBitmap.Get(); }

private:
    bool CompileShaders(ID3D11Device* device);
    bool CreateResources(GraphicsDevice& gfx);

    ComPtr<ID3D11VertexShader> m_vs;
    ComPtr<ID3D11PixelShader> m_ps;
    ComPtr<ID3D11Buffer> m_cbuffer;
    ComPtr<ID3D11Texture2D> m_texture;
    ComPtr<ID3D11RenderTargetView> m_rtv;
    ComPtr<ID2D1Bitmap1> m_d2dBitmap;

    bool m_ready = false;
};

}  // namespace wkak