#include "renderer.h"
#include <waves_atmosphere.h>
#include <waves_shade.h>
#include <waves_sky.h>
#include <waves_surface.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {
constexpr unsigned columns = 256, rows = 224, side = 512;
constexpr unsigned length = 8192;
constexpr double tau = 2 * std::numbers::pi;

struct Parameters {
    float aspect, altitude, pitchSin, pitchCos;
    float eyeX, yawSin, yawCos, daylight;
    float coastZ, tileZ, seedX, seedY;
    float swell, breaker, chop, tide;
    float drift, wash, wind, curtain;
    float columnsPerRow, rowCount, skyGlow, band;
};

uint32_t mixBits(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

float unit(uint32_t x) {
    return (mixBits(x) >> 8) * (1.f / 16777216.f);
}

// Sample independent, nested scales along the coast. The same centerline
// guides the camera and the mesh, but the camera ignores small inlets.
float coastalNoise(double z, unsigned span, unsigned channel) {
    const double cell = z/span;
    const int i = int(std::floor(cell));
    const float t = float(cell-i);
    auto knot = [=](int j) {
        return unit((unsigned(j) & (length/span-1)) + channel*length);
    };
    return std::lerp(knot(i),knot(i+1),t*t*(3-2*t));
}

float centerline(double z) {
    return 32*(coastalNoise(z,256,1)-.5f) + 17*(coastalNoise(z,64,2)-.5f)
         + 9*(coastalNoise(z,32,3)-.5f) + 3.4f*(coastalNoise(z,16,4)-.5f);
}

struct Shore {
    float position, exposure, bluff, shelf;
};

std::vector<Shore> makeProfile() {
    std::vector<Shore> coast(length);
    for (unsigned i = 0; i < length; ++i) {
        const float exposure = coastalNoise(i,32,5);
        coast[i] = {centerline(i) + (coastalNoise(i,8,6)-.5f)*(.7f+1.6f*exposure),
                    exposure,coastalNoise(i,64,7),coastalNoise(i,16,8)};
    }
    return coast;
}

// Periodic, smooth value noise with an integral number of cells per tile.
float field(unsigned x, unsigned y, unsigned cell, unsigned salt) {
    const unsigned mask = side/cell - 1;
    auto corner = [=](unsigned i, unsigned j) {
        return unit((i & mask) + side*(j & mask) + salt) - .5f;
    };
    auto weight = [=](unsigned i) {
        const float u = float(i % cell) / cell;
        return u*u*(3 - 2*u);
    };
    const unsigned i = x/cell, j = y/cell;
    return std::lerp(std::lerp(corner(i,j),corner(i+1,j),weight(x)),
                     std::lerp(corner(i,j+1),corner(i+1,j+1),weight(x)),weight(y));
}

// Pack speckle, turbulent relief, foam filaments and smooth swells together.
std::vector<uint32_t> makeNoise() {
    std::vector<uint32_t> pixels(side*side);
    auto byte = [](float x) { return uint32_t(255.f*std::clamp(x,0.f,1.f) + .5f); };
    for (unsigned y = 0; y < side; ++y) {
        for (unsigned x = 0; x < side; ++x) {
            const float a = field(x,y,32,1u<<20);
            const float b = field(x,y,16,2u<<20);
            const float c = field(x,y,8,3u<<20);
            const float d = field(x,y,4,4u<<20);
            const float e = field(x,y,2,5u<<20);
            const float relief = .70f*a + .40f*b + .24f*c + .14f*d + .08f*e;
            const float vein = std::min(std::abs(b + .36f*c + .16f*d),
                                        std::abs(c + .43f*d + .19f*e));
            const unsigned i = y*side+x;
            pixels[i] = byte(unit(i)) | byte(.5f+relief)<<8 |
                        byte(1.f-12.f*vein)<<16 | byte(.5f+a)<<24;
        }
    }
    return pixels;
}

Parameters flight(float aspect, double seconds, uint32_t seed) {
    // Reduce phases before conversion to float. All spatial harmonics meet
    // across the 8192 m origin shift, and texture motion wraps in whole tiles.
    auto cycle = [=](double period) { return std::fmod(seconds/period,1.); };
    auto phase = [&](double period) { return float(tau*cycle(period)); };
    const double z = std::fmod(length*double(unit(seed)) + .83*seconds,double(length));
    const double rise = .5 - .5*std::cos(phase(113.) + .42*std::sin(phase(79.)));
    const float climb = float(rise*rise*(3.-2.*rise));
    const float altitude = 1.65f + 12.f*climb + .09f*std::sin(phase(19.));
    const float pitch = .285f + .115f*climb;
    const float heading = std::atan((centerline(z+21)-centerline(z-9))/30);
    const float yaw = -.37f + .69f*heading;
    const float x = .5f*centerline(z) + .25f*(centerline(z-4)+centerline(z+4))
                  + .98f + .31f*altitude;
    const float daylight = std::clamp(.46f + .64f*std::cos(phase(480.)),0.f,1.f);
    return {aspect,altitude,std::sin(pitch),std::cos(pitch),
            x,std::sin(yaw),std::cos(yaw),daylight*daylight*(3-2*daylight),
            float(z),float(std::fmod(z,256.)),unit(seed+1),unit(seed+2),
            phase(14.7),phase(10.3),phase(6.3),phase(31.),
            float(cycle(184.)),float(cycle(119.)),float(cycle(720.)),float(cycle(183.)),
            float(columns),float(rows),phase(53.),phase(137.)};
}
}

Coast::Coast() {
    check(device->CreateVertexShader(waves_sky,sizeof waves_sky,nullptr,&sky),L"Create sky shader");
    check(device->CreateVertexShader(waves_surface,sizeof waves_surface,nullptr,&surface),L"Create coast shader");
    check(device->CreatePixelShader(waves_atmosphere,sizeof waves_atmosphere,nullptr,&atmosphere),L"Create atmosphere shader");
    check(device->CreatePixelShader(waves_shade,sizeof waves_shade,nullptr,&shade),L"Create surf shader");

    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Parameters);
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(device->CreateBuffer(&cb,nullptr,&constants),L"Create flight parameters");

    // Both axes include their ends. Draw near rows first for early depth rejection.
    static_assert((columns+1)*(rows+1) <= 65536);
    std::vector<uint16_t> grid;
    grid.reserve(columns*rows*6);
    for (unsigned j = 1; j <= rows; ++j) {
        for (unsigned i = 0; i < columns; ++i) {
            const unsigned k = j*(columns+1)+i;
            for (unsigned v : {k,k+1,k-columns-1,k-columns-1,k+1,k-columns})
                grid.push_back(static_cast<uint16_t>(v));
        }
    }
    D3D11_BUFFER_DESC ib{};
    ib.ByteWidth = UINT(grid.size()*sizeof(uint16_t));
    ib.Usage = D3D11_USAGE_IMMUTABLE;
    ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{grid.data()};
    check(device->CreateBuffer(&ib,&data,&indices),L"Create coast grid");

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = side;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    Ptr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc,nullptr,&texture),L"Create sea noise");
    check(device->CreateShaderResourceView(texture.Get(),nullptr,&noise),L"Create sea noise view");
    context->UpdateSubresource(texture.Get(),0,nullptr,makeNoise().data(),side*4,0);
    context->GenerateMips(noise.Get());
    D3D11_TEXTURE1D_DESC strip{};
    strip.Width = length;
    strip.MipLevels = strip.ArraySize = 1;
    strip.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    strip.Usage = D3D11_USAGE_IMMUTABLE;
    strip.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Ptr<ID3D11Texture1D> coastline;
    const auto shore = makeProfile();
    D3D11_SUBRESOURCE_DATA samples{shore.data()};
    check(device->CreateTexture1D(&strip,&samples,&coastline),L"Create coastal profile");
    check(device->CreateShaderResourceView(coastline.Get(),nullptr,&profile),L"Create coastal profile view");
    D3D11_SAMPLER_DESC ss{};
    ss.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    ss.MaxLOD = D3D11_FLOAT32_MAX;
    check(device->CreateSamplerState(&ss,&sampler),L"Create sea sampler");
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    check(device->CreateRasterizerState(&rs,&raster),L"Create coast rasterizer");

    preparePlants();
    context->RSSetState(raster.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R16_UINT,0);
    context->VSSetConstantBuffers(0,1,constants.GetAddressOf());
    context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
    context->VSSetShaderResources(0,1,noise.GetAddressOf());
    context->VSSetShaderResources(1,1,profile.GetAddressOf());
    context->PSSetShaderResources(0,1,noise.GetAddressOf());
    context->VSSetSamplers(0,1,sampler.GetAddressOf());
    context->PSSetSamplers(0,1,sampler.GetAddressOf());
}

void Coast::bindGround(Surface& target, Depth& depth) {
    const UINT w = UINT(target.bounds().Width), h = UINT(target.bounds().Height);
    if (depth.width != w || depth.height != h) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_D16_UNORM;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        Ptr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc,nullptr,&texture),L"Create island depth buffer");
        check(device->CreateDepthStencilView(texture.Get(),nullptr,depth.view.ReleaseAndGetAddressOf()),
              L"Create island depth view");
        depth.width = w;
        depth.height = h;
    }
    context->ClearDepthStencilView(depth.view.Get(),D3D11_CLEAR_DEPTH,1.f,0);
    target.bindTarget(context.Get(),depth.view.Get());
}

void Coast::draw(Surface& target, Depth& depth, float aspect, double seconds, uint32_t seed) {
    const auto p = flight(aspect,seconds,seed);
    context->UpdateSubresource(constants.Get(),0,nullptr,&p,0,0);
    context->IASetInputLayout(nullptr);
    context->VSSetShader(sky.Get(),nullptr,0);
    context->PSSetShader(atmosphere.Get(),nullptr,0);
    context->Draw(3,0);
    bindGround(target,depth);
    context->VSSetShader(surface.Get(),nullptr,0);
    context->PSSetShader(shade.Get(),nullptr,0);
    context->DrawIndexed(columns*rows*6,0,0);
    drawPlants();
}
