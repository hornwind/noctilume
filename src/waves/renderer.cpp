#include "renderer.h"
#include <waves_atmosphere.h>
#include <waves_shade.h>
#include <waves_sky.h>
#include <waves_surface.h>
#include <waves_surf.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <vector>

namespace {
constexpr unsigned columns = 224, rows = 160, side = 512;
// The far grid shares its first row with the projected grid. See coastRow
// in waves.hlsl for the four bands of 2, 4, 8 and 16 metre intervals.
constexpr unsigned farColumns = columns/2, farRows = 88+40+40+64;
constexpr unsigned farStart = (columns+1)*rows;
constexpr unsigned gridIndices = 6*(columns*rows+farColumns*farRows);
constexpr unsigned length = 8192;
constexpr int surfWidth = 64, surfRows = 256, cellsPerMeter = 4, ticksPerSecond = 30;
constexpr double tau = 2 * std::numbers::pi;

struct SeaState {
    float primary, secondary, ripple, level;
};

struct Wind {
    float x, z, u, v;
};

struct Step {
    SeaState waves;
    Wind air;
    int row, shift, initialize, padding;
};

struct Burial {
    float x, z, radius, light;
    float axisX, axisZ, mound, grip;
};

struct Parameters {
    float aspect, altitude, pitchSin, pitchCos;
    float eyeX, yawSin, yawCos, daylight;
    float coastZ, tileZ, seedX, seedY;
    float rustle, flutter, skyGlow, band;
    float rippleX, rippleZ, clouds, curtain;
    float columnsPerRow, rowCount, rowOffset, previousOffset;
    SeaState waves;
    Wind air;
    float blend, gridStart, pixelAngle, padding;
    WispField wisps;
    Burial artifact;
};
static_assert(sizeof(Step) == 48 && sizeof(Parameters) == 144+sizeof(WispField)+32);

uint32_t mixBits(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

float unit(uint32_t x) {
    return (mixBits(x) >> 8) * (1.f / 16777216.f);
}

// Sample independent, nested scales along the coast. The same centerline
// guides the camera and the mesh, but the camera ignores small inlets.
float coastalNoise(double z, unsigned span, unsigned channel) {
    const double cell = z/span;
    const int i = int(std::floor(cell));
    const float t = float(cell-i);
    auto knot = [=](int j) {
        return unit((unsigned(j) & (length/span-1)) + channel*length);
    };
    return std::lerp(knot(i),knot(i+1),t*t*(3-2*t));
}

float centerline(double z) {
    return 32*(coastalNoise(z,256,1)-.5f) + 17*(coastalNoise(z,64,2)-.5f)
         + 9*(coastalNoise(z,32,3)-.5f) + 3.4f*(coastalNoise(z,16,4)-.5f);
}

struct Shore {
    float position, exposure, bluff, shelf;
};

Shore shoreAt(int i) {
    const float exposure = coastalNoise(i,32,5);
    return {centerline(i) + (coastalNoise(i,8,6)-.5f)*(.7f+1.6f*exposure),
            exposure,coastalNoise(i,64,7),coastalNoise(i,16,8)};
}

const auto& shoreSamples() {
    static const auto samples = [] {
        std::array<Shore,length> result;
        for (unsigned i = 0; i < length; ++i) result[i] = shoreAt(i);
        return result;
    }();
    return samples;
}

float smoothStep(float a, float b, float x) {
    const float t = std::clamp((x-a)/(b-a),0.f,1.f);
    return t*t*(3-2*t);
}

float capeAt(const Shore& p) {
    return smoothStep(.54f,.91f,p.exposure)*(1-smoothStep(.22f,.79f,p.shelf));
}

float islandHeight(const Shore& p, float cape, float inland) {
    const float foot = std::lerp(6+10*p.bluff,1.8f,cape);
    return .058f*std::min(22.f,inland) + .93f*cape*smoothStep(1.4f,6.2f,inland)
         + (.77f+2.35f*p.exposure)*smoothStep(foot,foot+10+15*p.shelf,inland);
}

float plantingDistance(const Shore& p, float setback) {
    return setback+4*p.bluff;
}

// Maximum shift from the two shoreline noise samples in surfaceMain.
float shoreWarp(const Shore& p) {
    return .44f+1.105f*p.exposure;
}

// Bound islandHeight over each metre of the linearly sampled coastline.
// Take the steepest possible cape, earliest dune and maximum inward warp.
float hillTop(const Shore& a, const Shore& b, float x) {
    const Shore p{std::min(a.position,b.position),std::max(a.exposure,b.exposure),
                  std::min(a.bluff,b.bluff),std::min(a.shelf,b.shelf)};
    const float cape = capeAt(p);
    float inland = x-p.position+3.2f*cape;
    inland += shoreWarp(p)*smoothStep(6,2,inland);
    // Include the maximum dry-sand displacement in surfaceMain.
    return islandHeight(p,cape,inland)+.05f;
}

float smoothMax(float a, float b, float width) {
    const float overlap = std::max(0.f,width-std::abs(a-b));
    return std::max(a,b)+overlap*overlap/(4*width);
}

float clearTerrain(float altitude, float x, double z, float aspect, float pitch, float gridStart) {
    // Cover both lower corners at the near clip plane and first mesh row,
    // regardless of heading. Keep that row fixed while lifting the eye.
    constexpr float lens = .54f;
    constexpr float highestLand = .058f*22 + .93f + .77f + 2.35f;
    const float sinPitch = std::sin(pitch), cosPitch = std::cos(pitch);
    const float depth = std::max(.6f,gridStart/(cosPitch-lens*sinPitch));
    const float clearance = std::max(1.f,depth*(sinPitch+lens*cosPitch)+.1f);
    if (altitude > highestLand+clearance+.5f) return altitude;
    const float radius = depth*std::sqrt(1+aspect*aspect*lens*lens)+.1f;
    // Ease up before a headland and back down after it. Use distance along
    // the route so pauses, time offsets and the island seam need no history.
    const int first = int(std::floor(z-radius-9));
    const int end = int(std::ceil(z+radius+9));
    const auto& samples = shoreSamples();
    Shore a = samples[unsigned(first)&(length-1)];
    float ground = 0;
    for (int i = first; i < end; ++i) {
        const Shore b = samples[unsigned(i+1)&(length-1)];
        const float away = std::max(0.f,float(std::abs(z-i-.5))-radius-.5f);
        ground = smoothMax(ground,hillTop(a,b,x+radius)-.08f*away*away,.10f);
        a = b;
    }
    return smoothMax(altitude,ground+clearance,.3f);
}

// Periodic, smooth value noise with an integral number of cells per tile.
float field(unsigned x, unsigned y, unsigned cell, unsigned salt) {
    const unsigned mask = side/cell - 1;
    auto corner = [=](unsigned i, unsigned j) {
        return unit((i & mask) + side*(j & mask) + salt) - .5f;
    };
    auto weight = [=](unsigned i) {
        const float u = float(i % cell) / cell;
        return u*u*(3 - 2*u);
    };
    const unsigned i = x/cell, j = y/cell;
    return std::lerp(std::lerp(corner(i,j),corner(i+1,j),weight(x)),
                     std::lerp(corner(i,j+1),corner(i+1,j+1),weight(x)),weight(y));
}

uint32_t byte(float x) { return uint32_t(255.f*std::clamp(x,0.f,1.f) + .5f); }

// Pack speckle, turbulent relief, foam filaments and smooth swells together.
std::vector<uint32_t> makeNoise() {
    std::vector<uint32_t> pixels(side*side);
    for (unsigned y = 0; y < side; ++y) {
        for (unsigned x = 0; x < side; ++x) {
            const float a = field(x,y,32,1u<<20);
            const float b = field(x,y,16,2u<<20);
            const float c = field(x,y,8,3u<<20);
            const float d = field(x,y,4,4u<<20);
            const float e = field(x,y,2,5u<<20);
            const float relief = .70f*a + .40f*b + .24f*c + .14f*d + .08f*e;
            const float vein = std::min(std::abs(b + .36f*c + .16f*d),
                                        std::abs(c + .43f*d + .19f*e));
            const unsigned i = y*side+x;
            pixels[i] = byte(unit(i)) | byte(.5f+relief)<<8 |
                        byte(1.f-12.f*vein)<<16 | byte(.5f+a)<<24;
        }
    }
    return pixels;
}

// Deposit overlapping, wind-stretched heaps and hollows on a torus. Random
// centres avoid the lattice that survives mip filtering of regular noise.
std::vector<uint16_t> makeSand() {
    std::vector<float> bed(side*side);
    auto at = [&](int x, int z) -> float& {
        return bed[(unsigned(x)&(side-1)) + side*(unsigned(z)&(side-1))];
    };
    uint32_t key = 0x7a33f5u;
    auto scatter = [&](int count, int span, float amplitude) {
        for (int i = 0; i < count; ++i) {
            const int cx = int(unit(key++)*side), cz = int(unit(key++)*side);
            const float width = span*(.26f+.51f*unit(key++));
            const float reach = span*(.6f+.4f*unit(key++));
            const float skew = .88f*(unit(key++)-.5f);
            const float height = amplitude*(unit(key++)-.5f);
            for (int z = -span; z <= span; ++z) {
                const float v = z/reach;
                const float drift = skew*z;
                const int start = int(std::floor(drift-width));
                const int end = int(std::ceil(drift+width));
                for (int x = start; x <= end; ++x) {
                    const float u = (x-drift)/width;
                    const float w = std::max(0.f,1-u*u-v*v);
                    at(cx+x,cz+z) += height*w*w;
                }
            }
        }
    };
    scatter(520,42,.61f);
    scatter(3600,15,.26f);
    scatter(21500,5,.11f);

    // Let steep faces slump into their neighbours. Each pair exchanges
    // equal amounts, including across the edges. Only run at startup.
    auto settle = [](float& a, float& b) {
        const float delta = a-b;
        const float flow = .24f*(delta-std::clamp(delta,-.037f,.037f));
        a -= flow;
        b += flow;
    };
    for (int pass = 0; pass < 3; ++pass) {
        for (int z = 0; z < int(side); ++z) {
            for (int x = 0; x < int(side); ++x) {
                settle(at(x,z),at(x+1,z));
                settle(at(x,z),at(x,z+1));
            }
        }
    }

    // Store height and signed slope towards the low sun. Both filter to
    // their local mean in the mip chain without per-pixel neighbour taps.
    std::vector<uint16_t> pixels(side*side);
    for (int z = 0; z < int(side); ++z) {
        for (int x = 0; x < int(side); ++x) {
            const float slope = at(x+1,z)-at(x-1,z) + .6f*(at(x,z-1)-at(x,z+1));
            pixels[z*side+x] = uint16_t(byte(.5f+at(x,z)) | byte(.5f+5.4f*slope)<<8);
        }
    }
    return pixels;
}

// A short pre-roll can reach negative times when starting at the origin.
SeaState seaState(double seconds) {
    auto angle = [=](double period) { return float(tau*std::fmod(seconds/period,1.)); };
    return {angle(4.9),angle(7.3),angle(2.85),.033f+.006f*std::sin(angle(31.))};
}

// Onshore breeze in m/s. Integrate the changing velocity analytically so
// gusts and wavelets never jump when the wind turns or the flight seeks.
struct Weather {
    Wind air;
    float rippleX, rippleZ;
};

Weather weatherAt(double seconds, uint32_t seed) {
    const double a = tau*(std::fmod(seconds/37.,1.)+unit(seed+3));
    const double b = tau*(std::fmod(seconds/17.,1.)+unit(seed+4));
    const double c = tau*(std::fmod(seconds/29.,1.)+unit(seed+5));
    const double x = 4.5*seconds - (1.3*37*std::cos(a)+.55*17*std::cos(b))/tau;
    const double z = 1.1*seconds - 1.05*29*std::cos(c)/tau;
    Wind air{float(4.5+1.3*std::sin(a)+.55*std::sin(b)),float(1.1+1.05*std::sin(c)),
             float(unit(seed+6)-std::fmod(x/256.,1.)),float(unit(seed+7)-std::fmod(z/256.,1.))};
    return {air,float(std::remainder(.12*x,256.)),float(std::remainder(.12*z,256.))};
}

struct ArtifactSite {
    uint32_t key;
    float x, z;
    bool flyby;
};

Parameters flight(float aspect, double seconds, uint32_t seed, const Coast::ViewState& state,
                  double z, const std::optional<ArtifactSite>& site) {
    // Reduce phases before conversion to float. All spatial harmonics meet
    // across the 8192 m origin shift, and texture motion wraps in whole tiles.
    auto cycle = [=](double period) { return std::fmod(seconds/period,1.); };
    auto phase = [&](double period) { return float(tau*cycle(period)); };
    auto offset = [=](int row) {
        return float(std::remainder(z*cellsPerMeter-row,double(length*cellsPerMeter)));
    };
    const double rise = .5 - .5*std::cos(phase(113.) + .42*std::sin(phase(79.)));
    const float climb = float(rise*rise*(3.-2.*rise));
    float cruise = 1.65f + 12.f*climb + .09f*std::sin(phase(19.));
    float pitch = .285f + .115f*climb;
    const float heading = std::atan((centerline(z+21)-centerline(z-9))/30);
    float yaw = -.37f + .69f*heading;
    const float shore = .5f*centerline(z) + .25f*(centerline(z-4)+centerline(z+4));
    float x = shore + .98f + .31f*cruise;
    if (site && site->flyby) {
        // Ease onto a parallel track just inland of the lights. Release the
        // gaze before passing them so the camera never turns to look back.
        const float d = site->z;
        const float pass = smoothStep(-14,2,d)*smoothStep(30,4,d);
        const float setback = std::clamp(site->x-centerline(z+d)+.65f,1.5f,6.6f);
        x = std::lerp(x,shore+setback,pass);
        cruise = std::lerp(cruise,1.52f,pass);
        const float look = pass*smoothStep(-7,4,d);
        const float bearing = std::atan((site->x-x)/smoothMax(3.f,d,3.f));
        yaw = std::lerp(yaw,std::clamp(bearing,-.65f,.55f),look);
        pitch = std::lerp(pitch,.43f,look);
    }
    const float gridStart = .28f*cruise;
    const float altitude = clearTerrain(cruise,x,z,aspect,pitch,gridStart);
    const float daylight = std::clamp(.46f + .64f*std::cos(phase(480.)),0.f,1.f);
    const Weather weather = weatherAt(seconds,seed);
    return {aspect,altitude,std::sin(pitch),std::cos(pitch),
            x,std::sin(yaw),std::cos(yaw),daylight*daylight*(3-2*daylight),
            float(z),float(std::fmod(z,256.)),unit(seed+1),unit(seed+2),
            phase(.91),phase(.43),phase(53.),phase(137.),
            weather.rippleX,weather.rippleZ,float(cycle(720.)),float(cycle(183.)),
            float(columns),float(rows),offset(state.row),offset(state.previousRow),seaState(seconds),weather.air,
            float(1.+seconds*ticksPerSecond-double(state.tick)),gridStart,0,0,{},{}};
}

Shore sampleShore(float along) {
    const auto& samples = shoreSamples();
    const int i = int(std::floor(along));
    const auto& a = samples[unsigned(i)&(length-1)];
    const auto& b = samples[unsigned(i+1)&(length-1)];
    const float t = along-i;
    return {std::lerp(a.position,b.position,t),std::lerp(a.exposure,b.exposure,t),
            std::lerp(a.bluff,b.bluff,t),std::lerp(a.shelf,b.shelf,t)};
}

// Bound the rendered surface without reading back noise or surf textures.
// The shallow solver caps the water at 15 cm and the open sea stays below it.
float surfaceBound(float along, float x) {
    const Shore p = sampleShore(along);
    const float cape = capeAt(p);
    const float inland = x-p.position+3.2f*cape;
    const float warp = shoreWarp(p)*smoothStep(6,2,inland);
    // Bound the two sides of the sand mask separately. This includes raised
    // burial mounds and tapers back to the unmodified forest floor.
    const float dry = smoothStep(2.7f,3.8f,inland+warp)*smoothStep(7.2f,5.8f,inland-warp);
    return std::max(.15f,islandHeight(p,cape,inland+warp)+.05f*dry);
}

// Intersect a line through the light with the two edges and the diagonal
// of its mesh cell. Interpolating vertex bounds also bounds the triangle,
// even where a valley lies below the straight edge between two high points.
template<class Position, class Height>
float triangleBound(float u, float t, unsigned count, Position position, Height height) {
    auto edge = [&](unsigned i) { return std::lerp(position(i,0),position(i,1),t); };
    if (u < edge(0) || u > edge(count)) return 0;
    unsigned lo = 0, hi = count;
    while (hi-lo > 1) {
        const unsigned mid = (lo+hi)/2;
        if (edge(mid) < u) lo = mid;
        else hi = mid;
    }
    const float a = position(lo,0), d = position(hi,1);
    const float diagonal = std::lerp(a,d,t);
    const float ha = height(a,0), hd = height(d,1);
    const float centre = std::lerp(ha,hd,t);
    if (u < diagonal) {
        const float c = position(lo,1);
        const float left = std::lerp(a,c,t);
        const float f = std::clamp((u-left)/std::max(.00001f,diagonal-left),0.f,1.f);
        return std::lerp(std::lerp(ha,height(c,1),t),centre,f);
    }
    const float b = position(hi,0);
    const float right = std::lerp(b,d,t);
    const float f = std::clamp((u-diagonal)/std::max(.00001f,right-diagonal),0.f,1.f);
    return std::lerp(centre,std::lerp(height(b,0),hd,t),f);
}

// Mirror surfaceMain's grid only at the light, after temporal interpolation.
// The far grid has fixed world x columns, the near grid fixed view z rows.
float meshBound(const Parameters& p, const WispField::Light& w) {
    constexpr float join = 64.f;
    const float forward = (w.x-p.eyeX)*p.yawSin+w.z*p.yawCos;
    auto span = [&](float z) { return 1.14f*.54f*p.aspect*(z*p.pitchCos+p.altitude*p.pitchSin+.35f); };
    if (forward >= join) {
        if (w.x < -40) return .15f; // The seaward extension is entirely ocean.
        const float x = std::min(70.f,1.25f*std::floor(w.x/1.25f));
        const float shift = std::fmod(p.coastZ,16.f);
        auto position = [&](unsigned row, int i) {
            const float dx = x+1.25f*i-p.eyeX;
            const float front = (join-dx*p.yawSin)/p.yawCos;
            // Only the first two bands can contribute to the wisp field.
            if (row >= 88) return std::max(front,160.f+4*(row-88)-shift);
            float z = 2.f*row-16-shift;
            if (row&1) z -= 2*smoothStep(120,144,z);
            return std::max(front,z);
        };
        // On wide displays a flier deep in the forest can reach the inland
        // extension. Its rows run across the view at constant forward depth.
        if (w.x >= 70) {
            auto depth = [&](unsigned j) { return (x-p.eyeX)*p.yawSin+position(j,0)*p.yawCos; };
            unsigned lo = 0, hi = 128;
            while (hi-lo > 1) {
                const unsigned mid = (lo+hi)/2;
                if (depth(mid) <= forward) lo = mid;
                else hi = mid;
            }
            const float z[] = {depth(lo),depth(hi)};
            if (forward > z[1] || z[1] <= z[0]) return 0;
            constexpr unsigned wings = farColumns/2-44;
            auto across = [&](unsigned j, int i) {
                const float end = p.eyeX+span(z[i])*p.yawCos+z[i]*p.yawSin;
                return x+std::max(0.f,end-x)*j/wings;
            };
            auto ground = [&](float u, int i) {
                return surfaceBound(p.coastZ+(z[i]-(u-p.eyeX)*p.yawSin)/p.yawCos,u);
            };
            return triangleBound(w.x,(forward-z[0])/(z[1]-z[0]),wings,across,ground);
        }
        auto height = [&](float z, int i) { return surfaceBound(p.coastZ+z,x+1.25f*i); };
        return triangleBound(w.z,(w.x-x)/1.25f,128,position,height);
    }
    if (forward < p.gridStart) return 0;
    const float range = std::log2(join/p.gridStart);
    const unsigned row = std::min(rows-1,unsigned(rows*std::log2(forward/p.gridStart)/range));
    const float endSpan = span(join);
    const float z[] = {p.gridStart*std::exp2(row*range/rows),
                       row+1 == rows ? join : p.gridStart*std::exp2((row+1)*range/rows)};
    auto position = [&](unsigned col, int i) {
        // Two near cells meet each far cell at the shared row.
        if (i && row+1 == rows) col &= ~1u;
        const float column = .5f*col-.25f*columns;
        const float dx = 15+1.25f*std::clamp(column,-44.f,44.f)-p.eyeX;
        float joinX = (dx-join*p.yawSin)/p.yawCos;
        const float wing = std::max(0.f,std::abs(column)-44)/(.25f*columns-44);
        const float direction = std::copysign(1.f,column);
        joinX += wing*direction*std::max(0.f,endSpan-direction*joinX);
        return span(z[i])*std::lerp(column/(.25f*columns),joinX/endSpan,smoothStep(16,join,z[i]));
    };
    auto height = [&](float x, int i) {
        return surfaceBound(p.coastZ+z[i]*p.yawCos-x*p.yawSin,p.eyeX+x*p.yawCos+z[i]*p.yawSin);
    };
    const float right = (w.x-p.eyeX)*p.yawCos-w.z*p.yawSin;
    return triangleBound(right,(forward-z[0])/(z[1]-z[0]),columns,position,height);
}

// A 20 m jitter band leaves at least 44 m between sites, including at the
// island seam. Only one site can be in the camera's (-14, 30) m interval.
std::optional<ArtifactSite> findArtifact(float coastZ, uint32_t seed) {
    constexpr int span = 64;
    const int first = int(coastZ)/span;
    for (int i = first; i <= first+1; ++i) {
        const uint32_t key = mixBits(seed ^ (0xa5bc721du+unsigned(i)%(length/span)));
        const float along = i*span + 22.f + 20.f*unit(key);
        const float z = along-coastZ;
        if (z <= -14 || z >= 30 || unit(key+1) < .10f) continue;
        const Shore shore = sampleShore(along);
        const float cape = capeAt(shore);
        if (cape > .24f) continue;
        // The highest still water reaches 0.039 / 0.058 m inland. Leave a
        // small margin for the warped strand, but let waves wash over it.
        const float waterline = .8f+shoreWarp(shore);
        const float grass = plantingDistance(shore,Coast::grassSetback);
        const float inland = std::lerp(waterline,grass,unit(key+2));
        const bool flyby = inland < 6.f && unit(key+6) < .5f;
        return ArtifactSite{key,shore.position-3.2f*cape+inland,z,flyby};
    }
    return std::nullopt;
}

void animateArtifact(Parameters& p, ArtifactSparks& field, const ArtifactSite& site,
                     double seconds, uint32_t seed) {
    const auto [key,x,z,flyby] = site;
    const float fade = smoothStep(-8,-2,z)*smoothStep(30,17,z);
    if (fade <= 0) return;

    // Accessory, dagger, sword or hammer, armour. No item mesh is needed.
    struct Size { float spread, rise; int count; };
    constexpr Size sizes[] = {{.17f,.29f,4}, {.24f,.39f,9}, {.32f,.51f,17},
                              {.40f,.60f,ArtifactSparks::sources}};
    const unsigned kind = mixBits(key+3)&3;
    const auto size = sizes[kind];
    const float angle = flora::turn*unit(key+4);
    const float trace = unit(key+5);
    const bool grip = kind == 2 && trace < .22f;
    p.artifact = {x,z,.24f+size.spread,0,std::cos(angle),std::sin(angle),
                  !grip && trace > .86f ? fade : 0.f,grip ? fade : 0.f};

    // Each spark keeps the breeze at birth. Sample that same path at fixed
    // emission times so the glints stay behind, even after a seek.
    float energy = 0;
    for (int j = 0; j < size.count; ++j) {
        const uint32_t id = mixBits(key+47u+unsigned(j));
        const double duration = 2.4+1.9*unit(id);
        const double clock = seconds/duration+unit(id+1);
        const double birth = std::floor(clock);
        const float t = float(clock-birth);
        const float age = float(duration*(clock-birth));
        const Wind wind = weatherAt((birth-unit(id+1))*duration,seed).air;
        const uint32_t cycle = mixBits(id+uint32_t(uint64_t(birth)));
        flora::Random r{cycle};
        const float a = flora::turn*r.next();
        const float radius = size.spread*std::sqrt(r.next());
        const float baseX = x+radius*std::cos(a), baseZ = z+radius*std::sin(a);
        const float rise = size.rise*r.range(.58f,1.f);
        auto position = [&](float u) {
            const float drift = .025f*u*u;
            return ArtifactSparks::Spark{
                baseX+drift*wind.x+.034f*u*std::sin(a+5*u),
                rise*u*(1.32f-.32f*u),
                baseZ+drift*wind.z+.030f*u*std::cos(a+4*u)};
        };
        const float pulse = std::sin(3.141593f*t);
        const float gleam = pulse*pulse*r.range(.55f,1.f);
        auto head = position(t);
        head.rays = r.next() < .38f ? gleam*gleam : 0.f;
        head.radius = r.range(.045f,.084f);
        head.angle = a+.55f*t;
        const float power = smoothStep(0,.19f,t)*(1-smoothStep(.43f,1,t))*(.36f+gleam);
        head.power = fade*power;
        field.sparks[field.count++] = head;
        energy += power*(1-.74f*head.lift/rise);

        constexpr float interval = .16f;
        constexpr float lifetime = interval*ArtifactSparks::trailStars;
        const int last = int(age/interval);
        for (int k = last; k > 0 && k > last-ArtifactSparks::trailStars; --k) {
            const float emitted = k*interval;
            const float elapsed = age-emitted;
            const float twinkle = smoothStep(0,.08f,elapsed)*smoothStep(lifetime,.08f,elapsed);
            flora::Random star{mixBits(cycle+unsigned(k))};
            auto tail = position(float(emitted/duration));
            tail.x += star.range(-.012f,.012f);
            tail.z += star.range(-.012f,.012f);
            tail.radius = star.range(.023f,.041f);
            tail.angle = star.range(-.42f,.42f);
            tail.rays = 1.f;
            tail.power = head.power*twinkle*star.range(.36f,.72f);
            field.sparks[field.count++] = tail;
        }
    }
    p.artifact.light = fade*(.041f+.17f*energy/size.count);
}
}

double flightRoute(double seconds, uint32_t seed) {
    const double z = std::fmod(length*double(unit(seed)) + .83*seconds,double(length));
    return z < 0 ? z+length : z;
}

float Coast::groundHeight(float along, float x) {
    const Shore p = sampleShore(along);
    const float cape = capeAt(p);
    return islandHeight(p,cape,x-p.position+3.2f*cape);
}

void Coast::plantRoot(float along, float setback, float& x, float& y) {
    const Shore p = sampleShore(along);
    const float cape = capeAt(p);
    const float inland = plantingDistance(p,setback);
    x = p.position-3.2f*cape+inland;
    y = islandHeight(p,cape,inland);
}

Coast::Coast() {
    check(device->CreateVertexShader(waves_sky,sizeof waves_sky,nullptr,&sky),L"Create sky shader");
    check(device->CreateVertexShader(waves_surface,sizeof waves_surface,nullptr,&surface),L"Create coast shader");
    check(device->CreatePixelShader(waves_atmosphere,sizeof waves_atmosphere,nullptr,&atmosphere),L"Create atmosphere shader");
    check(device->CreatePixelShader(waves_shade,sizeof waves_shade,nullptr,&shade),L"Create surf shader");
    check(device->CreateComputeShader(waves_surf,sizeof waves_surf,nullptr,&surf),L"Create shallows shader");

    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Parameters);
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check(device->CreateBuffer(&cb,nullptr,&constants),L"Create flight parameters");
    cb.ByteWidth = sizeof(Step);
    check(device->CreateBuffer(&cb,nullptr,&step),L"Create surf parameters");

    // At the join, pairs of near cells share a far vertex. This leaves no
    // T-junctions as the camera turns or the projected grid changes scale.
    static_assert(columns%2 == 0 && farStart+(farColumns+1)*(farRows+1) <= 65536);
    std::vector<uint16_t> grid;
    grid.reserve(gridIndices);
    for (unsigned j = 0; j < rows+farRows; ++j) {
        const unsigned across = j < rows ? columns : farColumns;
        const unsigned start = j < rows ? j*(columns+1) : farStart+(j-rows)*(farColumns+1);
        const unsigned ratio = j == rows-1 ? 2 : 1;
        for (unsigned i = 0; i < across; ++i) {
            const unsigned a = start+i, b = start+across+1;
            const unsigned c = b+i/ratio, d = b+(i+1)/ratio;
            for (unsigned v : {c,d,a,a,d,a+1})
                grid.push_back(static_cast<uint16_t>(v));
        }
    }
    D3D11_BUFFER_DESC ib{};
    ib.ByteWidth = UINT(grid.size()*sizeof(uint16_t));
    ib.Usage = D3D11_USAGE_IMMUTABLE;
    ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{grid.data()};
    check(device->CreateBuffer(&ib,&data,&indices),L"Create coast grid");

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = side;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    auto makeField = [&](const auto& pixels, Ptr<ID3D11ShaderResourceView>& view) {
        Ptr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc,nullptr,&texture),L"Create coastal texture");
        check(device->CreateShaderResourceView(texture.Get(),nullptr,&view),L"Create coastal texture view");
        context->UpdateSubresource(texture.Get(),0,nullptr,pixels.data(),side*sizeof(pixels[0]),0);
        context->GenerateMips(view.Get());
    };
    makeField(makeNoise(),noise);
    desc.Format = DXGI_FORMAT_R8G8_UNORM;
    makeField(makeSand(),sand);
    D3D11_TEXTURE1D_DESC strip{};
    strip.Width = length;
    strip.MipLevels = strip.ArraySize = 1;
    strip.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    strip.Usage = D3D11_USAGE_IMMUTABLE;
    strip.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Ptr<ID3D11Texture1D> coastline;
    D3D11_SUBRESOURCE_DATA samples{shoreSamples().data()};
    check(device->CreateTexture1D(&strip,&samples,&coastline),L"Create coastal profile");
    check(device->CreateShaderResourceView(coastline.Get(),nullptr,&profile),L"Create coastal profile view");
    D3D11_SAMPLER_DESC ss{};
    ss.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    ss.MaxLOD = D3D11_FLOAT32_MAX;
    check(device->CreateSamplerState(&ss,&sampler),L"Create sea sampler");
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    check(device->CreateRasterizerState(&rs,&raster),L"Create coast rasterizer");

    preparePlants();
    context->RSSetState(raster.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R16_UINT,0);
    context->VSSetConstantBuffers(0,1,constants.GetAddressOf());
    context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
    context->VSSetShaderResources(0,1,noise.GetAddressOf());
    context->VSSetShaderResources(1,1,profile.GetAddressOf());
    context->PSSetShaderResources(0,1,noise.GetAddressOf());
    context->VSSetShaderResources(5,1,sand.GetAddressOf());
    context->PSSetShaderResources(5,1,sand.GetAddressOf());
    context->VSSetSamplers(0,1,sampler.GetAddressOf());
    context->PSSetSamplers(0,1,sampler.GetAddressOf());
    context->CSSetShader(surf.Get(),nullptr,0);
    context->CSSetConstantBuffers(1,1,step.GetAddressOf());
    context->CSSetShaderResources(0,1,noise.GetAddressOf());
    context->CSSetShaderResources(1,1,profile.GetAddressOf());
    context->CSSetSamplers(0,1,sampler.GetAddressOf());
}

void Coast::advanceSurf(ViewState& state, double seconds, uint32_t seed) {
    const auto target = int64_t(std::ceil(seconds*ticksPerSecond));
    bool initialize = !state.current.read;
    if (initialize) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = surfWidth;
        desc.Height = surfRows;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        for (auto* field : {&state.current,&state.next}) {
            Ptr<ID3D11Texture2D> texture;
            check(device->CreateTexture2D(&desc,nullptr,&texture),L"Create surf field");
            check(device->CreateShaderResourceView(texture.Get(),nullptr,&field->read),L"Create surf input");
            check(device->CreateUnorderedAccessView(texture.Get(),nullptr,&field->write),L"Create surf output");
        }
        // Fill the strip from the incoming sea and allow a wave to reach the sand.
        // Startup work is independent of the requested --time.
        state.tick = target-6*ticksPerSecond-1;
    }

    while (state.tick < target) {
        const double time = double(++state.tick)/ticksPerSecond;
        state.previousRow = state.row;
        state.row = int(flightRoute(time,seed)*cellsPerMeter);
        const int shift = initialize ? 0 : (state.row-state.previousRow+int(length)*cellsPerMeter)
                                         % (int(length)*cellsPerMeter);
        const Step params{seaState(time),weatherAt(time,seed).air,state.row,shift,int(initialize),0};
        context->UpdateSubresource(step.Get(),0,nullptr,&params,0,0);
        context->CSSetShaderResources(2,1,state.current.read.GetAddressOf());
        context->CSSetUnorderedAccessViews(0,1,state.next.write.GetAddressOf(),nullptr);
        context->Dispatch(surfWidth/8,surfRows/8,1);
        ID3D11UnorderedAccessView* none = nullptr;
        context->CSSetUnorderedAccessViews(0,1,&none,nullptr);
        std::swap(state.current,state.next);
        initialize = false;
    }
    ID3D11ShaderResourceView* empty = nullptr;
    context->CSSetShaderResources(2,1,&empty);
}

void Coast::bindGround(Surface& target, ViewState& depth) {
    const UINT w = UINT(target.bounds().Width), h = UINT(target.bounds().Height);
    if (depth.width != w || depth.height != h) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_D16_UNORM;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        Ptr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc,nullptr,&texture),L"Create island depth buffer");
        check(device->CreateDepthStencilView(texture.Get(),nullptr,depth.view.ReleaseAndGetAddressOf()),
              L"Create island depth view");
        depth.width = w;
        depth.height = h;
    }
    context->ClearDepthStencilView(depth.view.Get(),D3D11_CLEAR_DEPTH,1.f,0);
    target.bindTarget(context.Get(),depth.view.Get());
}

void Coast::draw(Surface& target, ViewState& state, float aspect, double seconds, uint32_t seed) {
    advanceSurf(state,seconds,seed);
    const double z = flightRoute(seconds,seed);
    const auto site = findArtifact(float(z),seed);
    auto p = flight(aspect,seconds,seed,state,z,site);
    ArtifactSparks sparks;
    if (site) animateArtifact(p,sparks,*site,seconds,seed);
    const int lights = state.wisps.advance(p.wisps,*state.vegetation,seconds,seed,p.coastZ,p.daylight);
    for (int i = 0; i < lights; ++i) {
        auto& w = p.wisps.lights[i];
        const float floor = std::max(surfaceBound(p.coastZ+w.z,w.x),meshBound(p,w));
        w.y = smoothMax(w.y,floor+WispFlight::minClearance,.12f);
    }
    prepareGrove(*state.vegetation,seed,p.coastZ);
    p.pixelAngle = 1.08f/target.bounds().Height;
    context->UpdateSubresource(constants.Get(),0,nullptr,&p,0,0);
    context->IASetInputLayout(nullptr);
    context->VSSetShader(sky.Get(),nullptr,0);
    context->PSSetShader(atmosphere.Get(),nullptr,0);
    context->Draw(3,0);
    bindGround(target,state);
    ID3D11ShaderResourceView* fields[] = {state.current.read.Get(),state.next.read.Get()};
    context->VSSetShaderResources(2,2,fields);
    context->PSSetShaderResources(2,2,fields);
    context->VSSetShader(surface.Get(),nullptr,0);
    context->PSSetShader(shade.Get(),nullptr,0);
    context->DrawIndexed(gridIndices,0,0);
    ID3D11ShaderResourceView* empty[2]{};
    context->VSSetShaderResources(2,2,empty);
    context->PSSetShaderResources(2,2,empty);
    drawPlants(*state.vegetation,p.wisps,lights,sparks,p.coastZ,p.eyeX,p.altitude,p.yawSin,p.yawCos,aspect);
}
