#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "simulation/scene.h"

struct Failure { HRESULT code; const wchar_t* operation; };
inline void check(HRESULT hr, const wchar_t* operation) {
    if (FAILED(hr)) throw Failure{hr,operation};
}

class Renderer {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> context;
    Ptr<IDXGIFactory6> factory;
    Ptr<ID3D11RasterizerState> raster;
    Ptr<ID3D11BlendState> blend, trailBlend, lensBlend;
    Ptr<ID3D11PixelShader> glow, aurora, nebula, nucleusPixel, lensPixel;
    Ptr<ID3D11VertexShader> lensVertex;
    Ptr<ID3D11Texture2D> lensTexture;
    Ptr<ID3D11ShaderResourceView> lensView;
    Ptr<ID3D11Buffer> lensConstants;
    Ptr<ID3D11SamplerState> lensSampler;
    struct Batch {
        Ptr<ID3D11VertexShader> shader;
        Ptr<ID3D11InputLayout> layout;
        Ptr<ID3D11Buffer> buffer;
    } curves, lights, nuclei;
    void setup(Batch&, const void*, size_t, UINT, bool);
    void upload(Batch&, const void*, UINT, UINT);
public:
    struct Surface {
    private:
        friend class Renderer;
        Ptr<IDXGISwapChain2> chain;
        Ptr<ID3D11RenderTargetView> target;
        Ptr<ID3D11Texture2D> back;
        D3D11_VIEWPORT viewport{};
    public:
        HANDLE latency() const { return chain->GetFrameLatencyWaitableObject(); }
    };
    Renderer();
    void attach(Surface&, HWND window);
    void resize(Surface&, UINT width, UINT height);
    void draw(Surface&, const scene::Frame* frame);
};
