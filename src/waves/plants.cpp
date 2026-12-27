#include "renderer.h"
#include "flora/broadleaves.h"
#include "flora/palms.h"
#include "flora/groundcover.h"
#include <waves_plant.h>
#include <waves_foliage.h>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
using namespace flora;
constexpr int span = 16, blocks = 32, loop = 8192/span;
constexpr int trees = 40, shrubs = 16*4, grasses = 36*6;
constexpr int maxParts = trees*14 + shrubs + grasses;
constexpr int maxSprites = WispField::limit + ArtifactSparks::limit;
constexpr int variants = 4;
constexpr int baseLayers = 3*variants, forms = 2;

struct Species {
    void (*paint)(Mask&, Random&);
    float height, aspect, warmth, sway;
};

// Full card height in metres, width/height, leaf tint and wind displacement.
// Each pair of masks shares a growth habit but has independent architecture.
enum Kind { Banana, Taro, Monstera, Pineapple, Fan, Fishtail, Nest, Fern, Xanadu, Pennywort, DefaultCover };
constexpr Species species[] = {
    {banana,     4.70f, .94f,.57f,.088f},
    {elephantEar,2.40f,1.16f,.24f,.050f},
    {monstera,   1.90f,1.28f,.13f,.032f},
    {pineapple,   .91f,1.48f,.80f,.016f},
    {fanPalm,    3.30f, .94f,.52f,.054f},
    {fishtail,   4.30f, .81f,.34f,.074f},
    {birdsNest,  1.05f,1.42f,.63f,.033f},
    {swordFern,   .79f,1.86f,.47f,.045f},
    {xanadu,     1.28f,1.58f,.29f,.031f},
    {pennywort,   .24f,3.60f,.68f,.009f}
};
static_assert(std::size(species) == DefaultCover);

// Keep exposed sand grassy. Behind the strand, adjoining drifts share
// a preference for moisture but choose their own dominant species.
Kind colony(Random& r, bool grass, float x, float wet) {
    const float pick = r.next();
    if (grass) {
        const float inland = std::clamp((x-9.f)/6.f,0.f,1.f);
        if (pick > .18f+.36f*inland+.18f*wet) return DefaultCover;
        if (r.next() > wet+.12f*inland) return Pineapple;
        const float choice = r.next();
        return choice < .30f ? Pennywort : choice < .72f ? Fern : Nest;
    }
    if (pick > .72f) return DefaultCover;
    if (x < 14 || r.next() < .42f) {
        const float choice = r.next();
        return choice < .34f ? Xanadu : choice < .70f ? Monstera : Taro;
    }
    if (r.next() < .55f*wet) return Banana;
    return r.next() < .54f ? Fan : Fishtail;
}

uint32_t mix(uint32_t x) {
    x = (x^(x>>16))*0x7feb352du;
    x = (x^(x>>15))*0x846ca68bu;
    return x^(x>>16);
}

// Periodic value noise in shore coordinates. Both levels vary across the
// strand as well as along it, so gaps in one stand reveal a different layer.
float habitat(uint32_t seed, float z, float x, int period, float width) {
    const float u = z/period, v = x/width;
    const int i = int(std::floor(u)), j = int(std::floor(v));
    auto knot = [=](int a, int b) {
        const unsigned row = unsigned(a)&(8192/period-1);
        return (mix(seed+row+unsigned(b)*8192u)>>8)*(1.f/16777216.f);
    };
    auto smooth = [](float t) { return t*t*(3-2*t); };
    const float t = smooth(u-i);
    return std::lerp(std::lerp(knot(i,j),knot(i+1,j),t),
                     std::lerp(knot(i,j+1),knot(i+1,j+1),t),smooth(v-j));
}

// Cantilever deflection under a 5 m/s reference wind (about 15 Pa).
// Use the effective section of a tapered member, I = pi*r^4/4. The
// projected area includes gaps in the foliage and the drag coefficient.
float deflection(float length, float radius, float modulus, float area, float loadFactor) {
    const float r2 = radius*radius;
    return 15.f*area*length*length*length/(loadFactor*modulus*(turn/8)*r2*r2);
}

// Layer -2 is a spark, -1 a wisp, 0 a trunk, positive layers are leaf masks.
// Coordinates are relative to the patch along the route, even at the seam.
struct Part {
    float x,y,z,layer;
    float width,height,dx,dz;
    float bend,light,phase,opacity;
    float crownX,crownZ,trunkFlex,branchFlex;
};
static_assert(sizeof(Part) == 64);

struct Group {
    float x,z,radius,range;
    int first,count;
};

struct Patch {
    int id = -1;
    int groups,parts,trunks;
    Group group[trees+shrubs+grasses];
    Part part[maxParts];
};

struct Visible {
    const Part* first;
    int count;
    float offset,depth,opacity;
};

struct Site {
    float z,x,priority;
    uint32_t key;
};

// Use independent uniform proposals, then keep local priority maxima in
// a disk. Include neighbouring patches so spacing never restarts at a seam.
Site site(uint32_t seed, int block, int i) {
    const uint32_t key = mix(seed+unsigned(block&(loop-1))*trees+i);
    Random rng{key};
    return {span*rng.next(),rng.range(9.8f,43.f),rng.next(),key};
}
}

struct Vegetation {
    Patch patches[blocks];
    Visible visible[blocks*(trees+shrubs+grasses)+maxSprites];

    void grow(Patch& patch, int block, uint32_t seed) {
        patch.id = block;
        patch.groups = patch.parts = 0;
        const float start = float(block*span);
        const uint32_t weather = mix(seed^0x801c3a5du);
        auto cover = [&](float z, float x) {
            return .68f*habitat(weather,start+z,x,128,36)
                 + .32f*habitat(weather+1,start+z,x,16,9);
        };
        auto plant = [&](float z, float x, float radius, float range) -> Part* {
            float px,py;
            Coast::plantRoot(start+z,x,px,py);
            patch.group[patch.groups++] = {px,z,radius,range,patch.parts,1};
            Part* base = patch.part+patch.parts++;
            *base = {px,py,z};
            return base;
        };

        Site sites[3*trees];
        for (int i = 0; i < 3*trees; ++i) {
            sites[i] = site(seed,block+i/trees-1,i%trees);
            sites[i].z += span*(i/trees-1);
        }
        for (int i = trees; i < 2*trees; ++i) {
            const Site& p = sites[i];
            const float wet = cover(p.z,p.x);
            Random r{mix(p.key+467u)};
            const float density = std::clamp(2.1f*wet-.31f,.16f,1.f);
            if (r.next() > density*std::clamp((p.x-9)/6,.2f,1.f)) continue;
            bool crowded = false;
            for (const Site& other : sites) {
                if (other.priority <= p.priority) continue;
                const float dx = other.x-p.x, dz = other.z-p.z;
                if (dx*dx+dz*dz < 2.45f*2.45f) { crowded = true; break; }
            }
            if (crowded) continue;

            const bool palm = r.next() < (p.x < 17 ? .85f : .63f-.51f*wet);
            const float size = r.range(.60f,1.25f)*(.81f+.38f*wet);
            const float height = size*(palm ? r.range(5.5f,9.4f) : r.range(3.2f,7.7f));
            const float lean = size*(palm ? r.range(-2.6f,-.2f) : r.range(-.8f,.8f));
            const float leanZ = r.range(-1.3f,1.3f)*size;
            const float phase = turn*r.next(), tone = r.range(.69f,1.18f);
            Part* trunk = plant(p.z,p.x,(palm ? 9.f : 7.5f)*size,385);
            trunk->y -= .36f;
            trunk->width = (palm ? .21f : .32f)*size;
            trunk->height = height+.36f;
            trunk->dx = lean;
            trunk->dz = leanZ;
            trunk->light = tone;
            trunk->phase = phase;
            const int count = palm ? 10+int(4*r.next()) : 5+int(5*r.next());
            // The crown loads the trunk near its tip. Share its position
            // and compliance across all children, including off-axis limbs.
            trunk->crownX = trunk->x+lean;
            trunk->crownZ = p.z+leanZ;
            const float area = (palm ? 11.f : 19.f)*size*size;
            trunk->trunkFlex = deflection(height,.68f*trunk->width,palm ? 1.8e9f : 5.e9f,area,3);
            // Divide the conducting area at the trunk tip among the limbs.
            const float branchRadius = .41f*trunk->width/std::sqrt(float(count));
            patch.group[patch.groups-1].count += count;
            for (int j = 0; j < count; ++j) {
                const float angle = phase+j*2.399963f+r.range(-.24f,.24f);
                const float age = float(j)/(count-1);
                const float layer = float(1+int(variants*r.next()));
                Part& part = patch.part[patch.parts++];
                part = {trunk->crownX,trunk->y+trunk->height,trunk->crownZ,layer};
                part.crownX = trunk->crownX;
                part.crownZ = trunk->crownZ;
                part.trunkFlex = trunk->trunkFlex;
                part.light = tone*r.range(.79f,1.14f)*(1-.29f*age);
                part.phase = angle;
                if (palm) {
                    const float length = size*(1.4f+1.9f*std::sin(2.23f*age))*r.range(.85f,1.18f);
                    part.dx = length*std::cos(angle);
                    part.dz = length*std::sin(angle);
                    part.width = size*r.range(.51f,.86f);
                    part.height = size*(2.08f-4.2f*age);
                    part.bend = size*r.range(.52f,1.02f);
                    // Leaflets distribute their load along the midrib.
                    const float reach = std::sqrt(length*length+part.height*part.height);
                    part.branchFlex = deflection(reach,branchRadius*(.78f+.16f*age),
                                                 2.2e9f,.55f*reach*part.width,8);
                } else {
                    const float radius = size*2.18f*std::sqrt(age);
                    part.x += radius*std::cos(angle);
                    part.z += radius*std::sin(angle);
                    part.y -= size*(.69f+1.91f*age);
                    part.layer += variants;
                    part.width = size*r.range(1.85f,3.01f);
                    part.height = part.width*r.range(1.25f,1.82f);
                    const float reach = std::sqrt(radius*radius+.36f*part.height*part.height);
                    part.branchFlex = deflection(reach,branchRadius*(1.08f-.28f*age),
                                                 5.e9f,.35f*part.width*part.height,3);
                }
            }
        }

        patch.trunks = patch.groups;
        // Scatter offspring around independent parent points. Allow a drift
        // to cross a patch boundary instead of clipping it to a rectangle.
        for (bool grass : {false,true}) {
            Random r{mix(seed+unsigned(block)+(grass ? 82519u : 17347u))};
            const int count = grass ? 6 : 4;
            for (int i = 0; i < (grass ? grasses : shrubs)/count; ++i) {
                const float z = span*r.next();
                // Most shrubs fringe the beach. A few drifts reach under
                // the canopy, visible through gaps and on higher passes.
                const float x = grass ? r.range(Coast::grassSetback,18.5f) : r.range(11.1f,i%4 ? 26.f : 41.f);
                const float wet = cover(z,x);
                if (r.next() > .47f+.66f*wet) continue;
                const float scale = r.range(.64f,1.34f)*(.79f+.46f*wet);
                const int n = 2+int((count-1)*r.next());
                const Kind dominant = colony(r,grass,x,wet);
                for (int j = 0; j < n; ++j) {
                    const float dz = r.range(-2.4f,2.4f), dx = r.range(-1.6f,1.6f);
                    const float size = scale*r.range(.59f,1.31f);
                    // Let smaller neighbours fill in around a tall specimen.
                    Kind kind = dominant;
                    if (j && kind != DefaultCover) {
                        if (species[kind].height > 3 && (j >= 2 || r.next() < .65f))
                            kind = r.next() < wet ? Monstera : Xanadu;
                        else if (r.next() < .24f) kind = DefaultCover;
                    }
                    Part* tuft;
                    if (kind == DefaultCover) {
                        tuft = plant(z+dz,x+dx,2.2f*size,grass ? 78.f : 155.f);
                        tuft->layer = float(1+(grass ? 2 : 1)*variants+int(variants*r.next()));
                        tuft->width = size*(grass ? .69f : 1.48f);
                        tuft->height = size*(grass ? r.range(.42f,.93f) : r.range(1.47f,2.86f));
                    } else {
                        const Species& s = species[kind];
                        const float h = s.height*std::clamp(size,.54f,1.38f);
                        const float w = h*.5f*s.aspect*r.range(.88f,1.12f);
                        tuft = plant(z+dz,x+dx,1.5f*w+.16f,grass ? 78.f : 155.f);
                        tuft->layer = float(1+baseLayers+forms*kind+int(forms*r.next()));
                        tuft->width = w;
                        tuft->height = h;
                        // Ground cards have no trunk lean. Reuse those two
                        // components for leaf tint and signed sway (mirror).
                        tuft->dx = s.warmth+r.range(-.10f,.10f);
                        tuft->dz = r.next() < .5f ? -s.sway : s.sway;
                    }
                    // Negative bend marks ground cover and sets the depth
                    // of its curved footprint as a fraction of half-width.
                    tuft->bend = -.24f-.24f*(dz+2.4f)/4.8f;
                    tuft->phase = turn*r.next();
                    tuft->light = r.range(.72f,1.27f);
                }
            }
        }
    }
};

Coast::ViewState::ViewState() : vegetation(std::make_unique<Vegetation>()) {}
Coast::ViewState::~ViewState() = default;

void Coast::preparePlants() {
    check(device->CreateVertexShader(waves_plant,sizeof waves_plant,nullptr,&plant),L"Create plant shader");
    check(device->CreatePixelShader(waves_foliage,sizeof waves_foliage,nullptr,&foliage),L"Create foliage shader");
    const D3D11_INPUT_ELEMENT_DESC format[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",1,DXGI_FORMAT_R32G32B32A32_FLOAT,0,32,D3D11_INPUT_PER_INSTANCE_DATA,1},
        {"TEXCOORD",2,DXGI_FORMAT_R32G32B32A32_FLOAT,0,48,D3D11_INPUT_PER_INSTANCE_DATA,1}
    };
    check(device->CreateInputLayout(format,UINT(std::size(format)),waves_plant,sizeof waves_plant,&plantLayout),
          L"Create plant instance layout");
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = (blocks*maxParts+maxSprites)*sizeof(Part);
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    check(device->CreateBuffer(&desc,nullptr,&plants),L"Create island vegetation");

    // Four sections along an arch, split down the midrib.
    uint16_t grid[48];
    int n = 0;
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 2; ++i) {
            const int k = j*3+i;
            for (int v : {0,1,3,3,1,4}) grid[n++] = uint16_t(k+v);
        }
    }
    desc.ByteWidth = sizeof(grid);
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.CPUAccessFlags = 0;
    desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{grid};
    check(device->CreateBuffer(&desc,&data,&plantIndices),L"Create leaf grid");

    D3D11_TEXTURE2D_DESC texture{};
    texture.Width = texture.Height = side;
    texture.ArraySize = baseLayers+forms*UINT(std::size(species));
    texture.SampleDesc.Count = 1;
    texture.Format = DXGI_FORMAT_R8G8_UNORM;
    texture.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    texture.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    Ptr<ID3D11Texture2D> masks;
    check(device->CreateTexture2D(&texture,nullptr,&masks),L"Create foliage masks");
    check(device->CreateShaderResourceView(masks.Get(),nullptr,&leaves),L"Create foliage view");
    masks->GetDesc(&texture);
    Mask mask;
    Random rng{17};
    for (UINT i = 0; i < texture.ArraySize; ++i) {
        std::fill(mask.pixels.begin(),mask.pixels.end(),uint16_t{});
        if (i < variants) mask.frond(rng);
        else if (i < 2*variants) mask.crown(rng);
        else if (i < baseLayers) mask.grass(rng);
        else {
            Random form{mix(i+5329u)};
            species[(i-baseLayers)/forms].paint(mask,form);
        }
        context->UpdateSubresource(masks.Get(),D3D11CalcSubresource(0,i,texture.MipLevels),
                                   nullptr,mask.pixels.data(),side*sizeof(uint16_t),0);
    }
    context->GenerateMips(leaves.Get());
    context->PSSetShaderResources(4,1,leaves.GetAddressOf());

    D3D11_BLEND_DESC blend{};
    auto& target = blend.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_ONE;
    target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    check(device->CreateBlendState(&blend,&coverage),L"Create foliage blending");
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    check(device->CreateDepthStencilState(&depth,&readDepth),L"Create foliage terrain test");
}

void Coast::prepareGrove(Vegetation& grove, uint32_t seed, float along) {
    const int first = int(along/span)-5;
    for (int i = first; i < first+blocks; ++i) {
        Patch& patch = grove.patches[i&(blocks-1)];
        const int id = i&(loop-1);
        if (patch.id != id) grove.grow(patch,id,seed);
    }
}

void Coast::avoidTrees(const Vegetation& grove, float origin, float height,
                       Point& position, Point& velocity) {
    // Only the leading tree groups in the current and adjacent patches can
    // intersect a short lookahead. Use the same curved trunk as plantMain.
    const int block = int(std::floor((origin+position.y)/span));
    for (int b = block-1; b <= block+1; ++b) {
        const Patch& patch = grove.patches[b&(blocks-1)];
        const float offset = b*span-origin;
        for (int j = 0; j < patch.trunks; ++j) {
            const Part& trunk = patch.part[patch.group[j].first];
            const float t = (height-trunk.y)/trunk.height;
            if (t > 1.08f) continue;
            const float lean = t*(2-t);
            const Point delta = position-Point{trunk.x+lean*trunk.dx,offset+trunk.z+lean*trunk.dz};
            const float d2 = delta.x*delta.x+delta.y*delta.y;
            if (d2 > 12.25f) continue;
            const float d = std::sqrt(d2);
            const Point normal = d > .0001f ? delta*(1/d) : Point{1,0};
            const float radius = trunk.width*(1-.59f*t)+.46f;
            if (d < radius) position = position+normal*(radius-d);
            const float approach = -(normal.x*velocity.x+normal.y*velocity.y);
            if (approach <= 0) continue;
            const float risk = std::clamp((radius+.72f*approach+.38f-d)*1.8f,0.f,1.f);
            const Point tangent{-normal.y,normal.x};
            const float sign = tangent.x*velocity.x+tangent.y*velocity.y < 0 ? -1.f : 1.f;
            velocity = velocity+(normal+tangent*(.8f*sign))*(risk*approach);
        }
    }
}

void Coast::drawPlants(Vegetation& grove, const WispField& field, int lightCount, const ArtifactSparks& sparks,
                       float along, float eye, float altitude, float yawSin, float yawCos, float aspect) {
    const int first = int(along/span)-5;
    int count = 0;
    Part sprites[maxSprites];
    for (int i = 0; i < lightCount; ++i) {
        const auto& w = field.lights[i];
        const float x = w.x-eye;
        auto& sprite = sprites[i];
        sprite = {w.x,w.y,w.z,-1.f};
        sprite.width = float(i);
        grove.visible[count++] = {&sprite,1,0,x*x+w.z*w.z,1};
    }
    for (int i = 0; i < sparks.count; ++i) {
        const auto& s = sparks.sparks[i];
        auto& sprite = sprites[lightCount+i];
        const float y = groundHeight(along+s.z,s.x)+s.lift;
        sprite = {s.x,y,s.z,-2.f,s.radius,0,s.rays,s.angle};
        const float x = s.x-eye;
        grove.visible[count++] = {&sprite,1,0,x*x+s.z*s.z,s.power};
    }
    for (int i = first; i < first+blocks; ++i) {
        const Patch& patch = grove.patches[i&(blocks-1)];
        const float offset = i*span-along;
        for (int j = 0; j < patch.groups; ++j) {
            const auto& g = patch.group[j];
            const float dx = g.x-eye, dz = g.z+offset;
            const float distance2 = dx*dx+dz*dz;
            if (distance2 >= g.range*g.range) continue;
            // Conservative side planes include the whole crown and the
            // extra depth below a pitched camera, even in a steep turn.
            const float forward = dx*yawSin+dz*yawCos;
            const float farEdge = forward+g.radius+.4f*altitude+1;
            if (farEdge < 0 || std::abs(dx*yawCos-dz*yawSin) > .54f*aspect*farEdge+g.radius) continue;
            const float fade = std::clamp((1-distance2/(g.range*g.range))*2.5f,0.f,1.f);
            grove.visible[count++] = {patch.part+g.first,g.count,offset,distance2,fade*fade*(3-2*fade)};
        }
    }
    if (!count) return;
    // Keep each tree together. Only the terrain writes depth, so partial
    // pixel coverage reveals the foliage behind it instead of cutting holes.
    std::sort(grove.visible,grove.visible+count,[](const Visible& a, const Visible& b) {
        return a.depth > b.depth;
    });
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(plants.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped),L"Upload visible plants");
    auto* out = static_cast<Part*>(mapped.pData);
    UINT instances = 0;
    for (int i = 0; i < count; ++i) {
        const auto& g = grove.visible[i];
        for (int j = 0; j < g.count; ++j) {
            Part p = g.first[j];
            p.z += g.offset;
            p.crownZ += g.offset;
            p.opacity = g.opacity;
            out[instances++] = p;
        }
    }
    context->Unmap(plants.Get(),0);
    const UINT stride = sizeof(Part), offset = 0;
    context->IASetInputLayout(plantLayout.Get());
    context->IASetVertexBuffers(0,1,plants.GetAddressOf(),&stride,&offset);
    context->IASetIndexBuffer(plantIndices.Get(),DXGI_FORMAT_R16_UINT,0);
    context->VSSetShader(plant.Get(),nullptr,0);
    context->PSSetShader(foliage.Get(),nullptr,0);
    context->OMSetDepthStencilState(readDepth.Get(),0);
    context->OMSetBlendState(coverage.Get(),nullptr,~0u);
    context->DrawIndexedInstanced(48,instances,0,0,0);
    context->OMSetBlendState(nullptr,nullptr,~0u);
    context->OMSetDepthStencilState(nullptr,0);
    context->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R16_UINT,0);
}
