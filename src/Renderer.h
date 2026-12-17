#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <utility>

#include "Frame.h"

class Renderer {
public:
    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void upload(const Frame& f);
    void draw();

    // Lets another renderer (libmpv) draw into the back buffer, then presents.
    void drawExternal(const std::function<void(ID3D11Texture2D*)>& fn);
    ID3D11Device* device() const { return dev_.Get(); }
    ID3D11DeviceContext* context() const { return ctx_.Get(); }
    void setRangeOverride(int mode) { rangeMode_ = mode; }  // 0 auto, 1 full, 2 limited

    // Same as draw()/drawExternal() but runs the overlay callback (UI) before presenting.
    void setOverlay(std::function<void()> fn) { overlay_ = std::move(fn); }
    void drawWithOverlay();
    void drawExternalWithOverlay(const std::function<void(ID3D11Texture2D*)>& fn);

private:
    bool createTexture(uint32_t texW, uint32_t texH);
    bool createBackbufferView();
    void runOverlay();

    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> dev_;
    Ptr<ID3D11DeviceContext> ctx_;
    Ptr<IDXGISwapChain1> swap_;
    Ptr<ID3D11Texture2D> bb_;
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
    int rangeMode_ = 0;
    std::function<void()> overlay_;
};
