#pragma once

#include "platform/ComPtr.hpp"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_2.h>

#include <cstdint>

namespace wkak {

class GraphicsDevice {
public:
    bool Initialize(HWND hwnd, uint32_t widthPx, uint32_t heightPx, float dpi);
    void Shutdown() noexcept;

    bool Resize(uint32_t widthPx, uint32_t heightPx, float dpi);

    bool BeginDraw() noexcept;
    bool EndDraw() noexcept;

    [[nodiscard]] ID2D1DeviceContext* D2DContext() const noexcept { return m_d2dContext.Get(); }
    [[nodiscard]] IDWriteFactory* DWriteFactory() const noexcept { return m_dwriteFactory.Get(); }
    [[nodiscard]] ID3D11Device* D3DDevice() const noexcept { return m_d3dDevice.Get(); }
    [[nodiscard]] ID3D11DeviceContext* D3DContext() const noexcept { return m_d3dContext.Get(); }
    [[nodiscard]] float Dpi() const noexcept { return m_dpi; }
    [[nodiscard]] float LogicalWidth() const noexcept { return static_cast<float>(m_widthPx) * (96.0f / m_dpi); }
    [[nodiscard]] float LogicalHeight() const noexcept { return static_cast<float>(m_heightPx) * (96.0f / m_dpi); }

private:
    bool CreateSwapChainResources(HWND hwnd, uint32_t widthPx, uint32_t heightPx);
    bool BindBackBuffer();

    ComPtr<ID3D11Device> m_d3dDevice;
    ComPtr<ID3D11DeviceContext> m_d3dContext;
    ComPtr<IDXGIDevice> m_dxgiDevice;
    ComPtr<IDXGISwapChain1> m_swapChain;

    ComPtr<ID2D1Factory1> m_d2dFactory;
    ComPtr<ID2D1Device> m_d2dDevice;
    ComPtr<ID2D1DeviceContext> m_d2dContext;
    ComPtr<ID2D1Bitmap1> m_targetBitmap;

    ComPtr<IDWriteFactory> m_dwriteFactory;

    ComPtr<IDCompositionDevice> m_dcompDevice;
    ComPtr<IDCompositionTarget> m_dcompTarget;
    ComPtr<IDCompositionVisual> m_dcompVisual;

    uint32_t m_widthPx = 1;
    uint32_t m_heightPx = 1;
    float m_dpi = 96.0f;
};

}  // namespace wkak