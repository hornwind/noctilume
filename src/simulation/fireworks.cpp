#include "scene.h"
#include "math.h"

namespace scene {
namespace {
using DirectX::XMFLOAT2;
constexpr float tau = DirectX::XM_2PI;

enum class Shape { peony, chrysanthemum, willow, palm, ring, crossette, bouquet, rockets, fish };
struct Style {
    Shape shape;
    unsigned count, trail, children;
    float reach, fall, memory;
};

// Trail samples linger for a fraction of the parent flight.
constexpr Style styles[] = {
    {Shape::peony,          96,  0,  0, .48f, .13f, 0.f},
    {Shape::chrysanthemum,  42, 16,  0, .53f, .19f, .32f},
    {Shape::willow,         22, 32,  0, .56f, .88f, .62f},
    {Shape::palm,            9, 54,  0, .67f, .65f, .68f},
    {Shape::ring,           64,  5,  0, .45f, .08f, .09f},
    {Shape::crossette,      14, 11,  4, .39f, .14f, .21f},
    {Shape::bouquet,         8, 11, 16, .37f, .12f, .26f},
    {Shape::rockets,         8, 32, 12, .70f, .22f, .55f},
    {Shape::fish,           18, 22,  0, .43f, .14f, .31f}
};
static_assert(std::size(styles) == fireworkStyles);
static_assert([] {
    for (auto s : styles)
        if (1 + s.count*(1+s.trail+4*s.children) > sparksPerBurst) return false;
    return true;
}());

constexpr XMFLOAT3 colors[] = {
    {1.f,.055f,.025f}, {1.f,.35f,.036f}, {1.f,.72f,.22f}, {.85f,.93f,1.f},
    {.10f,1.f,.32f}, {.025f,.71f,1.f}, {.19f,.22f,1.f}, {.66f,.13f,1.f}, {1.f,.09f,.42f}
};

XMFLOAT3 blend(XMFLOAT3 a, XMFLOAT3 b, float t) {
    return {std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t),std::lerp(a.z,b.z,t)};
}
}

XMFLOAT2 fireworkOffset(uint32_t key, unsigned styleIndex) {
    const auto shape = styles[styleIndex].shape;
    const bool gold = shape == Shape::willow || shape == Shape::palm;
    return {1.18f*unit(key+2)-.59f, shape == Shape::rockets ? -.64f :
            gold ? .21f : .76f*unit(key+3)-.38f};
}

void firework(Frame& frame, double age, float aspect, uint32_t key, float brightness,
              double colorTime, unsigned styleIndex, XMFLOAT2 center,
              float zoom, bool turn, bool downward) {
    const float u = float(age / (12. + 18.*unit(key)));
    if (u <= 0 || u >= 1) return;
    const auto& style = styles[styleIndex];
    const auto shape = style.shape;
    const bool fan = shape == Shape::rockets;
    const bool gold = shape == Shape::willow || shape == Shape::palm;
    const float scale = zoom*(turn ? .76f : 1.f)*(.83f + .32f*unit(key+8));
    const auto spark = [&](XMFLOAT2 p, float r, XMFLOAT3 rgb, float light) {
        if (light <= .00001f) return;
        const float x = center.x + p.x*scale/aspect, y = center.y + p.y*scale;
        if (std::abs(x) > 1+r/aspect || std::abs(y) > 1+r) return;
        frame.lights[frame.particles++] = {{x,y},{r/aspect,r},dim(rgb,brightness*light)};
    };

    const unsigned hue = mix(key+11)%std::size(colors);
    const auto primary = gold ? colors[2] : colors[hue];
    const auto accent = colors[(hue+2+mix(key+12)%6)%std::size(colors)];
    const auto ambient = tint(colorTime + 540.*unit(key+13));
    const float rotation = tau*unit(key+14);
    const float direction = downward ? -1.f : 1.f;
    const float ringTilt = .58f + .42f*unit(key+15);
    const float drift = (unit(key+16)-.5f)*.16f;
    spark({0,0},.072f,blend(primary,colors[3],.65f),.032f*fade(u*24)*fade(1-u*6));

    for (unsigned i = 0; i < style.count; ++i) {
        const auto id = mix(key+101+i);
        const float fraction = (i+.5f)/style.count;
        const float jitter = unit(id)-.5f;
        const float delay = fan ? .18f*fraction : .032f*unit(id+1);
        const float life = style.children ? .42f + .17f*unit(id+2) :
                           shape == Shape::ring ? .91f : .74f + .26f*unit(id+2);
        const float t = (u-delay)/life;
        if (t <= 0) continue;

        // Project a spherical shell, or distribute the streamers along an arc.
        float angle = rotation + i*2.39996323f;
        float reach = style.reach*(1 + .21f*jitter);
        if (shape == Shape::peony || shape == Shape::chrysanthemum) {
            const float z = 2*fraction-1;
            reach *= std::sqrt(1-z*z);
        } else if (shape == Shape::ring) {
            angle = tau*fraction;
            reach = style.reach;
        } else if (gold || fan) {
            angle = DirectX::XM_PIDIV2 + (fraction-.5f)*(fan ? 1.95f : 3.28f) + .09f*jitter;
        } else {
            angle = rotation + tau*fraction + .22f*jitter;
        }
        float vx = reach*std::cos(angle), vy = reach*std::sin(angle);
        if (shape == Shape::ring) {
            const float x = vx, y = vy*ringTilt;
            vx = x*std::cos(rotation)-y*std::sin(rotation);
            vy = x*std::sin(rotation)+y*std::cos(rotation);
        }
        if (gold || fan) vy *= direction;
        const auto position = [&](float v) -> XMFLOAT2 {
            const float travel = fan ? v*(.76f+.24f*v) : v*(2-v);
            const float wiggle = shape == Shape::fish ?
                .18f*std::sin(15*v + 9*jitter)*v : 0.f;
            return {vx*travel + drift*v*v - vy*wiggle,
                    vy*travel - style.fall*v*v + vx*wiggle};
        };
        auto rgb = gold ? blend(primary,colors[1],unit(id+4)) :
                   fan ? colors[(hue+i)%std::size(colors)] :
                   blend(primary,accent,shape == Shape::ring ? .5f+.5f*std::cos(3*angle) :
                         (unit(id+3) < .28f ? 1.f : 0.f));
        rgb = blend(rgb,ambient,.16f);
        const float radius = (.014f + .014f*unit(id+5))*(fan || shape == Shape::palm ? 1.5f : 1.f);
        const float burn = fade(t*10)*fade((1-t)*(style.children ? 12.f : 3.3f));
        if (t < 1) {
            const auto hot = blend(rgb,colors[3],.36f*fade(1-t*3));
            spark(position(t),radius,hot,.046f*burn);
        }
        // Sample earlier positions so glitter stays behind the moving tips.
        for (unsigned j = 0; j < style.trail; ++j) {
            const float q = (j+.5f)/style.trail;
            const float v = t - q*style.memory;
            if (v <= 0 || v >= 1) continue;
            const float ember = unit(id+31+j);
            auto p = position(v);
            p.x += .019f*q*(ember-.5f);
            p.y -= .044f*q*q*ember;
            const auto ash = blend(rgb,gold || fan ? colors[1] : colors[3],q*.68f);
            const float glow = fade(1-q)*fade(v*9)*fade((1-v)*5)*fade((1-u)*7);
            spark(p,radius*(.31f+.5f*ember),ash,.023f*glow*(.21f+.79f*ember));
        }

        if (!style.children || t < .96f) continue;
        const float split = delay + .96f*life;
        const float sub = (u-split)/(1-split);
        const auto start = position(.96f);
        const auto childColor = blend(colors[(hue+i+3)%std::size(colors)],colors[3],.18f);
        const float phase = rotation + tau*unit(id+8);
        for (unsigned k = 0; k < style.children; ++k) {
            const float a = phase + tau*k/style.children;
            const float length = shape == Shape::crossette ? .136f : .09f+.106f*unit(id+81+k);
            const float dx = length*std::cos(a), dy = length*std::sin(a);
            for (int j = 0; j < 4; ++j) {
                const float v = sub - j*.042f;
                if (v <= 0) continue;
                const float d = v*(2-v);
                const float light = fade(v*12)*fade((1-sub)*2.1f)*(.041f-.010f*j);
                spark({start.x+dx*d+.10f*vx*v,start.y+dy*d-.081f*v*v},
                      .018f-.003f*j,blend(childColor,rgb,v*.72f),light);
            }
        }
    }
}
}
