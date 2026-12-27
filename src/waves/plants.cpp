#include "renderer.h"
#include <waves_plant.h>
#include <waves_foliage.h>
#include <cmath>
#include <vector>

namespace {
struct Point {
    float x,y,z;
    Point operator+(Point b) const { return {x+b.x,y+b.y,z+b.z}; }
    Point operator*(float s) const { return {x*s,y*s,z*s}; }
};

Point radial(float angle) { return {std::cos(angle),0,std::sin(angle)}; }
constexpr Point up{0,1,0};
constexpr float turn = 6.2831853f;

struct Vertex {
    Point position;
    float light, flex, kind;
};

struct Mesh {
    std::vector<Vertex> vertices;
    uint32_t state = 17;

    float random() {
        state = state*1664525u+1013904223u;
        return (state>>8)*(1.f/16777216.f);
    }

    void triangle(Point a, Point b, Point c, float light, float flex, float kind) {
        vertices.push_back({a,light*.87f,flex,kind});
        vertices.push_back({b,light,flex,kind});
        vertices.push_back({c,light*1.12f,flex,kind});
    }

    void palm() {
        // A tapered trunk leans out, then turns back up toward the crown.
        auto trunk = [](float t) { return Point{1.46f*t*(2-t),6.8f*t-.32f,.36f*t*t}; };
        auto ring = [&](int row, int i) {
            const float t = row/12.f;
            return trunk(t) + radial(turn*i/7)*(.156f-.073f*t+.065f*std::exp(-t*14));
        };
        for (int j = 0; j < 12; ++j) {
            for (int i = 0; i < 7; ++i) {
                const float tone = .64f+.31f*std::cos(turn*i/7)+.13f*random();
                triangle(ring(j,i),ring(j,i+1),ring(j+1,i),tone,0,0);
                triangle(ring(j+1,i),ring(j,i+1),ring(j+1,i+1),tone,0,0);
            }
        }

        // Each arch has a central rib and two ranks of drooping leaflets.
        for (int i = 0; i < 15; ++i) {
            const Point axis = radial(i*2.39996f);
            const Point side{-axis.z,0,axis.x};
            const float age = i/14.f;
            const float span = 1.26f + 1.72f*std::sin(age*2.12f) + .43f*random();
            const float lift = 3.6f - 1.88f*age;
            const float fall = 1.3f + 2.03f*age + .41f*random();
            auto rib = [&](float t) {
                return trunk(1) + axis*(span*t) + up*(t*(lift-fall*t)) + side*(.22f*t*t);
            };
            const float tone = .59f+.38f*random()-.21f*age;
            for (int j = 0; j < 13; ++j) {
                const float t = j/13.f, next = (j+1)/13.f;
                const float width = .08f+.42f*std::sin(3.12f*std::sqrt(t));
                for (float sign : {-1.f,1.f}) {
                    const Point offset = side*(sign*width);
                    const Point tip = rib(next) + offset*(.85f+.35f*random())
                                    + axis*(.09f+.25f*width) + up*(-width*(.68f+.55f*random()));
                    const Point base = rib(t)+offset*.49f;
                    triangle(rib(t),rib(next),base,tone,1,1);
                    triangle(base,rib(next),rib(next)+offset*.49f,tone*.9f,1,1);
                    triangle(base,rib(next)+offset*.17f,tip,tone*(.72f+.42f*random()),1,1);
                }
            }
        }
    }

    void bush() {
        // Intersecting sprays form a low, irregular crown with a dense core.
        for (int i = 0; i < 12; ++i) {
            const Point axis = radial(i*2.39996f);
            const float radius = .22f+.65f*random();
            const Point center = axis*radius + up*(.79f-.62f*radius+.25f*random());
            for (int j = 0; j < 9; ++j) {
                const Point dir = radial(j*turn/9);
                const Point tip = center + dir*(.31f+.32f*random()) + up*(.34f*random());
                const Point flank = center + radial((j+.95f)*turn/9)*.39f;
                const float light = .39f+.55f*random();
                triangle(axis*radius+dir*.39f+up*(-.21f),flank,tip,light*.63f,.28f,2);
                triangle(flank,tip,center+up*.37f,light,.28f,2);
                triangle(center,tip,tip+up*(.07f+.12f*random())+dir*.06f,light,.28f,2);
            }
        }
    }

    void grass() {
        for (int i = 0; i < 11; ++i) {
            const Point root = radial(i*2.4f)*(.66f*random()) + up*(-.084f);
            for (int j = 0; j < 7; ++j) {
                const Point dir = radial(random()*turn);
                const Point side{-dir.z,0,dir.x};
                const Point tip = root + dir*(.11f+.23f*random()) + up*(.21f+.26f*random());
                triangle(root+side*.049f,root+side*(-.049f),tip,.48f+.65f*random(),.11f,3);
            }
        }
    }
};
}

void Coast::preparePlants() {
    check(device->CreateVertexShader(waves_plant,sizeof waves_plant,nullptr,&plant),L"Create plant shader");
    check(device->CreatePixelShader(waves_foliage,sizeof waves_foliage,nullptr,&foliage),L"Create foliage shader");
    const D3D11_INPUT_ELEMENT_DESC format[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    check(device->CreateInputLayout(format,2,waves_plant,sizeof waves_plant,&plantLayout),
          L"Create plant vertex layout");
    Mesh mesh;
    mesh.palm();
    palmCount = UINT(mesh.vertices.size());
    mesh.bush();
    bushCount = UINT(mesh.vertices.size())-palmCount;
    mesh.grass();
    grassCount = UINT(mesh.vertices.size())-palmCount-bushCount;
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = UINT(mesh.vertices.size()*sizeof(Vertex));
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{mesh.vertices.data()};
    check(device->CreateBuffer(&desc,&data,&plants),L"Create island vegetation");
}

void Coast::drawPlants() {
    const UINT stride = sizeof(Vertex), offset = 0;
    context->IASetInputLayout(plantLayout.Get());
    context->IASetVertexBuffers(0,1,plants.GetAddressOf(),&stride,&offset);
    context->VSSetShader(plant.Get(),nullptr,0);
    context->PSSetShader(foliage.Get(),nullptr,0);
    // Two candidates per cell. The vertex shader skips empty patches.
    context->DrawInstanced(palmCount,12,0,0);
    context->DrawInstanced(bushCount,32,palmCount,0);
    context->DrawInstanced(grassCount,64,palmCount+bushCount,0);
}
