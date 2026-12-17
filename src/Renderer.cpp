#include "Renderer.h"

#include <d3dcompiler.h>

#include <cstring>
#include <cstdio>

static const char* kShader = R"hlsl(
cbuffer Params : register(b0) { float fullRange; float3 pad; };
Texture2D<float4> yuy2 : register(t0);

struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uv;
    return o;
}

float4 PSMain(VSOut i) : SV_Target {
    uint w, h, levels;
    yuy2.GetDimensions(0, w, h, levels);
    uint px = min((uint)(i.uv.x * (w * 2)), w * 2 - 1);
    uint py = min((uint)(i.uv.y * h), h - 1);
    uint cx = px >> 1;

    float4 t0 = yuy2.Load(int3(cx, py, 0));
    float y = (px & 1) ? t0.b : t0.r;
    float2 c = t0.ga;
    if (px & 1) {
        float4 t1 = yuy2.Load(int3(min(cx + 1, w - 1), py, 0));
        c = 0.5 * (c + t1.ga);
    }

    float Y, Cb, Cr;
    if (fullRange > 0.5) {
        Y = y; Cb = c.x - 0.5; Cr = c.y - 0.5;
    } else {
        Y = (y - 16.0 / 255.0) * (255.0 / 219.0);
        Cb = (c.x - 128.0 / 255.0) * (255.0 / 224.0);
        Cr = (c.y - 128.0 / 255.0) * (255.0 / 224.0);
    }
    float3 rgb;
    rgb.r = Y + 1.5748 * Cr;
    rgb.g = Y - 0.1873 * Cb - 0.4681 * Cr;
    rgb.b = Y + 1.8556 * Cb;
    return float4(saturate(rgb), 1.0);
}
)hlsl";

static bool compile(const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
    Microsoft::WRL::ComPtr<ID3DBlob> err;
    HRESULT hr = D3DCompile(kShader, std::strlen(kShader), nullptr, nullptr, nullptr, entry, target, 0, 0, &out, &err);
    if (FAILED(hr)) {
        if (err) std::fprintf(stderr, "Shader error: %s\n", static_cast<const char*>(err->GetBufferPointer()));
        return false;
    }
    return true;
}

bool Renderer::init(HWND hwnd) {
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                 D3D11_SDK_VERSION, &dev_, nullptr, &ctx_))) return false;

    Ptr<IDXGIDevice> dxgiDev;
    Ptr<IDXGIAdapter> adapter;
    Ptr<IDXGIFactory2> factory;
    if (FAILED(dev_.As(&dxgiDev))) return false;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(factory->CreateSwapChainForHwnd(dev_.Get(), hwnd, &sd, nullptr, nullptr, &swap_))) return false;
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    if (!createBackbufferView()) return false;

    Ptr<ID3DBlob> vsBlob, psBlob;
    if (!compile("VSMain", "vs_5_0", vsBlob) || !compile("PSMain", "ps_5_0", psBlob)) return false;
    if (FAILED(dev_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_))) return false;
    if (FAILED(dev_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_))) return false;

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    float init[4] = {0, 0, 0, 0};
    D3D11_SUBRESOURCE_DATA sr = {init, 0, 0};
    return SUCCEEDED(dev_->CreateBuffer(&bd, &sr, &cb_));
}

bool Renderer::createBackbufferView() {
    if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&bb_)))) return false;
    if (FAILED(dev_->CreateRenderTargetView(bb_.Get(), nullptr, &rtv_))) return false;
    DXGI_SWAP_CHAIN_DESC1 d = {};
    swap_->GetDesc1(&d);
    winW_ = d.Width;
    winH_ = d.Height;
    return true;
}

void Renderer::resize(UINT w, UINT h) {
    if (!swap_ || w == 0 || h == 0) return;
    ctx_->OMSetRenderTargets(0, nullptr, nullptr);
    rtv_.Reset();
    bb_.Reset();
    swap_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    createBackbufferView();
}

bool Renderer::createTexture(uint32_t texW, uint32_t texH) {
    tex_.Reset();
    srv_.Reset();
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = texW;
    td.Height = texH;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev_->CreateTexture2D(&td, nullptr, &tex_))) return false;
    if (FAILED(dev_->CreateShaderResourceView(tex_.Get(), nullptr, &srv_))) return false;
    texW_ = texW;
    texH_ = texH;
    return true;
}

void Renderer::upload(const Frame& f) {
    if (f.format != PixelFormat::YUY2 || f.width == 0 || f.height == 0) return;
    if (f.data.size() < static_cast<size_t>(f.stride) * f.height) return;

    uint32_t tw = f.width / 2;
    if (!tex_ || tw != texW_ || f.height != texH_) {
        if (!createTexture(tw, f.height)) return;
    }

    bool full = (rangeMode_ == 0) ? f.fullRange : (rangeMode_ == 1);
    float params[4] = {full ? 1.0f : 0.0f, 0, 0, 0};
    ctx_->UpdateSubresource(cb_.Get(), 0, nullptr, params, 0, 0);

    D3D11_MAPPED_SUBRESOURCE m = {};
    if (FAILED(ctx_->Map(tex_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    auto* dst = static_cast<uint8_t*>(m.pData);
    for (uint32_t y = 0; y < f.height; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * m.RowPitch, f.data.data() + static_cast<size_t>(y) * f.stride, f.width * 2);
    }
    ctx_->Unmap(tex_.Get(), 0);
}

void Renderer::draw() {
    if (!rtv_ || winW_ == 0 || winH_ == 0) return;

    ID3D11RenderTargetView* rtv = rtv_.Get();
    ctx_->OMSetRenderTargets(1, &rtv, nullptr);
    const float black[4] = {0, 0, 0, 1};
    ctx_->ClearRenderTargetView(rtv, black);

    if (srv_ && texH_ > 0) {
        float srcAspect = static_cast<float>(texW_ * 2) / static_cast<float>(texH_);
        float winAspect = static_cast<float>(winW_) / static_cast<float>(winH_);
        float vw, vh;
        if (winAspect > srcAspect) {
            vh = static_cast<float>(winH_);
            vw = vh * srcAspect;
        } else {
            vw = static_cast<float>(winW_);
            vh = vw / srcAspect;
        }
        D3D11_VIEWPORT vp = {(winW_ - vw) * 0.5f, (winH_ - vh) * 0.5f, vw, vh, 0.0f, 1.0f};
        ctx_->RSSetViewports(1, &vp);
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx_->VSSetShader(vs_.Get(), nullptr, 0);
        ctx_->PSSetShader(ps_.Get(), nullptr, 0);
        ID3D11ShaderResourceView* srv = srv_.Get();
        ctx_->PSSetShaderResources(0, 1, &srv);
        ID3D11Buffer* cb = cb_.Get();
        ctx_->PSSetConstantBuffers(0, 1, &cb);
        ctx_->Draw(3, 0);
    }

    swap_->Present(1, 0);
}

void Renderer::drawExternal(const std::function<void(ID3D11Texture2D*)>& fn) {
    if (!bb_ || winW_ == 0 || winH_ == 0) return;
    fn(bb_.Get());
    swap_->Present(1, 0);
}
