#include "renderer.h"
#include <waves_plant.h>
#include <waves_foliage.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
constexpr float turn = 6.2831853f;
constexpr int span = 16, blocks = 32, loop = 8192/span;
constexpr int trees = 40, shrubs = 16*4, grasses = 36*6;
constexpr int maxParts = trees*14 + shrubs + grasses;
constexpr int variants = 4, side = 256;

uint32_t mix(uint32_t x) {
    x = (x^(x>>16))*0x7feb352du;
    x = (x^(x>>15))*0x846ca68bu;
    return x^(x>>16);
}

struct Random {
    uint32_t state;
    float next() {
        state = state*1664525u+1013904223u;
        return (state>>8)*(1.f/16777216.f);
    }
    float range(float a, float b) { return a+(b-a)*next(); }
};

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

// Each instance is a bent frond, a trunk, a cluster of leaves or a tuft.
// Coordinates are relative to the patch along the route, even at the seam.
struct Part {
    float x,y,z,layer;
    float width,height,dx,dz;
    float bend,light,phase,opacity;
};
static_assert(sizeof(Part) == 48);

struct Group {
    float x,z,radius,range;
    int first,count;
};

struct Patch {
    int id = -1;
    int groups,parts;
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

// Rasterize tapered leaves into isolated array slices once at startup.
// Store premultiplied light and coverage so mip filtering conserves both.
struct Mask {
    std::vector<uint32_t> pixels = std::vector<uint32_t>(side*side);

    void leaf(float x0, float y0, float x1, float y1, float radius, float light) {
        const float dx = x1-x0, dy = y1-y0;
        const float inv = 1.f/std::max(.001f,dx*dx+dy*dy);
        const int right = std::min(side-2,int(std::max(x0,x1)+radius+1));
        const int top = std::min(side-2,int(std::max(y0,y1)+radius+1));
        const uint32_t color = 0xff000000u | unsigned(255*std::clamp(light,0.f,1.f));
        for (int y = std::max(1,int(std::min(y0,y1)-radius)); y <= top; ++y) {
            for (int x = std::max(1,int(std::min(x0,x1)-radius)); x <= right; ++x) {
                const float t = ((x-x0)*dx+(y-y0)*dy)*inv;
                const float d = (x-x0)*dy-(y-y0)*dx;
                if (d*d*inv < 4*radius*radius*t*(1-t)) pixels[y*side+x] = color;
            }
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
}

struct Vegetation {
    Patch patches[blocks];
    Visible visible[blocks*(trees+shrubs+grasses)];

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
            const float sway = r.range(-1.3f,1.3f)*size;
            const float phase = turn*r.next(), tone = r.range(.69f,1.18f);
            Part* trunk = plant(p.z,p.x,7.5f*size,385);
            trunk->y -= .36f;
            trunk->width = (palm ? .21f : .32f)*size;
            trunk->height = height+.36f;
            trunk->dx = lean;
            trunk->dz = sway;
            trunk->light = tone;
            trunk->phase = phase;
            const int count = palm ? 10+int(4*r.next()) : 5+int(5*r.next());
            patch.group[patch.groups-1].count += count;
            for (int j = 0; j < count; ++j) {
                const float angle = phase+j*2.399963f+r.range(-.24f,.24f);
                const float age = float(j)/(count-1);
                const float layer = float(1+int(variants*r.next()));
                Part& part = patch.part[patch.parts++];
                part = {trunk->x+lean,trunk->y+trunk->height,p.z+sway,layer};
                part.light = tone*r.range(.79f,1.14f)*(1-.29f*age);
                part.phase = phase+age;
                if (palm) {
                    const float length = size*(1.4f+1.9f*std::sin(2.23f*age))*r.range(.85f,1.18f);
                    part.dx = length*std::cos(angle);
                    part.dz = length*std::sin(angle);
                    part.width = size*r.range(.51f,.86f);
                    part.height = size*(2.08f-4.2f*age);
                    part.bend = size*r.range(.52f,1.02f);
                } else {
                    const float radius = size*2.18f*std::sqrt(age);
                    part.x += radius*std::cos(angle);
                    part.z += radius*std::sin(angle);
                    part.y -= size*(.69f+1.91f*age);
                    part.layer += variants;
                    part.width = size*r.range(1.85f,3.01f);
                    part.height = part.width*r.range(1.25f,1.82f);
                }
            }
        }

        // Scatter offspring around independent parent points. Allow a drift
        // to cross a patch boundary instead of clipping it to a rectangle.
        for (bool grass : {false,true}) {
            Random r{mix(seed+unsigned(block)+(grass ? 82519u : 17347u))};
            const int count = grass ? 6 : 4;
            for (int i = 0; i < (grass ? grasses : shrubs)/count; ++i) {
                const float z = span*r.next();
                const float x = grass ? r.range(8.9f,18.5f) : r.range(11.1f,26.f);
                const float wet = cover(z,x);
                if (r.next() > .47f+.66f*wet) continue;
                const float scale = r.range(.64f,1.34f)*(.79f+.46f*wet);
                const int n = 2+int((count-1)*r.next());
                for (int j = 0; j < n; ++j) {
                    const float dz = r.range(-2.4f,2.4f), dx = r.range(-1.6f,1.6f);
                    const float size = scale*r.range(.59f,1.31f);
                    Part* tuft = plant(z+dz,x+dx,2.2f*size,grass ? 78.f : 155.f);
                    tuft->layer = float(1+(grass ? 2 : 1)*variants+int(variants*r.next()));
                    tuft->width = size*(grass ? .69f : 1.48f);
                    tuft->height = size*(grass ? r.range(.42f,.93f) : r.range(1.47f,2.86f));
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
        {"TEXCOORD",1,DXGI_FORMAT_R32G32B32A32_FLOAT,0,32,D3D11_INPUT_PER_INSTANCE_DATA,1}
    };
    check(device->CreateInputLayout(format,3,waves_plant,sizeof waves_plant,&plantLayout),
          L"Create plant instance layout");
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = blocks*maxParts*sizeof(Part);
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
    texture.ArraySize = 3*variants;
    texture.SampleDesc.Count = 1;
    texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    texture.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    Ptr<ID3D11Texture2D> masks;
    check(device->CreateTexture2D(&texture,nullptr,&masks),L"Create foliage masks");
    check(device->CreateShaderResourceView(masks.Get(),nullptr,&leaves),L"Create foliage view");
    masks->GetDesc(&texture);
    Mask mask;
    Random rng{17};
    for (UINT i = 0; i < texture.ArraySize; ++i) {
        std::fill(mask.pixels.begin(),mask.pixels.end(),0u);
        if (i < variants) mask.frond(rng);
        else if (i < 2*variants) mask.crown(rng);
        else mask.grass(rng);
        context->UpdateSubresource(masks.Get(),D3D11CalcSubresource(0,i,texture.MipLevels),
                                   nullptr,mask.pixels.data(),side*4,0);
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

void Coast::drawPlants(Vegetation& grove, uint32_t seed, float along, float eye,
                       float altitude, float yawSin, float yawCos, float aspect) {
    const int first = int(along/span)-5;
    int count = 0;
    for (int i = first; i < first+blocks; ++i) {
        Patch& patch = grove.patches[i&(blocks-1)];
        const int id = i&(loop-1);
        if (patch.id != id) grove.grow(patch,id,seed);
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
