#include "render/GraphicsDevice.hpp"

#include <algorithm>
#include <iterator>

namespace wkak {

bool GraphicsDevice::Initialize(HWND hwnd, uint32_t widthPx, uint32_t heightPx, float dpi) {
    m_widthPx = std::max(1u, widthPx);
    m_heightPx = std::max(1u, heightPx);
    m_dpi = std::max(48.0f, dpi);

    // 1. D3D11 device with BGRA support (required for Direct2D interop).
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                                   &m_d3dDevice, nullptr, &m_d3dContext);
    if (FAILED(hr)) {
        // Software fallback for VMs / headless / remote sessions.
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                               &m_d3dDevice, nullptr, &m_d3dContext);
    }
    if (!CheckHr(hr, L"D3D11CreateDevice")) {
        return false;
    }

    if (!CheckHr(m_d3dDevice.As(&m_dxgiDevice), L"QueryInterface IDXGIDevice")) {
        return false;
    }

    // 2. Direct2D 1.1 factory, device, and device context.
    D2D1_FACTORY_OPTIONS factoryOptions{};
    if (!CheckHr(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                   &factoryOptions, &m_d2dFactory),
                 L"D2D1CreateFactory")) {
        return false;
    }
    if (!CheckHr(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice), L"CreateD2DDevice")) {
        return false;
    }
    if (!CheckHr(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext),
                 L"CreateD2DDeviceContext")) {
        return false;
    }

    // 3. DirectWrite factory.
    if (!CheckHr(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf())),
                 L"DWriteCreateFactory")) {
        return false;
    }

    // 4. DXGI composition swap chain + DirectComposition visual tree.
    if (!CreateSwapChainResources(hwnd, m_widthPx, m_heightPx)) {
        return false;
    }
    if (!BindBackBuffer()) {
        return false;
    }
    return true;
}

bool GraphicsDevice::CreateSwapChainResources(HWND hwnd, uint32_t widthPx, uint32_t heightPx) {
    ComPtr<IDXGIAdapter> adapter;
    if (!CheckHr(m_dxgiDevice->GetAdapter(&adapter), L"GetAdapter")) {
        return false;
    }
    ComPtr<IDXGIFactory2> dxgiFactory;
    if (!CheckHr(adapter->GetParent(IID_PPV_ARGS(&dxgiFactory)), L"GetParent IDXGIFactory2")) {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = widthPx;
    desc.Height = heightPx;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (!CheckHr(dxgiFactory->CreateSwapChainForComposition(m_d3dDevice.Get(), &desc, nullptr, &m_swapChain),
                 L"CreateSwapChainForComposition")) {
        return false;
    }

    if (!CheckHr(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)),
                 L"DCompositionCreateDevice")) {
        return false;
    }
    if (!CheckHr(m_dcompDevice->CreateTargetForHwnd(hwnd, TRUE, &m_dcompTarget),
                 L"CreateTargetForHwnd")) {
        return false;
    }
    if (!CheckHr(m_dcompDevice->CreateVisual(&m_dcompVisual), L"CreateVisual")) {
        return false;
    }
    if (!CheckHr(m_dcompVisual->SetContent(m_swapChain.Get()), L"Visual::SetContent")) {
        return false;
    }
    if (!CheckHr(m_dcompTarget->SetRoot(m_dcompVisual.Get()), L"Target::SetRoot")) {
        return false;
    }
    return CheckHr(m_dcompDevice->Commit(), L"DComp::Commit");
}

bool GraphicsDevice::BindBackBuffer() {
    ComPtr<IDXGISurface> surface;
    if (!CheckHr(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)), L"SwapChain::GetBuffer")) {
        return false;
    }

    D2D1_BITMAP_PROPERTIES1 props{};
    props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    props.dpiX = m_dpi;
    props.dpiY = m_dpi;

    if (!CheckHr(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_targetBitmap),
                 L"CreateBitmapFromDxgiSurface")) {
        return false;
    }

    m_d2dContext->SetTarget(m_targetBitmap.Get());
    m_d2dContext->SetDpi(m_dpi, m_dpi);
    return true;
}

bool GraphicsDevice::Resize(uint32_t widthPx, uint32_t heightPx, float dpi) {
    if (!m_swapChain || !m_d2dContext) {
        return false;
    }
    const uint32_t newW = std::max(1u, widthPx);
    const uint32_t newH = std::max(1u, heightPx);
    const float newDpi = std::max(48.0f, dpi);

    if (newW == m_widthPx && newH == m_heightPx) {
        m_dpi = newDpi;
        m_d2dContext->SetDpi(m_dpi, m_dpi);
        return true;
    }

    m_widthPx = newW;
    m_heightPx = newH;
    m_dpi = newDpi;

    m_d2dContext->SetTarget(nullptr);
    m_targetBitmap.Reset();

    if (!CheckHr(m_swapChain->ResizeBuffers(0, m_widthPx, m_heightPx, DXGI_FORMAT_UNKNOWN, 0),
                 L"SwapChain::ResizeBuffers")) {
        return false;
    }

    if (!BindBackBuffer()) {
        return false;
    }
    return CheckHr(m_dcompDevice->Commit(), L"DComp::Commit(Resize)");
}

bool GraphicsDevice::BeginDraw() noexcept {
    if (!m_d2dContext || !m_targetBitmap) {
        return false;
    }
    m_d2dContext->BeginDraw();
    m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
    // Clear to fully transparent so Windows 11 Desktop Acrylic shines right through.
    m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    return true;
}

bool GraphicsDevice::EndDraw() noexcept {
    if (!m_d2dContext || !m_swapChain) {
        return false;
    }
    const HRESULT endHr = m_d2dContext->EndDraw();
    if (!CheckHr(endHr, L"D2D::EndDraw")) {
        return false;
    }
    const HRESULT presentHr = m_swapChain->Present(1, 0);
    return SUCCEEDED(presentHr);
}

void GraphicsDevice::Shutdown() noexcept {
    if (m_d2dContext) {
        m_d2dContext->SetTarget(nullptr);
    }
    m_targetBitmap.Reset();
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_swapChain.Reset();
    m_dwriteFactory.Reset();
    m_d2dContext.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_dxgiDevice.Reset();
    m_d3dContext.Reset();
    m_d3dDevice.Reset();
}

}  // namespace wkak