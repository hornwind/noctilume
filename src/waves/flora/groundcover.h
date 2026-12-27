#pragma once
#include "mask.h"

namespace flora {
namespace groundcoverDetail {
constexpr float pi = turn*.5f;

inline void stem(Mask& m, const Curve& path, float thick, float thin, float light) {
    Point p = path.base, edge = normal(path.tangent(0))*thick;
    for (int i = 1; i <= 12; ++i) {
        const float t = i/12.f;
        const Point q = path.at(t);
        const Point next = normal(path.tangent(t))*(thick+(thin-thick)*t);
        quad(m,p-edge,p+edge,q+next,q-next,light);
        p = q;
        edge = next;
    }
}

inline void strap(Mask& m, const Curve& path, float width, float twist, float phase, float light) {
    Point mid = path.base, left = mid, right = mid, fold = mid, rib = mid;
    for (int i = 1; i <= 24; ++i) {
        const float t = i/24.f;
        const Point next = path.at(t), n = normal(path.tangent(t));
        // The middle stays broad, with a tucked base and an entire, rippled margin.
        const float breadth = i == 24 ? 0.f
            : width*std::pow(std::sin(pi*t),.62f)*(.66f+.56f*t);
        const float ripple = std::sin(7*pi*t+phase);
        const float roll = twist*std::sin(pi*t)+.09f*ripple;
        const Point a = next+n*(breadth*(1+roll));
        const Point b = next-n*(breadth*(1-roll));
        const Point shoulder = next+(a-next)*(.57f+.14f*ripple);
        const Point vein = next+n*(breadth*.075f);
        const float sheen = .06f*std::sin(4.5f*pi*t+phase);
        quad(m,right,mid,next,b,light*.76f);
        quad(m,mid,fold,shoulder,next,light+sheen);
        quad(m,fold,left,a,shoulder,light*(.88f+.10f*ripple));
        quad(m,mid,rib,vein,next,light*.60f);
        mid = next;
        left = a;
        right = b;
        fold = shoulder;
        rib = vein;
    }
}

inline void feather(Mask& m, const Curve& path, float spread, float light, Random& r) {
    stem(m,path,1.9f,.38f,light*.80f);
    const int pairs = 14+int(r.next()*4);
    for (int i = 0; i < pairs; ++i) {
        const float s = float(i)/float(pairs);
        const float profile = (.40f+.97f*std::sin(pi*s))*(1-.79f*s);
        for (float sign : {-1.f,1.f}) {
            const float t = .16f+.79f*s+sign*.010f+r.range(-.007f,.007f);
            const Point rib = path.at(t), n = normal(path.tangent(t));
            const Point forward{n.y,-n.x};
            const float reach = spread*profile*r.range(.83f,1.13f);
            const float tone = light*r.range(.83f,1.09f);
            const float width = reach*r.range(.16f,.21f);
            const Point base = rib - n*(sign*1.1f);
            const Point elbow = rib+n*(sign*reach*.48f)+forward*(reach*.10f);
            const Point apex = rib+n*(sign*reach)+forward*(reach*(.32f+.27f*s));
            const Point shoulder = elbow+(apex-elbow)*.75f;
            const Point a = elbow-forward*width, b = elbow+forward*width;
            const Point a1 = shoulder-forward*(width*.52f), b1 = shoulder+forward*(width*.42f);
            m.triangle(base,a,elbow,tone*.80f);
            quad(m,a,a1,shoulder,elbow,tone*.80f);
            m.triangle(a1,apex,shoulder,tone*.80f);
            m.triangle(base,elbow,b,tone);
            quad(m,elbow,shoulder,b1,b,tone);
            m.triangle(shoulder,apex,b1,tone);
        }
    }
    m.blade(path.at(.90f),path.tip,2.1f,.4f,light);
}

inline void dissectedLeaf(Mask& m, Point base, Point tip, float width, float bow,
                         float light, Random& r) {
    const Point axis = tip-base, across = normal(axis);
    const float litSide = r.next() < .5f ? -1.f : 1.f;
    const int lobes = 4+int(r.next()*2);
    const auto middle = [&](float t) {
        return base+axis*t+across*(4*t*(1-t)*bow);
    };
    const auto notch = [&](float t) {
        return width*.43f*std::sin(pi*t)*(.95f-.22f*t);
    };

    for (float sign : {-1.f,1.f}) {
        const float face = light*(sign == litSide ? 1.f : .76f);
        const Point out = across*sign;
        for (int i = 0; i < lobes; ++i) {
            const float t = .87f*float(i)/float(lobes);
            const float step = .87f/float(lobes), end = t+step;
            const float profile = (1.11f-.52f*t)*(.81f+.25f*std::sin(pi*t));
            const float reach = width*profile*r.range(.86f,1.12f);
            const float spread = r.range(.88f,1.12f);
            const Point start = middle(t), finish = middle(end), root = middle(t+.47f*step);
            const Point cleft = start+out*notch(t), nextCleft = finish+out*notch(end);
            const Point shoulder = middle(t+.22f*step)+out*(reach*.78f);
            const Point outer = middle(t+step*(.57f+.14f*t)*spread)+out*reach;
            const Point corner = middle(t+.88f*step)+out*(reach*.91f);
            const Point inner = middle(t+.97f*step)+out*(reach*.58f);
            m.triangle(root,start,cleft,face*.83f);
            m.triangle(root,cleft,shoulder,face);
            m.triangle(root,shoulder,outer,face*.86f);
            m.triangle(root,outer,corner,face*1.06f);
            m.triangle(root,corner,inner,face*1.02f);
            m.triangle(root,inner,nextCleft,face);
            m.triangle(root,nextCleft,finish,face*.91f);
            const Point vein = root+(outer-root)*.86f;
            m.leaf(root.x,root.y,vein.x,vein.y,.87f,face*1.10f);
        }
    }
    m.blade(middle(.77f),tip,width*.22f,bow*.10f,light*.97f);
    const Curve midrib{base,base+axis*(1.f/3.f)+across*(bow*(4.f/3.f)),
                       base+axis*(2.f/3.f)+across*(bow*(4.f/3.f)),tip};
    stem(m,midrib,1.55f,.15f,light*1.12f);
}

inline void kidneyLeaf(Mask& m, Point root, Point center, float height, float aspect,
                       float tilt, float arch, float light) {
    // Work in displayed proportions so the broad groundcover billboard leaves
    // an individual blade round. The petiole meets the blade below its centre.
    const float cs = std::cos(tilt), sn = std::sin(tilt);
    const auto project = [&](float x, float y) {
        return center+Point{(cs*x-sn*y)/3.60f,sn*x+cs*y};
    };
    const auto rim = [&](float a) {
        const float c = std::cos(a), s = std::sin(a);
        const float notch = std::pow(std::max(0.f,c),22.f)*.54f;
        const float scallop = 1+.040f*std::cos(11*a)-notch;
        const float shoulder = 1+.10f*std::max(0.f,c);
        return project(height*aspect*s*scallop*shoulder,-height*c*scallop);
    };
    const Point hub = project(0,-height*.30f);
    const float rise = hub.y-root.y;
    stem(m,{root,{root.x+arch,root.y+.28f*rise},
                 {hub.x-arch*.36f,hub.y-.31f*rise},hub},1.20f,.75f,light*.71f);
    Point edge = rim(0);
    for (int i = 1; i <= 44; ++i) {
        const float a = turn*float(i)/44.f;
        const Point next = rim(a);
        const float panel = .90f+.11f*std::sin(a-.13f)-.07f*std::cos(5*a);
        m.triangle(hub,edge,next,light*panel);
        edge = next;
    }
    for (int i = 0; i < 5; ++i) {
        const Point end = hub+(rim(1.05f+1.04f*float(i))-hub)*.83f;
        m.leaf(hub.x,hub.y,end.x,end.y,.66f,light*1.11f);
    }
}
} // namespace groundcoverDetail

inline void birdsNest(Mask& m, Random& r) {
    struct Leaf {
        Point first, second, tip;
        float width, light;
    };
    const Leaf leaves[] = {
        {{-8,83},{-43,154},{-37,228},17,.60f},
        {{ 5,91},{ 41,185},{ 87,181},21,.57f},
        {{ 2,83},{ 14,169},{ 43,219},18,.64f},
        {{-8,72},{-74,166},{-102,132},23,.68f},
        {{ 8,72},{ 77,158},{ 102,117},24,.69f},
        {{-6,64},{-39,166},{-76,187},19,.74f},
        {{-7,83},{ 21,170},{  4,228},19,.78f},
        {{ 4,61},{ 41,140},{ 63,158},21,.76f},
        {{-21,35},{-51,112},{-79,93},24,.78f},
        {{ 9,40},{ 49,123},{ 52,94},20,.84f}
    };
    const float shift = r.range(-3,3);
    const float lift = r.range(-.025f,.022f);
    const float lean = r.range(-13,13);
    const int young = int(r.next()*3);
    for (int i = 0; i < 10; ++i) {
        if (i == young) continue;
        const Leaf& p = leaves[i];
        const Point base{128+shift+r.range(-4,4),8+r.range(-2,3)};
        const float reach = r.range(.965f,1.02f);
        const auto place = [&](Point v) {
            const float sway = lean*(1-std::abs(v.x)/130.f)*v.y/230.f;
            return base+Point{v.x*reach+sway,v.y*(1+lift)};
        };
        const Point first = place(p.first);
        const Point second = place(p.second+Point{r.range(-7,7),r.range(-7,7)});
        const Point tip = place(p.tip+Point{r.range(-4,4),r.range(-5,5)});
        const float width = p.width*r.range(.84f,1.10f);
        const float twist = r.range(-.33f,.34f);
        const float phase = turn*r.next(), tone = p.light*r.range(.91f,1.08f);
        groundcoverDetail::strap(m,Curve{base,first,second,tip},width,twist,phase,tone);
    }
}

inline void swordFern(Mask& m, Random& r) {
    struct Frond {
        Point first, second, tip;
        float width, light;
    };
    const Frond fronds[] = {
        {{-53,104},{-80,172},{-104,102},27,.64f},
        {{ 41,114},{ 96,169},{ 104, 93},28,.64f},
        {{-11, 92},{-82,192},{ -59,198},29,.71f},
        {{  4,113},{ 74,235},{  54,201},29,.73f},
        {{  2, 91},{-28,187},{  -8,226},25,.76f},
        {{-16, 94},{-62,155},{ -79,121},25,.76f},
        {{ 23, 80},{ 62,152},{  86,133},25,.82f},
        {{ 12, 72},{ 36,121},{  51, 77},22,.83f},
        {{ -7, 45},{-39,115},{ -49, 88},21,.79f}
    };
    const float lean = r.range(-14,14);
    const float lift = r.range(-.028f,.037f);
    const int omitted = 5+int(r.next()*4);
    for (int i = 0; i < 9; ++i) {
        if (i == omitted) continue;
        const Frond& p = fronds[i];
        const Point base{128+r.range(-5,5),8+r.range(-2,3)};
        const float reach = r.range(.93f,1.03f);
        const auto place = [&](Point v) {
            const float sway = lean*(1-std::abs(v.x)/130.f)*v.y/236.f;
            return base+Point{v.x*reach+sway,v.y*(1+lift)};
        };
        const Point first = place(p.first);
        const Point second = place(p.second+Point{r.range(-6,6),r.range(-8,8)});
        Point tip = place(p.tip+Point{r.range(-4,4),r.range(-6,6)});
        if (i == 4) tip.y = std::clamp(tip.y,225.f,247.f);
        const float width = p.width*r.range(.86f,1.10f);
        const float light = p.light*r.range(.91f,1.05f);
        groundcoverDetail::feather(m,{base,first,second,tip},width,light,r);
    }
}

inline void xanadu(Mask& m, Random& r) {
    struct Leaf {
        Point base, tip;
        float width, sweep, light;
    };
    const Leaf leaves[] = {
        {{109,129},{ 80,217},23,-6,.62f},
        {{140,126},{185,216},25, 8,.66f},
        {{129,157},{112,236},19,-9,.72f},
        {{ 91,123},{ 20,150},24,-7,.69f},
        {{166,124},{234,151},24, 8,.70f},
        {{132,126},{143,222},28, 8,.79f},
        {{ 95, 98},{ 23, 79},29,-12,.80f},
        {{158, 95},{232, 72},28, 12,.83f},
        {{121, 71},{ 90,160},32,-7,.81f},
        {{141, 54},{190,120},27, 8,.86f}
    };
    const float lean = r.range(-12,12);
    const int skipped = int(r.next()*2);
    const bool young = r.next() < .62f;
    for (int i = 0; i < 10; ++i) {
        if (i == skipped || (i == 5 && !young)) continue;
        const Leaf& p = leaves[i];
        const Point root{128+r.range(-7,7),8+r.range(-2,3)};
        const Point attach = p.base+Point{lean*.6f+r.range(-7,7),r.range(-9,9)};
        const Point end{std::clamp(p.tip.x+lean+r.range(-8,8),14.f,242.f),
                        p.tip.y+r.range(-7,7)};
        const float girth = p.width*r.range(.90f,1.10f);
        const float bow = p.sweep*r.range(.79f,1.22f);
        const float light = p.light*r.range(.90f,1.03f);
        const Point run = attach-root;
        const Point elbow = root+Point{run.x*.17f-bow,run.y*.52f};
        const Point neck = attach-Point{run.x*.42f+bow,run.y*.13f};
        groundcoverDetail::stem(m,{root,elbow,neck,attach},3.15f,1.65f,light*.72f);
        groundcoverDetail::dissectedLeaf(m,attach,end,girth,bow,light,r);
    }
}

inline void pennywort(Mask& m, Random& r) {
    struct Shoot {
        float x, lean, height, radius, side, lower;
    };
    const Shoot shoots[] = {
        { 21,  1,124,27, 16, 74}, { 49,-3,180,28, 16,112},
        { 82, -5,153,33,  8, 84}, {114, 3,200,34,-13,133},
        {151, -3,167,29, 13, 95}, {186, 8,189,33, -9,124},
        {224,  2,127,28,-12, 78}
    };
    Point roots[7];
    for (int i = 0; i < 7; ++i) {
        const Shoot& p = shoots[i];
        const Point root{p.x+r.range(-3,3),9+r.range(-2,3)};
        roots[i] = root;
        if (i == 0) continue;
        const Point prev = roots[i-1];
        const float bow = r.range(.9f,4.2f);
        groundcoverDetail::stem(m,{prev,prev+Point{9,bow},root-Point{9,bow*.64f},root},
                                1.1f,.94f,.49f);
    }
    const float tuft = r.range(-17,17);
    const int clear = 1+int(r.next()*5);
    for (bool front : {false,true}) {
        for (int i = 0; i < 7; ++i) {
            if (front && (i == clear || r.next() < .12f)) continue;
            const Shoot& p = shoots[i];
            const Point root = roots[i];
            const float x = std::clamp(root.x+(front ? p.side : p.lean)+r.range(-5,5),20.f,236.f);
            const float height = front ? p.lower+r.range(-13,14)
                : p.height+tuft*((p.x-113)/113.f)+r.range(-14,12);
            const float radius = p.radius*r.range(.86f,1.06f)*(front ? .73f : 1.f);
            const float tilt = r.range(-.68f,.70f);
            const float aspect = r.range(1.04f,1.37f);
            const float top = radius*std::hypot(aspect*std::sin(tilt),std::cos(tilt));
            const float y = std::min(height,249.f-1.05f*top);
            const float arch = r.range(-9,8);
            const float light = front ? r.range(.69f,.92f) : r.range(.56f,.79f);
            groundcoverDetail::kidneyLeaf(m,root,{x,y},radius,aspect,tilt,arch,light);
        }
    }
}
} // namespace flora
