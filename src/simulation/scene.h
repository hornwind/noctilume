#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <DirectXMath.h>

namespace scene {
float potentialKernel(DirectX::XMFLOAT2 a, DirectX::XMFLOAT2 b);
constexpr float gravity = .024f;
constexpr float minMass = .60f, maxMass = 3.25f;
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
constexpr unsigned maxHoles = 25, maxBodies = maxComets + maxHoles;
constexpr unsigned trailBudget = 18000;
constexpr int segments = 1080;
constexpr unsigned maxDebris = 256, fragmentHistory = 14, fragmentSamples = 3;
constexpr unsigned fadingTrails = 6, fadingSamples = 160;
struct TrailEcho {
    std::array<DirectX::XMFLOAT2,fadingSamples> path;
    unsigned count{};
    float hue{}, width{};
    uint64_t born{};
};
struct Remnant {
    uint32_t id{}, mergers{}, tidalHost{};
    float spin{}, phase{}, heat{}, stretch{}, radius{}, exposure{}, assembled{1.f};
    DirectX::XMFLOAT2 axis{1.f,0.f};
    bool hole{};
    // Disk mass is already included in the gravitational mass.
    float disk{}, opacity{}, glow{}, azimuth{}, flow{}, tilt{};
};
struct Comet {
    DirectX::XMFLOAT2 position, velocity;
    float mass, hue, luminosity;
    std::array<DirectX::XMFLOAT2, segments + 1> trail;
    std::array<float, segments + 1> fadeStep;
    unsigned head{}, count{};
    bool turning{}, tracked{}, covered{}, incoming{};
    uint64_t reserveAt{}, escapeAt{}, recheckAt{};
    Remnant core{};
};
struct ExternalField {
    DirectX::XMFLOAT2 drift{};
    float escape2{};
};
ExternalField fieldAt(const Comet& c, std::span<const Comet> bodies, unsigned target);
float pairPeriapsis(const Comet& a, const Comet& b, float attraction);
// Orbital time scales as radius^(3/2). Double it when the view doubles in width.
inline float formationScale(float zoom) { return 1.f/std::cbrt(zoom*zoom); }
bool headingIntoView(const Comet& c, DirectX::XMFLOAT2 focus, float zoom, float aspect,
                     float minChord = 0.f);
struct Debris {
    DirectX::XMFLOAT2 position, velocity;
    float mass{}, hue{}, spin{};
    uint32_t source{};
    unsigned age{};
    enum class Kind { Dust, Rock, Stream, Moon } kind{};
    float energyRatio{};
    float lightScale = 1.f;
    std::array<DirectX::XMFLOAT2,fragmentHistory> path{};
    unsigned head{}, count{};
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
struct Lens {
    DirectX::XMFLOAT2 center;
    float radius, opacity, heat, phase, direction, gain, tilt, flow;
    uint32_t id;
};
struct Nucleus {
    DirectX::XMFLOAT2 center, radius, axis;
    float stretch, heat;
    DirectX::XMFLOAT3 color;
    float phase;
};
struct Frame {
    std::array<Vertex, maxCurtains * (2 * (curtainSegments + 1) + 2)> curves;
    std::array<Particle, trailBudget * maxSamples + 3 * starCount * starCopies + (scheduledCapacity + turnCapacity) * sparksPerBurst
                       + (1 + fragmentHistory * fragmentSamples) * maxDebris + fadingTrails * fadingSamples> lights;
    // A transitioning body can emit both a nucleus and a lens.
    std::array<Lens,maxBodies> lenses;
    unsigned lensCount{};
    std::array<Nucleus,maxBodies> nuclei;
    unsigned nucleusCount{};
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
    void update(double elapsed, double paletteDelta, float smoothing);
    void updateAtSpeed(double dt, double paletteDelta, float smoothing) {
        update(dt*std::exp2(speed*.25),paletteDelta,smoothing);
    }
};

struct Effects {
    // Insert an exact 6x setting between the regular 5.66x and 6.73x stops.
    static constexpr int defaultCometSpeed = 11, maxCometSpeed = 16;
    Effect comets{.speed = defaultCometSpeed}, stars, aurora, fireworks;
    double cometRate() const {
        const int step = comets.speed;
        if (step == defaultCometSpeed) return 6.;
        if (step == maxCometSpeed) return 12.;
        return std::exp2(.25*(step > defaultCometSpeed ? step-1 : step));
    }
    unsigned cometCount = defaultComets;
    bool blackHoles = true;
    static constexpr int maxCollapseStep = 4;
    int collapseStep = 0;
    float collapseMass() const { return 6.5f * std::exp2(.25f * collapseStep); }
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
    std::array<Comet, maxBodies> storage{};
    unsigned bodyCount = defaultComets, holeCount = 0, targetCount = defaultComets;
    std::span<Comet> activeBodies() { return {storage.data(),bodyCount}; }
    void removeBody(unsigned index);
    void trimComets(unsigned keep);
    void addComet(float aspect);
    uint32_t generation{};
    uint32_t nextId{}, cameraAnchor{}, challenger{}, trackedHole{};
    uint64_t refillAt{};
    std::array<Debris,maxDebris> debris{};
    void scatter(Comet& host, const Comet& donor, DirectX::XMFLOAT2 axis, float gravity);
    bool disrupt(const Comet& host, Comet& donor, DirectX::XMFLOAT2 axis, float distance, float gravity);
    void clusterDebris(float gravity);
    std::array<TrailEcho,fadingTrails> echoes{};
    unsigned nextEcho{};
    void leaveTrail(const Comet& c);
    // Two full departing groups fit alongside five live trails in the same frame budget.
    struct DepartedTrail {
        Comet comet;
        uint64_t born{};
    };
    static constexpr unsigned departureSlots = 10;
    static_assert((departureSlots+5)*segments <= trailBudget);
    std::array<DepartedTrail,departureSlots> departed{};
    unsigned nextDeparture{};
    float trackingRate{}; // Physics seconds per real second, zero when tracking is off.
    bool contactsEnabled{}; // Initial formations and arrivals use the current B setting.
    bool drainingSurplus{}; // Returning nuclei temporarily count as extra comets.
    uint64_t ticks{};
    DirectX::XMFLOAT2 focus{}, panVelocity{};
    double originX{}, originY{};
    float zoom = 1.f, groupDelay{};
    float auroraTracking{};
    unsigned cameraReset{};
    void updateCamera(float aspect, const Effects& effects, float dt);
    void selectGroup();
    bool groupLeaving(float aspect) const;
    void restartGroup(float aspect);
    bool canReform(float aspect);
    void drawComets(Frame& frame, float aspect, float brightness, float colorPhase, float flightRate);
    void advance(double seconds, float aspect, const Effects& effects, float flightRate);
    void advanceDebris(float dt, float gravity, float aspect, bool firstStep, bool contacts);
    void encounters(float dt, float gravity, float aspect, bool firstStep);
    void evolveRemnants(const Effects& effects, float rotationStep);
    uint64_t turnStartTick{};
    void restartFireworks();
    void restartStars();
    void initializeComets(float aspect, float attraction, uint32_t layoutSeed, unsigned first = 0);
    void launch(Comet& body, float angle, float radius, uint32_t key, float tangentOffset);
    void chooseEntry(Comet& body, float aspect, std::span<const Comet> existing, uint32_t key);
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
    unsigned cometCount() const { return bodyCount-holeCount; }
    unsigned blackHoleCount() const { return holeCount; }
    void sample(Frame& frame, float aspect, Effects& effects, float brightness,
                double dt, double paletteDelta, float smoothing);
};
}
