#pragma once
#include "flora/mask.h"

struct Vegetation;

// Mirrored in Flight. The masks cover consecutive eight-metre strips along
// the coast, starting eight metres behind the eye.
struct WispField {
    static constexpr int limit = 12, stripCount = 24;
    struct Light {
        float x, y, z, power;
        float red, green, blue, phase;
    };
    Light lights[limit];
    uint32_t strips[stripCount];
};
static_assert(sizeof(WispField) == 480);

struct WispFlight {
    static constexpr float minClearance = .75f;
    int advance(WispField& field, Vegetation& grove, double seconds, uint32_t seed,
                float along, float daylight);

private:
    static constexpr int history = 16;
    struct Sample {
        flora::Point position, velocity;
        float clearance;
    };
    struct Flier {
        flora::Point position, previous, velocity;
        flora::Random random;
        float origin, height, lastHeight, lift, speed, phase, hue;
        float direction, setback, turnAt, pace;
        int age, period, remaining, target;
        int runAt, duration, delay;
        int destination, visitAt, visitEnd;
        int restUntil, hideUntil;
        float cover;
        bool pink, leader, traveller;
        Sample trail[history];
    };
    Flier fliers[WispField::limit]{};
    int64_t tick = -1;
    static flora::Point separation(const Flier& from, const Flier& to);
    int chooseGroup(Flier& f, int count, int available, int chase = -1, int avoid = -1);
    void visit(Flier& f, int destination);
    void finishChase(int leader, int count);
    void move(int count, uint32_t seed, const Vegetation& grove);
};
