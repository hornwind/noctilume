#include "scene.h"
#include "math.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace scene {
namespace {
using DirectX::XMFLOAT2;
constexpr double frequency = 30.;
constexpr float gravity = .024f;
constexpr float gravityCore = .105f;
constexpr float trailFadeRate = 1.4f;
// Keep light groups gravitationally bound more often without raising peak pull.
constexpr float minMass = .60f, maxMass = 3.25f;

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
                if ((i < node.begin || i >= node.end) && d2 > node.openingDistance2) {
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

// Intersect the forward velocity ray with both viewport slabs at the same time.
bool headingIntoView(const Comet& c, XMFLOAT2 focus, float zoom, float aspect) {
    float enter = 0.f, leave = INFINITY;
    const auto clip = [&](float offset, float velocity, float extent) {
        if (velocity == 0.f) return std::abs(offset) <= extent;
        const float a = (-extent-offset)/velocity, b = (extent-offset)/velocity;
        enter = std::max(enter,std::min(a,b));
        leave = std::min(leave,std::max(a,b));
        return enter <= leave;
    };
    return clip(c.position.x-focus.x,c.velocity.x,aspect/zoom) &&
           clip(c.position.y-focus.y,c.velocity.y,1.f/zoom);
}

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
    const float mass = (c.mass-minMass)/(maxMass-minMass);
    const float size = (.024f + .048f*mass)*(.55f + .45f*limit/segments)*diameterScale;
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
        const float tip = fade((distance + .5f*length)/(1.6f*size));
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
    c.luminosity = .48f + .92f*weight;
    c.turning = c.tracked = c.covered = false;
    c.reserveAt = 0;
    c.head = 0;
    c.count = 1;
    c.trail[0] = c.position;
}

// Magnitude per unit mass and unit gravity, continuous across the linear core.
static float potentialKernel(XMFLOAT2 a, XMFLOAT2 b) {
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

    // Shoot through a point near the group, with room for grazing encounters.
    const float x = std::cos(angle), y = std::sin(angle);
    const float edge = 1.06f/std::max(std::abs(x),std::abs(y));
    c.position = {focus.x + x*edge*aspect/zoom,focus.y + y*edge/zoom};
    c.trail[0] = c.position;
    const bool guided = targetCount >= 3 && targetCount <= 8;
    XMFLOAT2 aim{}, momentum{};
    float weightSum = 0, potential = 0;
    for (const auto& other : existing) {
        if (&other == &c) continue;
        // Offscreen bodies contribute to gravity but do not steer the approach.
        if (guided) potential += other.mass*potentialKernel(c.position,other.position);
        const float sx = (other.position.x-focus.x)*zoom/aspect;
        const float sy = (other.position.y-focus.y)*zoom;
        if (std::abs(sx) > 1 || std::abs(sy) > 1) continue;
        const float w = guided ? other.mass : 1.f;
        aim.x += w*sx;
        aim.y += w*sy;
        weightSum += w;
        if (guided) {
            momentum.x += w*other.velocity.x;
            momentum.y += w*other.velocity.y;
        }
    }
    const float weight = weightSum > 0 ? .8f/weightSum : 0.f;
    aim.x = std::clamp(weight*aim.x + .64f*(unit(key+6)-.5f),-.85f,.85f);
    aim.y = std::clamp(weight*aim.y + .64f*(unit(key+7)-.5f),-.85f,.85f);
    const float dx = (aim.x-x*edge)*aspect, dy = aim.y-y*edge;
    const float distance = std::hypot(dx,dy);
    const float speed = std::hypot(c.velocity.x,c.velocity.y)/distance;
    if (guided && weightSum > 0) {
        const float escape = std::sqrt(2.f*gravity*(3.f/targetCount)*potential);
        const float relative = (.70f + .25f*unit(key+8))*escape/distance;
        c.velocity = {momentum.x/weightSum + dx*relative,momentum.y/weightSum + dy*relative};
        if (headingIntoView(c,focus,zoom,aspect)) return;
    }
    // Keep a direct entry when the group is absent or drifting past the viewport.
    c.velocity = {dx*speed,dy*speed};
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
    float best = 0;
    XMFLOAT2 anchor{};
    for (const auto& candidate : bodies) {
        float score = 0;
        unsigned members = 0;
        for (const auto& other : bodies) {
            if (!near(candidate.position,other.position)) continue;
            score += 1.f + .12f*other.mass/maxMass + (other.tracked ? .22f : 0.f);
            ++members;
        }
        if (members < 2 && cometCount > 1) continue;
        if (score > best) {
            best = score;
            anchor = candidate.position;
        }
    }
    for (auto& c : bodies) c.tracked = best > 0 && near(anchor,c.position);
}

void Scene::updateCamera(float aspect, const Effects& effects, float dt) {
    const float target = effects.targetZoom();
    zoom = std::lerp(zoom,target,1.f-std::exp(-4.f*dt));
    if (std::abs(zoom-target) < .00001f) zoom = target;
    XMFLOAT2 desired{};
    if (effects.trackingComets()) {
        groupDelay -= dt;
        if (groupDelay <= 0.f) {
            selectGroup();
            groupDelay = .25f;
        }
        XMFLOAT2 center{};
        float weight = 0;
        for (const auto& c : activeComets()) {
            if (!c.tracked) continue;
            const float w = 1.f + .12f*c.mass/maxMass;
            center.x += w*(c.position.x-focus.x);
            center.y += w*(c.position.y-focus.y);
            weight += w;
        }
        if (weight > 0.f) {
            const auto follow = [](float offset, float margin) {
                return .85f*(offset-std::clamp(offset,-margin,margin));
            };
            desired.x = follow(center.x/weight,.22f*aspect/zoom);
            desired.y = follow(center.y/weight,.22f/zoom);
        }
    } else {
        groupDelay = 0.f;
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
        for (auto& burst : scheduled) shift(burst.center);
        for (auto& burst : turns) shift(burst.center);
        originX += focus.x;
        originY += focus.y;
        focus = {};
    }
}

static float groupSpeedScale(std::span<const Comet> group, float totalMass, float attraction, float ratio) {
    float binding = 0, kinetic = 0;
    for (size_t i = 0; i < group.size(); ++i) {
        const auto& a = group[i];
        for (const auto& b : group.first(i)) {
            const float masses = a.mass*b.mass;
            binding += masses*potentialKernel(a.position,b.position);
            // Pairwise differences exclude center-of-mass motion.
            const float vx = a.velocity.x-b.velocity.x, vy = a.velocity.y-b.velocity.y;
            kinetic += masses*(vx*vx + vy*vy);
        }
    }
    kinetic *= .5f/totalMass;
    return kinetic > 0 ? std::sqrt(ratio*attraction*binding/kinetic) : 1.f;
}

void Scene::advance(double seconds, float aspect, const Effect& fireworks) {
    const auto comets = activeComets();
    constexpr float dt = .40f / float(frequency);
    const auto target = static_cast<uint64_t>(seconds*frequency);
    if (ticks && ticks == target) return;
    // Keep the pace comparable as more bodies contribute to each acceleration.
    const float pull = gravity*dt*(3.f/targetCount);
    if (!comets.front().count) {
        const float phase = DirectX::XM_2PI*unit(seed+711);
        const float paletteStart = unit(seed ^ 0x94d049bbu);
        const bool smallGroup = cometCount >= 3 && cometCount <= 5;
        XMFLOAT2 momentum{};
        float total = 0;
        for (unsigned i = 0; i < cometCount; ++i) {
            auto& c = comets[i];
            const auto key = mix(seed+712+i);
            float offset = (smallGroup ? 1.9f : .54f)*(unit(key+2)-.5f);
            // The phase already randomizes the first body's location.
            if (smallGroup && i == 0 && unit(seed+709) < .5f) offset += DirectX::XM_PI;
            launch(c,phase + DirectX::XM_2PI*i/cometCount + .5f*(unit(key+5)-.5f),aspect,key,offset);
            const float hue = paletteStart + float(i)/cometCount;
            c.hue = hue - std::floor(hue);
            momentum.x += c.velocity.x*c.mass;
            momentum.y += c.velocity.y*c.mass;
            total += c.mass;
        }
        if (cometCount > 1) {
            // Start a binary near orbital speed even for two very light bodies.
            float scale = 1.f;
            if (cometCount == 2) {
                const auto& a = comets[0];
                const auto& b = comets[1];
                const float separation = std::hypot(a.position.x-b.position.x,a.position.y-b.position.y);
                const float relative = std::hypot(a.velocity.x-b.velocity.x,a.velocity.y-b.velocity.y);
                scale = (.72f + .4f*unit(seed+710))*std::sqrt(pull*total/(dt*separation))/relative;
            } else if (smallGroup) {
                scale = groupSpeedScale(comets,total,pull/dt,.30f + .15f*unit(seed+710));
            }
            for (auto& c : comets) {
                c.velocity.x = scale*(c.velocity.x - momentum.x/total);
                c.velocity.y = scale*(c.velocity.y - momentum.y/total);
            }
        }
        for (auto& c : comets) {
            c.position.x += focus.x;
            c.position.y += focus.y;
            c.trail[0] = c.position;
        }
    }
    while (ticks < target) {
        // Symplectic Euler: update all velocities before moving any body.
        if (cometCount > 1) BarnesHut(comets).kick(pull);
        for (auto& c : comets) {
            c.position.x += dt*c.velocity.x;
            c.position.y += dt*c.velocity.y;
            c.head = (c.head+1) % (segments+1);
            c.count = std::min(c.count+1,unsigned(segments+1));
            c.trail[c.head] = c.position;
            // This tick advances the fade clock for the entire existing trail.
            const float speed = std::sqrt(c.velocity.x*c.velocity.x + c.velocity.y*c.velocity.y);
            const float mass = (c.mass-minMass)/(maxMass-minMass);
            c.fadeStep[c.head] = trailFadeRate/(.24f + .68f*speed/(speed+.18f) + .08f*mass);
        }
        if (cometCount == 1) {
            ++ticks;
            continue;
        }
        if (fireworks.enabled && ticks >= turnStartTick + 30) {
            for (auto& c : comets) detectTurn(c,aspect,fireworks.seconds);
        }
        ++ticks;
    }
}
void Effect::update(double dt, double paletteDelta, float smoothing) {
    const float target = std::exp2(exposure * .25f);
    if (restart) {
        seconds = colorTime = 0.;
        gain = target;
        restart = false;
        return;
    }
    seconds += dt * std::exp2(speed * .25);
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

void Scene::drawComets(Frame& f, float aspect, float brightness, float colorPhase) {
    const unsigned limit = std::min(unsigned(segments),trailBudget/cometCount);
    const float diameterScale = std::sqrt(std::sqrt(zoom));
    const unsigned capacity = std::min(maxComets,targetCount +
        (targetCount <= 2 ? 0u : targetCount <= 5 ? 1u : 2u));
    std::array<bool,maxComets> retire{};
    unsigned visible = 0;
    for (unsigned i = 0; i < cometCount; ++i) {
        auto& c = storage[i];
        const bool present = drawComet(f,c,aspect,brightness,colorPhase,focus,zoom,diameterScale,limit);
        if (present) ++visible;

        // Wait for the last visible sample of the curved trail.
        const float dx = c.position.x-focus.x, dy = c.position.y-focus.y;
        if (present || dx*c.velocity.x+dy*c.velocity.y <= 0 ||
            headingIntoView(c,focus,zoom,aspect)) {
            c.reserveAt = 0;
            c.covered = false;
            continue;
        }
        // Keep a margin beyond the widest lens, regardless of manual zoom.
        // A lone body follows a straight line and cannot curve back.
        constexpr float extent = 1.2f/Effects::minZoom;
        if (targetCount == 1 || std::abs(dx) > extent*aspect || std::abs(dy) > extent) {
            retire[i] = true;
        } else if (capacity > targetCount && !c.covered && !c.reserveAt) {
            const double delay = 5. + 3.*unit(seed+uint32_t(ticks)+i);
            c.reserveAt = ticks + uint64_t(std::ceil(delay*frequency));
        }
    }

    // Work backwards so swapping out an escaping body never skips one.
    for (unsigned i = cometCount; i-- > 0;) {
        if (!retire[i]) continue;
        if (cometCount > targetCount) {
            --cometCount;
            if (i != cometCount) storage[i] = storage[cometCount];
        } else {
            launchIncoming(storage[i],aspect,activeComets());
        }
    }
    for (unsigned i = 0; i < cometCount && cometCount < capacity && visible < targetCount; ++i) {
        auto& c = storage[i];
        if (!c.reserveAt || ticks < c.reserveAt) continue;
        c.reserveAt = 0;
        c.covered = true;
        launchIncoming(storage[cometCount],aspect,activeComets());
        ++cometCount;
        ++visible;
    }
}

void Scene::sample(Frame& f, float aspect, Effects& effects, float brightness,
                   double dt, double paletteDelta, float smoothing) {
    f.vertices = f.particles = f.nebulae = 0;
    auto& bodies = effects.comets;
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
        if (std::min(targetCount,requested) <= 2) bodies.restart = true;
        targetCount = requested;
        if (bodies.enabled && !bodies.restart) {
            for (unsigned i = cometCount; i < requested; ++i)
                launchIncoming(storage[i],aspect,{storage.data(),i});
            cometCount = requested;
        }
    }
    if (bodies.enabled && bodies.restart) {
        ticks = turnStartTick = generation = 0;
        cometCount = targetCount;
        groupDelay = 0.f;
        for (auto& c : activeComets()) c.count = 0;
    }
    // Turn bursts need the fireworks clock before the first comet step.
    if (bursts.enabled) {
        const double before = bursts.restart ? 0. : bursts.seconds;
        if (bursts.restart) restartFireworks();
        bursts.update(dt,paletteDelta,smoothing);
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
        bodies.update(dt,paletteDelta,smoothing);
        advance(bodies.seconds,aspect,bursts);
    }
    updateCamera(aspect,effects,float(dt));
    if (bodies.enabled) {
        const float colorPhase = float(std::fmod(bodies.colorTime,540.)/540.);
        drawComets(f,aspect,brightness*bodies.gain,colorPhase);
    }
    f.trailSamples = f.particles;

    auto& skyEffect = effects.aurora;
    if (skyEffect.enabled) {
        // Crossfade in real time even when the aurora clock runs slowly.
        const float target = effects.trackingComets() ? 1.f : 0.f;
        const float step = float(dt * .5);
        auroraTracking = skyEffect.restart ? target
            : auroraTracking + std::clamp(target-auroraTracking,-step,step);
        skyEffect.update(dt,paletteDelta,smoothing);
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
        background.update(dt,0.,smoothing);
        drawStars(f,background.seconds,aspect,brightness*background.gain);
    }
}
}
