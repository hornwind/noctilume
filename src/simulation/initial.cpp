#include "scene.h"
#include "math.h"

namespace scene {
using DirectX::XMFLOAT2;

// Only starts with physical contacts need protection against an early merger.
static void prepareRing(std::span<Comet> bodies, float attraction, XMFLOAT2 momentum, float mass,
                        float energyRatio, bool contacts) {
    std::array<XMFLOAT2,5> original{}, best{};
    XMFLOAT2 center{};
    float binding = 0.f, inertia = 0.f;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto& c = bodies[i];
        original[i] = c.velocity;
        center.x += c.mass*c.position.x;
        center.y += c.mass*c.position.y;
        for (const auto& b : bodies.first(i))
            binding += attraction*c.mass*b.mass*potentialKernel(c.position,b.position);
    }
    center.x /= mass;
    center.y /= mass;
    const XMFLOAT2 drift{momentum.x/mass,momentum.y/mass};
    if (!contacts) {
        // A close pass is safe here. Keep individual headings and speed ratios
        // in the center-of-mass frame, rescaling only very cold or hot starts.
        float kinetic = 0.f;
        for (auto& c : bodies) {
            c.velocity.x -= drift.x;
            c.velocity.y -= drift.y;
            kinetic += .5f*c.mass*(c.velocity.x*c.velocity.x+c.velocity.y*c.velocity.y);
        }
        const float target = std::clamp(kinetic,.25f*binding,.75f*binding);
        if (target != kinetic && kinetic > 0.f) {
            const float scale = std::sqrt(target/kinetic);
            for (auto& c : bodies) {
                c.velocity.x *= scale;
                c.velocity.y *= scale;
            }
        }
        return;
    }
    for (const auto& c : bodies) {
        const float x = c.position.x-center.x, y = c.position.y-center.y;
        inertia += c.mass*(x*x+y*y);
    }
    const float omega = std::sqrt(binding/std::max(inertia,1.e-12f));
    float bestClearance = -1.f;
    for (float blend : {.5f,.75f}) {
        float kinetic = 0.f;
        for (size_t i = 0; i < bodies.size(); ++i) {
            auto& c = bodies[i];
            c.velocity = {std::lerp(original[i].x-drift.x,-omega*(c.position.y-center.y),blend),
                          std::lerp(original[i].y-drift.y, omega*(c.position.x-center.x),blend)};
            kinetic += .5f*c.mass*(c.velocity.x*c.velocity.x+c.velocity.y*c.velocity.y);
        }
        // Start slightly above virial equilibrium so the ring can expand
        // while keeping the total mechanical energy negative.
        const float scale = std::sqrt(energyRatio*binding/std::max(kinetic,1.e-12f));
        float clearance = INFINITY;
        for (size_t i = 0; i < bodies.size(); ++i) {
            auto& c = bodies[i];
            c.velocity.x *= scale;
            c.velocity.y *= scale;
            for (const auto& b : bodies.first(i))
                clearance = std::min(clearance,pairPeriapsis(c,b,attraction)/(c.core.radius+b.core.radius));
        }
        if (clearance > bestClearance) {
            bestClearance = clearance;
            for (size_t i = 0; i < bodies.size(); ++i) best[i] = bodies[i].velocity;
        }
        if (clearance >= 2.5f) break;
    }
    for (size_t i = 0; i < bodies.size(); ++i) bodies[i].velocity = best[i];
}

void Scene::initializeComets(float aspect, float attraction, uint32_t layoutSeed, unsigned first) {
    const auto survivors = activeBodies().first(first);
    auto bodies = activeBodies().subspan(first);
    const unsigned count = unsigned(bodies.size());
    float phase = DirectX::XM_2PI*unit(layoutSeed+711);
    const float paletteStart = unit(layoutSeed ^ 0x94d049bbu);
    if (count <= 5) {
        XMFLOAT2 momentum{};
        float total = 0;
        const float extent = std::min(1.f,aspect)*(count >= 3 ? formationScale(zoom) : 1.f);
        if (!survivors.empty()) {
            // Rotate the new positions away from surviving bodies without changing their paths.
            float best = -1.f, chosen = phase;
            for (unsigned attempt = 0; attempt < 8; ++attempt) {
                const float candidate = phase+DirectX::XM_2PI*attempt/8.f;
                float clearance = INFINITY;
                for (unsigned i = 0; i < count; ++i) {
                    const auto key = mix(layoutSeed+712+i);
                    const float radius = extent*(.50f+.20f*unit(key));
                    const float angle = candidate+DirectX::XM_2PI*i/count+.5f*(unit(key+5)-.5f);
                    const float x = focus.x+radius*std::cos(angle), y = focus.y+radius*std::sin(angle);
                    for (const auto& b : survivors) {
                        const float dx = x-b.position.x, dy = y-b.position.y;
                        clearance = std::min(clearance,dx*dx+dy*dy);
                    }
                }
                if (clearance > best) { best = clearance; chosen = candidate; }
            }
            phase = chosen;
        }
        for (unsigned i = 0; i < count; ++i) {
            auto& c = bodies[i];
            const auto key = mix(layoutSeed+712+i);
            const float radius = count >= 3 ? .50f+.20f*unit(key) : .36f+.24f*unit(key);
            launch(c,phase+DirectX::XM_2PI*i/count+.5f*(unit(key+5)-.5f),
                   radius*extent,key,.54f*(unit(key+2)-.5f));
            const float hue = paletteStart+float(i)/count;
            c.hue = hue-std::floor(hue);
            momentum.x += c.velocity.x*c.mass;
            momentum.y += c.velocity.y*c.mass;
            total += c.mass;
        }
        if (count == 2) {
            const auto& a = bodies[0];
            const auto& b = bodies[1];
            const float separation = std::hypot(a.position.x-b.position.x,a.position.y-b.position.y);
            const float relative = std::hypot(a.velocity.x-b.velocity.x,a.velocity.y-b.velocity.y);
            const float scale = (.72f+.4f*unit(layoutSeed+710))*std::sqrt(attraction*total/separation)/relative;
            for (auto& c : bodies) {
                c.velocity.x = scale*(c.velocity.x-momentum.x/total);
                c.velocity.y = scale*(c.velocity.y-momentum.y/total);
            }
        } else if (count >= 3) {
            prepareRing(bodies,attraction,momentum,total,.54f+.08f*unit(layoutSeed+710),contactsEnabled);
        }
    } else {
        const float extent = std::min(1.f,aspect);
        const float choice = unit(layoutSeed+801);
        const bool ring = choice < .4f;
        const bool clustered = choice >= .7f && choice < .9f;
        const bool central = choice >= .9f;
        const unsigned groups = clustered ? std::min(3u,bodyCount/2) : 1u;
        for (unsigned i = 0; i < bodyCount; ++i) {
            const auto key = mix(layoutSeed+712+i);
            auto& c = bodies[i];
            launch(c,0,0,key,0);
            const float hue = paletteStart+float(i)/bodyCount;
            c.hue = hue-std::floor(hue);
            bool placed = false;
            for (unsigned attempt = 0; attempt < 64 && !placed; ++attempt) {
                const auto k = mix(key+100u+attempt*7u);
                float angle = DirectX::XM_2PI*unit(k);
                float radius = extent*(.12f+.55f*std::sqrt(unit(k+1)));
                if (ring) {
                    angle = phase+DirectX::XM_2PI*(i+.35f*(unit(k)-.5f))/bodyCount;
                    // Widen the annulus for dense starts without moving it off screen.
                    const float width = std::clamp(.004f*bodyCount,.12f,.4f);
                    radius = extent*(.46f+width*unit(k+1));
                } else if (clustered) {
                    angle = phase+DirectX::XM_2PI*(i%groups)/groups;
                    const float local = DirectX::XM_2PI*unit(k);
                    const float spread = std::max(extent*.19f,
                        .045f*std::sqrt(float(bodyCount)/groups));
                    const float distance = spread*std::sqrt(unit(k+1));
                    c.position = {extent*.43f*std::cos(angle)+distance*std::cos(local),
                                  extent*.43f*std::sin(angle)+distance*std::sin(local)};
                } else if (central && i < (bodyCount*2)/3) {
                    radius = std::max(extent*.25f,.045f*std::sqrt(float(bodyCount)))
                        *std::sqrt(unit(k+1));
                } else if (central) {
                    radius = extent*(.52f+.22f*unit(k+1));
                }
                if (!clustered) c.position = {radius*std::cos(angle),radius*std::sin(angle)};
                placed = true;
                for (unsigned j = 0; j < i; ++j) {
                    const auto& b = bodies[j];
                    if (std::hypot(c.position.x-b.position.x,c.position.y-b.position.y)
                        < c.core.radius+b.core.radius) { placed = false; break; }
                }
            }
            if (!placed) {
                // Restart the whole layout on a grid with physical clearance.
                const unsigned side = unsigned(std::ceil(std::sqrt(float(bodyCount))));
                const float spacing = std::max(.08f,.052f*std::cbrt(maxMass));
                const auto gridPosition = [&](unsigned j) -> XMFLOAT2 {
                    return {spacing*(float(j%side)-.5f*float(side-1)),
                            spacing*(float(j/side)-.5f*float(side-1))};
                };
                for (unsigned j = 0; j < bodyCount; ++j) {
                    if (j > i) {
                        launch(bodies[j],0,0,mix(layoutSeed+712+j),0);
                        const float color = paletteStart+float(j)/bodyCount;
                        bodies[j].hue = color-std::floor(color);
                    }
                    bodies[j].position = gridPosition(j);
                }
                break;
            }
        }
        const float sense = unit(layoutSeed+802) < .5f ? -1.f : 1.f;
        for (unsigned i = 0; i < bodyCount; ++i) {
            auto& c = bodies[i];
            const auto k = mix(layoutSeed+900+i);
            const float direction = sense*(unit(k) < .85f ? 1.f : -1.f);
            const float band = unit(k+1);
            const float degrees = band < .70f ? 15.f*unit(k+2)
                : band < .95f ? 15.f+25.f*unit(k+2) : 40.f+35.f*unit(k+2);
            const float offset = degrees*(DirectX::XM_PI/180.f)*(unit(k+3)<.5f ? -1.f : 1.f);
            const float angle = std::atan2(c.position.y,c.position.x);
            const float heading = angle+direction*DirectX::XM_PIDIV2+offset;
            const float speed = .10f+.135f*unit(k+4);
            c.velocity = {speed*std::cos(heading),speed*std::sin(heading)};
        }
        XMFLOAT2 momentum{};
        float total = 0;
        for (const auto& c : bodies) {
            total += c.mass;
            momentum.x += c.mass*c.velocity.x;
            momentum.y += c.mass*c.velocity.y;
        }
        float kinetic = 0, binding = 0;
        for (unsigned i = 0; i < bodyCount; ++i) {
            auto& c = bodies[i];
            c.velocity.x -= momentum.x/total;
            c.velocity.y -= momentum.y/total;
            kinetic += .5f*c.mass*(c.velocity.x*c.velocity.x+c.velocity.y*c.velocity.y);
            for (unsigned j = 0; j < i; ++j)
                binding += attraction*c.mass*bodies[j].mass*potentialKernel(c.position,bodies[j].position);
        }
        const float band = unit(layoutSeed+803), u = unit(layoutSeed+804);
        const float base = band < .10f ? .20f+.15f*u : band < .30f ? .35f+.10f*u
            : band < .70f ? .45f+.10f*u : band < .95f ? .55f+.20f*u : .75f+.20f*u;
        const float q = .5f+(base-.5f)*std::min(1.f,std::sqrt(5.f/bodyCount));
        if (kinetic > 1e-12f) {
            const float scale = std::sqrt(q*binding/kinetic);
            for (auto& c : bodies) { c.velocity.x *= scale; c.velocity.y *= scale; }
        }
    }
    for (auto& c : bodies) {
        c.position.x += focus.x;
        c.position.y += focus.y;
        c.trail[0] = c.position;
    }
}
}
