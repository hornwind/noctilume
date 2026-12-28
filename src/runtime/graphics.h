#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

struct Failure { HRESULT code; const wchar_t* operation; };
inline void check(HRESULT hr, const wchar_t* operation) {
    if (FAILED(hr)) throw Failure{hr,operation};
}

class Graphics {
protected:
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> context;
    Ptr<IDXGIFactory6> factory;

public:
    struct Surface {
    private:
        friend class Graphics;
        Ptr<IDXGISwapChain2> chain;
        Ptr<ID3D11RenderTargetView> target;
        Ptr<ID3D11Texture2D> back;
        D3D11_VIEWPORT viewport{};
    public:
        const D3D11_VIEWPORT& bounds() const { return viewport; }
        ID3D11Texture2D* backBuffer() const { return back.Get(); }
        void bindTarget(ID3D11DeviceContext* ctx, ID3D11DepthStencilView* depth = nullptr) const {
            ctx->OMSetRenderTargets(1,target.GetAddressOf(),depth);
        }
        HANDLE latency() const { return chain->GetFrameLatencyWaitableObject(); }
    };

    Graphics();
    void attach(Surface&, HWND window);
    void resize(Surface&, UINT width, UINT height);
    void begin(Surface&);
    void present(Surface&);
};
