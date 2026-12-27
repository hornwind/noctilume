#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace flora {
constexpr float turn = 6.2831853f;
constexpr int side = 256;

struct Point {
    float x,y;
    Point operator+(Point b) const { return {x+b.x,y+b.y}; }
    Point operator-(Point b) const { return {x-b.x,y-b.y}; }
    Point operator*(float s) const { return {x*s,y*s}; }
};

inline Point normal(Point v) {
    return Point{-v.y,v.x}*(1.f/std::max(.01f,std::hypot(v.x,v.y)));
}

struct Curve {
    Point base, first, second, tip;

    Point at(float t) const {
        const float u = 1-t;
        return base*(u*u*u)+first*(3*u*u*t)+second*(3*u*t*t)+tip*(t*t*t);
    }

    Point tangent(float t) const {
        const float u = 1-t;
        return (first-base)*(u*u)+(second-first)*(2*u*t)+(tip-second)*(t*t);
    }
};

struct Random {
    uint32_t state;
    float next() {
        state = state*1664525u+1013904223u;
        return (state>>8)*(1.f/16777216.f);
    }
    float range(float a, float b) { return a+(b-a)*next(); }
};

// Rasterize tapered leaves into isolated array slices once at startup.
// Store premultiplied light and coverage so mip filtering conserves both.
struct Mask {
    std::vector<uint16_t> pixels = std::vector<uint16_t>(side*side);

    static uint16_t ink(float light) {
        return uint16_t(0xff00u | unsigned(255*std::clamp(light,0.f,1.f)));
    }

    void leaf(float x0, float y0, float x1, float y1, float radius, float light) {
        const float dx = x1-x0, dy = y1-y0;
        const float inv = 1.f/std::max(.001f,dx*dx+dy*dy);
        const int right = std::min(side-2,int(std::max(x0,x1)+radius+1));
        const int top = std::min(side-2,int(std::max(y0,y1)+radius+1));
        const uint16_t color = ink(light);
        for (int y = std::max(1,int(std::min(y0,y1)-radius)); y <= top; ++y) {
            for (int x = std::max(1,int(std::min(x0,x1)-radius)); x <= right; ++x) {
                const float t = ((x-x0)*dx+(y-y0)*dy)*inv;
                const float d = (x-x0)*dy-(y-y0)*dx;
                if (d*d*inv < 4*radius*radius*t*(1-t)) pixels[y*side+x] = color;
            }
        }
    }

    // Scan horizontal spans at texel centres. Shared edges include the same
    // samples on both triangles, keeping folded leaves solid after mipmapping.
    void triangle(Point a, Point b, Point c, float light) {
        if (a.y > b.y) std::swap(a,b);
        if (b.y > c.y) std::swap(b,c);
        if (a.y > b.y) std::swap(a,b);
        if (c.y == a.y) return;
        const uint16_t color = ink(light);
        const int end = std::min(side-1,int(std::ceil(c.y)));
        for (int y = std::max(1,int(std::ceil(a.y))); y < end; ++y) {
            auto edge = [y](Point p, Point q) {
                return p.x+(q.x-p.x)*((y-p.y)/(q.y-p.y));
            };
            const float x = edge(a,c), u = y < b.y ? edge(a,b) : edge(b,c);
            const int left = std::max(1,int(std::ceil(std::min(x,u))));
            const int right = std::min(side-2,int(std::floor(std::max(x,u))));
            if (left <= right) std::fill_n(pixels.data()+y*side+left,right-left+1,color);
        }
    }

    // A curved midrib, with one plane of the blade turned away from the sky.
    void blade(Point base, Point tip, float radius, float bow, float light) {
        const Point axis = tip-base;
        const Point n = normal(axis);
        Point mid = base, left = base, right = base;
        for (int i = 1; i <= 12; ++i) {
            const float t = i/12.f, curve = 4*t*(1-t);
            const Point next = base+axis*t+n*(bow*curve);
            const Point spread = n*(radius*curve*(1.3f-.6f*t));
            triangle(left,mid,next,light);
            triangle(left,next,next+spread,light);
            triangle(right,mid,next,light*.77f);
            triangle(right,next,next-spread,light*.77f);
            left = next+spread;
            right = next-spread;
            mid = next;
        }
    }

    void frond(Random& r) {
        leaf(3,128,251,128,5,.82f);
        for (int i = 0; i < 32; ++i) {
            const float t = (i+.5f)/32, x = 7+202*t;
            const float reach = 103*std::sin(2.94f*std::sqrt(t));
            for (float sign : {-1.f,1.f}) {
                leaf(x,128-sign*4,x+r.range(20,41),128+sign*reach*r.range(.78f,1.14f),
                     r.range(2.6f,6.1f),r.range(.46f,1));
            }
        }
    }

    void crown(Random& r) {
        for (int i = 0; i < 68; ++i) {
            const float angle = turn*r.next(), radius = 89*std::sqrt(r.next());
            const float x = 128+radius*std::cos(angle), y = 124+radius*std::sin(angle);
            const float tone = (.35f+.0022f*y)*r.range(.76f,1.17f);
            leaf(x-22,y-12,x+22,y+13,20,tone*.83f);
            for (int j = 0; j < 26; ++j) {
                const float a = turn*r.next(), len = r.range(17,35);
                leaf(x,y,x+len*std::cos(a),y+len*std::sin(a),r.range(3,9),tone*r.range(.73f,1.29f));
            }
        }
    }

    void grass(Random& r) {
        for (int i = 0; i < 10; ++i) {
            const float root = r.range(53,203), height = r.range(116,242);
            for (int j = 0; j < 13; ++j) {
                const float lean = r.range(-61,61);
                leaf(root+r.range(-10,10),3,std::clamp(root+lean,4.f,251.f),
                     height*r.range(.54f,1)-std::abs(lean)*.5f,r.range(1.7f,4.7f),r.range(.44f,1));
            }
        }
    }
};

inline void quad(Mask& m, Point a, Point b, Point c, Point d, float light) {
    m.triangle(a,b,c,light);
    m.triangle(a,c,d,light);
}
} // namespace flora
