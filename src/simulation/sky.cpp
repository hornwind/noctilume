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
float starSize(uint32_t key) {
    const float u = unit(key);
    return u*u;
}

double lifetime(uint32_t key) {
    return 345. - 255.*starSize(key);
}

XMFLOAT3 starlight(uint32_t key) {
    constexpr XMFLOAT3 colors[] = {
        {1.f,.31f,.13f}, {1.f,.62f,.32f}, {1.f,.87f,.62f},
        {.89f,.94f,1.f}, {.52f,.74f,1.f}, {.36f,.51f,1.f}
    };
    return colors[mix(key+3)%std::size(colors)];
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

void Scene::drawStars(Frame& f, double t, float aspect, float brightness) {
    // Repeat the same field across boundaries. Include the glow and cloud
    // margins so each copy enters and leaves through a transparent edge.
    const float scale = std::pow(zoom,.05f);
    const float width = std::max(aspect,.5f);
    const XMFLOAT2 offset{float(std::remainder(.05*(originX+focus.x)/width,2.)),
                          float(std::remainder(.05*(originY+focus.y),2.))};
    const auto emit = [&](uint32_t key, float radius, XMFLOAT3 color) {
        const auto wrap = [](float p) { return p - 2.f*std::floor(.5f*(p+1.f)); };
        const float x = wrap(1.96f*unit(key+1)-.98f-offset.x);
        const float y = wrap(1.96f*unit(key+2)-.98f-offset.y);
        const float r = radius*scale;
        // Even at minimum zoom, the view plus the largest cloud (.382)
        // spans less than two periods per axis, including in portrait.
        static_assert(starCopies >= 4);
        for (float u : {x,x-std::copysign(2.f,x)}) {
            const float px = u*width*scale;
            if (std::abs(px) > aspect+r) continue;
            for (float v : {y,y-std::copysign(2.f,y)}) {
                const float py = v*scale;
                if (std::abs(py) <= 1.f+r)
                    f.lights[f.particles++] = {{px/aspect,py},{r/aspect,r},color};
            }
        }
    };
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
        emit(star.key,r,dim(starlight(star.key),light));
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
        emit(key,radius,dim(rgb,brightness));
    }

    // Expanding, textured quads remain batched after all the point lights.
    const unsigned points = f.particles;
    for (const auto& star : stars) {
        const float age = float(t-star.born);
        if (age >= 20.f) continue;
        const auto key = star.remnant;
        const float u = age/20.f;
        const float radius = .012f + (.18f + .19f*starSize(key))*u*(2-u);
        const float light = brightness*.016f*fade(age/2.f)*fade(1-u);
        const auto rgb = dim(tint(540.*unit(key+7)),light);
        emit(key,radius,rgb);
    }
    f.nebulae = f.particles-points;
}

namespace {
struct CurtainView {
    double width, x, y, scaleX, scaleY, raySlope;
    int begin, end;
};

// Each sheet has its own drift, activity cycle and travelling concentrations
// of light. Evaluate the slow fields per column, leaving fine rays to the GPU.
void curtain(Frame& f, const CurtainView& view, const Effect& sky, float brightness,
             int layer, uint32_t key, bool full) {
    const double phase = DirectX::XM_2PI*unit(key);
    const double direction = layer ? 1. : -1.;
    const double time = sky.seconds*(.84 + .32*unit(key+1));
    const double drift = .18*std::sin(.051*time + phase) + .11*std::cos(.083*time);
    const double bend = .21*std::sin(.037*time + phase);
    const float activity = fade(float(.50 + .32*std::sin(.057*time + phase)
                                         + .26*std::cos(.093*time - phase)));
    const float gain = brightness * sky.gain * (layer ? .021f : .012f)
                     * (full ? 1.f : .24f + .76f*activity);
    const double shape = .15*time*direction + phase;
    const double tintPhase = .027*sky.colorTime + phase;
    append(f, [&] {
        const unsigned first = f.vertices;
        for (int i = view.begin; i <= view.end; ++i) {
            const double u = 2.*i/curtainSegments - 1.;
            const double p = u*view.width + drift;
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
            const double x = view.x + 1.28*u*view.width + .16*std::sin(wave) + .097*curl*std::sin(fold);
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
                const double rise = height*h;
                const float px = float((x+view.raySlope*rise)*view.scaleX);
                const float py = float((view.y+base+rise)*view.scaleY);
                f.curves[f.vertices++] = {{px,py},h,{ray,light,hue},{local,flow,lift}};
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

void Scene::drawAurora(Frame& f, const Effect& sky, float aspect, float brightness, bool full) const {
    const double scale = std::pow(double(zoom),.15);
    const double width = std::max(1.,double(aspect));
    const double raySlope = .085*std::sin(.054*sky.seconds);
    const auto drawSheet = [&](double dx, double dy, int layer, uint32_t key, float weight) {
        // .257 for lateral folds plus .102 for the longest tilted ray.
        const double reach = aspect/scale + .36;
        if (std::abs(dx) > 1.28*width+reach) return;
        // Keep one extra column at either side for silhouette feathering.
        const auto index = [&](double edge) {
            return .5*curtainSegments*(1.+(edge-dx)/(1.28*width));
        };
        const int begin = std::max(0,int(std::floor(index(-reach)))-1);
        const int end = std::min(curtainSegments,int(std::ceil(index(reach)))+1);
        const CurtainView view{width,dx,dy,scale/aspect,scale,raySlope,begin,end};
        curtain(f,view,sky,brightness*weight,layer,mix(key+324+layer),full);
    };

    const float tracking = fade(auroraTracking);
    if (tracking < 1.f) {
        // One screen spans two units. Even at 1x each sheet's offset stays
        // within a quarter screen: hypot(.30 + .18, .10) < .5.
        const double sway = .30*std::sin(.015*sky.seconds);
        const double split = .18*std::sin(.022*sky.seconds);
        const double lift = .05*(1.-std::cos(.022*sky.seconds));
        drawSheet((sway+split)*aspect, lift,0,seed,1.f-tracking);
        drawSheet((sway-split)*aspect,-lift,1,seed,1.f-tracking);
        if (tracking == 0.f) return;
    }

    // Seed each patch by its location. Drift by one column in 15 minutes
    // on average. Jittering the centers gives 10–20 minute intervals and
    // leaves occasional stretches of open sky without a transition timer.
    constexpr double pitch = 4.2, rowPitch = 2.85;
    const double x = .10*(originX+focus.x)/width + sky.seconds*(pitch/900.);
    const double y = .10*(originY+focus.y);
    const auto column = std::llround(x/pitch);
    const auto row = std::llround(y/rowPitch);
    // At 0.3x zoom each view extends <= 1.20 units from its center.
    // Two columns apart are >= 7 units, two rows apart >= 5.06.
    // Even including all folds and rays only 2x2 patches can intersect.
    static_assert(Effects::minZoom >= .3f && 2*rowPitch-.64 > 2*1.20+.85+1.72);
    static_assert(maxCurtains >= 2*2*2 + 2);
    for (auto i = column-1; i <= column+1; ++i) {
        const auto key = mix(seed+uint32_t(i));
        const double jitter = i == 0 ? 0. : 1.4*(unit(key)-.5);
        const double dx = (double(i)*pitch+jitter-x)*width;
        for (auto j = row-1; j <= row+1; ++j) {
            const auto patch = mix(key+uint32_t(j));
            const double dy = double(j)*rowPitch-y + (i || j ? .64*(unit(patch)-.5) : 0.);
            if (dy > 1./scale+.85 || dy < -1./scale-1.72) continue;
            for (int layer = 0; layer < 2; ++layer)
                drawSheet(dx,dy,layer,i || j ? patch : seed,tracking);
        }
    }
}
}
