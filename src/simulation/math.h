#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace scene {
using DirectX::XMFLOAT3;

inline float fade(float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * x * (10.f + x * (6.f * x - 15.f));
}

inline XMFLOAT3 linearRGB(XMFLOAT3 c) {
    const auto cube = [](float x) { return x * x * x; };
    const float l = cube(c.x + .396338f*c.y + .215804f*c.z);
    const float m = cube(c.x - .105561f*c.y - .063854f*c.z);
    const float s = cube(c.x - .089484f*c.y - 1.291486f*c.z);
    return {4.076742f*l - 3.307712f*m + .230970f*s,
           -1.268438f*l + 2.609757f*m - .341319f*s,
           -.004196f*l - .703419f*m + 1.707615f*s};
}

inline XMFLOAT3 tint(double seconds) {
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
    return linearRGB(c);
}
inline uint32_t mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

inline float unit(uint32_t key) { return float(mix(key) >> 8) * 0x1p-24f; }

inline XMFLOAT3 dim(XMFLOAT3 rgb, float k) { return {rgb.x*k, rgb.y*k, rgb.z*k}; }
}
