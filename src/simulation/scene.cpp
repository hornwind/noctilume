#include "scene.h"
#include "math.h"
#include <algorithm>
#include <cmath>

namespace scene {
namespace {
// Duplicate the adjoining endpoints so separate strips share a draw call.
template<class Generate>
void append(Frame& f, Generate generate) {
    const unsigned start = f.vertices;
    if (start) f.vertices += 2;
    generate();
    if (start) {
        f.curves[start] = f.curves[start-1];
        f.curves[start+1] = f.curves[start+2];
    }
}

using DirectX::XMFLOAT2;
constexpr double frequency = 30.;
constexpr float gravity = .024f;

void drawComet(Frame& f, const Comet& c, float aspect, float brightness, double colorTime,
               XMFLOAT2 focus, float zoom) {
    const auto rgb = tint(colorTime + c.hue);
    const auto dustColor = tint(colorTime + c.hue + 62.);
    const float size = .034f + .009f*c.mass;
    const float gain = brightness * fade(c.count / 54.f);
    if (c.count < 2) return;

    const auto point = [&](unsigned age) {
        return c.trail[(c.head + segments + 1 - age) % (segments + 1)];
    };
    // Integrate round glow kernels along the path. A reversal has no strip
    // normal to flip. Weight by arc length so slow points do not pile up.
    float distance = 0.f;
    for (unsigned i = 0; i+1 < c.count;) {
        const auto a = point(i);
        unsigned end = i;
        float length = 0.f;
        // Combine nearby samples, stopping before a tight bend or a long gap.
        do {
            const auto p = point(end), q = point(end+1);
            const float dx = q.x-p.x, dy = q.y-p.y;
            const float step = zoom*std::sqrt(dx*dx + dy*dy);
            if (end > i && length + step > .10f*size) break;
            length += step;
            ++end;
        } while (end+1 < c.count && end-i < 6);
        const auto b = point(end);
        const float age = .5f*(i+end)/segments;
        const float tip = fade((distance + .5f*length)/(1.6f*size));
        const float radius = size*(1.f - .42f*age)*(.58f + .42f*tip);
        // A short soft leading edge, then continuous falloff to zero at the end.
        const float remaining = 1.f-age*age;
        const float falloff = std::exp2(-2.2f*age)*remaining*remaining;
        const float tail = tip*falloff*fade((c.count-1-.5f*(i+end))/54.f);
        const float warmth = .55f*fade(age);
        const float core = .085f*std::exp2(-24.f*age);
        const XMFLOAT3 shade{std::lerp(rgb.x,dustColor.x,warmth)+core,
                             std::lerp(rgb.y,dustColor.y,warmth)+core,
                             std::lerp(rgb.z,dustColor.z,warmth)+core};
        const int n = std::clamp(int(std::ceil(length/(.18f*radius))),1,maxSamples);
        // The glow profile integrates to approximately 0.56 radii across a line.
        const auto color = dim(shade,.065f*gain*tail*length/(.56f*radius*n));
        for (int j = 0; j < n; ++j) {
            const float u = (j+.5f)/n;
            const float x = (std::lerp(a.x,b.x,u)-focus.x)*zoom/aspect;
            const float y = (std::lerp(a.y,b.y,u)-focus.y)*zoom;
            f.lights[f.particles++] = {{x,y},{radius/aspect,radius},color};
        }
        distance += length;
        i = end;
    }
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
        if (event.burst.start > 0 && now-event.burst.start < 8.) continue;
        event = {{now,mix(seed + 5000u + turnIndex++)},center};
        break;
    }
}
void Scene::launch(Comet& c, float angle, float aspect, uint32_t key) {
    const float radius = (.36f + .24f*unit(key))*std::min(1.f,aspect);
    const float speed = .125f + .085f*unit(key+1);
    const float heading = angle + DirectX::XM_PIDIV2 + .54f*(unit(key+2)-.5f);
    c.position = {radius*std::cos(angle),radius*std::sin(angle)};
    c.velocity = {speed*std::cos(heading),speed*std::sin(heading)};
    c.mass = .6f + 1.1f*unit(key+3);
    c.hue = 540.f*unit(key+4);
    c.turning = false;
    c.head = 0;
    c.count = 1;
    c.trail[0] = c.position;
}

// Frame recent paths as well as positions so a close pass cannot cause a sudden zoom.
void Scene::reframe(float aspect, float response) {
    auto lo = comets.front().position;
    auto hi = lo;
    for (const auto& c : comets) {
        for (unsigned i = 0; i < std::min(c.count,framingSamples); ++i) {
            const auto p = c.trail[(c.head+segments+1-i) % (segments+1)];
            lo.x = std::min(lo.x,p.x);
            lo.y = std::min(lo.y,p.y);
            hi.x = std::max(hi.x,p.x);
            hi.y = std::max(hi.y,p.y);
        }
    }
    const float span = std::max((hi.x-lo.x)/aspect,hi.y-lo.y);
    const float target = std::clamp(1.26f/std::max(span,.01f),.85f,3.2f);
    focus.x = std::lerp(focus.x,(hi.x+lo.x)*.5f,response);
    focus.y = std::lerp(focus.y,(hi.y+lo.y)*.5f,response);
    zoom = std::lerp(zoom,target,response);
}

void Scene::advance(double seconds, float aspect, const Effect& fireworks) {
    if (!comets.front().count) {
        const float phase = DirectX::XM_2PI*unit(seed+711);
        // Rotate the starting palette as a group, with independent jitter per trail.
        const float paletteStart = 540.f*unit(seed ^ 0x94d049bbu);
        XMFLOAT2 momentum{};
        float total = 0;
        for (unsigned i = 0; i < cometCount; ++i) {
            auto& c = comets[i];
            const auto key = mix(seed+712+i);
            launch(c,phase + DirectX::XM_2PI*i/cometCount + .5f*(unit(key+5)-.5f),aspect,key);
            c.hue = paletteStart + 180.f*i + 70.f*(unit(key+4)-.5f) + 540.f;
            momentum.x += c.velocity.x*c.mass;
            momentum.y += c.velocity.y*c.mass;
            total += c.mass;
        }
        // Keep the initial center of mass from drifting out of view.
        for (auto& c : comets) {
            c.velocity.x -= momentum.x/total;
            c.velocity.y -= momentum.y/total;
        }
    }
    if (!ticks) reframe(aspect,1.f);
    const auto replaceEscaped = [&] {
        for (auto& c : comets) {
            if (std::abs(c.position.x-focus.x)*zoom <= aspect &&
                std::abs(c.position.y-focus.y)*zoom <= 1.f) continue;
            const auto key = mix(seed + 810 + generation++);
            launch(c,DirectX::XM_2PI*unit(key+5),aspect,key);
            c.position.x = focus.x + c.position.x/zoom;
            c.position.y = focus.y + c.position.y/zoom;
            c.trail[0] = c.position;
        }
    };
    replaceEscaped(); // A resize can move the boundary between steps.
    constexpr float dt = .40f / float(frequency);
    const auto target = static_cast<uint64_t>(seconds*frequency);
    while (ticks < target) {
        // Symplectic Euler. Softening limits acceleration during close passes.
        for (unsigned i = 0; i < cometCount; ++i) {
            for (unsigned j = i+1; j < cometCount; ++j) {
                auto& a = comets[i];
                auto& b = comets[j];
                const float dx = b.position.x-a.position.x, dy = b.position.y-a.position.y;
                const float r2 = dx*dx + dy*dy + .065f*.065f;
                const float impulse = gravity*dt/(r2*std::sqrt(r2));
                a.velocity.x += dx*impulse*b.mass;
                a.velocity.y += dy*impulse*b.mass;
                b.velocity.x -= dx*impulse*a.mass;
                b.velocity.y -= dy*impulse*a.mass;
            }
        }
        for (auto& c : comets) {
            c.position.x += dt*c.velocity.x;
            c.position.y += dt*c.velocity.y;
            c.head = (c.head+1) % (segments+1);
            c.count = std::min(c.count+1,unsigned(segments+1));
            c.trail[c.head] = c.position;
        }
        replaceEscaped();
        reframe(aspect,.016f);
        if (fireworks.enabled && ticks >= turnStartTick + 30) {
            for (auto& c : comets) detectTurn(c,aspect,fireworks.seconds);
        }
        ++ticks;
    }
}
namespace {
float starSize(uint32_t key) {
    const float u = unit(key);
    return u*u;
}

double lifetime(uint32_t key) {
    return 345. - 255.*starSize(key);
}

XMFLOAT2 starPosition(uint32_t key) {
    return {1.96f*unit(key+1)-.98f,1.96f*unit(key+2)-.98f};
}

XMFLOAT3 starlight(uint32_t key) {
    constexpr XMFLOAT3 colors[] = {
        {1.f,.31f,.13f}, {1.f,.62f,.32f}, {1.f,.87f,.62f},
        {.89f,.94f,1.f}, {.52f,.74f,1.f}, {.36f,.51f,1.f}
    };
    return colors[mix(key+3)%std::size(colors)];
}
}

void Scene::drawStars(Frame& f, double t, float aspect, float brightness) {
    for (auto& star : stars) {
        while (t >= star.born + star.lifetime) {
            star.born += star.lifetime;
            star.remnant = star.key;
            star.key = mix(star.key+37);
            star.lifetime = lifetime(star.key);
        }
        const float age = float(t-star.born);
        const float size = starSize(star.key);
        const float r = .005f + .015f*size;
        const float light = brightness*(.003f + .008f*size)*fade(age/6.f);
        f.lights[f.particles++] = {starPosition(star.key),{r/aspect,r},dim(starlight(star.key),light)};
        if (age >= 4.f) continue;
        // The retiring star remains visible through the rise of its flash.
        const auto key = star.remnant;
        const float oldSize = starSize(key);
        const float flash = fade(age/.75f)*fade((4.f-age)/3.25f);
        const float radius = .005f + .015f*oldSize + .075f*flash;
        auto rgb = dim(starlight(key),(.003f + .008f*oldSize)*fade(1-age/4.f));
        const float peak = (.028f + .04f*oldSize)*flash;
        rgb.x += peak;
        rgb.y += .91f*peak;
        rgb.z += .83f*peak;
        f.lights[f.particles++] = {starPosition(key),{radius/aspect,radius},dim(rgb,brightness)};
    }

    // One expanding, textured quad per remnant, batched after the point lights.
    f.nebulae = 0;
    for (const auto& star : stars) {
        const float age = float(t-star.born);
        if (age >= 20.f) continue;
        const auto key = star.remnant;
        const float u = age/20.f;
        const float radius = .012f + (.18f + .19f*starSize(key))*u*(2-u);
        const float light = brightness*.016f*fade(age/2.f)*fade(1-u);
        const auto rgb = dim(tint(540.*unit(key+7)),light);
        f.lights[f.particles++] = {starPosition(key),{radius/aspect,radius},rgb};
        ++f.nebulae;
    }
}
namespace {
// Each sheet has its own drift, activity cycle and travelling concentrations
// of light. Evaluate the slow fields per column, leaving fine rays to the GPU.
void curtain(Frame& f, double t, float aspect, float strength, double colorTime,
             int layer, uint32_t key, bool full) {
    const double phase = DirectX::XM_2PI*unit(key);
    const double direction = layer ? 1. : -1.;
    const double time = t*(.84 + .32*unit(key+1));
    const double drift = .18*std::sin(.051*time + phase) + .11*std::cos(.083*time);
    const double bend = .21*std::sin(.037*time + phase);
    const double lean = .085*std::sin(.054*time + phase);
    const float activity = fade(float(.50 + .32*std::sin(.057*time + phase)
                                         + .26*std::cos(.093*time - phase)));
    const float gain = strength * (layer ? .021f : .012f)
                     * (full ? 1.f : .24f + .76f*activity);
    const double shape = .15*time*direction + phase;
    const double tintPhase = .027*colorTime + phase;
    append(f, [&] {
        const unsigned first = f.vertices;
        for (int i = 0; i <= curtainSegments; ++i) {
            const double u = 2.*i/curtainSegments - 1.;
            const double p = u*aspect + drift;
            // Uneven wave fronts move along the arc, independently of its folds.
            const double front = 2.45*p - direction*.31*time + phase
                               + .69*std::sin(1.7*p + .13*time);
            const float surge = fade(float(.22 + .76*std::cos(front)));
            const float patch = fade(float(.47 + .33*std::sin(5.3*p + .23*time - phase)
                                              + .25*std::cos(2.4*p - .11*time)));
            const float local = .49f*surge + .33f*patch + .18f*activity;
            const double wave = 2.65*p + shape + .72*std::sin(1.8*p - .47*shape);
            const double fold = 8.6*p - .77*shape + 1.57*std::sin(wave)
                              + .52*local*std::sin(4.2*p - .47*time);
            const double curl = .44 + .56*local;
            const double x = 1.28*u + (.16*std::sin(wave) + .097*curl*std::sin(fold))/aspect;
            const double base = .06 - .29*layer + bend*u + .14*std::cos(wave)
                              + curl*(.085*std::cos(fold) + .023*std::sin(2.1*fold + shape));
            const double height = (.57 + .44*local + .12*std::sin(2.6*p - shape)
                                  + .07*std::cos(.63*fold)) * (layer ? 1. : .81);
            const float light = gain*fade(float((1.-std::abs(u))*6.))
                              * (.22f + .71f*patch + .89f*surge);
            const float hue = float(.5 + .32*std::sin(tintPhase + .95*p)
                                       + .18*std::cos(wave*.71 + tintPhase));
            const float ray = float(17.*p + .83*std::sin(wave) + .42*std::sin(fold) + layer*83.);
            const float flow = float(1.35*std::sin(.19*time + 2.3*p + phase)
                                     + .48*std::sin(.36*time - 3.1*p));
            const float lift = float(.5 + .5*std::sin(front - .67*time + .38*std::sin(fold)));
            for (float h : {-.13f, 1.f}) {
                f.curves[f.vertices++] = {{float(x + (lean-.18*x)*h),float(base + height*h)},
                                         h,{ray,light,hue},{local,flow,lift}};
            }
        }
        // A projected fold can reverse the order of adjacent rays. Feather
        // the shared silhouette on both sides, before triangle rasterization.
        for (unsigned i = first + 2; i + 2 < f.vertices; ++i) {
            const auto& p = f.curves[i].position;
            const auto& q = f.curves[i ^ 1u].position;
            const auto& a = f.curves[i-2].position;
            const auto& b = f.curves[i+2].position;
            const float slope = (q.x-p.x)/(q.y-p.y);
            const float left = (p.x-a.x) - slope*(p.y-a.y);
            const float right = (b.x-p.x) - slope*(b.y-p.y);
            const float spacing = std::min(std::abs(left),std::abs(right));
            const float opacity = left*right <= 0 ? 0.f : fade(spacing*curtainSegments*1.6f);
            f.curves[i].emission.y *= opacity;
        }
    });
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
    older = previous = {};
    next = {3. + 14.*unit(seed+323),mix(seed)};
    turns = {};
    turnIndex = scheduledIndex = 0;
    turnStartTick = ticks;
    for (auto& c : comets) c.turning = false;
    // A seeded shuffle gives every scheduled style a turn before repeating.
    for (unsigned i = 0; i < fireworkStyles; ++i) {
        order[i] = i;
        std::swap(order[i],order[mix(seed+12000+i)%(i+1)]);
    }
}

void Scene::restartStars() {
    for (unsigned i = 0; i < starCount; ++i) {
        auto& star = stars[i];
        star.remnant = mix(seed+9000+i);
        star.key = mix(star.remnant+37);
        star.lifetime = lifetime(star.key);
        star.born = -star.lifetime*unit(star.key+8);
    }
}

void Scene::sample(Frame& f, float aspect, Effects& effects, float brightness,
                   double dt, double paletteDelta, float smoothing) {
    f.vertices = f.particles = f.nebulae = 0;
    auto& bodies = effects.comets;
    auto& bursts = effects.fireworks;
    if (bodies.enabled && bodies.restart) {
        ticks = turnStartTick = generation = 0;
        for (auto& c : comets) c.count = 0;
    }
    // Turn bursts need the fireworks clock before the first comet step.
    if (bursts.enabled) {
        if (bursts.restart) restartFireworks();
        bursts.update(dt,paletteDelta,smoothing);
    }
    if (bodies.enabled) {
        bodies.update(dt,paletteDelta,smoothing);
        advance(bodies.seconds,aspect,bursts);
        for (const auto& c : comets)
            drawComet(f,c,aspect,brightness*bodies.gain,bodies.colorTime,focus,zoom);
    }
    f.trailSamples = f.particles;

    auto& skyEffect = effects.aurora;
    if (skyEffect.enabled) {
        skyEffect.update(dt,paletteDelta,smoothing);
        for (int layer = 0; layer < 2; ++layer)
            curtain(f,skyEffect.seconds,aspect,brightness*skyEffect.gain,skyEffect.colorTime,
                    layer,mix(seed+324+layer),effects.fullAurora);
    }
    if (bursts.enabled) {
        const double t = bursts.seconds;
        const double colorTime = bursts.colorTime;
        const float light = brightness*bursts.gain;
        while (t >= next.start) {
            scheduledIndex = (scheduledIndex+1)%fireworkStyles;
            older = previous;
            previous = next;
            next = {previous.start + 12. + 34.*unit(previous.key+100), mix(previous.key+1)};
        }
        for (const auto& event : turns) {
            const double age = t-event.burst.start;
            if (event.burst.start > 0 && age < 8.)
                firework(f,3.75*age,aspect,event.burst.key,light,colorTime,
                         mix(event.burst.key+93)%fireworkStyles,&event.center);
        }
        if (older.start > 0)
            firework(f,1.5*(t-older.start),aspect,older.key,light,colorTime,
                     order[(scheduledIndex+fireworkStyles-1)%fireworkStyles]);
        if (previous.start > 0)
            firework(f,1.5*(t-previous.start),aspect,previous.key,light,colorTime,
                     order[scheduledIndex]);
    }
    auto& background = effects.stars;
    if (background.enabled) {
        if (background.restart) restartStars();
        background.update(dt,0.,smoothing);
        drawStars(f,background.seconds,aspect,brightness*background.gain);
    }
}
}
