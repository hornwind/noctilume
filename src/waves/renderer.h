#pragma once
#include "runtime/graphics.h"
#include <cstdint>

class Coast final : public Graphics {
public:
    struct Depth {
        Ptr<ID3D11DepthStencilView> view;
        UINT width = 0, height = 0;
    };
    Coast();
    void draw(Surface& target, Depth& depth, float aspect, double seconds, uint32_t seed);

private:
    void preparePlants();
    void drawPlants();
    void bindGround(Surface& target, Depth& depth);
    Ptr<ID3D11VertexShader> sky, surface, plant;
    Ptr<ID3D11PixelShader> atmosphere, shade, foliage;
    Ptr<ID3D11Buffer> constants, indices, plants;
    Ptr<ID3D11InputLayout> plantLayout;
    UINT palmCount = 0, bushCount = 0, grassCount = 0;
    Ptr<ID3D11ShaderResourceView> noise, profile;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11RasterizerState> raster;
};
