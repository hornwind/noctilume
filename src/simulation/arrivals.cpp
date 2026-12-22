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

// Solve |speed * direction - drift| = relative for the forward ray.
float raySpeed(Vec direction, Vec drift, float relative) {
    const float along = dot(direction,drift);
    const float disc = relative*relative - norm2(drift) + along*along;
    return disc >= 0.f ? along+std::sqrt(disc) : 0.f;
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

// A line can look like a direct hit in the view even if the hole is moving.
// Check the apparent aim and the gravitationally focused pass separately.
static float holeClearance(const Comet& c, std::span<const Comet> bodies, float attraction,
                           Vec focus, float zoom, float aspect, float minSine) {
    float score = 1.f;
    for (const auto& b : bodies) {
        if (&b == &c || !b.core.hole) continue;
        const Vec offset = mul(sub(b.position,focus),zoom);
        if (std::abs(offset.x) > 1.1f*aspect || std::abs(offset.y) > 1.1f) continue;
        const Vec r = sub(b.position,c.position);
        const float gap = 6.f*b.core.radius+c.core.radius;
        if (dot(r,c.velocity) > 0.f) {
            const float cross = r.x*c.velocity.y-r.y*c.velocity.x;
            const float sine = std::abs(cross)/std::sqrt(norm2(r)*norm2(c.velocity));
            score = std::min(score,sine/minSine);
        }
        const float closest = dot(r,sub(c.velocity,b.velocity)) > 0.f
            ? pairPeriapsis(c,b,attraction) : std::sqrt(norm2(r));
        score = std::min(score,closest/gap);
    }
    return score;
}

// Draw a heading first, then slide its line across the projected width of
// the viewport. Interior target points would overrepresent central crossings.
static void wideEntry(Comet& c, std::span<const Comet> bodies, uint32_t key, unsigned target,
                      Vec focus, float zoom, float aspect) {
    const float base = std::sqrt(norm2(c.velocity));
    const float fraction = arrivalSpeed(unit(key+8));
    const float minSine = .12f+.30f*unit(key+9);
    const Vec extent{aspect/zoom,1.f/zoom};
    const float chord = (.25f+.55f*unit(key+22))*std::min(extent.x,extent.y);
    float best = -1.f;
    Vec bestStart{}, bestVelocity{};
    for (unsigned i = 0; i < 16; ++i) {
        const float angle = DirectX::XM_2PI*unit(key+30+2*i);
        const Vec dir{std::cos(angle),std::sin(angle)};
        const Vec normal{-dir.y,dir.x};
        const float width = std::abs(normal.x)*extent.x+std::abs(normal.y)*extent.y;
        const float u = 2.f*unit(key+31+2*i)-1.f;
        const Vec offset = mul(normal,width*.92f*u*(1.5f-.5f*std::abs(u)));
        // Backtrack to the first intersection with the padded view.
        const auto enter = [](float p, float v, float half) {
            return v == 0.f ? -INFINITY : (-std::copysign(1.06f*half,v)-p)/v;
        };
        const float t = std::max(enter(offset.x,dir.x,extent.x),enter(offset.y,dir.y,extent.y));
        c.position = add(focus,add(offset,mul(dir,t)));
        c.velocity = dir;
        if (i != 15 && !headingIntoView(c,focus,zoom,aspect,chord)) continue;
        const auto field = fieldAt(c,bodies,target);
        const float speed = raySpeed(dir,field.drift,fraction*std::sqrt(field.escape2));
        c.velocity = mul(dir,speed > 0.f ? speed : base);
        float score = holeClearance(c,bodies,gravity*(3.f/target),focus,zoom,aspect,minSine);
        if (speed <= 0.f) score *= .75f;
        if (score > best) {
            bestStart = c.position;
            bestVelocity = c.velocity;
            best = score;
        }
        if (best >= 1.f || field.escape2 <= 0.f) break;
    }
    c.position = c.trail[0] = bestStart;
    c.velocity = bestVelocity;
}

// A parabolic flyby has zero outgoing speed at infinity in the two-body
// approximation. Its net impulse on the hole points along the relative entry
// velocity. Prefer a braking impulse and keep well outside the tidal radius.
static bool brakingPass(Comet& c, const Comet& hole, std::span<const Comet> bodies, Vec drift, float attraction,
                        Vec focus, float zoom, float aspect, bool local, uint32_t key) {
    const float mu = attraction*(hole.mass+c.mass);
    const float clearance = std::max(6.f*hole.core.radius,3.f*(hole.core.radius+c.core.radius));
    for (unsigned i = 0; i < 16; ++i) {
        const auto k = mix(key+300+i);
        const float angle = DirectX::XM_2PI*unit(k);
        const Vec dir{std::cos(angle),std::sin(angle)};
        Vec start;
        if (local) {
            start = add(hole.position,mul(dir,clearance*(1.6f+unit(k+1))));
            const Vec p = mul(sub(start,focus),zoom);
            if (std::abs(p.x) > .92f*aspect || std::abs(p.y) > .92f) continue;
        } else {
            const float edge = 1.06f/(zoom*std::max(std::abs(dir.x),std::abs(dir.y)));
            start = add(focus,{dir.x*edge*aspect,dir.y*edge});
        }
        const Vec offset = sub(start,hole.position);
        const float d = std::sqrt(norm2(offset));
        const float peri = std::max(clearance,d*(.38f+.35f*unit(k+2)));
        if (peri >= .85f*d) continue;
        const Vec radial = mul(offset,1.f/d);
        Vec tangent{-radial.y,radial.x};
        if (dot(tangent,drift) > 0.f) tangent = mul(tangent,-1.f);
        const float fraction = peri/d;
        const Vec ray = sub(mul(tangent,std::sqrt(fraction)),mul(radial,std::sqrt(1.f-fraction)));
        if (dot(ray,drift) > -.55f*std::sqrt(norm2(drift))) continue;
        c.position = start;
        c.velocity = add(hole.velocity,mul(ray,std::sqrt(2.f*mu/d)));
        if (!local && !headingIntoView(c,focus,zoom,aspect)) continue;
        const auto obstructs = [&](const Comet& b) {
            if (&b == &c || &b == &hole) return false;
            const Vec r = sub(b.position,start);
            const float contact = b.core.radius+c.core.radius;
            return norm2(r) < 9.f*contact*contact ||
                   (dot(r,sub(c.velocity,b.velocity)) > 0.f && pairPeriapsis(c,b,attraction) < contact);
        };
        if (std::any_of(bodies.begin(),bodies.end(),obstructs)) continue;
        c.trail[0] = start;
        c.incoming = !local;
        return true;
    }
    return false;
}

// Evaluate the visible survivors only when a departing comet frees a slot.
// Energy in the center-of-mass frame separates internal motion from drift.
bool Scene::canReform(float aspect) {
    const auto bodies = activeBodies();
    const auto visible = [&](const Comet& c) {
        return std::abs(c.position.x-focus.x)*zoom <= aspect &&
               std::abs(c.position.y-focus.y)*zoom <= 1.f;
    };
    const float g = gravity*(3.f/targetCount);
    float mass = 0.f, binding = 0.f;
    Vec center{}, momentum{};
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto& c = bodies[i];
        if (!visible(c)) continue;
        mass += c.mass;
        center = add(center,mul(sub(c.position,focus),c.mass));
        momentum = add(momentum,mul(c.velocity,c.mass));
        for (const auto& b : bodies.first(i))
            if (visible(b)) binding += g*c.mass*b.mass*potentialKernel(c.position,b.position);
    }
    if (mass <= 0.f) return false;
    center = mul(center,1.f/mass);
    const Vec drift = mul(momentum,1.f/mass);
    float kinetic = 0.f, expansion = 0.f;
    for (const auto& c : bodies) {
        if (!visible(c)) continue;
        const Vec velocity = sub(c.velocity,drift);
        kinetic += .5f*c.mass*norm2(velocity);
        expansion += c.mass*dot(sub(sub(c.position,focus),center),velocity);
    }
    if (binding > 0.f && kinetic >= binding && expansion > 0.f) return false;

    // Can the group stay in view for roughly two orbital crossing times?
    // Subtract camera velocity only for this framing estimate.
    const float r = .55f*std::min(aspect,1.f)*formationScale(zoom);
    const float horizon = 2.f*std::sqrt(r*r*r/(g*mass));
    const Vec pan = trackingRate > 0.f ? mul(panVelocity,1.f/trackingRate) : Vec{};
    const Vec future = add(center,mul(sub(drift,pan),horizon));
    return std::abs(future.x)*zoom < aspect && std::abs(future.y)*zoom < 1.f;
}

// Estimate the relative orbit of the newcomer and the surviving group.
// The existing bodies keep all of their recoil.
static void localEntry(Comet& c, std::span<const Comet> bodies, uint32_t key, unsigned target,
                       Vec focus, float zoom, float aspect, bool contacts, bool tracking) {
    Vec center{}, momentum{};
    float mass = 0.f;
    for (const auto& b : bodies) {
        if (&b == &c) continue;
        const Vec offset = sub(b.position,focus);
        if (std::abs(offset.x)*zoom > aspect || std::abs(offset.y)*zoom > 1.f) continue;
        center = add(center,mul(offset,b.mass));
        momentum = add(momentum,mul(b.velocity,b.mass));
        mass += b.mass;
    }
    const Vec drift = mass > 0.f ? mul(momentum,1.f/mass) : Vec{};
    if (mass > 0.f) center = mul(center,1.f/mass);
    // Measure the actual group before clamping its spawn region. Screen
    // fractions set the strength, world coordinates give the inward direction.
    const float edge = zoom*std::max(std::abs(center.x)/aspect,std::abs(center.y));
    Vec desiredDrift{};
    if (tracking && edge > .20f) {
        const float speed = .04f*fade((edge-.20f)/.65f);
        desiredDrift = mul(center,-speed/std::sqrt(norm2(center)));
    }
    const float scale = std::min(aspect,1.f)*formationScale(zoom);
    // Keep newcomers visually separate even when physical contacts are disabled.
    const float preferredGap = .40f*(contacts ? std::max(1.f,scale) : scale);
    center.x = std::clamp(center.x,-.82f*aspect/zoom,.82f*aspect/zoom);
    center.y = std::clamp(center.y,-.82f/zoom,.82f/zoom);
    const float attraction = gravity*(3.f/target);
    // Choose the orbital scale once per arrival. Optimizing drift across
    // candidate directions must not systematically select the slowest orbit.
    const float orbit = scale*(tracking ? .56f+.22f*unit(key+90) : .42f+.22f*unit(key+90));
    const float fraction = tracking ? .71f+.12f*unit(key+91) : .54f+.18f*unit(key+91);
    // Relative escape speed of the newcomer and the visible group. Both
    // move about their common center, especially for comparable masses.
    const float speed = mass > 0.f ? fraction*std::sqrt(2.f*attraction*(mass+c.mass)/orbit) : .16f;
    Vec bestPosition{}, bestVelocity{};
    float best = -1.f;
    for (unsigned i = 0; i < 24; ++i) {
        const auto k = mix(key+100+i);
        // A final ray toward the view center always fits and preserves the
        // orbital radius used to calculate the speed, even near a corner.
        const float angle = i == 23 && best < 0.f ? std::atan2(-center.y,-center.x) : DirectX::XM_2PI*unit(k);
        const Vec radial{std::cos(angle),std::sin(angle)};
        const Vec p = add(center,mul(radial,orbit));
        if (std::abs(p.x)*zoom > .94f*aspect || std::abs(p.y)*zoom > .94f) continue;
        c.position = add(focus,p);
        const float side = unit(k+2) < .20f ? -1.f : 1.f;
        const float heading = angle+side*DirectX::XM_PIDIV2+.80f*(unit(k+3)-.5f);
        const Vec tangent{std::cos(heading),std::sin(heading)};
        c.velocity = add(drift,mul(tangent,speed));
        float clearance = 1.f;
        for (const auto& b : bodies) {
            if (&b == &c) continue;
            const Vec r = sub(b.position,c.position);
            const float distance2 = norm2(r);
            // Penalize each close neighbor, but retain a fallback in crowded views.
            if (distance2 < preferredGap*preferredGap) {
                if (tracking) clearance *= .01f;
                else clearance = std::min(clearance,std::sqrt(distance2)/preferredGap);
            }
            if (!tracking && !contacts) continue;
            const float contact = b.core.radius+c.core.radius;
            const float gap = b.core.hole ? 6.f*b.core.radius+contact : 2.5f*contact;
            clearance = std::min(clearance,std::sqrt(distance2)/(1.5f*gap));
            if (dot(r,sub(c.velocity,b.velocity)) > 0.f)
                clearance = std::min(clearance,pairPeriapsis(c,b,attraction)/gap);
        }
        const Vec residual = mul(add(momentum,mul(c.velocity,c.mass)),1.f/(mass+c.mass));
        float score = clearance;
        if (tracking) {
            score /= 1.f+norm2(sub(residual,desiredDrift))/(.01f+norm2(drift));
        } else {
            // Favor an orbit that fits in the frame, leaving room for the
            // pair to turn. A clear, contained launch needs no further search.
            const Vec barycenter = add(center,mul(radial,orbit*c.mass/(mass+c.mass)));
            const Vec future = add(barycenter,mul(residual,2.f*orbit/speed));
            const float reach = zoom*std::max((std::abs(future.x)+orbit)/aspect,
                                              std::abs(future.y)+orbit);
            score /= 1.f+4.f*std::max(0.f,reach-1.f);
        }
        if (score > best) {
            best = score;
            bestPosition = c.position;
            bestVelocity = c.velocity;
            if (!tracking && score >= 1.f) break;
        }
    }
    c.position = c.trail[0] = bestPosition;
    c.velocity = bestVelocity;
    c.incoming = false;
}

void Scene::chooseEntry(Comet& c, float aspect, std::span<const Comet> existing, uint32_t key) {
    const bool local = targetCount >= 3 && targetCount <= 5;
    if (trackingRate > 0.f && trackedHole) {
        for (const auto& hole : existing) {
            if (&hole == &c || !hole.core.hole || hole.core.id != trackedHole) continue;
            const Vec offset = sub(hole.position,focus);
            const Vec drift = sub(mul(hole.velocity,trackingRate),panVelocity);
            // Predict the next second relative to the moving camera.
            const auto leaving = [](float x, float v, float extent) {
                return std::abs(x) < extent && x*v > 0.f && std::abs(x+v) > .9f*extent;
            };
            if (std::abs(offset.x)*zoom > aspect || std::abs(offset.y)*zoom > 1.f) break;
            if (!leaving(offset.x,drift.x,aspect/zoom) && !leaving(offset.y,drift.y,1.f/zoom)) break;
            const Vec start = c.position, velocity = c.velocity;
            const float attraction = gravity*(3.f/targetCount);
            if (brakingPass(c,hole,existing,drift,attraction,focus,zoom,aspect,local,key)) {
                if (targetCount <= 5 || holeClearance(c,existing,attraction,focus,zoom,aspect,.18f) >= 1.f)
                    return;
                c.trail[0] = start;
            }
            c.position = start;
            c.velocity = velocity;
            break;
        }
    }
    if (local) {
        localEntry(c,existing,key,targetCount,focus,zoom,aspect,contactsEnabled,trackingRate > 0.f);
        return;
    }
    if (targetCount > 5) {
        wideEntry(c,existing,key,targetCount,focus,zoom,aspect);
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
        return;
    }
    c.velocity = fallback;
}
}
