#include "scene.h"
#include <algorithm>
#include <cmath>

namespace scene {
namespace {
using DirectX::XMFLOAT3;

float fade(float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * x * (10.f + x * (6.f * x - 15.f));
}

XMFLOAT3 tint(double seconds) {
    // Interpolate in OKLab before converting to linear sRGB.
    constexpr XMFLOAT3 palette[] = {
        {0.72f,-0.103f,-0.023f}, {0.60f,-0.028f,-0.144f},
        {0.59f, 0.091f,-0.139f}, {0.74f, 0.077f,-0.080f},
        {0.70f, 0.111f, 0.006f}, {0.67f,-0.018f,-0.092f}
    };
    constexpr auto count = std::size(palette);
    const double phase = std::fmod(seconds / 90., double(count));
    const auto i = static_cast<size_t>(phase);
    const auto lab = DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&palette[i]),
        DirectX::XMLoadFloat3(&palette[(i + 1) % count]), fade(float(phase - double(i))));
    XMFLOAT3 c;
    DirectX::XMStoreFloat3(&c, lab);
    const auto cube = [](float x) { return x * x * x; };
    const float l = cube(c.x + .396338f*c.y + .215804f*c.z);
    const float m = cube(c.x - .105561f*c.y - .063854f*c.z);
    const float s = cube(c.x - .089484f*c.y - 1.291486f*c.z);
    return {4.076742f*l - 3.307712f*m + .230970f*s,
           -1.268438f*l + 2.609757f*m - .341319f*s,
           -.004196f*l - .703419f*m + 1.707615f*s};
}
}

namespace {
uint32_t mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

float unit(uint32_t key) { return float(mix(key) >> 8) * 0x1p-24f; }

XMFLOAT3 dim(XMFLOAT3 rgb, float k) { return {rgb.x*k, rgb.y*k, rgb.z*k}; }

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
    const float size = .064f + .018f*c.mass;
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
        const float tip = fade((distance + .5f*length)/(2.f*size));
        const float radius = size*(1.f - .58f*age)*(.35f + .65f*tip);
        const float tail = tip*fade(age*7.f)*fade(1-age)*fade((c.count-1-.5f*(i+end))/42.f);
        const int n = std::clamp(int(std::ceil(length/(.18f*radius))),1,maxSamples);
        // The glow profile integrates to approximately 0.56 radii across a line.
        const auto color = dim(rgb,.065f*gain*tail*length/(.56f*radius*n));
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

void Scene::detectTurn(Comet& c, float aspect) {
    constexpr unsigned window = 15;
    const double now = (ticks+1)/frequency;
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
        for (unsigned i = 0; i < c.count; ++i) {
            const auto p = c.trail[i];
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

void Scene::advance(double seconds, float aspect) {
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
        for (auto& c : comets) detectTurn(c,aspect);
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
void bloom(Frame& f, double age, float aspect, uint32_t key, float brightness, double colorTime,
           const XMFLOAT2* origin = nullptr) {
    const float u = float(age / (12. + 18.*unit(key)));
    if (u <= 0 || u >= 1) return;
    const unsigned count = 16 + mix(key+1)%49;
    const float x = origin ? origin->x : 1.3f*unit(key+2) - .65f;
    const float y = origin ? origin->y : unit(key+3) - .5f;
    const auto color = dim(tint(colorTime + 540.*unit(key+4)),brightness);
    const float envelope = fade(u*5)*fade((1-u)*1.4f);
    for (unsigned i = 0; i < count; ++i) {
        const float variation = unit(key+5+i);
        const float a = 2.399963f*i + 6.f*unit(key+6) + (.2f + .4f*variation)*u;
        const float distance = (.15f + .34f*variation)*u*(2-u);
        const float r = .011f + .014f*variation;
        f.lights[f.particles++] = {{x + distance*std::cos(a)/aspect,
            y + distance*std::sin(a) - .09f*u*u}, {r/aspect,r},
            dim(color,.064f*envelope*(.45f + .55f*variation))};
    }
}

namespace {
// Two sheets at different depths. The lower edge doubles back in places,
// while the rays lean towards a common point above the viewer.
void curtain(Frame& f, double t, float aspect, float strength, double colorTime, int layer) {
    const double phase = t*.11 + layer*3.7;
    const double drift = .17*std::sin(.63*phase) + .09*std::cos(.29*phase);
    const float hue = float(.5 + .5*std::sin(.027*colorTime + layer*1.9));
    const float gain = strength * (layer ? .021f : .012f);
    append(f, [&] {
        for (int i = 0; i <= curtainSegments; ++i) {
            const double u = 2. * i / curtainSegments - 1.;
            const double p = u*aspect + drift;
            const double wave = 3.2*p + phase + .6*std::sin(1.7*p - phase*.48);
            const double fold = 9.*p - phase*.74 + 1.65*std::sin(wave);
            const double x = 1.28*u + (.16*std::sin(wave) + .082*std::sin(fold))/aspect;
            const double base = .04 - .28*layer + .16*u + .15*std::cos(wave)
                              + .059*std::cos(fold) + .025*std::sin(2.3*fold + phase);
            const double height = (.73 + .17*std::sin(2.6*p - phase)
                                  + .11*std::cos(fold*.63)) * (layer ? 1. : .78);
            const double lean = -.18*x + .065*std::sin(phase*.4);
            const float light = gain * fade(float((1.-std::abs(u))*6.))
                              * float(.69 + .31*std::cos(wave - .7));
            // Reuse the strip layout: height, then ray coordinate, radiance and hue.
            const float ray = float(18.*p + 1.2*std::sin(wave) + .47*std::sin(fold) + layer*83.);
            for (float h : {-.13f, 1.f}) {
                f.curves[f.vertices++] = {{float(x + lean*h),float(base + height*h)},
                                         h, {ray,light,hue}};
            }
        }
    });
}
}

Scene::Scene(uint32_t initialSeed) : seed(initialSeed),
    next{3. + 14.*unit(seed+323), mix(seed)} {
    for (unsigned i = 0; i < starCount; ++i) {
        auto& star = stars[i];
        star.remnant = mix(seed+9000+i);
        star.key = mix(star.remnant+37);
        star.lifetime = lifetime(star.key);
        star.born = -star.lifetime*unit(star.key+8);
    }
}
void Scene::sample(Frame& f, double t, float aspect, bool aurora,
                   float brightness, double colorTime) {
    f.vertices = f.particles = 0;
    const double motion = 1.5*t;
    advance(t,aspect);
    for (const auto& c : comets) drawComet(f,c,aspect,brightness,colorTime,focus,zoom);
    f.trailSamples = f.particles;
    // Independent long waves leave a faint curtain between brighter displays.
    const double phase = t + 180.*unit(seed+324);
    const float sky = aurora ? 1.f : float(.56 + .32*std::sin(.083*phase)
                                              + .16*std::sin(.147*phase + 1.3));
    for (int layer = 0; layer < 2; ++layer)
        curtain(f, motion + 180.*unit(seed+324), aspect, brightness*sky, colorTime, layer);
    for (const auto& event : turns) {
        const double age = t-event.burst.start;
        if (event.burst.start > 0 && age < 8.)
            bloom(f,3.75*age,aspect,event.burst.key,brightness,colorTime,&event.center);
    }
    // At most two scheduled bursts can overlap with a 20 s maximum life and 12 s minimum gap.
    while (t >= next.start) {
        older = previous;
        previous = next;
        next = {previous.start + 12. + 34.*unit(previous.key+100), mix(previous.key+1)};
    }
    if (older.start > 0) bloom(f,1.5*(t-older.start),aspect,older.key,brightness,colorTime);
    if (previous.start > 0) bloom(f,1.5*(t-previous.start),aspect,previous.key,brightness,colorTime);
    drawStars(f,t,aspect,brightness);
}
}
