#include "scene.h"
#include "math.h"

namespace scene {
namespace {
using Vec = DirectX::XMFLOAT2;
Vec add(Vec a, Vec b) { return {a.x+b.x,a.y+b.y}; }
Vec sub(Vec a, Vec b) { return {a.x-b.x,a.y-b.y}; }
Vec mul(Vec a, float k) { return {a.x*k,a.y*k}; }
float dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y; }
float norm2(Vec a) { return dot(a,a); }

float arrivalSpeed(float u) {
    if (u < .15f) return .30f + .30f*u/.15f;
    if (u < .65f) return .60f + .25f*(u-.15f)/.50f;
    if (u < .95f) return .85f + .13f*(u-.65f)/.30f;
    if (u < .99f) return .98f + .04f*(u-.95f)/.04f;
    return 1.02f + .28f*(u-.99f)/.01f;
}

struct Group {
    Vec center{}, drift{};
    float mass{}, radius{};
    unsigned count{};
    uint32_t signature{};
};

// Accumulate offsets around the anchor to retain precision far from the origin.
Group localGroup(const Comet& anchor, std::span<const Comet> bodies, const Comet* skip = nullptr) {
    Group g;
    float second = 0.f;
    for (const auto& b : bodies) {
        if (&b == skip) continue;
        const Vec offset = sub(b.position,anchor.position);
        const float d2 = norm2(offset);
        if (d2 > .85f*.85f) continue;
        g.signature ^= mix(b.core.id ^ mix(b.core.mergers) ^ mix(b.disruptions+0x9e3779b9u));
        g.center = add(g.center,mul(offset,b.mass));
        g.drift = add(g.drift,mul(b.velocity,b.mass));
        g.mass += b.mass;
        second += b.mass*d2;
        g.radius = std::max(g.radius,b.core.radius);
        ++g.count;
    }
    // The anchor is always a member.
    g.center = mul(g.center,1.f/g.mass);
    g.drift = mul(g.drift,1.f/g.mass);
    g.radius = std::sqrt(std::max(g.radius*g.radius,second/g.mass-norm2(g.center)));
    g.center = add(g.center,anchor.position);
    return g;
}

// Solve |speed * direction - drift| = relative for the forward ray.
float raySpeed(Vec direction, Vec drift, float relative) {
    const float along = dot(direction,drift);
    const float disc = relative*relative - norm2(drift) + along*along;
    return disc >= 0.f ? along+std::sqrt(disc) : 0.f;
}

// Estimate the two-body periapsis in the target frame while keeping the
// sampled speed in the field frame. Reject incompatible rays after four tries.
bool approach(Comet& c, const Group& g, float peri, float side, float mu,
              Vec drift, float relative) {
    const Vec r = sub(c.position,g.center);
    const float d = std::sqrt(norm2(r));
    if (peri <= 0.f || peri >= .85f*d) return false;
    const Vec radial = mul(r,1.f/d);
    const Vec tangent{-radial.y*side,radial.x*side};
    const Vec offset = sub(drift,g.drift);
    float speed = relative;
    for (int i = 0; i < 4; ++i) {
        const float vt = peri/d*std::sqrt(speed*speed+2.f*mu*(1.f/peri-1.f/d));
        if (vt >= speed) return false;
        const Vec dir = add(mul(radial,-std::sqrt(1.f-(vt/speed)*(vt/speed))),mul(tangent,vt/speed));
        const float next = raySpeed(dir,offset,relative);
        if (next <= 0.f) return false;
        if (std::abs(next-speed) <= .02f*speed) {
            c.velocity = add(g.drift,mul(dir,next));
            return true;
        }
        speed = next;
    }
    return false;
}
}

ExternalField fieldAt(const Comet& c, std::span<const Comet> bodies, unsigned target) {
    float mass = 0.f, potential = 0.f;
    Vec momentum{};
    for (const auto& b : bodies) {
        if (&b == &c) continue;
        potential += b.mass*potentialKernel(c.position,b.position);
        mass += b.mass;
        momentum = add(momentum,mul(b.velocity,b.mass));
    }
    if (mass <= 0.f) return {};
    return {mul(momentum,1.f/mass),2.f*gravity*(3.f/target)*potential};
}

// Two-body estimate used only when choosing initial conditions. Actual close
// encounters still use all bodies, the softened force and the tidal model.
float pairPeriapsis(const Comet& a, const Comet& b, float attraction) {
    const Vec r = sub(a.position,b.position), v = sub(a.velocity,b.velocity);
    const float d = std::sqrt(norm2(r));
    if (d <= a.core.radius+b.core.radius) return 0.f;
    const float mu = attraction*(a.mass+b.mass);
    const float h = r.x*v.y-r.y*v.x;
    const float p = h*h/mu;
    return p/(1.f+std::sqrt(std::max(0.f,1.f+p*(norm2(v)/mu-2.f/d))));
}

static void freePass(Comet& c, std::span<const Comet> bodies, uint32_t key, unsigned target,
                     Vec focus, float zoom, float aspect) {
    const float base = std::sqrt(norm2(c.velocity));
    const float sample = arrivalSpeed(unit(key+8));
    // Keep rare fast visitors, but bias ordinary entries toward orbital speed.
    const float ratio = sample >= 1.f ? sample : std::lerp(.70f,sample,.40f);
    const float attraction = gravity*(3.f/target);
    Vec bestPosition{}, bestVelocity{};
    float best = -1.f;
    for (unsigned i = 0; i < 24; ++i) {
        const auto k = mix(key+100+i);
        const float angle = DirectX::XM_2PI*unit(k);
        const Vec radial{std::cos(angle),std::sin(angle)};
        const float edge = 1.06f/std::max(std::abs(radial.x),std::abs(radial.y));
        c.position = add(focus,{radial.x*edge*aspect/zoom,radial.y*edge/zoom});
        // Pass to either side of the viewport center. No body supplies an aim point.
        const float side = unit(k+1) < .5f ? -1.f : 1.f;
        const float offset = side*(.32f+.52f*unit(k+2));
        const Vec ray{(-edge*radial.x-offset*radial.y)*aspect,
                      -edge*radial.y+offset*radial.x};
        const Vec dir = mul(ray,1.f/std::sqrt(norm2(ray)));
        const auto field = fieldAt(c,bodies,target);
        const float speed = raySpeed(dir,field.drift,ratio*std::sqrt(field.escape2));
        c.velocity = mul(dir,speed > 0.f ? speed : base);
        float score = speed > 0.f ? 1.f : .8f;
        for (const auto& b : bodies) {
            if (&b == &c) continue;
            const Vec toBody = sub(b.position,c.position);
            const float contact = b.core.radius+c.core.radius;
            if (b.core.hole && dot(toBody,dir) > 0.f) {
                // Also reject the visual bullseye when the hole itself is moving.
                const float miss = std::abs(toBody.x*dir.y-toBody.y*dir.x);
                score = std::min(score,miss/std::max(4.f*contact,.18f/zoom));
            }
            if (dot(toBody,sub(c.velocity,b.velocity)) > 0.f) {
                const float clearance = b.core.hole ? 6.f*b.core.radius+contact : 2.5f*contact;
                score = std::min(score,pairPeriapsis(c,b,attraction)/clearance);
            }
            score = std::min(score,std::sqrt(norm2(toBody))/(3.f*contact));
        }
        if (score > best) {
            bestPosition = c.position;
            bestVelocity = c.velocity;
            best = score;
        }
        if (score >= 1.f) break;
    }
    c.position = c.trail[0] = bestPosition;
    c.velocity = bestVelocity;
}

void Scene::sampleNeighborhoods() {
    for (auto& c : activeComets()) {
        const auto g = localGroup(c,activeComets());
        if (g.count < 2 || g.signature != c.neighborhood ||
            g.radius > 2.f*c.typicalRadius || g.radius < .5f*c.typicalRadius) {
            c.neighborhood = g.signature;
            c.stableSince = ticks;
            c.typicalRadius = g.radius;
        } else {
            c.typicalRadius = std::lerp(c.typicalRadius,g.radius,.1f);
        }
    }
}

void Scene::chooseEntry(Comet& c, float aspect, std::span<const Comet> existing, uint32_t key) {
    if (targetCount >= 3 && targetCount <= 5) {
        freePass(c,existing,key,targetCount,focus,zoom,aspect);
        return;
    }
    const auto field = fieldAt(c,existing,targetCount);
    const float s = arrivalSpeed(unit(key+8));
    const float relative = s*std::sqrt(field.escape2);
    const float base = std::sqrt(norm2(c.velocity));
    const float chord = unit(key+22) < .9f ? std::min(aspect,1.f)/zoom : 0.f;
    const Vec start = sub(c.position,focus);
    // Draw chords through random interior points. The fallback uses the first
    // valid chord even if bulk drift makes the chosen relative speed impossible.
    Vec fallback{};
    bool found = false;
    for (unsigned i = 0; i < 12; ++i) {
        // The last point lies in the central inscribed disk, ensuring a long chord.
        const float safe = .3f*std::min(aspect,1.f);
        const Vec point{(2.f*unit(key+30+2*i)-1.f)*(i == 11 ? safe : aspect)/zoom,
                        (2.f*unit(key+31+2*i)-1.f)*(i == 11 ? safe : 1.f)/zoom};
        const Vec ray = sub(point,start);
        const Vec dir = mul(ray,1.f/std::sqrt(norm2(ray)));
        c.velocity = dir;
        if (!headingIntoView(c,focus,zoom,aspect,chord)) continue;
        if (norm2(fallback) == 0.f) fallback = mul(dir,base);
        if (relative <= 0.f) break;
        const float speed = raySpeed(dir,field.drift,relative);
        if (speed <= 0.f) continue;
        c.velocity = mul(dir,speed);
        found = true;
        break;
    }
    if (!found) {
        c.velocity = fallback;
        return;
    }

    const bool fast = s >= 1.f;
    const float a = std::min(1.f,3.f/targetCount);
    const float draw = unit(key+9);
    if (draw >= (fast ? 1.2f*std::sqrt(a) : .10f*a)) return;
    const Comet* anchor = nullptr;
    Group group{};
    uint32_t best = 0;
    for (const auto& b : existing) {
        if (&b == &c || std::abs(b.position.x-focus.x)*zoom > aspect ||
            std::abs(b.position.y-focus.y)*zoom > 1.f) continue;
        const auto score = mix((key+10)^b.core.id);
        if (anchor && score <= best) continue;
        if (fast) {
            const auto candidate = localGroup(b,existing,&c);
            if (candidate.count < 2) continue;
            group = candidate;
        }
        anchor = &b;
        best = score;
    }
    if (!anchor) return;
    float peri;
    if (fast) {
        const float age = anchor->neighborhood == group.signature ?
            float(ticks-anchor->stableSince)/30.f : 0.f;
        const float boost = 1.f+std::clamp((age-300.f)/600.f,0.f,1.f);
        if (draw >= .60f*std::sqrt(a)*boost) return;
        peri = group.radius*(.8f+1.2f*unit(key+11));
    } else {
        if (unit(key+13) >= maxMass/(maxMass+anchor->mass)) return;
        group.center = anchor->position;
        group.drift = anchor->velocity;
        group.mass = anchor->mass;
        const float u = unit(key+11);
        peri = (c.core.radius+anchor->core.radius)*(u < .14f ? .55f+3.f*u : 1.45f+4.2f*u);
    }
    const Vec freeVelocity = c.velocity;
    const float mu = gravity*(3.f/targetCount)*(group.mass+c.mass);
    if (!approach(c,group,peri,unit(key+12) < .5f ? -1.f : 1.f,mu,field.drift,relative) ||
        !headingIntoView(c,focus,zoom,aspect)) {
        c.velocity = freeVelocity;
        return;
    }
    if (!fast) return;
    // Reject a direct hit on any moving member along the initial ray.
    for (const auto& b : existing) {
        if (&b == &c) continue;
        const Vec r = sub(c.position,b.position), v = sub(c.velocity,b.velocity);
        const float t = std::max(0.f,-dot(r,v)/std::max(norm2(v),1.e-12f));
        const float contact = c.core.radius+b.core.radius;
        if (norm2(add(r,mul(v,t))) <= contact*contact) {
            c.velocity = freeVelocity;
            return;
        }
    }
}
}
