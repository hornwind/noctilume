#pragma once
#include "runtime/graphics.h"
#include <cstdint>

class Coast final : public Graphics {
public:
    Coast();
    void draw(float aspect, double seconds, uint32_t seed);

private:
    Ptr<ID3D11VertexShader> sky, surface;
    Ptr<ID3D11PixelShader> atmosphere, shade;
    Ptr<ID3D11Buffer> constants, indices;
    Ptr<ID3D11ShaderResourceView> noise, profile;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11RasterizerState> raster;
};
