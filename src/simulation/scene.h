#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <DirectXMath.h>

namespace scene {
struct Vertex {
    DirectX::XMFLOAT2 position;
    float altitude;
    DirectX::XMFLOAT3 emission;
    DirectX::XMFLOAT3 dynamics;
};

struct Particle {
    DirectX::XMFLOAT2 center, radius;
    DirectX::XMFLOAT3 color;
};

constexpr unsigned defaultComets = 3, maxComets = 100;
constexpr unsigned trailBudget = 18000;
constexpr int segments = 1080;
struct Comet {
    DirectX::XMFLOAT2 position, velocity;
    float mass, hue, luminosity;
    std::array<DirectX::XMFLOAT2, segments + 1> trail;
    std::array<float, segments + 1> fadeStep;
    unsigned head{}, count{};
    bool turning{}, tracked{}, covered{};
    uint64_t reserveAt{};
};
constexpr int curtainSegments = 320;
constexpr int maxCurtains = 10, starCopies = 4; // Four sky patches plus the fixed pair during a crossfade.
constexpr int maxSamples = 6;
constexpr int starCount = 80;
constexpr int turnCapacity = 32;
constexpr int maxFireworkRateStep = 8; // Quarter stops, up to 4x.
constexpr unsigned scheduledCapacity = 7; // Up to 20 seconds of life, at least 3 seconds apart.
constexpr int sparksPerBurst = 768;
constexpr unsigned fireworkStyles = 9;
struct Frame {
    std::array<Vertex, maxCurtains * (2 * (curtainSegments + 1) + 2)> curves;
    std::array<Particle, trailBudget * maxSamples + 3 * starCount * starCopies + (scheduledCapacity + turnCapacity) * sparksPerBurst> lights;
    unsigned vertices = 0, particles = 0, trailSamples = 0, nebulae = 0;
};

DirectX::XMFLOAT2 fireworkOffset(uint32_t key, unsigned styleIndex);
void firework(Frame& frame, double age, float aspect, uint32_t key, float brightness,
              double colorTime, unsigned styleIndex, DirectX::XMFLOAT2 center,
              float zoom, bool turn, bool downward);

struct Effect {
    bool enabled = true, restart = true;
    int exposure = 0, speed = 0;
    double seconds = 0., colorTime = 0.;
    float gain = 1.f;
    void setEnabled(bool value) {
        if (value && !enabled) restart = true;
        enabled = value;
    }
    void update(double dt, double paletteDelta, float smoothing);
};

struct Effects {
    Effect comets, stars, aurora, fireworks;
    unsigned cometCount = defaultComets;
    bool tracking = false;
    bool trackingComets() const { return tracking && comets.enabled; }
    static constexpr float minZoom = .3f;
    static constexpr int zoomSteps = 14;
    int zoomStep = 0;
    unsigned cameraReset = 0;
    float targetZoom() const {
        // Keep eight steps per doubling and land exactly on the wide limit.
        return zoomStep <= -zoomSteps ? minZoom : std::exp2(zoomStep / 8.f);
    }
    int fireworkRateStep = 0;
    double fireworkRate() const { return std::exp2(fireworkRateStep * .25); }
    bool fullAurora = false;
    bool anyEnabled() const {
        return comets.enabled || stars.enabled || aurora.enabled || fireworks.enabled;
    }
};

class Scene {
    struct Burst {
        double start;
        uint32_t key;
        DirectX::XMFLOAT2 center;
        bool downward;
    };
    uint32_t seed;
    std::array<Comet, maxComets> storage{};
    unsigned cometCount = defaultComets, targetCount = defaultComets;
    std::span<Comet> activeComets() { return {storage.data(),cometCount}; }
    uint32_t generation{};
    uint64_t ticks{};
    DirectX::XMFLOAT2 focus{}, panVelocity{};
    double originX{}, originY{};
    float zoom = 1.f, groupDelay{};
    float auroraTracking{};
    unsigned cameraReset{};
    void updateCamera(float aspect, const Effects& effects, float dt);
    void selectGroup();
    void drawComets(Frame& frame, float aspect, float brightness, float colorPhase);
    void advance(double seconds, float aspect, const Effect& fireworks);
    uint64_t turnStartTick{};
    void restartFireworks();
    void restartStars();
    void launch(Comet& body, float angle, float aspect, uint32_t key, float tangentOffset);
    void launchIncoming(Comet& body, float aspect, std::span<const Comet> existing);
    std::array<Burst, scheduledCapacity> scheduled{};
    unsigned nextSlot{};
    double launchDelay{};
    uint32_t nextKey{};
    std::array<Burst, turnCapacity> turns{};
    unsigned turnIndex{}, scheduledIndex{};
    std::array<unsigned, fireworkStyles> order{};
    void detectTurn(Comet& c, float aspect, double now);
    struct Star {
        double born, lifetime;
        uint32_t key, remnant;
    };
    std::array<Star, starCount> stars{};
    void drawStars(Frame& frame, double seconds, float aspect, float brightness);
    void drawAurora(Frame& frame, const Effect& sky, float aspect, float brightness, bool full) const;
public:
    explicit Scene(uint32_t initialSeed) : seed(initialSeed) {}
    void sample(Frame& frame, float aspect, Effects& effects, float brightness,
                double dt, double paletteDelta, float smoothing);
};
}
