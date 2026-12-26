#pragma once
#include "runtime/graphics.h"
#include "simulation/scene.h"

class Renderer : public Graphics {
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
    Renderer();
    void draw(Surface&, const scene::Frame& frame);
};
