#include "scene.h"
#include "math.h"
#include <algorithm>
#include <cmath>

namespace scene {
namespace {
using Vec = DirectX::XMFLOAT2;
Vec add(Vec a, Vec b) { return {a.x+b.x,a.y+b.y}; }
Vec sub(Vec a, Vec b) { return {a.x-b.x,a.y-b.y}; }
Vec mul(Vec a, float k) { return {a.x*k,a.y*k}; }
float dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y; }
float cross(Vec a, Vec b) { return a.x*b.y-a.y*b.x; }
float norm2(Vec a) { return dot(a,a); }
Vec barycenter(Vec a, double m, Vec b, double n) {
    return {float((m*a.x+n*b.x)/(m+n)),float((m*a.y+n*b.y)/(m+n))};
}
float radius(const Comet& c) {
    return c.core.hole ? .034f*std::cbrt(c.mass/6.5f) : .026f*std::cbrt(c.mass);
}

// Fold a parcel into the center of mass. Internal angular momentum includes
// orbital motion about the new center, including when a whole body is captured.
void absorb(Comet& c, Vec p, Vec v, float mass, float spin, float hue, float g, bool feedDisk = true) {
    auto& r = c.core;
    const Vec delta = sub(p,c.position);
    const float fraction = mass/(mass+c.mass);
    const float orbital = c.mass*fraction*cross(delta,sub(v,c.velocity));
    r.spin += spin + orbital;
    c.position = barycenter(c.position,c.mass,p,mass);
    c.velocity = barycenter(c.velocity,c.mass,v,mass);
    c.hue += fraction*std::remainder(hue-c.hue,1.f);
    c.hue -= std::floor(c.hue);
    // At very high supply, unresolved symmetric outflows carry away excess
    // material at the barycentric velocity. Never let replenishment increase
    // the force scale without limit over an overnight run.
    constexpr float maxRetained = 40.f;
    const float retained = std::min(mass,maxRetained-c.mass);
    r.spin *= (c.mass+retained)/(c.mass+mass);
    c.mass += retained;
    r.heat = std::min(1.f,r.heat + 3.f*fraction);
    if (r.hole && feedDisk) {
        const float impact = std::atan2(delta.y,delta.x);
        r.azimuth += std::remainder(impact-r.azimuth,DirectX::XM_2PI)*mass/(mass+r.glow);
        const float angular = std::abs(orbital)/(mass*(1.f-fraction));
        const float orbit = angular*angular/(g*c.mass);
        const float diskFraction = std::clamp(orbit/(r.radius+.001f),.08f,1.f);
        r.disk += retained*diskFraction;
        r.glow = std::min(1.f,r.glow + .65f*mass);
    }
    r.radius = radius(c);
}

// Eject from a surface with recoil. The source retains the unresolved spin.
void shed(Comet& c, Debris& p, Vec axis, float mass, Vec relative) {
    const Vec offset = mul(axis,1.08f*c.core.radius);
    p = {add(c.position,offset),add(c.velocity,relative),mass,c.hue,0.f,c.core.id,0};
    c.mass -= mass;
    c.position = sub(c.position,mul(offset,mass/c.mass));
    c.velocity = sub(c.velocity,mul(relative,mass/c.mass));
    c.core.spin -= mass*(1.f+mass/c.mass)*cross(offset,relative);
    c.core.radius = radius(c);
}

float contactTime(Vec r, Vec v, float distance, float duration) {
    const float gap = norm2(r)-distance*distance;
    const float rv = dot(r,v);
    if (gap <= 0.f) return gap < -1.e-7f || rv < 0.f ? 0.f : INFINITY;
    if (rv >= 0.f || gap > -2.f*rv*duration) return INFINITY;
    const float d = rv*rv-norm2(v)*gap;
    return d >= 0.f ? gap/(std::sqrt(d)-rv) : INFINITY;
}
}

// A close tidal pass can tear a nucleus apart well outside the capture
// surface. Only the resulting stream crosses that smaller surface.
static float tidalRadius(const Comet& host, const Comet& donor) {
    if (donor.core.hole) return 0.f;
    // At constant density the donor's radius cancels the mass ratio.
    if (host.core.hole) return host.core.radius*(3.25f*.026f/.034f)*std::cbrt(6.5f);
    // The differential pull depends on mass and distance, regardless of
    // whether the larger nucleus has already experienced a merger.
    if (host.mass > 2.f*donor.mass) return 2.65f*host.core.radius;
    return 0.f;
}

static float interactionRadius(const Comet& a, const Comet& b) {
    const bool first = a.core.hole || (!b.core.hole && a.mass >= b.mass);
    const auto& host = first ? a : b;
    const auto& donor = first ? b : a;
    const float contact = host.core.radius+donor.core.radius;
    // Overlapping tidal zones must not alternately strip the same nucleus
    // at zero elapsed time. Physical contact remains active with every body.
    if (donor.core.tidalHost) return contact;
    return std::max(contact,tidalRadius(host,donor));
}

// Return true only if there is no surviving nucleus. Freeze the tidal
// energy distribution at entry, then integrate every fragment independently.
bool Scene::disrupt(const Comet& host, Comet& donor, Vec axis, float d, float g) {
    const Vec v = sub(donor.velocity,host.velocity);
    const float mu = g*(host.mass+donor.mass);
    const float h = d*cross(axis,v);
    const float energy = .5f*norm2(v)-mu/std::max(d,.0001f);
    const float eccentricity = std::sqrt(std::max(0.f,1.f+2.f*energy*h*h/(mu*mu)));
    const float peri = h*h/(mu*(1.f+eccentricity));
    const float depth = 1.f-peri/tidalRadius(host,donor);
    const bool full = host.core.hole && (depth >= .34f || donor.mass < .12f);
    const bool cometPair = !host.core.hole && !host.core.mergers && !donor.core.mergers;
    const float penetration = fade(depth/.4f);
    // Keep an ordinary flyby less destructive than a compact-object pass.
    // A solid impact may still follow if the reduced radii overlap.
    const float lost = full ? 1.f : cometPair ? .08f+.37f*penetration : .10f+.53f*penetration;
    donor.core.tidalHost = host.core.id;
    donor.core.exposure = 0.f;
    if (dot(axis,v) >= 0.f || donor.mass < .06f) return false;
    std::array<Debris*,64> slots;
    const unsigned lightBudget = full ? 44u : 8u+2u*unsigned(10.f*lost);
    const unsigned wanted = full ? unsigned(slots.size()) : lightBudget+2u*(lightBudget/4u);
    unsigned n = 0;
    for (auto& p : debris) {
        if (p.mass) continue;
        slots[n++] = &p;
        if (n == wanted) break;
    }
    // Long return orbits can occupy the entire pool. Coarsen nearby parts
    // of an older stream only when their orbital energies have the same sign.
    if (n < 8) {
        for (auto& a : debris) {
            if (!a.mass || a.kind != Debris::Kind::Stream || a.age < 15) continue;
            for (auto& b : debris) {
                if (!b.mass || &a == &b || b.kind != a.kind || b.source != a.source || b.age < 15) continue;
                if ((a.energyRatio < 0.f) != (b.energyRatio < 0.f)) continue;
                const Vec r = sub(b.position,a.position), dv = sub(b.velocity,a.velocity);
                if (norm2(r) > .04f*.04f || norm2(dv) > .04f*.04f) continue;
                const float sum = a.mass+b.mass;
                a.spin += b.spin+a.mass*b.mass/sum*cross(r,dv);
                a.position = barycenter(a.position,a.mass,b.position,b.mass);
                a.velocity = barycenter(a.velocity,a.mass,b.velocity,b.mass);
                a.mass = sum;
                b.mass = 0.f;
                slots[n++] = &b;
                break;
            }
            if (n >= 8) break;
        }
    }
    n -= n%2;
    if (!n) return false;

    const float loose = donor.mass*lost;
    const float mass = loose/n;
    const Vec tangent = mul(Vec{-axis.y,axis.x},std::copysign(1.f,h));
    const float width = std::min((cometPair ? .43f : .34f)*d,1.65f*donor.core.radius);
    const float shear = std::sqrt(g*host.mass/d)*width/d;
    Vec moment{}, momentum{};
    float orbital = 0.f;
    for (unsigned j = 0; j < n; ++j) {
        // The outer end starts higher in the potential well. The tidal
        // velocity gradient and inherited orbit determine the escape fraction.
        const float u = (float(j/2)+.5f)*2.f/n;
        const float side = j%2 ? 1.f : -1.f;
        const float x = side*(full ? u : .74f+.26f*u);
        const float fan = unit(mix(donor.core.id+uint32_t(ticks)+j/2))-.5f;
        const Vec offset = mul(add(mul(axis,x),mul(tangent,.16f*x*fan)),width);
        const Vec kick = mul(add(mul(axis,.36f*x),mul(tangent,(.62f+.38f*fan)*x)),shear);
        // A little more mass leaves through the inner neck. Recoil changes
        // the survivor's orbit without imposing a prescribed return time.
        const float dm = full ? mass : mass*(1.f-.13f*side);
        auto& p = *slots[j];
        p = {add(donor.position,offset),add(donor.velocity,kick),dm,donor.hue,
             donor.core.spin*(dm/donor.mass),host.core.id,0,Debris::Kind::Stream};
        p.lightScale = std::min(1.f,float(lightBudget)/n);
        moment = add(moment,mul(offset,dm));
        momentum = add(momentum,mul(kick,dm));
        orbital += dm*cross(offset,kick);
    }
    if (full) {
        for (unsigned j = 0; j < n; ++j) slots[j]->spin -= orbital/n;
        return true;
    }
    donor.mass -= loose;
    donor.position = sub(donor.position,mul(moment,1.f/donor.mass));
    donor.velocity = sub(donor.velocity,mul(momentum,1.f/donor.mass));
    donor.core.spin = donor.core.spin*(1.f-lost)-orbital-cross(moment,momentum)/donor.mass;
    donor.core.radius = radius(donor);
    donor.core.stretch = 1.f;
    donor.core.axis = mul(axis,-1.f);
    donor.luminosity *= std::sqrt(1.f-lost);
    return false;
}

void Scene::scatter(Comet& host, const Comet& donor, Vec axis, float g) {
    std::array<Debris*,24> slots;
    unsigned n = 0;
    for (auto& p : debris) {
        if (p.mass) continue;
        slots[n++] = &p;
        if (n == slots.size()) break;
    }
    if (n < 2) {
        absorb(host,donor.position,donor.velocity,donor.mass,donor.core.spin,donor.hue,g);
        return;
    }
    const Vec r = sub(donor.position,host.position), v = sub(donor.velocity,host.velocity);
    const float total = host.mass+donor.mass;
    const float initialSpin = host.core.spin+donor.core.spin+host.mass*donor.mass/total*cross(r,v);
    const Vec center = barycenter(host.position,host.mass,donor.position,donor.mass);
    const Vec drift = barycenter(host.velocity,host.mass,donor.velocity,donor.mass);
    const float sense = std::copysign(1.f,cross(r,v));
    const uint32_t key = mix(host.core.id+donor.core.id*173u+uint32_t(ticks));
    const float loose = std::min(.82f*donor.mass,.36f*total);
    absorb(host,donor.position,donor.velocity,donor.mass-loose,0.f,donor.hue,g);
    host.core.assembled = .22f;
    Vec moment{}, momentum{};
    float orbital = 0.f;
    for (unsigned j = 0; j < n; ++j) {
        const auto k = mix(key+j);
        const float angle = DirectX::XM_2PI*(j/2)*2.f/n + (j%2 ? .082f : 0.f);
        const Vec side{-axis.y,axis.x};
        const Vec radial = add(mul(axis,std::cos(angle)),mul(side,std::sin(angle)));
        const Vec tangent{-sense*radial.y,sense*radial.x};
        const float distance = host.core.radius*(1.55f+1.15f*unit(key+j/2));
        const float speed = std::sqrt(g*host.mass/distance);
        const bool pair = j < 2;
        const float along = pair ? 1.f : .41f+.58f*unit(k+1);
        const float outward = pair ? .09f : .22f+.46f*unit(k+2);
        const Vec offset = mul(radial,distance);
        const Vec relative = mul(add(mul(tangent,along),mul(radial,outward)),speed);
        const float mass = loose/n;
        auto& p = *slots[j];
        p = {offset,relative,mass,donor.hue,0.f,host.core.id,0,Debris::Kind::Rock};
        p.lightScale = std::min(1.f,18.f/n);
        moment = add(moment,mul(offset,mass));
        momentum = add(momentum,mul(relative,mass));
        orbital += mass*cross(offset,relative);
    }
    // Translate the whole cloud back to the original center and momentum.
    // Any unresolved angular momentum stays in the central body's spin.
    const float combined = host.mass+loose;
    host.position = sub(center,mul(moment,1.f/combined));
    host.velocity = sub(drift,mul(momentum,1.f/combined));
    host.core.spin = initialSpin-orbital+cross(moment,momentum)/combined;
    for (unsigned j = 0; j < n; ++j) {
        auto& p = *slots[j];
        p.position = add(host.position,p.position);
        p.velocity = add(host.velocity,p.velocity);
    }
}

void Scene::clusterDebris(float g) {
    // Keep satellite motion entirely in the particle integrator. A source
    // ID identifies related fragments, never an orbit constraint.
    using Kind = Debris::Kind;
    std::array<Debris*,maxDebris> rocks;
    unsigned count = 0;
    for (auto& p : debris)
        if (p.mass && p.kind == Kind::Rock && p.age >= 5) rocks[count++] = &p;
    for (unsigned i = 0; i < count; ++i) {
        auto& a = *rocks[i];
        if (!a.mass) continue;
        for (unsigned j = i+1; j < count; ++j) {
            auto& b = *rocks[j];
            if (!b.mass || b.source != a.source) continue;
            const Vec r = sub(b.position,a.position), v = sub(b.velocity,a.velocity);
            const float m = a.mass+b.mass;
            if (norm2(r) > .016f*.016f || norm2(v) > 2.f*g*m/.016f) continue;
            a.position = barycenter(a.position,a.mass,b.position,b.mass);
            a.velocity = barycenter(a.velocity,a.mass,b.velocity,b.mass);
            a.spin += b.spin+a.mass*b.mass/m*cross(r,v);
            a.mass = m;
            a.kind = Kind::Moon;
            b.mass = 0.f;
            break;
        }
    }
}

void Scene::leaveTrail(const Comet& c) {
    if (c.count < 2 || c.core.hole) return;
    auto& echo = echoes[nextEcho++ % fadingTrails];
    echo.born = ticks;
    echo.count = std::min({c.count,fadingSamples,trailBudget/bodyCount});
    echo.hue = c.hue;
    echo.width = .024f+.048f*std::clamp((c.mass-.60f)/2.65f,0.f,1.f);
    for (unsigned j = 0; j < echo.count; ++j)
        echo.path[j] = c.trail[(c.head+segments+1-j)%(segments+1)];
}

void Scene::evolveRemnants(const Effects& effects, float rotationStep) {
    const float threshold = effects.collapseMass();
    if (!effects.blackHoles && holeCount) {
        // Returning nuclei already occupy storage. Let the surplus leave naturally.
        drainingSurplus = bodyCount > targetCount;
        holeCount = 0;
        trackedHole = 0;
        groupDelay = 0.f;
    }
    for (auto& c : activeBodies()) {
        auto& r = c.core;
        if (!effects.blackHoles) {
            r.hole = false;
            r.disk = 0.f; // Already counted in c.mass.
            r.tidalHost = 0;
            r.exposure = 0.f;
        } else if (!r.hole && holeCount < maxHoles && r.mergers >= 2 && c.mass >= threshold) {
            r.hole = true;
            ++holeCount;
            c.reserveAt = 0;
            c.covered = false;
            r.disk = .08f*c.mass*r.heat;
            r.glow = std::max(r.glow,.5f*r.heat);
            r.azimuth = r.phase;
            r.flow = r.phase;
            r.tilt = .78f*(unit(seed^mix(r.id))-.5f);
            r.tidalHost = 0;
            groupDelay = 0.f;
        }
        r.radius = radius(c);
        r.assembled = std::min(1.f,r.assembled+.015f);
        r.opacity = std::clamp(r.opacity + (r.hole ? .024f : -.035f),0.f,1.f);
        r.heat *= .991f;
        r.stretch *= .87f;
        r.exposure *= .86f;
        if (!r.hole || r.opacity < 1.f) {
            const float rate = r.spin/(.4f*c.mass*r.radius*r.radius);
            // Wrap after two turns so the half-speed ring also completes a full turn.
            r.phase = std::remainder(r.phase+.012f*rotationStep*std::clamp(rate,-4.f,4.f),2.f*DirectX::XM_2PI);
        }
        if (r.hole || r.opacity > 0.f) {
            // Fixed comet ticks. Drain the reservoir and let stored heat fade
            // independently, so multiple impacts can overlap smoothly.
            // Two steps reproduce the old unclipped reservoir and glow update.
            // Inflow gain = 1.4 * (1 + sqrt(.9917)) / (sqrt(.9917) + sqrt(.994)).
            const float inflow = r.disk*.00415865f;
            r.disk -= inflow;
            r.glow = std::min(1.f,.9969955f*r.glow + 1.402111f*inflow);
            r.azimuth = std::remainder(r.azimuth+std::copysign(.046f,r.spin),DirectX::XM_2PI);
            r.flow = std::remainder(r.flow+std::copysign(.022f,r.spin),DirectX::XM_2PI);
        }
    }
}

void Scene::advanceDebris(float dt, float g, float aspect, bool firstStep, bool contacts) {
    const float halfHeight = 1.f/zoom, halfWidth = aspect*halfHeight;
    const auto visible = [&](Vec point) {
        return std::abs(point.x-focus.x) <= halfWidth && std::abs(point.y-focus.y) <= halfHeight;
    };
    // Packets interact reciprocally with nuclei. A packet leaving the entire
    // simulation volume exports its mass, just as a departing comet does.
    for (auto& p : debris) {
        if (!p.mass) continue;
        if (firstStep) ++p.age;
        bool returning = false;
        for (auto& c : activeBodies()) {
            const Vec delta = sub(c.position,p.position);
            const float d2 = norm2(delta);
            const float softened = std::max(d2,.045f*.045f);
            const Vec impulse = mul(delta,g*dt/(softened*std::sqrt(softened)));
            p.velocity = add(p.velocity,mul(impulse,c.mass));
            c.velocity = sub(c.velocity,mul(impulse,p.mass));
            if (p.source != c.core.id) continue;
            if (p.kind == Debris::Kind::Stream) {
                const float binding = g*c.mass*potentialKernel(c.position,p.position);
                p.energyRatio = .5f*norm2(sub(p.velocity,c.velocity))/binding-1.f;
                returning = p.energyRatio < 0.f;
            }
            // Only tightly bound debris mixes with the inner flow. Let
            // marginal and escaping material finish its ballistic arc.
            if (contacts && d2 < .32f*.32f && ((p.kind == Debris::Kind::Stream && p.energyRatio < -.16f) ||
                (p.kind == Debris::Kind::Rock && p.age > 7))) {
                // A bound stream around a hole loses momentum more gradually.
                // Direct crossings of the capture radius still accrete immediately.
                const float drag = p.kind == Debris::Kind::Rock ? .58f : c.core.hole ? .18f : .36f;
                const Vec change = mul(sub(c.velocity,p.velocity),drag*dt);
                p.velocity = add(p.velocity,change);
                c.velocity = sub(c.velocity,mul(change,p.mass/c.mass));
                c.core.spin += p.mass*cross(delta,change);
            }
        }
        if (contacts) {
            float earliest = dt;
            Comet* receiver = nullptr;
            // Give freshly stripped material time to separate. Satellites keep
            // their ordinary collision radius even when crossing a comet's coma.
            const bool collectible = p.age >= 8 && p.kind != Debris::Kind::Moon && visible(p.position);
            for (auto& c : activeBodies()) {
                if (c.core.id == p.source && p.kind == Debris::Kind::Dust && p.age < 4) continue;
                float reach = c.core.radius;
                if (collectible && !c.core.mergers && !c.core.hole && visible(c.position))
                    reach *= 1.75f;
                const float time = contactTime(sub(c.position,p.position),sub(c.velocity,p.velocity),reach,earliest);
                if (time <= earliest) { earliest = time; receiver = &c; }
            }
            if (receiver) {
                const float before = receiver->mass;
                absorb(*receiver,p.position,p.velocity,p.mass,p.spin,p.hue,g);
                if (!receiver->core.mergers)
                    receiver->luminosity = std::min(1.4f,receiver->luminosity*std::sqrt(receiver->mass/before));
                p.mass = 0.f;
                continue;
            }
        }
        p.position = add(p.position,mul(p.velocity,dt));
        const Vec offset = sub(p.position,focus);
        if (!returning && norm2(offset) > 400.f && dot(offset,p.velocity) > 0.f) p.mass = 0.f;
    }
}

void Scene::encounters(float dt, float g, float aspect, bool firstStep) {
    if (firstStep) clusterDebris(g);
    const auto freePacket = [&]() -> Debris* {
        for (auto& p : debris) if (p.mass == 0.f) return &p;
        return nullptr;
    };
    // Each donor responds to its strongest tide. Eggleton gives a volume
    // radius for circular pairs, an instantaneous scale only for flybys.
    for (auto& c : activeBodies()) {
        auto& r = c.core;
        if (r.hole) {
            // Only gas beyond the Roche lobe can be drawn out of a disk.
            // Resolve the bridge as ordinary massive parcels, never by
            // adding mass to a companion before the stream actually arrives.
            if (!firstStep || r.disk < .012f || (ticks+r.id)%6 != 0) continue;
            const Comet* companion = nullptr;
            float strongest = 0.f;
            Vec axis{};
            for (const auto& other : activeBodies()) {
                if (!other.core.hole || &other == &c) continue;
                const Vec delta = sub(other.position,c.position);
                const float d = std::sqrt(norm2(delta));
                if (d <= r.radius+other.core.radius || d > .6f) continue;
                const float q = std::cbrt(c.mass/other.mass);
                const float lobe = d*.49f*q*q/(.6f*q*q+std::log1p(q));
                const float overflow = 1.f-lobe/(2.8f*r.radius);
                if (overflow <= strongest) continue;
                strongest = overflow;
                companion = &other;
                axis = mul(delta,1.f/d);
            }
            if (companion) {
                if (auto* p = freePacket()) {
                    const float dm = .055f*strongest*r.disk;
                    const float speed = std::sqrt(g*c.mass/r.radius);
                    const Vec side{-axis.y,axis.x};
                    const Vec flow = add(mul(axis,1.08f*speed),mul(side,std::copysign(.48f*speed,r.spin)));
                    shed(c,*p,axis,dm,flow);
                    r.disk -= dm;
                    p->kind = Debris::Kind::Stream;
                    p->source = companion->core.id;
                    p->energyRatio = -1.f;
                }
            }
            continue;
        }
        if (r.tidalHost) {
            // Rearm after leaving the disruption zone, never on a timer
            // while the same pericenter passage is still in progress.
            bool inside = false;
            for (const auto& other : activeBodies()) {
                if (other.core.id != r.tidalHost) continue;
                const float exit = 1.04f*tidalRadius(other,c);
                inside = norm2(sub(other.position,c.position)) <= exit*exit;
                break;
            }
            if (!inside) r.tidalHost = 0;
        }
        const Comet* companion = nullptr;
        float tide = 0.f, separation = 0.f;
        for (const auto& other : activeBodies()) {
            if (&other == &c) continue;
            const float d2 = norm2(sub(other.position,c.position));
            if (d2 > .16f || d2 < 1.e-10f) continue;
            const float d = std::sqrt(d2), strength = other.mass/(d2*d);
            if (strength > tide) { companion = &other; tide = strength; separation = d; }
        }
        if (!companion) continue;
        const float q = std::cbrt(c.mass/companion->mass);
        const float lobe = separation*.49f*q*q/(.6f*q*q+std::log1p(q));
        const float fill = r.radius/lobe;
        if (fill < .65f) continue;
        r.axis = mul(sub(companion->position,c.position),1.f/separation);
        r.stretch = std::max(r.stretch,fade((fill-.65f)/.58f));
        if (fill <= 1.f || separation <= r.radius+companion->core.radius || c.mass < .09f ||
            r.tidalHost == companion->core.id) continue;
        const float exposure = dt*std::sqrt(g*c.mass/(r.radius*r.radius*r.radius));
        r.exposure = std::min(1.f,r.exposure + exposure*(fill-1.f));
        if (r.exposure < .075f) continue;
        const float fraction = std::min(.12f,.45f*r.exposure);
        if (auto* p = freePacket()) {
            const Vec flow = mul(r.axis,.4f*std::sqrt(g*c.mass/r.radius));
            shed(c,*p,r.axis,c.mass*fraction,flow);
            r.exposure = 0.f;
        }
    }

    advanceDebris(dt,g,aspect,firstStep,true);

    // Swept contacts in chronological order. Rebuild candidates after every
    // event since compaction and recoil invalidate the previous trajectories.
    float left = dt;
    for (unsigned event = 0; event < maxBodies && left > 0.f; ++event) {
        unsigned first = 0, second = 0;
        float soonest = left;
        for (unsigned i = 0; i < bodyCount; ++i) {
            const auto& a = storage[i];
            for (unsigned j = i+1; j < bodyCount; ++j) {
                const auto& b = storage[j];
                const float t = contactTime(sub(b.position,a.position),sub(b.velocity,a.velocity),
                                            interactionRadius(a,b),left);
                if (t <= soonest) { first = i; second = j; soonest = t; }
            }
        }
        for (auto& c : activeBodies()) c.position = add(c.position,mul(c.velocity,soonest));
        left -= soonest;
        if (first == second) break;
        if (storage[first].core.hole != storage[second].core.hole ?
            storage[second].core.hole : storage[second].mass > storage[first].mass)
            std::swap(first,second);
        auto& a = storage[first];
        auto& b = storage[second];
        const Vec delta = sub(b.position,a.position), v = sub(b.velocity,a.velocity);
        const float distance = std::sqrt(norm2(delta));
        const Vec axis = distance > 1.e-6f ? mul(delta,1.f/distance) : Vec{1.f,0.f};
        const float total = a.mass+b.mass, contact = a.core.radius+b.core.radius;
        if (interactionRadius(a,b) > contact && distance > contact) {
            if (disrupt(a,b,axis,distance,g)) {
                leaveTrail(b);
                removeBody(second);
            }
            continue;
        }
        if (a.core.hole) {
            leaveTrail(b);
            const bool binary = b.core.hole;
            absorb(a,b.position,b.velocity,b.mass,b.core.spin,b.hue,g,!binary);
            if (binary) {
                // Both reservoirs are already part of the gravitational
                // masses. Only gas, never the second horizon, powers the light.
                auto& r = a.core;
                r.disk = (r.disk+b.core.disk)*(a.mass/total);
                r.glow = std::min(1.f,std::hypot(r.glow,b.core.glow)+.25f*r.disk);
                r.opacity = std::max(r.opacity,b.core.opacity);
                r.mergers += b.core.mergers+1;
                if (trackedHole == b.core.id) trackedHole = r.id;
                for (auto& p : debris)
                    if (p.mass && p.source == b.core.id) p.source = r.id;
            }
            removeBody(second);
            continue;
        }
        const float normal = dot(v,axis), tangent = cross(axis,v);
        const float escape2 = 2.f*g*total/contact;
        const float specificEnergy = .5f*(a.mass/total)*(b.mass/total)*norm2(v);
        const bool energetic = specificEnergy > .24f*escape2;
        // A glancing impact retains most of its orbital motion. Only bind
        // compact pairs after enough relative motion has been dissipated.
        const bool grazing = tangent*tangent > .32f*escape2;
        const bool fast = norm2(v) > 1.12f*escape2;
        if (energetic || grazing || fast || normal > 0.f) {
            const float push = std::max(0.f,contact-distance+.00001f);
            const float impulse = -1.78f*std::min(normal,0.f);
            const float drag = std::clamp(.05f*tangent,-.18f*impulse,.18f*impulse);
            const Vec kick = add(mul(axis,impulse),mul(Vec{-axis.y,axis.x},-drag));
            const float spin = (a.mass*b.mass/total)*(distance*drag-push*(tangent-drag));
            a.core.spin += spin*a.mass/total;
            b.core.spin += spin*b.mass/total;
            a.position = sub(a.position,mul(axis,push*b.mass/total));
            b.position = add(b.position,mul(axis,push*a.mass/total));
            a.velocity = sub(a.velocity,mul(kick,b.mass/total));
            b.velocity = add(b.velocity,mul(kick,a.mass/total));
            if (impulse > 0.f) {
                a.core.heat = std::max(a.core.heat,.45f);
                b.core.heat = std::max(b.core.heat,.55f);
            }
            if (energetic && b.mass > .06f && normal < 0.f) {
                if (auto* fragment = freePacket()) {
                    const Vec side{-axis.y,axis.x};
                    shed(b,*fragment,side,.37f*b.mass,mul(side,.35f*std::sqrt(escape2)));
                    b.core.heat = 1.f;
                    if (specificEnergy > .34f*escape2 || b.mass < .12f) {
                        if (auto* rest = freePacket()) {
                            *rest = {b.position,b.velocity,b.mass,b.hue,b.core.spin,b.core.id,0};
                            leaveTrail(b);
                            removeBody(second);
                        }
                    }
                }
            }
            // Moderate oblique impacts abrade a little material without binding
            // the pair. Near-tangent contacts have negligible normal impulse.
            if (!energetic && grazing && normal < -.12f*std::sqrt(escape2) && b.mass > .12f) {
                const float strength = std::min(1.f,-normal*std::abs(tangent)/escape2);
                const unsigned wanted = 2u + unsigned(strength > .4f) + unsigned(strength > .7f);
                std::array<Debris*,4> fan;
                unsigned count = 0;
                for (auto& p : debris) {
                    if (p.mass) continue;
                    fan[count++] = &p;
                    if (count == wanted) break;
                }
                if (count < 2) continue;
                const float budget = b.mass*.035f*strength;
                // Use at most half the lost relative kinetic energy, including
                // donor recoil. Eject from the trailing flank, clear of the host.
                const float loss = -impulse*(2.f*normal+impulse)+drag*(2.f*tangent-drag);
                const float available = .5f*loss*(a.mass*b.mass/total)*(1.f-budget/b.mass)/budget;
                const float escape = 2.f*g*b.mass*potentialKernel({}, {1.08f*b.core.radius,0.f});
                const float speed = std::sqrt(std::min(available,escape*(.60f+.55f*strength)));
                const Vec side = mul(Vec{-axis.y,axis.x},-std::copysign(1.f,tangent));
                for (unsigned j = 0; j < count; ++j) {
                    const float slope = .2f+1.4f*float(j)/float(count-1);
                    const Vec direction = mul(add(side,mul(axis,slope)),1.f/std::sqrt(1.f+slope*slope));
                    shed(b,*fan[j],direction,budget/count,mul(direction,speed));
                }
            }
            continue;
        }
        leaveTrail(a);
        leaveTrail(b);
        scatter(a,b,axis,g);
        a.core.mergers += b.core.mergers+1;
        a.core.heat = 1.f;
        a.core.axis = axis;
        a.core.stretch = 1.f;
        a.luminosity = std::min(1.4f,a.luminosity+.18f);
        a.tracked |= b.tracked;
        a.turning = false;
        a.reserveAt = 0;
        a.head = 0;
        a.count = 1;
        a.trail[0] = a.position;
        removeBody(second);
    }
    // A dense cluster may exhaust the contact budget. Preserve elapsed time
    // and resolve any remaining overlaps at the start of the next substep.
    if (left > 0.f)
        for (auto& c : activeBodies()) c.position = add(c.position,mul(c.velocity,left));
}
}
