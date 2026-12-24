#include "render/CoreOrbShader.hpp"

#include <d3dcompiler.h>

#include <cmath>
#include <cstring>

namespace wkak {

namespace {

struct alignas(16) OrbConstants {
    float time = 0.0f;
    float energy = 0.0f;
    float pointerDirX = 0.0f;
    float pointerDirY = 0.0f;
    float colorR = 0.22f;
    float colorG = 0.74f;
    float colorB = 0.97f;
    float pad = 0.0f;
};
static_assert(sizeof(OrbConstants) == 32, "OrbConstants must be 16-byte aligned and 32 bytes.");

// Fullscreen triangle generated purely from SV_VertexID (no vertex buffer needed).
constexpr const char* kVertexShaderSrc = R"hlsl(
struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint vid : SV_VertexID) {
    VSOut o;
    float2 grid = float2((vid << 1) & 2, vid & 2);
    o.uv = grid * float2(2.0, -2.0) + float2(-1.0, 1.0);
    o.pos = float4(o.uv, 0.0, 1.0);
    return o;
}
)hlsl";

// 3D Raymarched "WoKak Core" — liquid smooth-union metaballs + tilted orbital ring +
// Fresnel glass rim + cursor-tracking specular core + soft atmospheric bloom.
constexpr const char* kPixelShaderSrc = R"hlsl(
cbuffer OrbCB : register(b0) {
    float  uTime;
    float  uEnergy;
    float2 uPointerDir;
    float3 uColor;
    float  uPad;
};

struct PSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float2x2 rot2D(float a) {
    float s = sin(a);
    float c = cos(a);
    return float2x2(c, -s, s, c);
}

float smin(float a, float b, float k) {
    float h = saturate(0.5 + 0.5 * (b - a) / max(k, 0.0001));
    return lerp(b, a, h) - k * h * (1.0 - h);
}

float sdTorus(float3 p, float2 t) {
    float2 q = float2(length(p.xz) - t.x, p.y);
    return length(q) - t.y;
}

float mapCore(float3 p, float t, float energy) {
    // Organic wobbling central liquid sphere.
    float ripple = sin(p.x * 7.5 + t * 2.2) * sin(p.y * 7.5 - t * 1.9) * sin(p.z * 7.5 + t * 2.6);
    float coreR = 0.42 + energy * 0.035 + ripple * (0.022 + energy * 0.025);
    float d = length(p) - coreR;

    // Two orbiting metaball lobes that smoothly fuse into the core.
    float3 l1 = float3(cos(t * 1.45), sin(t * 1.85) * 0.72, sin(t * 1.15)) * (0.29 + energy * 0.07);
    float3 l2 = float3(sin(t * 1.25 + 2.1), cos(t * 1.55) * 0.65, cos(t * 1.40 + 1.0)) * (0.31 + energy * 0.05);
    d = smin(d, length(p - l1) - 0.19, 0.22);
    d = smin(d, length(p - l2) - 0.17, 0.22);
    return d;
}

float mapRing(float3 p, float t, float energy) {
    // Gently tilted gyroscopic orbital ring reacting to cursor direction.
    p.xz = mul(rot2D(t * 0.45 + uPointerDir.x * 0.45), p.xz);
    p.yz = mul(rot2D(0.95 + sin(t * 0.7) * 0.22 + uPointerDir.y * 0.35), p.yz);
    return sdTorus(p, float2(0.72 + energy * 0.05, 0.026 + energy * 0.01));
}

float3 calcNormal(float3 p, float t, float energy) {
    const float e = 0.0025;
    float2 k = float2(1.0, -1.0);
    float3 n = k.xyy * mapCore(p + k.xyy * e, t, energy) +
               k.yyx * mapCore(p + k.yyx * e, t, energy) +
               k.yxy * mapCore(p + k.yxy * e, t, energy) +
               k.xxx * mapCore(p + k.xxx * e, t, energy);
    return normalize(n + 1e-5);
}

float4 main(PSIn input) : SV_TARGET {
    // Map UV so orb sits cleanly in center while soft outer bloom fades to 0 before edge.
    float2 p = input.uv * 1.65;
    float dist2D = length(p);
    float edgeMask = smoothstep(1.62, 0.92, dist2D);

    float t = uTime * (1.0 + uEnergy * 0.65);
    float3 ro = float3(0.0, 0.0, 2.35);
    float3 rd = normalize(float3(p, -2.05));

    // Secondary light tracks the user's cursor across the canvas.
    float3 cursorLight = normalize(float3(uPointerDir.x * 0.85 - 0.35, uPointerDir.y * 0.85 + 0.50, 1.0));
    float3 rimLight = normalize(float3(0.65, -0.55, 0.6));
    float3 accent = max(uColor, float3(0.05, 0.05, 0.05));
    float3 coolShift = lerp(accent, float3(0.75, 0.93, 1.0), 0.35);

    // Ambient volumetric halo glow behind the sphere.
    float halo = exp(-dist2D * dist2D * 3.4) * (0.28 + uEnergy * 0.24) * edgeMask;
    float3 rgb = accent * halo;
    float alpha = halo * 0.85;

    // 1. Raymarch orbital ring first for crisp front/back depth feel.
    float tRing = 0.8;
    bool hitRing = false;
    for (int r = 0; r < 24; ++r) {
        float3 rp = ro + rd * tRing;
        float dr = mapRing(rp, t, uEnergy);
        if (dr < 0.004) {
            hitRing = true;
            break;
        }
        tRing += dr;
        if (tRing > 4.0) break;
    }

    // 2. Raymarch liquid metaball core.
    float tCore = 0.9;
    bool hitCore = false;
    for (int i = 0; i < 36; ++i) {
        float3 cp = ro + rd * tCore;
        float dc = mapCore(cp, t, uEnergy);
        if (dc < 0.003) {
            hitCore = true;
            break;
        }
        tCore += dc;
        if (tCore > 3.8) break;
    }

    // Draw back portion of ring behind core.
    if (hitRing && (!hitCore || tRing > tCore)) {
        float3 ringCol = coolShift * (1.05 + uEnergy * 0.75);
        rgb = lerp(rgb, ringCol, 0.72);
        alpha = max(alpha, 0.72);
    }

    if (hitCore) {
        float3 hp = ro + rd * tCore;
        float3 n = calcNormal(hp, t, uEnergy);
        float3 v = -rd;

        float ndv = saturate(dot(n, v));
        float fresnel = pow(max(1.0 - ndv, 0.0001), 2.15);

        // Deep obsidian glass body tinted internally with moving caustic waves.
        float caustic = 0.5 + 0.5 * sin(hp.x * 9.0 + hp.y * 7.0 - t * 2.5);
        float3 interior = lerp(accent * 0.22, accent * 0.78, caustic * 0.55 + (1.0 - ndv) * 0.45);

        // Key specular highlight tracking cursor + secondary rim highlight.
        float3 h1 = normalize(cursorLight + v);
        float spec1 = pow(max(dot(n, h1), 0.0001), 28.0);
        float spec2 = pow(max(dot(n, normalize(rimLight + v)), 0.0001), 16.0);

        float3 coreColor = interior +
                           coolShift * fresnel * (1.25 + uEnergy * 0.55) +
                           float3(1.0, 1.0, 1.0) * spec1 * 1.15 +
                           accent * spec2 * 0.60;

        // Smooth edge anti-aliasing.
        float coreAlpha = smoothstep(0.0, 0.08, ndv + 0.04);
        rgb = lerp(rgb, coreColor, coreAlpha);
        alpha = max(alpha, coreAlpha);
    }

    // Draw front portion of orbital ring wrapping across the core.
    if (hitRing && (!hitCore || tRing <= tCore)) {
        float ringGlow = 1.25 + uEnergy * 0.85;
        float3 frontRing = lerp(accent, float3(1.0, 1.0, 1.0), 0.48) * ringGlow;
        rgb = lerp(rgb, frontRing, 0.88);
        alpha = max(alpha, 0.90);
    }

    // Filmic soft shoulder compression so highlights stay creamy & rich.
    rgb = 1.0 - exp(-max(rgb, float3(0.0, 0.0, 0.0)) * 1.25);
    alpha = saturate(alpha * edgeMask);
    return float4(saturate(rgb) * alpha, alpha);
}
)hlsl";

void LogBlob(ID3DBlob* blob) noexcept {
#if !defined(NDEBUG)
    if (blob && blob->GetBufferPointer()) {
        OutputDebugStringA(static_cast<const char*>(blob->GetBufferPointer()));
        OutputDebugStringA("\n");
    }
#else
    (void)blob;
#endif
}

}  // namespace

bool CoreOrbShader::Initialize(GraphicsDevice& gfx) {
    m_ready = false;
    auto* device = gfx.D3DDevice();
    if (!device) {
        return false;
    }
    if (!CompileShaders(device)) {
        Shutdown();
        return false;
    }
    if (!CreateResources(gfx)) {
        Shutdown();
        return false;
    }
    m_ready = true;
    return true;
}

bool CoreOrbShader::CompileShaders(ID3D11Device* device) {
    const UINT flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> errBlob;
    HRESULT hr = D3DCompile(kVertexShaderSrc, std::strlen(kVertexShaderSrc), "WoKakOrbVS", nullptr, nullptr,
                            "main", "vs_5_0", flags, 0, &vsBlob, &errBlob);
    if (FAILED(hr)) {
        LogBlob(errBlob.Get());
        return CheckHr(hr, L"D3DCompile(OrbVS)");
    }
    if (!CheckHr(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr,
                                            &m_vs),
                 L"CreateVertexShader(Orb)")) {
        return false;
    }

    ComPtr<ID3DBlob> psBlob;
    errBlob.Reset();
    hr = D3DCompile(kPixelShaderSrc, std::strlen(kPixelShaderSrc), "WoKakOrbPS", nullptr, nullptr, "main",
                    "ps_5_0", flags, 0, &psBlob, &errBlob);
    if (FAILED(hr)) {
        LogBlob(errBlob.Get());
        return CheckHr(hr, L"D3DCompile(OrbPS)");
    }
    return CheckHr(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr,
                                             &m_ps),
                   L"CreatePixelShader(Orb)");
}

bool CoreOrbShader::CreateResources(GraphicsDevice& gfx) {
    auto* device = gfx.D3DDevice();
    auto* d2dCtx = gfx.D2DContext();
    if (!device || !d2dCtx) {
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(OrbConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (!CheckHr(device->CreateBuffer(&cbDesc, nullptr, &m_cbuffer), L"CreateBuffer(OrbCB)")) {
        return false;
    }

    D3D11_TEXTURE2D_DESC texDesc{};
    texDesc.Width = kTextureSize;
    texDesc.Height = kTextureSize;
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_DEFAULT;
    texDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (!CheckHr(device->CreateTexture2D(&texDesc, nullptr, &m_texture), L"CreateTexture2D(Orb)")) {
        return false;
    }
    if (!CheckHr(device->CreateRenderTargetView(m_texture.Get(), nullptr, &m_rtv), L"CreateRTV(Orb)")) {
        return false;
    }

    ComPtr<IDXGISurface> dxgiSurface;
    if (!CheckHr(m_texture.As(&dxgiSurface), L"OrbTexture->IDXGISurface")) {
        return false;
    }

    D2D1_BITMAP_PROPERTIES1 props{};
    props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    props.bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
    props.dpiX = 96.0f;
    props.dpiY = 96.0f;
    return CheckHr(d2dCtx->CreateBitmapFromDxgiSurface(dxgiSurface.Get(), &props, &m_d2dBitmap),
                   L"CreateBitmapFromDxgiSurface(Orb)");
}

void CoreOrbShader::Update(GraphicsDevice& gfx, const OrbRenderParams& params) {
    if (!m_ready) {
        return;
    }
    auto* d3dCtx = gfx.D3DContext();
    if (!d3dCtx) {
        return;
    }

    // Update shader constants.
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(d3dCtx->Map(m_cbuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        OrbConstants cb{};
        cb.time = params.time;
        cb.energy = Clamp(params.energy, 0.0f, 2.5f);
        cb.pointerDirX = Clamp(params.pointerDir.x, -1.0f, 1.0f);
        cb.pointerDirY = Clamp(params.pointerDir.y, -1.0f, 1.0f);
        cb.colorR = params.color.r;
        cb.colorG = params.color.g;
        cb.colorB = params.color.b;
        std::memcpy(mapped.pData, &cb, sizeof(cb));
        d3dCtx->Unmap(m_cbuffer.Get(), 0);
    }

    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11RenderTargetView* rtv = m_rtv.Get();
    d3dCtx->OMSetRenderTargets(1, &rtv, nullptr);
    d3dCtx->ClearRenderTargetView(rtv, clearColor);

    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(kTextureSize);
    vp.Height = static_cast<float>(kTextureSize);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    d3dCtx->RSSetViewports(1, &vp);

    d3dCtx->IASetInputLayout(nullptr);
    d3dCtx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d3dCtx->VSSetShader(m_vs.Get(), nullptr, 0);
    d3dCtx->PSSetShader(m_ps.Get(), nullptr, 0);
    ID3D11Buffer* cbs[1] = {m_cbuffer.Get()};
    d3dCtx->PSSetConstantBuffers(0, 1, cbs);
    d3dCtx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    d3dCtx->RSSetState(nullptr);
    d3dCtx->OMSetDepthStencilState(nullptr, 0);

    d3dCtx->Draw(3, 0);

    // Explicitly unbind RTV before Direct2D reads the shared GPU texture.
    ID3D11RenderTargetView* nullRtv = nullptr;
    d3dCtx->OMSetRenderTargets(1, &nullRtv, nullptr);
}

void CoreOrbShader::Shutdown() noexcept {
    m_ready = false;
    m_d2dBitmap.Reset();
    m_rtv.Reset();
    m_texture.Reset();
    m_cbuffer.Reset();
    m_ps.Reset();
    m_vs.Reset();
}

}  // namespace wkak