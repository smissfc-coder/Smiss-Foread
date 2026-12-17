#include "Renderer.h"

void Renderer::runOverlay() {
    if (!overlay_ || !rtv_) return;
    ID3D11RenderTargetView* rtv = rtv_.Get();
    ctx_->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp = {0.0f, 0.0f, static_cast<float>(winW_), static_cast<float>(winH_), 0.0f, 1.0f};
    ctx_->RSSetViewports(1, &vp);
    overlay_();
}

void Renderer::drawWithOverlay() {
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

    runOverlay();
    swap_->Present(1, 0);
}

void Renderer::drawExternalWithOverlay(const std::function<void(ID3D11Texture2D*)>& fn) {
    if (!bb_ || winW_ == 0 || winH_ == 0) return;
    fn(bb_.Get());
    runOverlay();
    swap_->Present(1, 0);
}
