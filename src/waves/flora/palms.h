#pragma once
#include "mask.h"

namespace flora {
namespace palmDetail {

inline void fold(Mask& m, Point a, Point b, Point nearEdge, Point farEdge,
                 float light) {
    m.triangle(a,nearEdge,b,light);
    m.triangle(nearEdge,farEdge,b,light);
}

inline void stem(Mask& m, Point base, Point top, float heel, float tip,
                 float bend, float light) {
    const Point axis = top-base;
    const Point curve = normal(axis)*bend;
    Point previous = base;
    Point edge = normal(axis+curve*4.f)*heel;
    for (int i = 1; i <= 8; ++i) {
        const float t = float(i)/8.f;
        const Point next = base+axis*t+curve*(4.f*t*(1.f-t));
        const Point width = normal(axis+curve*(4.f-8.f*t))*std::lerp(heel,tip,t);
        fold(m,previous,next,previous+edge,next+width,light*.74f);
        fold(m,previous,next,previous-edge,next-width,light);
        previous = next;
        edge = width;
    }
}

inline void sword(Mask& m, Point base, Point tip, Point first, Point last,
                  float width, float light, float shade) {
    const Curve path{base,first,last,tip};
    Point center = base, left = base, right = base;
    for (int i = 1; i <= 18; ++i) {
        const float t = float(i)/18.f, u = 1.f-t;
        const Point next = path.at(t), tangent = path.tangent(t);
        const float taper = std::min(1.f,t*5.2f)*std::pow(u,.66f);
        const float tooth = i%2 == 0 ? 1.f : .88f;
        const Point edge = normal(tangent)*(width*taper);
        const Point nextLeft = next+edge*tooth;
        const Point nextRight = next-edge*(1.72f-tooth);
        fold(m,center,next,left,nextLeft,light);
        fold(m,center,next,right,nextRight,light*shade);
        center = next;
        left = nextLeft;
        right = nextRight;
    }
}

inline void fan(Mask& m, Random& r, Point hub, Point scale, float tilt,
                float halfAngle, float light) {
    const Point forward{std::sin(tilt),std::cos(tilt)};
    const Point sideways{forward.y,-forward.x};
    const int pleats = 12+int(r.next()*6.f);
    const float step = 2.f*halfAngle/float(pleats);
    auto edge = [&](float angle, float length) {
        return hub+(forward*(scale.y*std::cos(angle))+sideways*(scale.x*std::sin(angle)))
                  *length;
    };

    Point valley = edge(-halfAngle,.70f);
    for (int i = 0; i < pleats; ++i) {
        const float angle = -halfAngle+float(i)*step;
        const float fullness = .77f+.23f*std::sin(3.141593f*(float(i)+.5f)/float(pleats));
        const float length = fullness*r.range(.97f,1.05f);
        const float split = r.next();
        const float depth = i+1 == pleats ? .70f : split < .25f ? .79f : .91f;
        const Point nextValley = edge(angle+step,fullness*depth);
        const Point firstShoulder = edge(angle+.23f*step,length*.98f);
        const Point ridge = edge(angle+.53f*step,length);
        const Point lastShoulder = edge(angle+.81f*step,length*.98f);
        const float tone = light*r.range(.91f,1.06f);
        m.triangle(hub,valley,firstShoulder,tone*.73f);
        m.triangle(hub,firstShoulder,ridge,tone*.79f);
        m.triangle(hub,ridge,lastShoulder,tone);
        m.triangle(hub,lastShoulder,nextValley,tone*.93f);
        valley = nextValley;
    }
}

inline void tailLeaf(Mask& m, Point base, Point tip, float width,
                     float skew, float light) {
    const Point axis = tip-base;
    const Point lateral = normal(axis)*width;
    auto edge = [&](float length, float across) {
        return base+axis*length+lateral*across;
    };

    // The wedge broadens toward a torn, unequal pair of lobes.
    const Point lowerShoulder = edge(.68f,-.79f);
    const Point lowerLobe = edge(1.f-skew,-.91f);
    const Point lowerNotch = edge(.83f,-.51f);
    const Point tooth = edge(.95f,-.33f);
    const Point fork = edge(.73f,-.08f);
    const Point innerLobe = edge(.95f,.25f);
    const Point upperNotch = edge(.87f,.49f);
    const Point upperLobe = edge(.96f+skew,.87f);
    const Point upperShoulder = edge(.65f,.73f);
    m.triangle(base,lowerShoulder,lowerLobe,light*.76f);
    m.triangle(base,lowerLobe,lowerNotch,light*.80f);
    m.triangle(base,lowerNotch,tooth,light*.80f);
    m.triangle(base,tooth,fork,light*.83f);
    m.triangle(base,fork,innerLobe,light);
    m.triangle(base,innerLobe,upperNotch,light);
    m.triangle(base,upperNotch,upperLobe,light*.95f);
    m.triangle(base,upperLobe,upperShoulder,light*.92f);
}

inline void compoundFrond(Mask& m, Random& r, Point crown, Point reach,
                          float rise, float spread, float light) {
    auto rachis = [&](float t) {
        return crown+reach*t+Point{0.f,4.f*rise*t*(1.f-t)};
    };
    Point previous = crown;
    for (int i = 1; i <= 8; ++i) {
        const float t = float(i)*.116f;
        const Point next = rachis(t);
        const Point edge = normal(next-previous)*(1.55f-t);
        fold(m,previous,next,previous+edge,next+edge,light*.82f);
        fold(m,previous,next,previous-edge,next-edge,light*.89f);
        previous = next;
    }

    const int pairs = 3+int(r.next()*2.f);
    for (int j = 0; j < pairs; ++j) {
        for (float wing : {-1.f,1.f}) {
            const float t = .19f+float(j)*(.59f/float(pairs-1))
                          +wing*r.range(.012f,.056f);
            const Point joint = rachis(t);
            const Point forward = reach+Point{0.f,4.f*rise*(1.f-2.f*t)};
            const Point along = forward*(1.f/std::hypot(forward.x,forward.y));
            const Point across{-along.y,along.x};
            const float size = spread*(1.f-.7f*t)*r.range(.84f,1.18f);
            const float room = std::min({joint.x-6.f,249.f-joint.x,249.f-joint.y});
            const float length = std::min(size,.53f*room);
            const Point branch = (along*.52f+across*(wing*.85f))*length;
            stem(m,joint,joint+branch,1.25f,.85f,wing*1.1f,light*.85f);

            const float drop = r.range(.4f,.82f);
            const float lobe = r.range(-.14f,.15f);
            const float tone = light*r.range(.88f,1.12f);
            const Point first = joint+branch*.33f;
            const Point second = joint+branch*.69f;
            const Point distal = joint+branch*.91f;
            tailLeaf(m,first,first+along*(length*.55f)+across*(wing*length*.33f),
                     length*.29f,lobe,tone*.88f);
            tailLeaf(m,second,second+along*(length*.61f)+across*(wing*length*.04f),
                     length*.32f,-lobe,tone);
            tailLeaf(m,distal,distal+along*(length*drop*.38f)+across*(wing*length*.55f),
                     length*.27f,lobe,tone*.95f);
        }
    }

    const float skew = r.range(-.10f,.13f);
    tailLeaf(m,rachis(.89f),rachis(1.f),spread*.11f,skew,light);
}

} // namespace palmDetail

inline void pineapple(Mask& m, Random& r) {
    const float crown = r.range(122.f,134.f);
    const float tilt = r.range(-24.f,24.f);
    const float habit = r.range(.86f,1.02f);
    m.blade({crown,7.f},{crown+tilt*.23f,64.f},13.f,0.f,.44f);

    // Upper, reclining, and intermediate ranks emerge from the same tight rosette.
    constexpr float reach[] = {68.f,110.f,98.f};
    constexpr float height[] = {239.f,112.f,181.f};
    constexpr float drop[] = {70.f,53.f,65.f};
    constexpr float curve[] = {-13.f,57.f,28.f};
    constexpr float tone[] = {.55f,.47f,.67f};
    for (int rank = 0; rank < 3; ++rank) {
        const int leaves = 8+int(r.next()*4.f);
        for (int i = 0; i < leaves; ++i) {
            const float uneven = r.range(-.07f,.07f);
            const float slot = 2.f*float(i)/float(leaves-1)-1.f;
            const float yaw = std::clamp(slot+uneven,-1.f,1.f);
            const float x = crown+habit*reach[rank]*yaw+tilt*(rank == 0 ? .8f : .15f);
            const bool spear = rank == 0 && i == leaves/2;
            const float jitter = r.range(-10.f,7.f);
            const float y = height[rank]-(spear ? 0.f : drop[rank]*std::abs(yaw))+jitter;
            const Point tip{x,y};
            const float rootJitter = r.range(-5.f,5.f);
            const float rootHeight = r.range(11.f,22.f);
            const Point base{crown+8.f*slot+rootJitter,rootHeight};
            const float dx = tip.x-base.x;
            const float launch = r.range(49.f,87.f);
            const float hook = curve[rank]+r.range(-15.f,12.f);
            const Point first = base+Point{.10f*dx+tilt*.31f,launch};
            const Point last = tip+Point{-.24f*dx+uneven*80.f,hook};
            const float width = r.range(7.f,13.f);
            const float light = tone[rank]*r.range(.89f,1.23f);
            const float shade = r.range(.68f,.84f);
            palmDetail::sword(m,base,tip,first,last,width,light,shade);
        }
    }

    const int leaves = 4+int(r.next()*3.f);
    for (int i = 0; i < leaves; ++i) {
        const float slot = 2.f*float(i)/float(leaves-1)-1.f;
        const float yaw = slot+r.range(-.12f,.12f);
        const float droop = r.range(27.f,42.f);
        const float tipHeight = r.range(87.f,118.f);
        const Point base{crown+slot*8.f,10.f};
        const Point tip{crown+65.f*yaw+tilt*.75f,tipHeight-std::abs(yaw)*droop};
        const Point first = base+Point{5.f*yaw+tilt*.27f,59.f};
        const Point last = tip+Point{-20.f*yaw,19.f};
        const float width = r.range(9.f,14.f);
        const float light = r.range(.62f,.85f);
        palmDetail::sword(m,base,tip,first,last,width,light,.72f);
    }
}

inline void fanPalm(Mask& m, Random& r) {
    const float hand = r.next() < .5f ? -1.f : 1.f;
    const float lean = hand*r.range(-5.f,11.f);
    const float trunkHeight = r.range(94.f,118.f);
    const float trunkWidth = r.range(4.5f,6.6f);
    const Point crown{128.f+lean,trunkHeight};
    palmDetail::stem(m,{128.f,8.f},crown,trunkWidth,trunkWidth*.65f,lean*.21f,.54f);

    struct Fan {
        Point hub, scale;
        float tilt, halfAngle, light;
    };
    constexpr Fan leaves[] = {
        {{-60.f,119.f},{40.f,31.f},-1.36f,2.01f,.55f},
        {{ 63.f,123.f},{39.f,25.f}, 1.28f,1.90f,.58f},
        {{ 14.f,175.f},{57.f,61.f},  .14f,2.33f,.65f},
        {{-49.f,162.f},{48.f,50.f}, -.50f,2.29f,.71f},
        {{ 48.f,153.f},{51.f,48.f},  .76f,2.25f,.74f},
        {{ -5.f,126.f},{44.f,47.f},-1.71f,2.25f,.79f},
    };

    Fan crownLeaves[6];
    const float lift = r.range(-.09f,.11f);
    for (int i = 0; i < 6; ++i) {
        const Fan& leaf = leaves[i];
        const float x = r.range(-5.f,6.f);
        const float y = r.range(-6.f,6.f);
        const float scale = r.range(.88f,1.05f);
        const float roll = r.range(-.14f,.17f);
        const float breadth = r.range(.90f,1.06f);
        const float cut = r.range(-.12f,.14f);
        const float light = leaf.light*r.range(.95f,1.04f);
        const Point hub{128.f+lean*.52f+hand*(leaf.hub.x+x),leaf.hub.y+y};
        const Point size{leaf.scale.x*scale*breadth,leaf.scale.y*scale};
        crownLeaves[i] = {hub,size,hand*(leaf.tilt+roll+lift),leaf.halfAngle+cut,light};
        palmDetail::stem(m,crown-Point{0.f,float(i%3)*1.8f},hub,
                          2.45f,1.3f,hand*(3.5f-x),light*.91f);
    }
    for (const Fan& leaf : crownLeaves) {
        palmDetail::fan(m,r,leaf.hub,leaf.scale,leaf.tilt,leaf.halfAngle,leaf.light);
    }
}

inline void fishtail(Mask& m, Random& r) {
    const float hand = r.next() < .5f ? -1.f : 1.f;
    const float lean = r.range(-8.f,8.f);
    const float crownY = r.range(155.f,165.f);
    const float dominant = r.range(.91f,1.04f);
    const float frontSpread = r.range(.85f,1.08f);
    const Point main{128.f+hand*lean,crownY};
    const Point rear{128.f+hand*(lean-33.f),r.range(113.f,133.f)};
    const Point front{128.f+hand*(lean+36.f),r.range(98.f,120.f)};

    palmDetail::stem(m,{128.f-hand*10.f,8.f},rear,5.f,3.2f,hand*-3.f,.47f);
    palmDetail::stem(m,{128.f+hand*13.f,7.f},front,5.3f,3.4f,hand*4.f,.55f);
    palmDetail::stem(m,{128.f,8.f},main,6.4f,4.1f,hand*lean*.26f,.58f);

    auto frond = [&](Point crown, float x, float y, float rise, float spread, float light) {
        const float variation = r.range(.90f,1.10f);
        palmDetail::compoundFrond(m,r,crown,{hand*x,y},rise*variation,spread*variation,light);
    };

    frond(rear,-69.f*dominant, 9.f,32.f,28.f,.51f);
    frond(rear, 27.f,32.f,28.f,26.f,.57f);
    frond(main,-98.f*dominant,-19.f,38.f,37.f,.56f);
    frond(main, 82.f,28.f,15.f,32.f,.59f);
    frond(front,62.f*frontSpread,-10.f,30.f,28.f,.64f);
    frond(main,-16.f,241.f-main.y,9.f,31.f,.71f);
    frond(main, 92.f*frontSpread,-33.f,42.f,38.f,.69f);
    frond(front,-27.f,31.f,22.f,27.f,.65f);
    frond(main,-55.f*dominant,-46.f,26.f,33.f,.77f);
}

} // namespace flora
