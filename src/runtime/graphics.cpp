#include "graphics.h"
#include <dxcore.h>
#include <algorithm>

Graphics::Graphics() {
    Ptr<IDXCoreAdapterFactory> core;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), L"Create DXGI factory");
    check(DXCoreCreateAdapterFactory(IID_PPV_ARGS(&core)), L"Create DXCore factory");
    const auto tryDevice = [this](IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& desc) {
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr,
            D3D11_CREATE_DEVICE_SINGLETHREADED, &level, 1, D3D11_SDK_VERSION,
            &device, nullptr, &context))) return false;
        OutputDebugStringW(desc.Description);
        OutputDebugStringW(L"\n");
        return true;
    };
    Ptr<IDXGIAdapter1> discrete;
    DXGI_ADAPTER_DESC1 discreteDesc{};
    UINT hardwareCount = 0;
    bool inventoryComplete = true;
    for (UINT i = 0;; ++i) {
        Ptr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapterByGpuPreference(i,
            DXGI_GPU_PREFERENCE_MINIMUM_POWER, IID_PPV_ARGS(&adapter));
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        check(hr, L"Enumerate graphics adapters");
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) {
            inventoryComplete = false;
            continue;
        }
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        // Count before filtering so an unverified second GPU blocks discrete use.
        ++hardwareCount;
        Ptr<IDXCoreAdapter> candidate;
        bool hardware = false, integrated = false;
        LUID id{};
        if (FAILED(core->GetAdapterByLuid(desc.AdapterLuid, IID_PPV_ARGS(&candidate))) ||
            FAILED(candidate->GetProperty(DXCoreAdapterProperty::IsHardware, &hardware)) ||
            FAILED(candidate->GetProperty(DXCoreAdapterProperty::IsIntegrated, &integrated)) ||
            FAILED(candidate->GetProperty(DXCoreAdapterProperty::InstanceLuid, &id)) ||
            !hardware || id.LowPart != desc.AdapterLuid.LowPart ||
            id.HighPart != desc.AdapterLuid.HighPart) continue;
        if (integrated) {
            if ((desc.VendorId == 0x8086 || desc.VendorId == 0x1002) &&
                tryDevice(adapter.Get(), desc)) break;
        } else if (hardwareCount == 1) {
            discrete = adapter;
            discreteDesc = desc;
        }
    }
    if (!device && inventoryComplete && hardwareCount == 1 && discrete)
        tryDevice(discrete.Get(), discreteDesc);
    if (!device) throw Failure{DXGI_ERROR_UNSUPPORTED,
        L"D3D11 requires a verified Intel or AMD integrated GPU or a sole discrete GPU"};
}

void Graphics::attach(Surface& surface, HWND window) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    Ptr<IDXGISwapChain1> base;
    check(factory->CreateSwapChainForHwnd(device.Get(),window,&desc,nullptr,nullptr,&base), L"Create swap chain");
    check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), L"Disable exclusive fullscreen");
    check(base.As(&surface.chain), L"Access swap chain");
    check(surface.chain->SetMaximumFrameLatency(1), L"Set frame latency");
}

void Graphics::resize(Surface& surface, UINT width, UINT height) {
    const double scale = std::min({1.,1920./width,1080./height});
    width = std::max(1u,UINT(width*scale + .5));
    height = std::max(1u,UINT(height*scale + .5));
    context->OMSetRenderTargets(0,nullptr,nullptr);
    surface.target.Reset();
    surface.back.Reset();
    check(surface.chain->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,
        DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT), L"Resize swap chain");
    check(surface.chain->GetBuffer(0,IID_PPV_ARGS(&surface.back)), L"Access back buffer");
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    check(device->CreateRenderTargetView(surface.back.Get(),&view,&surface.target), L"Create sRGB view");
    surface.viewport = {0,0,float(width),float(height),0,1};
}

void Graphics::begin(Surface& surface) {
    constexpr float black[] = {0,0,0,1};
    surface.bindTarget(context.Get());
    context->RSSetViewports(1,&surface.viewport);
    context->ClearRenderTargetView(surface.target.Get(),black);
}

void Graphics::present(Surface& surface) {
    check(surface.chain->Present(1,0), L"Present frame");
}
