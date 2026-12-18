#pragma once
#include <array>
#include <cstdint>
#include <DirectXMath.h>

namespace scene {
struct Vertex {
    DirectX::XMFLOAT2 position;
    float across;
    DirectX::XMFLOAT3 color;
};

struct Particle {
    DirectX::XMFLOAT2 center, radius;
    DirectX::XMFLOAT3 color;
};

constexpr int segments = 96;
constexpr int curtainSegments = 320;
struct Frame {
    std::array<Vertex, 4 * (2 * (segments + 1) + 2) + 2 * (2 * (curtainSegments + 1) + 2)> curves;
    std::array<Particle, 80 + 2 * 64> lights;
    unsigned vertices = 0, particles = 0, ribbonVertices = 0;
};

class Scene {
    struct Burst { double start; uint32_t key; };
    uint32_t seed;
    double changeAt{}, transitionStart{};
    uint32_t composition{}, incoming{};
    Burst older{}, previous{}, next{};
public:
    explicit Scene(uint32_t initialSeed);
    void sample(Frame& frame, double seconds, float aspect, bool aurora,
                float brightness, double colorTime);
};
}





