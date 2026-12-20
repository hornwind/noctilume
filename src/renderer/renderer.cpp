#include "renderer.h"
#include <dxcore.h>
#include <algorithm>
#include <glow_vs.h>
#include <glow_particle.h>
#include <glow_ps.h>
#include <glow_aurora.h>
#include <glow_nebula.h>

Renderer::Renderer() {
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

    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    check(device->CreateRasterizerState(&rs,&raster), L"Create rasterizer");
    D3D11_BLEND_DESC bs{};
    // Keep the brighter channel for the aurora and particles.
    bs.RenderTarget[0] = {TRUE,D3D11_BLEND_ONE,D3D11_BLEND_ONE,D3D11_BLEND_OP_MAX,
        D3D11_BLEND_ONE,D3D11_BLEND_ONE,D3D11_BLEND_OP_MAX,D3D11_COLOR_WRITE_ENABLE_ALL};
    check(device->CreateBlendState(&bs,&blend), L"Create glow blend state");
    // Screen in linear RGB: source + destination * (1 - source).
    // Both trails contribute smoothly, independent of their draw order.
    bs.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bs.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
    check(device->CreateBlendState(&bs,&trailBlend), L"Create trail blend state");
    check(device->CreatePixelShader(glow_ps,sizeof glow_ps,nullptr,&glow), L"Create glow shader");
    check(device->CreatePixelShader(glow_aurora,sizeof glow_aurora,nullptr,&aurora), L"Create aurora shader");
    check(device->CreatePixelShader(glow_nebula,sizeof glow_nebula,nullptr,&nebula), L"Create nebula shader");
    setup(curves,glow_vs,sizeof glow_vs,sizeof(scene::Frame::curves),false);
    setup(lights,glow_particle,sizeof glow_particle,sizeof(scene::Frame::lights),true);
}

void Renderer::attach(Surface& surface, HWND window) {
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

void Renderer::setup(Batch& b, const void* code, size_t length, UINT bytes, bool instanced) {
    check(device->CreateVertexShader(code,length,nullptr,&b.shader), L"Create vertex shader");
    const auto type = instanced ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA;
    const UINT step = instanced ? 1u : 0u;
    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,type,step},
        {"TEXCOORD",0,instanced ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT,0,8,type,step},
        {"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,D3D11_APPEND_ALIGNED_ELEMENT,type,step},
        {"TEXCOORD",1,DXGI_FORMAT_R32G32B32_FLOAT,0,D3D11_APPEND_ALIGNED_ELEMENT,type,step}
    };
    check(device->CreateInputLayout(layout,instanced ? 3u : 4u,code,length,&b.layout), L"Create input layout");
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = bytes;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(device->CreateBuffer(&desc,nullptr,&b.buffer), L"Allocate geometry");
}

void Renderer::resize(Surface& surface, UINT width, UINT height) {
    const double scale = std::min({1.,1920./width,1080./height});
    width = std::max(1u,UINT(width*scale + .5));
    height = std::max(1u,UINT(height*scale + .5));
    context->OMSetRenderTargets(0,nullptr,nullptr);
    surface.target.Reset();
    check(surface.chain->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,
        DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT), L"Resize swap chain");
    Ptr<ID3D11Texture2D> texture;
    check(surface.chain->GetBuffer(0,IID_PPV_ARGS(&texture)), L"Access back buffer");
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    check(device->CreateRenderTargetView(texture.Get(),&view,&surface.target), L"Create sRGB view");
    surface.viewport = {0,0,float(width),float(height),0,1};
}

void Renderer::upload(Batch& b, const void* data, UINT stride, UINT count) {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(b.buffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped), L"Stream geometry");
    memcpy(mapped.pData,data,stride*count);
    context->Unmap(b.buffer.Get(),0);
    constexpr UINT offset = 0;
    context->IASetInputLayout(b.layout.Get());
    context->IASetVertexBuffers(0,1,b.buffer.GetAddressOf(),&stride,&offset);
    context->VSSetShader(b.shader.Get(),nullptr,0);
}

void Renderer::draw(Surface& surface, const scene::Frame* frame) {
    constexpr float black[] = {0,0,0,1};
    context->ClearRenderTargetView(surface.target.Get(),black);
    if (frame) {
        context->OMSetRenderTargets(1,surface.target.GetAddressOf(),nullptr);
        context->OMSetBlendState(blend.Get(),nullptr,~0u);
        context->RSSetState(raster.Get());
        context->RSSetViewports(1,&surface.viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        if (frame->vertices) {
            upload(curves,frame->curves.data(),sizeof(scene::Vertex),frame->vertices);
            context->PSSetShader(aurora.Get(),nullptr,0);
            context->Draw(frame->vertices,0);
        }
        if (frame->particles) {
            context->PSSetShader(glow.Get(),nullptr,0);
            upload(lights,frame->lights.data(),sizeof(scene::Particle),frame->particles);
            if (frame->trailSamples) {
                context->OMSetBlendState(trailBlend.Get(),nullptr,~0u);
                context->DrawInstanced(4,frame->trailSamples,0,0);
            }
            const UINT points = frame->particles - frame->nebulae;
            if (frame->nebulae) {
                context->OMSetBlendState(trailBlend.Get(),nullptr,~0u);
                context->PSSetShader(nebula.Get(),nullptr,0);
                context->DrawInstanced(4,frame->nebulae,0,points);
                context->PSSetShader(glow.Get(),nullptr,0);
            }
            if (points > frame->trailSamples) {
                context->OMSetBlendState(blend.Get(),nullptr,~0u);
                context->DrawInstanced(4,points-frame->trailSamples,0,frame->trailSamples);
            }
        }
    }
    check(surface.chain->Present(1,0), L"Present frame");
}
