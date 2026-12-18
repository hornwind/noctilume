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

void ribbon(Frame& frame, double seconds, float aspect, double offset, float mirror, float strength, double colorTime) {
    const auto rgb = tint(colorTime + offset);
    for (int i = 0; i <= segments; ++i) {
        const float age = float(i) / segments;
        const double t = (seconds - 12. * age) * .6 + offset;
        // A rotating ellipse with a slowly drifting center and second harmonic.
        const double a = .215*t, b = .43*t + .9, c = .053*t, d = .071*t;
        const double x = .60*std::sin(a) + .09*std::sin(b) + .15*std::sin(c);
        const double y = .48*std::cos(a) + .10*std::cos(b) + .21*std::sin(d);
        const double dx = aspect*(.129*std::cos(a) + .0387*std::cos(b) + .00795*std::cos(c));
        const double dy = -.1032*std::sin(a) - .043*std::sin(b) + .01491*std::cos(d);
        const double width = (.054 + .017*std::sin(.37*t)) * (1. - .58*age);
        const double scale = width / std::hypot(dx, dy);
        const float intensity = .067f * strength * fade(age * 7.f) * fade(1.f - age);
        const XMFLOAT3 color{rgb.x * intensity, rgb.y * intensity, rgb.z * intensity};
        for (int edge = 0; edge < 2; ++edge) {
            const float side = edge ? 1.f : -1.f;
            frame.curves[frame.vertices++] = {{mirror*float(x - side*dy*scale/aspect), float(y + side*dx*scale)},
                                 side, color};
        }
    }
}

}

void dust(Frame& f, double t, float aspect, uint32_t seed, float strength, double colorTime) {
    const auto color = tint(colorTime + 90.);
    for (unsigned i = 0; i < 80; ++i) {
        const auto key = mix(seed + i);
        const float depth = unit(key);
        const double life = t / (110. + 95.*depth) + unit(key+1);
        const float u = float(life - std::floor(life));
        const auto cycle = mix(key + static_cast<uint32_t>(life));
        const float x = 1.96f*unit(cycle) - .98f + .065f*std::sin(5*u + depth*6)/aspect;
        const float y = 1.92f*unit(cycle+1) - .86f - .22f*u;
        const float r = .005f + .010f*depth;
        const float light = strength*(.0025f + .005f*depth)*fade(u*4)*fade((1-u)*4);
        f.lights[f.particles++] = {{x,y}, {r/aspect,r}, dim(color,light*1.6f)};
    }
}

void bloom(Frame& f, double age, float aspect, uint32_t key, float brightness, double colorTime) {
    const float u = float(age / (12. + 18.*unit(key)));
    if (u <= 0 || u >= 1) return;
    const unsigned count = 16 + mix(key+1)%49;
    const float x = 1.3f*unit(key+2) - .65f, y = unit(key+3) - .5f;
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
// Bits 0-3 select individual ribbons, 4 selects dust and 5 selects the aurora.
constexpr uint32_t dustBit = 16, auroraBit = 32;

uint32_t arrangement(uint32_t key) {
    uint32_t mask = mix(key) & 63u;
    if (!(mask & (15u | auroraBit))) mask |= 1u << (mix(key+1) % 4);
    return mask;
}
}

Scene::Scene(uint32_t initialSeed) : seed(initialSeed),
    changeAt(8. + 10.*unit(seed+321)), composition(arrangement(seed+322) | auroraBit),
    incoming(composition), next{3. + 14.*unit(seed+323), mix(seed)} {}

void Scene::sample(Frame& f, double t, float aspect, bool aurora,
                   float brightness, double colorTime) {
    f.vertices = f.particles = 0;
    // Keep scene changes independent of motion speed and frame rate.
    while (t >= changeAt) {
        transitionStart = changeAt;
        composition = incoming;
        const auto key = mix(seed ^ static_cast<uint32_t>(changeAt));
        incoming = arrangement(key);
        if (incoming == composition) incoming ^= dustBit;
        changeAt += 14. + 18.*unit(key+2);
    }
    const float transition = fade(float((t - transitionStart) / 5.));
    const auto weight = [&](uint32_t bit) {
        const float from = (composition & bit) ? 1.f : 0.f;
        const float to = (incoming & bit) ? 1.f : 0.f;
        return std::lerp(from, to, transition);
    };

    const double motion = 1.5*t;
    for (unsigned i = 0; i < 4; ++i) {
        const float strength = weight(1u << i);
        if (strength <= 0) continue;
        const double offset = 7.3*i + 2.*unit(seed+i) + 120.*unit(seed);
        append(f, [&] { ribbon(f, motion, aspect, offset, i%2 ? -1.f : 1.f, strength*brightness, colorTime); });
    }
    f.ribbonVertices = f.vertices;
    const float sky = aurora ? 1.f : weight(auroraBit);
    if (sky > 0) {
        for (int layer = 0; layer < 2; ++layer)
            curtain(f, motion + 180.*unit(seed+324), aspect, brightness*sky, colorTime, layer);
    }
    const float dustStrength = weight(dustBit);
    if (dustStrength > 0) dust(f,motion,aspect,seed,dustStrength*brightness,colorTime);

    // At most two bursts can overlap with a 20 s maximum life and 12 s minimum gap.
    while (t >= next.start) {
        older = previous;
        previous = next;
        next = {previous.start + 12. + 34.*unit(previous.key+100), mix(previous.key+1)};
    }
    if (older.start > 0) bloom(f,1.5*(t-older.start),aspect,older.key,brightness,colorTime);
    if (previous.start > 0) bloom(f,1.5*(t-previous.start),aspect,previous.key,brightness,colorTime);
}
}


