#pragma once
#include "runtime/graphics.h"
#include "wisps.h"
#include <cstdint>
#include <memory>

double flightRoute(double seconds, uint32_t seed);

struct ArtifactSparks {
    static constexpr int sources = 30, trailStars = 4;
    static constexpr int limit = sources*(1+trailStars);
    struct Spark {
        float x, lift, z, radius;
        float power, rays, angle;
    };
    Spark sparks[limit];
    int count = 0;
};

class Coast final : public Graphics {
public:
    static constexpr float grassSetback = 8.9f;

    struct Water {
        Ptr<ID3D11ShaderResourceView> read;
        Ptr<ID3D11UnorderedAccessView> write;
    };
    struct ViewState {
        ViewState();
        ~ViewState();
        std::unique_ptr<Vegetation> vegetation;
        WispFlight wisps;
        Ptr<ID3D11DepthStencilView> view;
        UINT width = 0, height = 0;
        Water current, next;
        int64_t tick = 0;
        int row = 0, previousRow = 0;
    };
    Coast();
    void draw(Surface& target, ViewState& state, float aspect, double seconds, uint32_t seed);

private:
    friend struct Vegetation;
    friend struct WispFlight;
    void preparePlants();
    static void prepareGrove(Vegetation& grove, uint32_t seed, float along);
    static void avoidTrees(const Vegetation& grove, float origin, float height,
                           flora::Point& position, flora::Point& velocity);
    void drawPlants(Vegetation& grove, const WispField& field, int lightCount, const ArtifactSparks& sparks,
                    float along, float eye, float altitude, float yawSin, float yawCos, float aspect);
    static void plantRoot(float along, float setback, float& x, float& y);
    static float groundHeight(float along, float x);
    void bindGround(Surface& target, ViewState& state);
    void advanceSurf(ViewState& state, double seconds, uint32_t seed);
    Ptr<ID3D11ComputeShader> surf;
    Ptr<ID3D11Buffer> step;
    Ptr<ID3D11VertexShader> sky, surface, plant;
    Ptr<ID3D11PixelShader> atmosphere, shade, foliage;
    Ptr<ID3D11Buffer> constants, indices, plants;
    Ptr<ID3D11InputLayout> plantLayout;
    Ptr<ID3D11Buffer> plantIndices;
    Ptr<ID3D11ShaderResourceView> leaves;
    Ptr<ID3D11BlendState> coverage;
    Ptr<ID3D11DepthStencilState> readDepth;
    Ptr<ID3D11ShaderResourceView> noise, profile, sand;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11RasterizerState> raster;
};
