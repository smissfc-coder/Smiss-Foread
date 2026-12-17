#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>

#include "Frame.h"

class Renderer {
public:
    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void upload(const Frame& f);
    void draw();

private:
    bool createTexture(uint32_t texW, uint32_t texH);
    bool createBackbufferView();

    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> dev_;
    Ptr<ID3D11DeviceContext> ctx_;
    Ptr<IDXGISwapChain1> swap_;
    Ptr<ID3D11RenderTargetView> rtv_;
    Ptr<ID3D11Texture2D> tex_;
    Ptr<ID3D11ShaderResourceView> srv_;
    Ptr<ID3D11VertexShader> vs_;
    Ptr<ID3D11PixelShader> ps_;
    Ptr<ID3D11Buffer> cb_;
    uint32_t texW_ = 0;
    uint32_t texH_ = 0;
    UINT winW_ = 0;
    UINT winH_ = 0;
};
