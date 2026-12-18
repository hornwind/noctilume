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

constexpr int cometCount = 3;
constexpr int segments = 600;
struct Comet {
    DirectX::XMFLOAT2 position, velocity;
    float mass, hue;
    std::array<DirectX::XMFLOAT2, segments + 1> trail;
    unsigned head{}, count{};
};
constexpr int curtainSegments = 320;
constexpr int maxSamples = 6;
struct Frame {
    std::array<Vertex, 2 * (2 * (curtainSegments + 1) + 2)> curves;
    std::array<Particle, cometCount * segments * maxSamples + 80 + 3 * 64> lights;
    unsigned vertices = 0, particles = 0, trailSamples = 0;
};

class Scene {
    struct Burst { double start; uint32_t key; };
    uint32_t seed;
    std::array<Comet, cometCount> comets{};
    uint32_t generation{};
    uint64_t ticks{};
    DirectX::XMFLOAT2 focus{};
    float zoom = 1.f;
    void reframe(float aspect, float response);
    void advance(double seconds, float aspect);
    void launch(Comet& body, float angle, float aspect, uint32_t key);
    double changeAt{}, transitionStart{};
    uint32_t composition{}, incoming{};
    Burst older{}, previous{}, next{}, turn{};
    DirectX::XMFLOAT2 turnCenter{};
    void detectTurn(const Comet& c, float aspect);
public:
    explicit Scene(uint32_t initialSeed);
    void sample(Frame& frame, double seconds, float aspect, bool aurora,
                float brightness, double colorTime);
};
}
