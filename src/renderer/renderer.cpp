#include "renderer.h"
#include <dxcore.h>
#include <algorithm>
#include <glow_vs.h>
#include <glow_particle.h>
#include <glow_ps.h>
#include <glow_aurora.h>
#include <glow_nebula.h>
#include <glow_nucleus.h>
#include <glow_nucleusps.h>
#include <glow_lens.h>
#include <glow_lensps.h>
#include <cstddef>
#include <cmath>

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
    bs.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bs.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bs.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    check(device->CreateBlendState(&bs,&lensBlend), L"Create lens blend state");
    check(device->CreatePixelShader(glow_ps,sizeof glow_ps,nullptr,&glow), L"Create glow shader");
    check(device->CreatePixelShader(glow_aurora,sizeof glow_aurora,nullptr,&aurora), L"Create aurora shader");
    check(device->CreatePixelShader(glow_nebula,sizeof glow_nebula,nullptr,&nebula), L"Create nebula shader");
    check(device->CreatePixelShader(glow_nucleusps,sizeof glow_nucleusps,nullptr,&nucleusPixel), L"Create nucleus shader");
    check(device->CreateVertexShader(glow_lens,sizeof glow_lens,nullptr,&lensVertex), L"Create lens vertex shader");
    check(device->CreatePixelShader(glow_lensps,sizeof glow_lensps,nullptr,&lensPixel), L"Create lens pixel shader");
    check(device->CreateVertexShader(glow_nucleus,sizeof glow_nucleus,nullptr,&nuclei.shader), L"Create nucleus vertex shader");
    const D3D11_INPUT_ELEMENT_DESC nucleusLayout[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,UINT(offsetof(scene::Nucleus,center)),D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,UINT(offsetof(scene::Nucleus,radius)),D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",1,DXGI_FORMAT_R32G32_FLOAT,0,UINT(offsetof(scene::Nucleus,axis)),D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",2,DXGI_FORMAT_R32G32_FLOAT,0,UINT(offsetof(scene::Nucleus,stretch)),D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,UINT(offsetof(scene::Nucleus,color)),D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",3,DXGI_FORMAT_R32_FLOAT,0,UINT(offsetof(scene::Nucleus,phase)),D3D11_INPUT_PER_INSTANCE_DATA,1}
    };
    check(device->CreateInputLayout(nucleusLayout,UINT(std::size(nucleusLayout)),glow_nucleus,sizeof glow_nucleus,&nuclei.layout), L"Create nucleus layout");
    D3D11_BUFFER_DESC nucleusBuffer{};
    nucleusBuffer.ByteWidth = sizeof(scene::Frame::nuclei);
    nucleusBuffer.Usage = D3D11_USAGE_DYNAMIC;
    nucleusBuffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    nucleusBuffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(device->CreateBuffer(&nucleusBuffer,nullptr,&nuclei.buffer), L"Allocate nuclei");
    D3D11_TEXTURE2D_DESC scratch{};
    scratch.Width = scratch.Height = 640;
    scratch.MipLevels = scratch.ArraySize = 1;
    scratch.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    scratch.SampleDesc.Count = 1;
    scratch.Usage = D3D11_USAGE_DEFAULT;
    scratch.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    check(device->CreateTexture2D(&scratch,nullptr,&lensTexture), L"Allocate lens crop");
    check(device->CreateShaderResourceView(lensTexture.Get(),nullptr,&lensView), L"Create lens view");
    D3D11_BUFFER_DESC constants{};
    constants.ByteWidth = 25 * 5 * 4 * sizeof(float);
    constants.Usage = D3D11_USAGE_DEFAULT;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(device->CreateBuffer(&constants,nullptr,&lensConstants), L"Allocate lens constants");
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    check(device->CreateSamplerState(&sampler,&lensSampler), L"Create lens sampler");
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
        if (frame->nucleusCount) {
            upload(nuclei,frame->nuclei.data(),sizeof(scene::Nucleus),frame->nucleusCount);
            context->PSSetShader(nucleusPixel.Get(),nullptr,0);
            context->OMSetBlendState(trailBlend.Get(),nullptr,~0u);
            context->DrawInstanced(4,frame->nucleusCount,0,0);
            context->OMSetBlendState(blend.Get(),nullptr,~0u);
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
    if (frame && frame->lensCount) {
        // Copy disjoint crops together. Split overlapping crops while the
        // draw budget allows so a later lens can see the preceding one.
        struct alignas(16) LensRecord {
            float center[4], motion[4], crop[4], viewport[4], appearance[4];
        };
        constexpr unsigned capacity = 25;
        static_assert(scene::maxBodies <= 5*capacity);
        static_assert(sizeof(LensRecord) == 80);
        LensRecord records[capacity]{};
        D3D11_BOX boxes[capacity]{};
        unsigned count = 0, batches = 0;
        const int width = int(surface.viewport.Width), height = int(surface.viewport.Height);
        const auto flush = [&]() {
            if (!count) return;
            context->OMSetRenderTargets(0,nullptr,nullptr);
            for (unsigned j = 0; j < count; ++j) {
                context->CopySubresourceRegion(lensTexture.Get(),0,(j%5)*128,(j/5)*128,0,
                                               surface.back.Get(),0,&boxes[j]);
            }
            context->UpdateSubresource(lensConstants.Get(),0,nullptr,records,0,0);
            context->OMSetRenderTargets(1,surface.target.GetAddressOf(),nullptr);
            context->OMSetBlendState(lensBlend.Get(),nullptr,~0u);
            context->IASetInputLayout(nullptr);
            context->VSSetShader(lensVertex.Get(),nullptr,0);
            context->VSSetConstantBuffers(0,1,lensConstants.GetAddressOf());
            context->PSSetConstantBuffers(0,1,lensConstants.GetAddressOf());
            context->PSSetShader(lensPixel.Get(),nullptr,0);
            context->PSSetShaderResources(0,1,lensView.GetAddressOf());
            context->PSSetSamplers(0,1,lensSampler.GetAddressOf());
            context->DrawInstanced(4,count,0,0);
            ID3D11ShaderResourceView* empty = nullptr;
            context->PSSetShaderResources(0,1,&empty);
            count = 0;
            ++batches;
        };
        for (unsigned i = 0; i < frame->lensCount; ++i) {
            const auto& lens = frame->lenses[i];
            const float radius = std::min(lens.radius * height * .5f,14.75f);
            if (!(radius > 1.f && lens.opacity > 0.f)) continue;
            const float cx = (lens.center.x + 1.f) * width * .5f;
            const float cy = (1.f - lens.center.y) * height * .5f;
            const int extent = int(std::ceil(radius * 4.f + 2.f));
            const int left = std::max(0,int(std::floor(cx))-extent);
            const int top = std::max(0,int(std::floor(cy))-extent);
            const int right = std::min(width,int(std::ceil(cx))+extent);
            const int bottom = std::min(height,int(std::ceil(cy))+extent);
            if (right <= left || bottom <= top) continue;
            const D3D11_BOX box{UINT(left),UINT(top),0,UINT(right),UINT(bottom),1};
            bool overlap = false;
            for (unsigned j = 0; j < count && !overlap; ++j) {
                const auto& b = boxes[j];
                overlap = box.left < b.right && box.right > b.left &&
                          box.top < b.bottom && box.bottom > b.top;
            }
            // Reserve enough slots for every remaining lens before splitting.
            // When the budget is tight, overlapping instances share the crop
            // snapshot and their alpha blending preserves frame order.
            if (overlap && batches < 4 &&
                frame->lensCount - i <= capacity * (4 - batches)) flush();
            const unsigned tileX = (count%5)*128, tileY = (count/5)*128;
            records[count] = {{cx,cy,radius,lens.opacity},
                              {lens.heat,lens.phase,lens.direction,lens.gain},
                              {float(left),float(top),float(right),float(bottom)},
                              {float(width),float(height),float(tileX),float(tileY)},
                              {lens.tilt,lens.flow,0,0}};
            boxes[count++] = box;
            if (count == capacity) flush();
        }
        flush();
    }
    check(surface.chain->Present(1,0), L"Present frame");
}
