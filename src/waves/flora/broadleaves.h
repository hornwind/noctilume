#pragma once
#include "mask.h"

namespace flora {
namespace broadleaf {

struct Axis {
    Point base, delta, normal;
    float bow;

    Axis(Point root, Point tip, float bend)
        : base(root), delta(tip-root),
          normal(flora::normal(delta)), bow(bend) {}

    Point at(float t, float offset = 0.f) const {
        return base+delta*t+normal*(offset+4.f*bow*std::max(0.f,t)*(1.f-t));
    }
};

inline void stalk(Mask& m, const Axis& axis, float foot, float end, float light) {
    Point last = axis.base;
    Point left = last+axis.normal*foot, right = last-axis.normal*foot;
    for (int i = 1; i <= 8; ++i) {
        const float t = float(i)/8.f;
        const float width = std::lerp(foot,end,t);
        const Point mid = axis.at(t);
        const Point nextLeft = mid+axis.normal*width, nextRight = mid-axis.normal*width;
        quad(m,left,last,mid,nextLeft,light);
        quad(m,right,last,mid,nextRight,light*.77f);
        last = mid;
        left = nextLeft;
        right = nextRight;
    }
}

inline Point mirror(Point p, float facing) {
    return {128.f+(p.x-128.f)*facing,p.y};
}

inline void paddle(Mask& m, Random& r, const Axis& axis, float reach, float light, int tears) {
    constexpr int steps = 24;
    for (float sign : {-1.f,1.f}) {
        const float width = reach*r.range(.82f,1.10f);
        const float face = light*(sign < 0.f ? .76f : 1.f);
        const int first = 8+int(4.f*r.next());
        const int second = 14+int(3.f*r.next());
        const int third = 19+int(3.f*r.next());
        const int count = sign < 0.f ? tears : std::max(0,tears-1);
        Point mid = axis.base, rim = mid;
        for (int i = 1; i <= steps; ++i) {
            const float t = float(i)/float(steps);
            const float profile = std::min(1.f,3.8f*t)*std::sqrt(4.f*t*(1.f-t));
            const bool torn = (count > 0 && i == first) || (count > 1 && i == second)
                           || (count > 2 && i == third);
            const float margin = torn ? r.range(.14f,.38f) : r.range(.96f,1.04f);
            const Point next = axis.at(t);
            const Point nextRim = axis.at(t,sign*width*profile*margin*(1.1f-.21f*t));
            const float gloss = 1.07f-.19f*t;
            quad(m,mid,rim,nextRim,next,face*gloss);
            if (torn) {
                const Point crease = mid+(rim-mid)*.68f;
                m.triangle(mid,crease,nextRim,face*gloss*.81f);
            }
            mid = next;
            rim = nextRim;
        }
    }
    stalk(m,axis,1.65f,0.f,light*1.16f);
}

inline void taroBlade(Mask& m, Random& r, const Axis& axis, float width, float light) {
    constexpr Point basal[] = {
        {0.f,-.035f},{.22f,-.21f},{.46f,-.34f},{.65f,-.36f},
        {.81f,-.28f},{.95f,-.15f},{1.f,0.f},
    };
    constexpr Point forward[] = {
        {1.f,0.f},{.97f,.11f},{.87f,.21f},{.87f,.30f},{.75f,.39f},
        {.62f,.49f},{.53f,.57f},{.43f,.64f},{.28f,.75f},{.15f,.84f},
        {.08f,.91f},{0.f,1.f},
    };
    for (float sign : {-1.f,1.f}) {
        const float scale = sign*width*r.range(.82f,1.12f);
        const float face = light*(sign < 0.f ? .69f : 1.f);
        const float lobeDepth = r.range(.87f,1.18f);
        Point rim = axis.at(basal[0].y*lobeDepth);
        for (int i = 1; i < 7; ++i) {
            const Point knot = basal[i];
            const Point next = axis.at(knot.y*lobeDepth,knot.x*scale);
            m.triangle(axis.base,rim,next,face*(.98f+.23f*knot.y));
            rim = next;
        }
        const Point lobeVein = axis.at(-.32f*lobeDepth,.63f*scale);
        m.leaf(axis.base.x,axis.base.y,lobeVein.x,lobeVein.y,1.4f,face*1.14f);

        Point mid = axis.base;
        for (int i = 1; i < 12; ++i) {
            const Point knot = forward[i];
            const Point next = axis.at(knot.y);
            const float ruffle = r.range(.95f,1.05f);
            const Point nextRim = axis.at(knot.y,knot.x*scale*ruffle);
            const float tone = face*r.range(.94f,1.05f);
            quad(m,mid,rim,nextRim,next,tone);
            mid = next;
            rim = nextRim;
        }
        for (int i : {2,4,6,8}) {
            const Point knot = forward[i];
            const Point root = axis.at(knot.y-.17f);
            const Point tip = axis.at(knot.y,knot.x*scale*.9f);
            m.leaf(root.x,root.y,tip.x,tip.y,1.2f,face*1.20f);
        }
    }
    stalk(m,axis,2.1f,0.f,std::min(.96f,light*1.18f));
}

inline void swissBlade(Mask& m, Random& r, const Axis& axis, float width,
                       float light, int lobes, int holes) {
    for (float sign : {-1.f,1.f}) {
        const float scale = sign*width*r.range(.86f,1.09f);
        const float sweep = r.range(.15f,.23f);
        const float face = light*(sign < 0.f ? .76f : 1.f);
        auto edge = [&](float t, float reach) {
            const float p = std::max(0.f,t);
            const float profile = std::pow(1.f-p,.84f)*(.95f+.55f*std::sin(turn*.5f*p));
            return axis.at(t+sweep*reach*(1.f-p)*std::min(1.f,3.f*p),scale*profile*reach);
        };

        float start = 0.f;
        for (int i = 0; i < lobes; ++i) {
            const bool shoulder = i == 0, terminal = i == lobes-1;
            const float end = terminal ? 1.f : (float(i)+1.f)/float(lobes)+r.range(-.035f,.035f);
            const float tone = face*r.range(.91f,1.07f);
            const float gap = r.range(.05f,.12f);
            auto at = [&](float along, float out) {
                return edge(std::lerp(start,end,along),out);
            };
            // Close the blade in a tapered drip tip beyond the last split.
            if (terminal) {
                Point a = axis.at(start), b = at(0,.32f);
                for (int j = 1; j <= 8; ++j) {
                    const float u = j/8.f;
                    const Point c = axis.at(std::lerp(start,end,u));
                    const Point d = at(u,.32f+.55f*std::sin(3.14f*std::sqrt(u)));
                    quad(m,a,b,d,c,tone);
                    a = c;
                    b = d;
                }
                break;
            }
            // The solid strip follows the rib. Lobes separate outside it.
            quad(m,axis.at(start),at(0.f,.32f),at(1.f,.32f),axis.at(end),tone);
            const Point contour[] = {
                at(0.f,.32f),
                shoulder ? edge(-.19f,.46f) : at(gap,.62f),
                shoulder ? edge(-.21f,.75f) : at(gap+.12f,.91f),
                shoulder ? edge(-.09f,.96f) : at(gap+.29f,1.f),
                at(.57f,1.f),
                at(.87f-gap*.7f,.94f),
                at(.95f,.58f),
                at(1.f,.32f),
            };
            if (i < holes) {
                const float opening = r.range(.59f,.88f);
                auto rim = [&](float along, float out) {
                    return at(.48f+(along-.48f)*opening,.53f+(out-.53f)*opening);
                };
                const Point window[] = {
                    rim(.38f,.37f),rim(.26f,.44f),rim(.25f,.56f),rim(.37f,.70f),
                    rim(.54f,.72f),rim(.67f,.60f),rim(.67f,.46f),rim(.59f,.37f),
                };
                for (int j = 0; j < 8; ++j) {
                    const int next = (j+1)%8;
                    quad(m,contour[j],contour[next],window[next],window[j],tone);
                }
            } else {
                const Point center = at(.50f,.49f);
                for (int j = 0; j < 8; ++j) {
                    m.triangle(center,contour[j],contour[(j+1)%8],tone);
                }
            }
            start = end;
        }
    }
    stalk(m,axis,1.8f,0.f,light*1.13f);
}

} // namespace broadleaf

inline void banana(Mask& m, Random& r) {
    using namespace broadleaf;
    const float facing = r.next() < .5f ? -1.f : 1.f;
    const Point root{r.range(124.f,131.f),8.f};
    const Point crown{128.f+facing*r.range(-5.f,9.f),r.range(122.f,136.f)};
    stalk(m,Axis{root,crown,3.f*facing},10.f,6.6f,.68f);
    const Point sheath = crown+Point{facing*6.f,-6.f};
    m.blade(sheath,root+Point{facing*8.f,10.f},3.5f,-2.f*facing,.52f);

    struct Paddle { Point neck, tip; float width, bow, light; int tears; };
    constexpr Paddle leaves[] = {
        {{-27.f,18.f},{16.f,198.f},19.f,-12.f,.57f,2},
        {{20.f,24.f},{217.f,213.f},21.f,10.f,.64f,1},
        {{-8.f,24.f},{114.f,241.f},16.5f,-10.f,.78f,0},
        {{-30.f,5.f},{11.f,120.f},21.f,-19.f,.69f,3},
        {{29.f,11.f},{243.f,112.f},23.f,19.f,.78f,3},
        {{10.f,6.f},{171.f,70.f},15.f,12.f,.66f,1},
        {{-13.f,12.f},{67.f,74.f},16.5f,-10.f,.62f,2},
    };
    const bool hangsLeft = r.next() < .53f;
    const bool extra = r.next() < .34f;
    for (int i = 0; i < 7; ++i) {
        if (!extra && ((i == 5 && hangsLeft) || (i == 6 && !hangsLeft))) continue;
        const Paddle& leaf = leaves[i];
        const Point neck = crown+Point{facing*(leaf.neck.x+r.range(-3.f,3.f)),leaf.neck.y+r.range(-5.f,5.f)};
        const Point tip = mirror(leaf.tip+Point{r.range(-3.f,3.f),r.range(-7.f,7.f)},facing);
        const float bow = facing*(leaf.bow+r.range(-3.5f,3.5f));
        const float width = leaf.width*r.range(.91f,1.13f);
        const float light = leaf.light*r.range(.92f,1.06f);
        const Point joint = crown+Point{0.f,-7.f+float(i%3)*3.f};
        stalk(m,Axis{joint,neck,bow*.23f},3.6f,2.2f,light*.89f);
        paddle(m,r,Axis{neck,tip,bow},width,light,leaf.tears);
    }
}

inline void elephantEar(Mask& m, Random& r) {
    using namespace broadleaf;
    const float facing = r.next() < .5f ? -1.f : 1.f;
    const float lean = r.range(-7.f,7.f);
    struct Leaf { Point join, tip; float width, light; };
    constexpr Leaf leaves[] = {
        {{145.f,157.f},{156.f,241.f},35.f,.61f},
        {{177.f,141.f},{231.f,203.f},32.f,.63f},
        {{82.f,143.f},{17.f,190.f},34.f,.72f},
        {{186.f,96.f},{236.f,119.f},25.f,.70f},
        {{116.f,108.f},{86.f,184.f},34.f,.81f},
        {{82.f,65.f},{40.f,88.f},18.f,.67f},
    };
    const bool lowLeaf = r.next() < .66f;
    const bool spread = r.next() < .57f;
    for (int i = 0; i < 6; ++i) {
        if ((i == 5 && !lowLeaf) || (i == 1 && !spread)) continue;
        const Leaf& leaf = leaves[i];
        const Point root = mirror({128.f+r.range(-7.f,7.f),8.f},facing);
        const Point join = mirror(leaf.join+Point{lean+r.range(-6.f,6.f),r.range(-11.f,10.f)},facing);
        const Point tip = mirror(leaf.tip+Point{r.range(-6.f,6.f),r.range(-8.f,7.f)},facing);
        const float bow = r.range(-6.5f,6.5f);
        const float width = leaf.width*r.range(.87f,1.07f);
        const float light = leaf.light*r.range(.91f,1.08f);
        stalk(m,Axis{root,join,-.13f*(join.x-root.x)},4.6f,2.9f,light*.95f);
        taroBlade(m,r,Axis{join,tip,bow*facing},width,light);
    }
}

inline void monstera(Mask& m, Random& r) {
    using namespace broadleaf;
    const float facing = r.next() < .5f ? -1.f : 1.f;
    const Point root = mirror({128.f+r.range(-6.f,6.f),8.f},facing);
    const Point node = mirror({122.f+r.range(-9.f,9.f),70.f},facing);
    const Point high = mirror({130.f+r.range(-7.f,7.f),114.f},facing);
    const Axis vine{root,node,8.f*facing};
    stalk(m,vine,5.6f,4.2f,.58f);
    stalk(m,Axis{node,high,-4.f*facing},4.2f,3.f,.57f);
    stalk(m,Axis{node,mirror({106.f,12.f},facing),-7.f*facing},2.4f,1.f,.44f);

    struct Leaf { Point join, tip; float width, light; int lobes, holes; };
    constexpr Leaf leaves[] = {
        {{164.f,88.f},{226.f,66.f},32.f,.58f,3,0},
        {{90.f,119.f},{21.f,190.f},45.f,.67f,5,2},
        {{154.f,152.f},{211.f,239.f},54.f,.80f,6,3},
        {{105.f,62.f},{58.f,64.f},18.f,.66f,1,0},
    };
    const bool juvenile = r.next() < .61f;
    const bool mature = r.next() < .65f;
    for (int i = 0; i < 4; ++i) {
        if (i == 3 && !juvenile) continue;
        const Leaf& leaf = leaves[i];
        const Point join = mirror(leaf.join+Point{r.range(-5.f,5.f),r.range(-7.f,7.f)},facing);
        const Point tip = mirror(leaf.tip+Point{r.range(-5.f,5.f),r.range(-6.f,6.f)},facing);
        const float width = leaf.width*r.range(.93f,1.06f);
        const float bow = r.range(-5.f,5.f)*facing;
        const float light = leaf.light*r.range(.94f,1.05f);
        const Point shoot = i == 2 ? high : i == 3 ? vine.at(.5f) : node;
        stalk(m,Axis{shoot,join,-.18f*(join.x-shoot.x)},3.7f,2.6f,light*.86f);
        swissBlade(m,r,Axis{join,tip,bow},width,light,leaf.lobes-(i == 2 && !mature ? 1 : 0),leaf.holes);
    }
}

} // namespace flora
