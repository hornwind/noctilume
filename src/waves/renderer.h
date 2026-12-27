#pragma once
#include "runtime/graphics.h"
#include <cstdint>

class Coast final : public Graphics {
public:
    struct Water {
        Ptr<ID3D11ShaderResourceView> read;
        Ptr<ID3D11UnorderedAccessView> write;
    };
    struct ViewState {
        Ptr<ID3D11DepthStencilView> view;
        UINT width = 0, height = 0;
        Water current, next;
        int64_t tick = 0;
        int row = 0, previousRow = 0;
    };
    Coast();
    void draw(Surface& target, ViewState& state, float aspect, double seconds, uint32_t seed);

private:
    void preparePlants();
    void drawPlants();
    void bindGround(Surface& target, ViewState& state);
    void advanceSurf(ViewState& state, double seconds, uint32_t seed);
    Ptr<ID3D11ComputeShader> surf;
    Ptr<ID3D11Buffer> step;
    Ptr<ID3D11VertexShader> sky, surface, plant;
    Ptr<ID3D11PixelShader> atmosphere, shade, foliage;
    Ptr<ID3D11Buffer> constants, indices, plants;
    Ptr<ID3D11InputLayout> plantLayout;
    UINT palmCount = 0, bushCount = 0, grassCount = 0;
    Ptr<ID3D11ShaderResourceView> noise, profile;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11RasterizerState> raster;
};
