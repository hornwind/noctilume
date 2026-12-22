#include "scene.h"
#include "math.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace scene {
namespace {
using DirectX::XMFLOAT2;
constexpr double frequency = 30.;
constexpr float gravityCore = .045f;
constexpr float trailFadeRate = 1.4f;

// Pack the quadtree in preorder. Each split creates at least two children,
// so N bodies need at most 2N-1 nodes, even for coincident positions.
class BarnesHut {
    struct Node {
        XMFLOAT2 center;
        float mass, openingDistance2;
        unsigned begin, end, next;
    };
    std::array<Node,2*maxComets-1> nodes;
    std::array<unsigned,maxComets> order;
    unsigned used = 0;
    std::span<Comet> bodies;

    void build(unsigned begin, unsigned end) {
        auto& node = nodes[used++];
        auto lo = bodies[order[begin]].position, hi = lo;
        XMFLOAT2 sum{};
        float mass = 0.f;
        for (unsigned i = begin; i < end; ++i) {
            const auto& c = bodies[order[i]];
            lo.x = std::min(lo.x,c.position.x);
            lo.y = std::min(lo.y,c.position.y);
            hi.x = std::max(hi.x,c.position.x);
            hi.y = std::max(hi.y,c.position.y);
            sum.x += c.mass*c.position.x;
            sum.y += c.mass*c.position.y;
            mass += c.mass;
        }
        constexpr float theta = .65f;
        const float side = std::max(hi.x-lo.x,hi.y-lo.y);
        node = {{sum.x/mass,sum.y/mass},mass,side*side/(theta*theta),begin,end,0};
        // Refit the square around each group and keep small clusters in a leaf.
        if (end-begin > 3 && side > .0001f) {
            const auto left = [&](unsigned i) { return bodies[i].position.x < (lo.x+hi.x)*.5f; };
            const auto lower = [&](unsigned i) { return bodies[i].position.y < (lo.y+hi.y)*.5f; };
            auto first = order.data()+begin, last = order.data()+end;
            auto mid = std::partition(first,last,left);
            auto split = first;
            auto leftMid = std::partition(first,mid,lower);
            auto rightMid = std::partition(mid,last,lower);
            for (auto stop : {leftMid,mid,rightMid,last}) {
                if (split == first && stop == last) break; // Midpoint rounded to an endpoint.
                if (stop != split) build(unsigned(split-order.data()),unsigned(stop-order.data()));
                split = stop;
            }
        }
        node.next = used;
    }

public:
    explicit BarnesHut(std::span<Comet> comets) : bodies(comets) {
        std::iota(order.begin(),order.begin()+bodies.size(),0u);
        build(0,unsigned(bodies.size()));
    }

    void kick(float pull) const {
        for (unsigned i = 0; i < bodies.size(); ++i) {
            auto& c = bodies[order[i]];
            XMFLOAT2 acceleration{};
            const auto attract = [&](float dx, float dy, float distance2, float mass) {
                // Inverse-square outside the core, linear inside to bound close passes.
                const float r2 = std::max(distance2,gravityCore*gravityCore);
                const float factor = mass/(r2*std::sqrt(r2));
                acceleration.x += dx*factor;
                acceleration.y += dy*factor;
            };
            for (unsigned k = 0; k < used;) {
                const auto& node = nodes[k++];
                const float dx = node.center.x-c.position.x, dy = node.center.y-c.position.y;
                const float d2 = dx*dx+dy*dy;
                // Never approximate a group containing the target itself.
                if ((i < node.begin || i >= node.end) && d2 > node.openingDistance2 && d2 > .04f) {
                    attract(dx,dy,d2,node.mass);
                    k = node.next;
                } else if (node.next == k) {
                    for (unsigned j = node.begin; j < node.end; ++j) {
                        if (j == i) continue;
                        const auto& other = bodies[order[j]];
                        const float x = other.position.x-c.position.x, y = other.position.y-c.position.y;
                        attract(x,y,x*x+y*y,other.mass);
                    }
                }
            }
            c.velocity.x += pull*acceleration.x;
            c.velocity.y += pull*acceleration.y;
        }
    }
};

}

// Intersect the forward velocity ray with both viewport slabs at the same time.
bool headingIntoView(const Comet& c, XMFLOAT2 focus, float zoom, float aspect, float minChord) {
    float enter = 0.f, leave = INFINITY;
    const auto clip = [&](float offset, float velocity, float extent) {
        if (velocity == 0.f) return std::abs(offset) <= extent;
        const float a = (-extent-offset)/velocity, b = (extent-offset)/velocity;
        enter = std::max(enter,std::min(a,b));
        leave = std::min(leave,std::max(a,b));
        return enter <= leave;
    };
    return clip(c.position.x-focus.x,c.velocity.x,aspect/zoom) &&
           clip(c.position.y-focus.y,c.velocity.y,1.f/zoom) &&
           (minChord == 0.f || (leave-enter)*std::hypot(c.velocity.x,c.velocity.y) >= minChord);
}

namespace {
// At constant OKLCH lightness and chroma, the widest gap's midpoint
// maximizes the distance to the nearest occupied hue, even across zero.
float chooseHue(std::span<const Comet> existing, const Comet& body, uint32_t key) {
    std::array<float,maxComets> hues;
    unsigned n = 0;
    for (const auto& other : existing)
        if (&other != &body) hues[n++] = other.hue;
    if (!n) return unit(key);
    std::sort(hues.begin(),hues.begin()+n);
    float best = -1.f, midpoint = 0.f;
    const unsigned start = mix(key)%n;
    for (unsigned j = 0; j < n; ++j) {
        const unsigned i = (start+j)%n;
        const float gap = (i+1 == n ? hues[0]+1.f : hues[i+1])-hues[i];
        if (gap > best + 1.e-6f) {
            best = gap;
            midpoint = hues[i] + .5f*gap;
        }
    }
    return midpoint - std::floor(midpoint);
}

XMFLOAT3 cometTint(float hue) {
    const float angle = DirectX::XM_2PI*hue;
    return linearRGB({.68f,.115f*std::cos(angle),.115f*std::sin(angle)});
}

bool drawComet(Frame& f, const Comet& c, float aspect, float brightness, float colorPhase,
               XMFLOAT2 focus, float zoom, float diameterScale, unsigned limit) {
    if (c.count < 2) return false;
    const unsigned start = f.particles;
    const auto rgb = cometTint(colorPhase + c.hue);
    const auto dustColor = cometTint(colorPhase + c.hue + 62.f/540.f);
    const float mass = std::clamp((c.mass-minMass)/(maxMass-minMass),0.f,1.f);
    // Stripped survivors can be smaller than the lightest launch comet.
    const float width = c.mass < minMass ? .024f*std::cbrt(c.mass/minMass) : .024f+.048f*mass;
    const float size = width*(.55f + .45f*limit/segments)*diameterScale;
    const float gain = brightness * c.luminosity * fade(c.count / 54.f);
    const unsigned count = std::min(c.count,limit+1);
    const float invLimit = 1.f/limit;

    const auto point = [&](unsigned age) {
        return c.trail[(c.head + segments + 1 - age) % (segments + 1)];
    };
    // Integrate round glow kernels along the path. A reversal has no strip
    // normal to flip. Weight by arc length so slow points do not pile up.
    // Sum elapsed fade time backwards. Every older point includes the same
    // recent steps, so a change of speed cannot revive or split the trail.
    float distance = 0.f, elapsed = 0.f;
    for (unsigned i = 0; i+1 < count && elapsed < 1.f;) {
        const auto a = point(i);
        const float startAge = elapsed;
        unsigned end = i;
        float length = 0.f;
        // Combine nearby samples, stopping before a tight bend or a long gap.
        do {
            const auto p = point(end), q = point(end+1);
            const float dx = q.x-p.x, dy = q.y-p.y;
            const float step = zoom*std::sqrt(dx*dx + dy*dy);
            if (end > i && length + step > .10f*size) break;
            length += step;
            elapsed += c.fadeStep[(c.head + segments + 1 - end) % (segments + 1)]*invLimit;
            ++end;
        } while (elapsed < 1.f && end+1 < count && end-i < 6);
        const auto b = point(end);
        const float age = .5f*(startAge + std::min(elapsed,1.f));
        const float tip = .35f + .65f*fade((distance + .5f*length)/(.75f*size));
        const float radius = size*(1.f - .42f*age)*(.58f + .42f*tip);
        // A short soft leading edge, then continuous falloff to zero at the end.
        const float remaining = 1.f-age*age;
        const float falloff = std::exp2(-2.2f*age)*remaining*remaining;
        const float intensity = tip*falloff*fade((c.count-1-.5f*(i+end))/54.f);
        const float warmth = .55f*fade(age);
        const float core = .085f*std::exp2(-24.f*age);
        const XMFLOAT3 shade{std::lerp(rgb.x,dustColor.x,warmth)+core,
                             std::lerp(rgb.y,dustColor.y,warmth)+core,
                             std::lerp(rgb.z,dustColor.z,warmth)+core};
        const int n = std::clamp(int(std::ceil(length/(.18f*radius))),1,maxSamples);
        // The glow profile integrates to approximately 0.56 radii across a line.
        const auto color = dim(shade,.065f*gain*intensity*length/(.56f*radius*n));
        for (int j = 0; j < n; ++j) {
            const float u = (j+.5f)/n;
            const float x = (std::lerp(a.x,b.x,u)-focus.x)*zoom/aspect;
            const float y = (std::lerp(a.y,b.y,u)-focus.y)*zoom;
            if (std::abs(x) <= 1.f + radius/aspect && std::abs(y) <= 1.f + radius) {
                f.lights[f.particles++] = {{x,y},{radius/aspect,radius},color};
            }
        }
        distance += length;
        i = end;
    }
    return f.particles != start;
}
}

void Scene::detectTurn(Comet& c, float aspect, double now) {
    constexpr unsigned window = 15;

    if (c.count <= 2*window) return;
    const auto mid = c.trail[(c.head+segments+1-window) % (segments+1)];
    const auto old = c.trail[(c.head+segments+1-2*window) % (segments+1)];
    const float ax = mid.x-old.x, ay = mid.y-old.y;
    const float bx = c.position.x-mid.x, by = c.position.y-mid.y;
    const float aa = ax*ax+ay*ay, bb = bx*bx+by*by;
    // Trigger once above 80 degrees, then rearm below 50 degrees.
    if (std::min(aa,bb)*zoom*zoom < .000025f) return;
    const float cosine = (ax*bx+ay*by)/std::sqrt(aa*bb);
    if (cosine > .642788f) c.turning = false;
    if (c.turning || cosine > .173648f) return;
    c.turning = true;
    const XMFLOAT2 center{(mid.x-focus.x)*zoom/aspect,(mid.y-focus.y)*zoom};
    if (std::abs(center.x) > 1 || std::abs(center.y) > 1) return;
    for (auto& event : turns) {
        if (event.start > 0 && now-event.start < 8.) continue;
        event = {now,mix(seed + 5000u + turnIndex++),mid,center.y > .38f};
        break;
    }
}
void Scene::launch(Comet& c, float angle, float aspect, uint32_t key, float tangentOffset) {
    const float radius = (.36f + .24f*unit(key))*std::min(1.f,aspect);
    const float speed = cometCount == 1 ? .075f + .045f*unit(key+1)
                                        : .10f + .135f*unit(key+1);
    const float heading = angle + DirectX::XM_PIDIV2 + tangentOffset;
    c.position = {radius*std::cos(angle),radius*std::sin(angle)};
    c.velocity = {speed*std::cos(heading),speed*std::sin(heading)};
    // Favor lighter bodies for night viewing.
    const float weight = unit(key+3);
    c.mass = std::lerp(minMass,maxMass,weight*weight);
    c.core = {};
    c.core.id = ++nextId;
    c.core.phase = DirectX::XM_2PI*unit(key+19);
    c.core.radius = .026f*std::cbrt(c.mass);
    const float rate = (.55f+1.15f*unit(key+20))*(unit(key+21) < .5f ? -1.f : 1.f);
    c.core.spin = .4f*c.mass*c.core.radius*c.core.radius*rate;
    c.luminosity = .48f + .92f*weight;
    c.turning = c.tracked = c.covered = c.incoming = false;
    c.reserveAt = c.escapeAt = c.recheckAt = 0;
    c.head = 0;
    c.count = 1;
    c.trail[0] = c.position;
}

// Magnitude per unit mass and unit gravity, continuous across the linear core.
float potentialKernel(XMFLOAT2 a, XMFLOAT2 b) {
    const float dx = a.x-b.x, dy = a.y-b.y;
    const float r2 = dx*dx + dy*dy;
    return r2 < gravityCore*gravityCore
        ? (1.5f - .5f*r2/(gravityCore*gravityCore))/gravityCore
        : 1.f/std::sqrt(r2);
}

void Scene::launchIncoming(Comet& c, float aspect, std::span<const Comet> existing) {
    const auto key = mix(seed + 712 + maxComets + generation++);
    const float angle = DirectX::XM_2PI*unit(key+5);
    launch(c,angle,aspect,key,.54f*(unit(key+2)-.5f));
    c.hue = chooseHue(existing,c,key+4);
    const float x = std::cos(angle), y = std::sin(angle);
    const float edge = 1.06f/std::max(std::abs(x),std::abs(y));
    c.position = {focus.x+x*edge*aspect/zoom,focus.y+y*edge/zoom};
    c.trail[0] = c.position;
    c.incoming = true;
    if (targetCount == 1) {
        const float dx = (.64f*(unit(key+6)-.5f)-x*edge)*aspect;
        const float dy = .64f*(unit(key+7)-.5f)-y*edge;
        const float scale = std::hypot(c.velocity.x,c.velocity.y)/std::hypot(dx,dy);
        c.velocity = {dx*scale,dy*scale};
        return;
    }
    chooseEntry(c,aspect,existing,key);
}

// Compare local groups in world space at 4 Hz, independent of simulation speed.
// Membership survives array compaction. A small lead cannot steal the camera.
void Scene::selectGroup() {
    const auto bodies = activeComets();
    constexpr float radius2 = .85f*.85f;
    const auto near = [](XMFLOAT2 a, XMFLOAT2 b) {
        const float x = a.x-b.x, y = a.y-b.y;
        return x*x+y*y <= radius2;
    };
    float best = 0, current = 0;
    const Comet *anchor = nullptr, *previous = nullptr;
    for (const auto& candidate : bodies) {
        float score = 0;
        unsigned members = 0;
        for (const auto& other : bodies) {
            if (!near(candidate.position,other.position)) continue;
            score += 1.f + .12f*std::min(other.mass/maxMass,1.f) + (other.tracked ? .22f : 0.f);
            ++members;
        }
        if (candidate.core.mergers) score += 2.f;
        else if (members < 2 && cometCount > 1) continue;
        if (candidate.core.id == cameraAnchor) { previous = &candidate; current = score; }
        if (score > best || (score == best && anchor && candidate.mass > anchor->mass)) {
            best = score;
            anchor = &candidate;
        }
    }
    if (anchor && previous && anchor != previous && (previous->core.mergers || anchor->core.mergers)
        && (best < current+.5f || challenger != anchor->core.id)) {
        challenger = best >= current+.5f ? anchor->core.id : 0;
        anchor = previous;
    } else challenger = 0;
    cameraAnchor = anchor ? anchor->core.id : 0;
    for (auto& c : bodies) c.tracked = anchor && near(anchor->position,c.position);
}

void Scene::updateCamera(float aspect, const Effects& effects, float dt) {
    const float target = effects.targetZoom();
    zoom = std::lerp(zoom,target,1.f-std::exp(-4.f*dt));
    if (std::abs(zoom-target) < .00001f) zoom = target;
    XMFLOAT2 desired{};
    if (trackingRate > 0.f) {
        const Comet* hole = nullptr;
        for (const auto& c : activeComets()) {
            if (!c.core.hole) continue;
            if (c.core.id == trackedHole) { hole = &c; break; }
            if (!hole || c.mass > hole->mass || (c.mass == hole->mass && c.core.id < hole->core.id))
                hole = &c;
        }
        trackedHole = hole ? hole->core.id : 0;
        groupDelay -= dt;
        if (hole) groupDelay = 0.f;
        else if (groupDelay <= 0.f) {
            selectGroup();
            groupDelay = .25f;
        }
        XMFLOAT2 center{};
        float weight = 0;
        const Comet* preferred = nullptr;
        for (const auto& c : activeComets()) {
            if (!c.tracked) continue;
            if (c.core.id == cameraAnchor && c.core.mergers) preferred = &c;
            const float w = 1.f + .12f*std::min(1.f,c.mass/maxMass);
            center.x += w*(c.position.x-focus.x);
            center.y += w*(c.position.y-focus.y);
            weight += w;
        }
        if (hole) {
            const auto followHole = [&](float offset, float velocity, float extent) {
                const float lead = std::clamp(.24f*velocity,-.2f*extent,.2f*extent);
                return offset+lead-std::clamp(offset+lead,-.08f*extent,.08f*extent);
            };
            // Follow the local barycenter for a close binary, tapering the
            // companion's influence as it leaves the framing region.
            XMFLOAT2 offset{}, velocity{};
            float mass = 0.f;
            for (const auto& c : activeComets()) {
                if (!c.core.hole) continue;
                const float dx = (c.position.x-hole->position.x)*zoom/aspect;
                const float dy = (c.position.y-hole->position.y)*zoom;
                const float w = c.mass*(1.f-fade((dx*dx+dy*dy-.25f)/.75f));
                offset.x += w*(c.position.x-focus.x);
                offset.y += w*(c.position.y-focus.y);
                velocity.x += w*c.velocity.x;
                velocity.y += w*c.velocity.y;
                mass += w;
            }
            desired.x = followHole(offset.x/mass,velocity.x/mass,aspect/zoom);
            desired.y = followHole(offset.y/mass,velocity.y/mass,1.f/zoom);
        } else if (weight > 0.f) {
            if (preferred) {
                center.x = std::lerp(center.x,weight*(preferred->position.x-focus.x),.6f);
                center.y = std::lerp(center.y,weight*(preferred->position.y-focus.y),.6f);
            }
            const auto follow = [](float offset, float margin) {
                return .85f*(offset-std::clamp(offset,-margin,margin));
            };
            desired.x = follow(center.x/weight,.22f*aspect/zoom);
            desired.y = follow(center.y/weight,.22f/zoom);
        }
    } else {
        groupDelay = 0.f;
        trackedHole = 0;
    }
    // Limit both speed and acceleration in screen heights per real second.
    const auto limit = [](XMFLOAT2 v, float maximum) {
        const float d2 = v.x*v.x+v.y*v.y;
        if (d2 <= maximum*maximum) return v;
        const float k = maximum/std::sqrt(d2);
        return XMFLOAT2{v.x*k,v.y*k};
    };
    desired = limit(desired,.18f/zoom);
    const auto change = limit({desired.x-panVelocity.x,desired.y-panVelocity.y},.16f*dt/zoom);
    panVelocity.x += change.x;
    panVelocity.y += change.y;
    focus.x += panVelocity.x*dt;
    focus.y += panVelocity.y*dt;
    // Keep float precision for small steps even after hours of travel.
    // Only the procedural sky needs the accumulated world displacement.
    if (std::abs(focus.x) > 32.f || std::abs(focus.y) > 32.f) {
        const auto shift = [&](XMFLOAT2& p) {
            p.x -= focus.x;
            p.y -= focus.y;
        };
        for (auto& c : activeComets()) {
            shift(c.position);
            for (unsigned i = 0; i < c.count; ++i) shift(c.trail[i]);
        }
        for (auto& p : debris) if (p.mass > 0.f) {
            shift(p.position);
            for (unsigned j = 0; j < p.count; ++j) shift(p.path[j]);
        }
        for (auto& echo : echoes)
            for (unsigned j = 0; j < echo.count; ++j) shift(echo.path[j]);
        for (auto& burst : scheduled) shift(burst.center);
        for (auto& burst : turns) shift(burst.center);
        originX += focus.x;
        originY += focus.y;
        focus = {};
    }
}

// Sample both coordinates at the same orbital phase. Slowing only the angle
// makes an eccentric satellite appear to bounce radially several times per turn.
static XMFLOAT2 debrisSample(Debris& p, std::span<const Comet> bodies, float attraction,
                            float rotationStep, float dt, float substep) {
    if (p.kind != Debris::Kind::Rock && p.kind != Debris::Kind::Moon) return p.position;
    const auto previous = p.previousRadius;
    const bool orbiting = previous.x != 0.f || previous.y != 0.f;
    const Comet* host = nullptr;
    const auto project = [&](float x, float y, float sn, float cs, float scale) {
        p.displayOffset = {scale*(cs*x-sn*y)-x,scale*(sn*x+cs*y)-y};
        return XMFLOAT2{p.position.x+p.displayOffset.x,p.position.y+p.displayOffset.y};
    };
    for (const auto& c : bodies) {
        if (c.core.id != p.source) continue;
        host = &c;
        if (c.core.hole) break;
        const float x = p.position.x-c.position.x, y = p.position.y-c.position.y;
        const float d2 = x*x+y*y;
        const float limit = orbiting ? .32f : .24f;
        if (d2 > limit*limit || d2 <= c.core.radius*c.core.radius) break;
        const float vx = p.velocity.x-c.velocity.x, vy = p.velocity.y-c.velocity.y;
        const float gravityMass = attraction*(c.mass+p.mass);
        const float binding = gravityMass*potentialKernel(p.position,c.position);
        // Hysteresis keeps marginally bound ejecta from switching every tick.
        if (vx*vx+vy*vy >= (orbiting ? 1.9f : 1.5f)*binding) break;
        if (!orbiting && (p.displayOffset.x != 0.f || p.displayOffset.y != 0.f)) break;
        const float radius = std::sqrt(d2);
        // Match the local acceleration even inside the softened gravity core.
        const float fraction = std::min(1.f,radius/gravityCore);
        const float mu = gravityMass*fraction*fraction*fraction;
        const float h = x*vy-y*vx;
        const float latus = h*h/mu;
        // Kick-drift velocities lag the sampled position by half a substep.
        // Resolve the eccentricity vector along and across the current radius.
        const float radial = (x*vx+y*vy)/radius - .5f*substep*mu/d2;
        const float along = latus/radius-1.f, across = -h*radial/mu;
        const float eccentricity = std::sqrt(along*along+across*across);
        // Plunging fragments should fall straight through to physical capture.
        // Avoid projecting a long excursion as a close satellite orbit.
        if (latus < c.core.radius*(1.f+eccentricity) ||
            latus > limit*(1.f-eccentricity)) break;
        p.previousRadius = {x,y};
        if (!orbiting) return p.position;
        const float dx = previous.x+p.displayOffset.x, dy = previous.y+p.displayOffset.y;
        const float displayed2 = std::max(dx*dx+dy*dy,c.core.radius*c.core.radius);
        const float turn = std::atan2(previous.x*y-previous.y*x,previous.x*x+previous.y*y);
        const float visualTurn = rotationStep*dt*h/displayed2;
        p.phaseOffset = std::remainder(p.phaseOffset+visualTurn-turn,DirectX::XM_2PI);
        const float sn = std::sin(p.phaseOffset), cs = std::cos(p.phaseOffset);
        const float orbitRadius = latus/(1.f+along*cs+across*sn);
        p.radialOffset = orbitRadius-radius;
        return project(x,y,sn,cs,orbitRadius/radius);
    }
    // Unwind around the host, never along a chord through its nucleus.
    p.previousRadius = {};
    if (host && (p.phaseOffset != 0.f || p.radialOffset != 0.f)) {
        const float x = p.position.x-host->position.x, y = p.position.y-host->position.y;
        const float radius = std::hypot(x,y);
        p.phaseOffset *= .90f;
        p.radialOffset *= .90f;
        if (radius > 0.f && radius*std::abs(p.phaseOffset)+std::abs(p.radialOffset) > .0005f) {
            // With contacts off the physical path can cross the nucleus.
            const float surface = host->core.radius;
            const float distance = radius < surface
                ? radius*(1.f+std::max(0.f,p.radialOffset)/surface)
                : std::max(surface,radius+p.radialOffset);
            return project(x,y,std::sin(p.phaseOffset),std::cos(p.phaseOffset),distance/radius);
        }
        p.displayOffset = {};
    }
    // Once the host disappears only the last world-space offset is available.
    p.phaseOffset = p.radialOffset = 0.f;
    p.displayOffset.x *= .86f;
    p.displayOffset.y *= .86f;
    if (std::abs(p.displayOffset.x)+std::abs(p.displayOffset.y) < .0005f) p.displayOffset = {};
    return {p.position.x+p.displayOffset.x,p.position.y+p.displayOffset.y};
}

void Scene::advance(double seconds, float aspect, const Effects& effects, float flightRate) {
    const auto& fireworks = effects.fireworks;
    constexpr float dt = .40f / float(frequency);
    const auto target = static_cast<uint64_t>(seconds*frequency);
    if (ticks && ticks == target) return;
    // Keep the pace comparable as more bodies contribute to each acceleration.
    const float pull = gravity*dt*(3.f/targetCount);
    // Above 1x, visual rotation scales with the square root of flight speed.
    const float rotationStep = .85f/std::sqrt(std::max(1.f,flightRate));
    if (!storage.front().count) initializeComets(aspect,pull/dt,seed);
    while (ticks < target) {
        // Symplectic Euler: update all velocities before moving any body.
        if (refillAt && ticks >= refillAt && departureFade == 0.f && !groupLeaving(aspect)) {
            if (cometCount < targetCount) {
                launchIncoming(storage[cometCount],aspect,activeComets());
                ++cometCount;
            }
            refillAt = cometCount < targetCount ? ticks+150+mix(seed+generation)%91 : 0;
        }
        evolveRemnants(effects,rotationStep);
        // Resolve the shortest close dynamical time without increasing the
        // trail sampling rate or advancing cooling clocks more than once.
        unsigned steps = 1;
        // After a breakup the last large body can be alone with a fast
        // inner stream. Keep resolving its orbit even without a second head.
        const bool hasDebris = std::any_of(debris.begin(),debris.end(),[](const auto& p) { return p.mass > 0.f; });
        if (hasDebris) {
            for (const auto& c : activeComets()) {
                if (!c.core.mergers) continue;
                const float d = effects.blackHoles ? std::max(gravityCore,c.core.radius) : gravityCore;
                const float rate = std::sqrt(pull*dt*c.mass/(d*d*d));
                steps = std::max(steps,std::min(8u,unsigned(std::ceil(rate/.22f))));
            }
        }
        if (targetCount <= 8 || pull > .0001f) {
            for (unsigned i = 0; i < cometCount; ++i) {
                for (unsigned j = 0; j < i; ++j) {
                    const auto& a = storage[i];
                    const auto& b = storage[j];
                    const float x = a.position.x-b.position.x, y = a.position.y-b.position.y;
                    if (x*x+y*y > .04f) continue;
                    // Without contacts a pair can cross all the way through the force core.
                    const float d = effects.blackHoles ? std::max(gravityCore,a.core.radius+b.core.radius) : gravityCore;
                    const float rate = std::sqrt(pull*dt*(a.mass+b.mass)/(d*d*d));
                    steps = std::max(steps,std::min(8u,unsigned(std::ceil(rate/.22f))));
                }
            }
        }
        for (unsigned s = 0; s < steps; ++s) {
            if (cometCount > 1) BarnesHut(activeComets()).kick(pull/steps);
            if (effects.blackHoles) {
                encounters(dt/steps,pull/dt,aspect,s == 0);
            } else {
                if (hasDebris) advanceDebris(dt/steps,pull/dt,aspect,s == 0,false);
                for (auto& c : activeComets()) {
                    c.position.x += c.velocity.x*(dt/steps);
                    c.position.y += c.velocity.y*(dt/steps);
                }
            }
        }
        for (auto& p : debris) {
            if (!p.mass) continue;
            p.head = p.count ? (p.head+1)%fragmentHistory : 0;
            p.path[p.head] = debrisSample(p,activeComets(),pull/dt,.5f*rotationStep,dt,dt/steps);
            p.count = std::min(fragmentHistory,p.count+1);
        }
        for (auto& c : activeComets()) {
            c.head = (c.head+1) % (segments+1);
            c.count = std::min(c.count+1,unsigned(segments+1));
            c.trail[c.head] = c.position;
            // This tick advances the fade clock for the entire existing trail.
            const float speed = std::sqrt(c.velocity.x*c.velocity.x + c.velocity.y*c.velocity.y);
            const float mass = std::clamp((c.mass-minMass)/(maxMass-minMass),0.f,1.f);
            c.fadeStep[c.head] = trailFadeRate/(.24f + .68f*speed/(speed+.18f) + .08f*mass);
        }
        if (cometCount == 1) {
            ++ticks;
            continue;
        }
        if (fireworks.enabled && ticks >= turnStartTick + 30) {
            for (auto& c : activeComets()) if (!c.core.hole) detectTurn(c,aspect,fireworks.seconds);
        }
        ++ticks;
    }
}
void Effect::update(double elapsed, double paletteDelta, float smoothing) {
    const float target = std::exp2(exposure * .25f);
    if (restart) {
        seconds = colorTime = 0.;
        gain = target;
        restart = false;
        return;
    }
    seconds += elapsed;
    colorTime += paletteDelta;
    gain = std::lerp(gain,target,smoothing);
}

void Scene::restartFireworks() {
    scheduled = {};
    nextSlot = 0;
    launchDelay = 3. + 14.*unit(seed+323);
    nextKey = mix(seed);
    turns = {};
    turnIndex = scheduledIndex = 0;
    turnStartTick = ticks;
    for (auto& c : activeComets()) c.turning = false;
    // A seeded shuffle gives every scheduled style a turn before repeating.
    for (unsigned i = 0; i < fireworkStyles; ++i) {
        order[i] = i;
        std::swap(order[i],order[mix(seed+12000+i)%(i+1)]);
    }
}

bool Scene::groupLeaving(float aspect) const {
    if (targetCount > 5) return false;
    // Test heads independently of lingering trails and merger vacancies.
    for (unsigned i = 0; i < cometCount; ++i) {
        const auto& c = storage[i];
        const float x = (c.position.x-focus.x)*zoom/aspect;
        const float y = (c.position.y-focus.y)*zoom;
        const float edge = std::max(std::abs(x),std::abs(y));
        if (edge < .90f) return false;
        if (edge > 1.f) continue;
        // A visible tracked hole or an inward pass can still keep the group in view.
        if (trackingRate > 0.f && c.core.id == trackedHole) return false;
        const float vx = c.velocity.x - (trackingRate > 0.f ? panVelocity.x/trackingRate : 0.f);
        const float vy = c.velocity.y - (trackingRate > 0.f ? panVelocity.y/trackingRate : 0.f);
        if ((std::abs(x) > std::abs(y) ? x*vx : y*vy) <= 0.f) return false;
    }
    return true;
}

void Scene::restartGroup(float aspect) {
    // Keep the camera, simulation clock and other effects running.
    cometCount = std::min(targetCount,defaultComets);
    cameraAnchor = challenger = trackedHole = 0;
    groupDelay = departureFade = 0.f;
    debris = {};
    echoes = {};
    nextEcho = 0;
    const uint32_t layoutSeed = seed ^ mix(++generation);
    initializeComets(aspect,gravity*(3.f/targetCount),layoutSeed);
    refillAt = cometCount < targetCount ? ticks+150+mix(layoutSeed)%91 : 0;
}

void Scene::drawComets(Frame& f, float aspect, float brightness, float colorPhase) {
    const unsigned limit = std::min(unsigned(segments),trailBudget/cometCount);
    const float diameterScale = std::sqrt(std::sqrt(zoom));
    const bool small = targetCount >= 3 && targetCount <= 5;
    const unsigned capacity = std::min(maxComets,targetCount + (targetCount <= 5 ? 0u : 2u));
    std::array<bool,maxComets> retire{};
    unsigned accounted = 0;
    for (auto& echo : echoes) {
        if (!echo.count) continue;
        const float age = float(ticks-echo.born)/45.f;
        if (age >= 1.f) { echo.count = 0; continue; }
        const auto color = cometTint(echo.hue+colorPhase);
        const float radius = echo.width*diameterScale;
        for (unsigned j = 1; j < echo.count; ++j) {
            const auto p = echo.path[j], q = echo.path[j-1];
            const float length = zoom*std::hypot(p.x-q.x,p.y-q.y);
            const float gain = .065f*brightness*std::min(.45f,length/(.56f*radius))*
                               (1.f-fade(age))*(1.f-fade(float(j)/echo.count));
            f.lights[f.particles++] = {{(p.x-focus.x)*zoom/aspect,(p.y-focus.y)*zoom},
                                       {radius/aspect,radius},dim(color,gain)};
        }
    }
    for (const auto& p : debris) {
        if (!p.mass) continue;
        const bool moon = p.kind == Debris::Kind::Moon;
        const bool stream = p.kind == Debris::Kind::Stream;
        const auto tint = cometTint(p.hue+colorPhase);
        const float flight = stream ? fade((p.energyRatio+.12f)/.25f) : 0.f;
        const float radius = (moon ? .019f : .0075f+.006f*std::min(1.f,std::sqrt(p.mass))+.004f*flight)*diameterScale;
        const float gain = brightness*(moon ? .095f : stream ? .034f+.027f*flight : .043f);
        const auto draw = [&](XMFLOAT2 pos, float size, float intensity) {
            const float x = (pos.x-focus.x)*zoom/aspect, y = (pos.y-focus.y)*zoom;
            if (std::abs(x) > 1.f+size/aspect || std::abs(y) > 1.f+size) return;
            f.lights[f.particles++] = {{x,y},{size/aspect,size},dim(tint,gain*intensity)};
        };
        draw(p.count ? p.path[p.head] : p.position,radius,1.f);
        const unsigned history = moon ? fragmentHistory : stream ? 7u+unsigned(7.f*flight) : 5u;
        for (unsigned j = 1; j < std::min(history,p.count); ++j) {
            const auto a = p.path[(p.head+fragmentHistory+1-j)%fragmentHistory];
            const auto b = p.path[(p.head+fragmentHistory-j)%fragmentHistory];
            const float length = zoom*std::hypot(a.x-b.x,a.y-b.y);
            const unsigned samples = std::clamp(unsigned(std::ceil(length/radius*2.f)),1u,fragmentSamples);
            const float tail = 1.f-float(j)/history;
            const float energy = std::min(.34f,.45f*length/(radius*samples))*tail*tail;
            for (unsigned k = 0; k < samples; ++k) {
                const float t = (k+.5f)/samples;
                draw({std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t)},radius*(.5f+.5f*tail),energy);
            }
        }
    }
    for (unsigned i = 0; i < cometCount; ++i) {
        auto& c = storage[i];
        const auto& r = c.core;
        const float blend = fade(r.opacity);
        bool present = blend < 1.f && drawComet(f,c,aspect,brightness*(1.f-blend),colorPhase,focus,zoom,diameterScale,limit);
        const XMFLOAT2 center{(c.position.x-focus.x)*zoom/aspect,(c.position.y-focus.y)*zoom};
        // The same silhouette grows continuously from a faint icy nucleus
        // to an aggregate. Tail history and the number of bodies do not set its size.
        const float scale = diameterScale*std::cbrt(c.mass/maxMass);
        const float margin = .05f*scale;
        if (std::abs(center.x) <= 1.f+margin/aspect && std::abs(center.y) <= 1.f+margin) {
            present = true;
            if (blend < 1.f) {
                const float weight = fade((c.mass-.25f)/1.8f);
                const float growth = r.assembled < 1.f ? std::cbrt(r.assembled) : 1.f;
                const float radius = .039f*scale*(.62f+.38f*weight)*growth;
                const float arrival = r.mergers ? 1.f : fade(c.count/30.f);
                const float gain = (.049f+.034f*weight)*brightness*(1.f-blend)*arrival;
                f.nuclei[f.nucleusCount++] = {center,{radius/aspect,radius},r.axis,r.stretch,r.heat,
                    dim(cometTint(c.hue+colorPhase),gain),r.phase};
            }
            if (blend > 0.f)
                f.lenses[f.lensCount++] = {center,.01176f*scale,blend,r.glow,-r.azimuth-r.tilt,
                    std::copysign(1.f,r.spin),.032f*brightness,r.tilt,-r.flow,r.id};
        }
        // Count an arriving replacement once, even before its head crosses the edge.
        if (present) c.incoming = false;
        const float dx = c.position.x-focus.x, dy = c.position.y-focus.y;
        const bool outward = dx*c.velocity.x+dy*c.velocity.y > 0.f;
        const bool entering = !present && headingIntoView(c,focus,zoom,aspect);
        if (c.incoming && !entering) c.incoming = false;
        if (present || c.incoming || (trackingRate > 0.f && r.id == trackedHole)) {
            ++accounted;
            c.reserveAt = c.escapeAt = 0;
            c.covered = false;
            continue;
        }
        if (small) {
            retire[i] = !entering;
            continue;
        }
        // A comet turning back is still absent until its trail reappears.
        constexpr float extent = 1.2f/Effects::minZoom;
        if (!outward || entering || (std::abs(dx) <= extent*aspect && std::abs(dy) <= extent)) {
            c.escapeAt = 0;
        } else if (ticks >= c.recheckAt) {
            // Recheck the energy during the grace period, at most once per comet second.
            c.recheckAt = ticks+30;
            const auto field = fieldAt(c,activeComets(),targetCount);
            const float vx = c.velocity.x-field.drift.x, vy = c.velocity.y-field.drift.y;
            if (vx*vx+vy*vy <= 1.02f*field.escape2 || dx*vx+dy*vy <= 0.f) {
                c.escapeAt = 0;
            } else if (!c.escapeAt) {
                c.escapeAt = ticks+240;
            } else if (ticks >= c.escapeAt) {
                retire[i] = true;
            }
        }
        if (targetCount == 1) retire[i] = outward && !entering;
        if (capacity > targetCount && !c.covered && !c.reserveAt) {
            const float u = unit(seed+uint32_t(ticks)+c.core.id);
            const float delay = targetCount <= 10 ? 2.f+2.f*u :
                                targetCount <= 25 ? 4.f+2.f*u : 5.f+3.f*u;
            c.reserveAt = ticks+uint64_t(std::ceil(delay*frequency));
        }
    }

    // Keep optical depth order stable across body pool compaction.
    if (f.lensCount > 1)
        std::sort(f.lenses.begin(),f.lenses.begin()+f.lensCount,
                  [](const Lens& a, const Lens& b) { return a.id < b.id; });
    // Wait for either a group restart or a return before replacing individual bodies.
    if (departureFade > 0.f || (targetCount <= 5 && !accounted)) return;
    // Drop all departures before selecting a new group's position and momentum.
    // Preserve vacancies from mergers on their separate refill clock.
    if (small) {
        const unsigned before = cometCount;
        for (unsigned i = before; i-- > 0;) {
            if (!retire[i]) continue;
            if (i != --cometCount) storage[i] = storage[cometCount];
        }
        while (cometCount < before) {
            launchIncoming(storage[cometCount],aspect,activeComets());
            ++cometCount;
        }
        return;
    }
    // Work backwards so swapping out an escaping body never skips one.
    for (unsigned i = cometCount; i-- > 0;) {
        if (!retire[i]) continue;
        if (cometCount > targetCount) {
            --cometCount;
            if (i != cometCount) storage[i] = storage[cometCount];
        } else {
            launchIncoming(storage[i],aspect,activeComets());
            ++accounted;
        }
    }
    // Reserve slots cover absences only. Permanent losses use the merger clock.
    if (capacity == targetCount) return;
    for (auto& c : activeComets()) {
        if (accounted >= targetCount) {
            c.reserveAt = 0;
            continue;
        }
        if (!c.reserveAt || ticks < c.reserveAt || cometCount < targetCount || cometCount >= capacity) continue;
        c.reserveAt = 0;
        c.covered = true;
        launchIncoming(storage[cometCount],aspect,activeComets());
        ++cometCount;
        ++accounted;
    }
}

void Scene::sample(Frame& f, float aspect, Effects& effects, float brightness,
                   double dt, double paletteDelta, float smoothing) {
    f.vertices = f.particles = f.nebulae = f.nucleusCount = 0;
    f.lensCount = 0;
    auto& bodies = effects.comets;
    const double flightRate = bodies.enabled ? effects.cometRate() : 0.;
    trackingRate = effects.trackingComets() ? .40f*float(flightRate) : 0.f;
    preferredLaunchGap = effects.blackHoles ? .40f : 0.f;
    auto& bursts = effects.fireworks;
    const unsigned requested = std::clamp(effects.cometCount,1u,maxComets);
    if (cameraReset != effects.cameraReset) {
        cameraReset = effects.cameraReset;
        if (focus.x != 0.f || focus.y != 0.f || originX || originY) bodies.restart = true;
        focus = panVelocity = {};
        originX = originY = 0.;
        zoom = 1.f;
        auroraTracking = 0.f;
    }
    if (targetCount != requested) {
        departureFade = 0.f;
        if (std::min(targetCount,requested) <= 2) bodies.restart = true;
        targetCount = requested;
        if (bodies.enabled && !bodies.restart) {
            unsigned slot = 0;
            for (unsigned i = requested; i < cometCount; ++i) {
                if (!storage[i].core.hole) continue;
                while (slot < requested && storage[slot].core.hole) ++slot;
                if (slot < requested) storage[slot++] = storage[i];
                else if (storage[i].core.id == trackedHole) storage[0] = storage[i];
            }
            for (unsigned i = cometCount; i < requested; ++i)
                launchIncoming(storage[i],aspect,{storage.data(),i});
            cometCount = requested;
            refillAt = 0;
        }
    }
    if (bodies.enabled && bodies.restart) {
        departureFade = 0.f;
        ticks = turnStartTick = generation = 0;
        nextId = cameraAnchor = challenger = trackedHole = 0;
        refillAt = 0;
        debris = {};
        echoes = {};
        nextEcho = 0;
        cometCount = targetCount;
        groupDelay = 0.f;
        for (auto& c : activeComets()) c.count = 0;
    }
    // Turn bursts need the fireworks clock before the first comet step.
    if (bursts.enabled) {
        const double before = bursts.restart ? 0. : bursts.seconds;
        if (bursts.restart) restartFireworks();
        bursts.updateAtSpeed(dt,paletteDelta,smoothing);
        // Only the countdown uses the rate. Active sparks keep their original clock.
        const double rate = effects.fireworkRate();
        launchDelay -= (bursts.seconds-before)*rate;
        while (launchDelay <= 0.) {
            scheduledIndex = (scheduledIndex+1)%fireworkStyles;
            const auto offset = fireworkOffset(nextKey,order[scheduledIndex]);
            const XMFLOAT2 center{focus.x + aspect*offset.x/zoom,focus.y + offset.y/zoom};
            scheduled[nextSlot] = {bursts.seconds + launchDelay/rate,nextKey,center,false};
            nextSlot = (nextSlot+1)%scheduledCapacity;
            launchDelay += 12. + 34.*unit(nextKey+100);
            nextKey = mix(nextKey+1);
        }
    }
    if (bodies.enabled) {
        bodies.update(dt*flightRate,paletteDelta,smoothing);
        advance(bodies.seconds,aspect,effects,float(flightRate));
    }
    updateCamera(aspect,effects,float(dt));
    if (bodies.enabled) {
        const float step = float(dt)/.35f;
        departureFade = std::clamp(departureFade+(groupLeaving(aspect) ? step : -step),0.f,1.f);
        if (departureFade >= 1.f) restartGroup(aspect);
        const float colorPhase = float(std::fmod(bodies.colorTime,540.)/540.);
        drawComets(f,aspect,brightness*bodies.gain*(1.f-fade(departureFade)),colorPhase);
    }
    f.trailSamples = f.particles;

    auto& skyEffect = effects.aurora;
    if (skyEffect.enabled) {
        // Crossfade in real time even when the aurora clock runs slowly.
        const float target = effects.trackingComets() ? 1.f : 0.f;
        const float step = float(dt * .5);
        auroraTracking = skyEffect.restart ? target
            : auroraTracking + std::clamp(target-auroraTracking,-step,step);
        skyEffect.updateAtSpeed(dt,paletteDelta,smoothing);
        drawAurora(f,skyEffect,aspect,brightness,effects.fullAurora);
    }
    if (bursts.enabled) {
        const double t = bursts.seconds;
        const auto draw = [&](const Burst& burst, unsigned style, bool turn) {
            const XMFLOAT2 center{(burst.center.x-focus.x)*zoom/aspect,(burst.center.y-focus.y)*zoom};
            firework(f,(turn ? 3.75 : 1.5)*(t-burst.start),aspect,burst.key,
                     brightness*bursts.gain,bursts.colorTime,style,center,zoom,turn,burst.downward);
        };
        for (const auto& event : turns) {
            if (event.start > 0 && t-event.start < 8.)
                draw(event,mix(event.key+93)%fireworkStyles,true);
        }
        for (unsigned i = 0; i < scheduledCapacity; ++i) {
            const auto& burst = scheduled[(nextSlot+scheduledCapacity-1-i)%scheduledCapacity];
            if (burst.start <= 0. || t-burst.start >= 20.) break;
            draw(burst,order[(scheduledIndex+fireworkStyles-i)%fireworkStyles],false);
        }
    }
    auto& background = effects.stars;
    if (background.enabled) {
        if (background.restart) restartStars();
        background.updateAtSpeed(dt,0.,smoothing);
        drawStars(f,background.seconds,aspect,brightness*background.gain);
    }
}
}
