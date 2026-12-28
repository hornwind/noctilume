struct Wisp {
    float4 location; // World x, height, eye-relative z, emitted power.
    float4 tint;     // Linear RGB and animation phase.
};

cbuffer Flight : register(b0) {
    float aspect, altitude, pitchSin, pitchCos;
    float eyeX, yawSin, yawCos, daylight;
    float coastZ, tileZ, seedX, seedY;
    float rustle, flutter, skyGlow, band;
    float2 rippleTravel;
    float cloudDrift, curtain;
    float columns, rows, rowOffset, previousOffset;
    float4 oceanClock;
    float4 air;
    float frameBlend, gridStart, pixelAngle;
    Wisp wisps[12];
    uint4 lightStrips[6];
    float4 artifact; // World x, eye-relative z, light radius and intensity.
    float4 burial;   // Grip axis, mound weight and exposed grip weight.
};
cbuffer Step : register(b1) {
    float4 stepClock;
    float4 stepAir;
    int stepRow, shiftRows, initialize, unused;
};
Texture2D<float4> sea : register(t0);
Texture1D<float4> coastline : register(t1);
Texture2D<float4> surfField : register(t2);
Texture2D<float4> previousSurf : register(t3);
Texture2D<float2> sediment : register(t5);
RWTexture2D<float4> nextSurf : register(u0);
SamplerState wrapLinear : register(s0);

static const float lens = .54;
static const float sun = -.94;
static const float2 seed = float2(seedX,seedY);

float2 world(float2 p) {
    return float2(yawCos*p.x + yawSin*p.y, yawCos*p.y - yawSin*p.x);
}

float bell(float x) { return exp2(-x*x); }

// Velocity in world x,z (m/s). The two noise channels share a 16 m
// envelope. Smaller eddies turn the flow inside each passing gust.
float2 windAt(float2 p, float4 state) {
    float2 noise = sea.SampleLevel(wrapLinear,p/256+state.zw,2).ag-.5;
    return state.xy + float2(3.8*noise.x,3.2*(noise.y-.55*noise.x));
}

float3 horizon(float u) {
    float gold = bell((u-sun)*1.48);
    return lerp(float3(.038,.065,.114),float3(.54,.278,.175)
        + float3(.55,.53,.18)*gold,daylight);
}

struct Sky {
    float4 position : SV_Position;
    float2 ray : TEXCOORD;
};

Sky skyMain(uint id : SV_VertexID) {
    // Cover the sky and a small strip behind the far end of the grid.
    float base = pitchSin/(pitchCos*lens) - .09;
    float2 ndc = float2(id == 1 ? 3 : -1,id == 2 ? 2-base : base);
    Sky o;
    o.position = float4(ndc,0,1);
    o.ray = ndc*float2(aspect,1)*lens;
    return o;
}

// Mip-filter the one-dimensional ray bundles as the folds narrow.
float strand(float x, float row) {
    return sea.Sample(wrapLinear,float2(x,row+.5)/512).r;
}

float3 sheetLight(float x, float elevation, float layer) {
    float time = curtain*6.2831853;
    float phase = lerp(time,-time,layer) + layer*3.7 + seedY*6;
    float wave = 4.7*x + 3*phase + .63*sin(3*x-band);
    float fold = 14*x - 2*phase + 1.57*sin(wave) + .48*sin(6*x-skyGlow);
    float front = 4*x - 2*skyGlow + phase + .6*sin(3.1*x+band);
    float patch = .5+.5*cos(front);
    float base = .056 + .052*layer + .024*cos(wave) + .013*cos(fold)
               + .006*sin(2*fold+phase) + .015*x*sin(band);
    float h = (elevation-base)/(.15+.114*patch+.041*sin(wave));
    float ray = 37*x + .83*sin(wave) + .42*sin(fold) + 83*layer;
    float flow = 1.35*sin(2*skyGlow+2.3*x+phase) + .48*sin(3*skyGlow-3.1*x);
    float broad = strand(.46*ray+.18*flow,5);
    float narrow = strand(2.5*ray+flow,17);
    float fine = strand(8.1*ray+1.7*flow+.65*narrow,41);
    float rays = .13+.63*narrow+.84*fine*fine;
    float height = max(0,h)/(.47+.29*broad+.14*narrow+.10*patch);
    float veil = smoothstep(-.074,.039,h)*exp2(-4.4*height)*(1-smoothstep(.58,1,height));
    float3 green = lerp(float3(.11,.88,.34),float3(.04,.81,.76),.5+.5*sin(wave+band));
    float3 high = float3(.48,.21,.76);
    float3 light = lerp(green,high,smoothstep(.24,.84,height))*veil*rays*(.29+.83*broad);
    light += high*bell((h-.43)*4.3)*.041 + float3(.77,.15,.46)*bell(h*25)*.069;
    return light*(.33+.67*patch)*bell((x+.41-.36*layer)*1.24);
}

float3 polarLight(float2 ray) {
    // Both curtains share a single projected magnetic direction. Only the
    // base and the height vary across folds, never the slope of a beam.
    float elevation = ray.y-pitchSin/pitchCos;
    float x = ray.x + yawSin - .085*sin(band)*elevation;
    return .82*sheetLight(x,elevation,0) + .53*sheetLight(x,elevation,1);
}

float4 atmosphereMain(Sky input) : SV_Target {
    float2 ground = world(float2(input.ray.x,pitchCos + input.ray.y*pitchSin));
    float2 p = float2(ground.x,input.ray.y*pitchCos - pitchSin)/max(.2,ground.y);
    float h = max(0,p.y);
    float2 q = float2(.22*p.x,.84*sqrt(h+.026)) + seed;
    float4 low = sea.Sample(wrapLinear,q + float2(cloudDrift,0));
    float4 high = sea.Sample(wrapLinear,q*float2(2.4,4.7) + float2(cloudDrift*2,0));
    float density = .68*low.g + .32*high.g;
    float clouds = smoothstep(.42,.69,density)*smoothstep(.004,.07,h);
    float glow = bell((p.x-sun)*3.25)*bell((h-.035)*10);
    float3 skyColor = lerp(horizon(p.x),lerp(float3(.009,.013,.043),
        float3(.122,.105,.224),daylight),1-exp2(-h*7.7));
    skyColor += daylight*(float3(.43,.34,.17)*glow + float3(.27,.19,.07)
               *bell((p.x-sun)*13)*bell((h-.034)*25));
    [branch] if (daylight < .99) {
        float2 star = (p+seed)*215;
        float sparkle = sea.SampleLevel(wrapLinear,(floor(star)+.5)/512.,0).r;
        float2 offset = frac(star)-.5;
        float stars = smoothstep(.982,1,sparkle)*exp2(-dot(offset,offset)*29);
        skyColor += (1-daylight)*(polarLight(input.ray) + stars*.72*smoothstep(.03,.16,h));
    }
    float3 shadow = lerp(float3(.012,.019,.042),float3(.122,.072,.092),daylight);
    skyColor = lerp(skyColor,shadow + daylight*float3(.26,.108,.037)
        *(1-smoothstep(.51,.67,density))*exp2(-h*6),clouds*.94);
    float coast = sea.Sample(wrapLinear,float2(p.x*.19+seedX,.45)).g;
    float ridge = .003 + .012*coast + smoothstep(-.14,.55,p.x)
                * (.019+.047*coast+.012*sin(p.x*11+seedY*6));
    float3 hill = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    skyColor = lerp(hill,skyColor,smoothstep(ridge-.002,ridge+.001,h));
    return float4(skyColor*skyColor,1);
}

float capeAt(float4 profile) {
    return smoothstep(.54,.91,profile.y)*(1-smoothstep(.22,.79,profile.w));
}

// Three incident wave trains. Integrate 1/sqrt(g*h) over the sloping
// shelf so that the crests slow and turn without drifting apart over time.
// Beyond 10 m the wave numbers approach their deep-water values.
static const float3 omega = float3(1.28228,.86071,2.20463);
static const float3 deepK = float3(.158,.059,.471);
static const float grade = .058;

// Long swell comes from offshore. Only the short train gains energy
// locally, mainly from the component blowing along its direction of travel.
float3 amplitudes(float2 velocity, float2 meanWind) {
    float following = dot(lerp(meanWind,velocity,.38),float2(.95,-.31));
    return float3(.019,.013,.002+.009*smoothstep(1.5,8,following));
}

float3 wavePhase(float d, float shoreX, float a, float3 clock) {
    float travel = 2.6515*(sqrt(clamp(d+.7,.15,10.7))-.83666);
    float offshore = max(0,d-10);
    float transition = offshore/(1+offshore/19);
    float3 angle = float3(73,-61,201)*a + float3(.65,-.84,.49)*sin(37*a);
    return clock + angle + omega*(travel+.4053*transition)
           + deepK*(offshore-transition-shoreX);
}

// Local-inertial shallow water equations on a shore-following grid.
// Each cell stores surface elevation, velocities on the two positive
// faces and the remaining plankton light. A shared face has identical
// flux in both adjacent cells, including at the wet/dry boundary.
static const float dtOverDx = 4./30.;
float2 faceFlow(float left, float right, float speed, float bedL, float bedR) {
    float sill = max(bedL,bedR);
    float h = max(0,max(left,right)-sill);
    // Below 10 cm, damp the thin sheet gradually so it can run up and drain back.
    float velocity = speed*(.994-.055*saturate(1-10*h))
                   + (9.81*dtOverDx)*(max(left,sill)-max(right,sill));
    velocity = clamp(velocity,-.76,.76)*saturate(500*h);
    // Limit each donor to its available water. Four outgoing faces at
    // the speed cap can drain at most 41 percent of a cell in one tick.
    float donor = velocity > 0 ? left-bedL : right-bedR;
    return float2(velocity,velocity*max(0,min(h,donor)));
}

[numthreads(8,8,1)]
void surfMain(uint3 id : SV_DispatchThreadID) {
    // 64 x 256 cells at 25 cm. Track the camera in whole rows, retaining
    // 8 m behind it. The outer rows and offshore edge absorb reflections.
    int2 cell = int2(id.xy);
    float d = (cell.x-12)*.25;
    float bed = -grade*d;
    float z = (stepRow+cell.y-32)*.25;
    float4 profile = coastline.SampleLevel(wrapLinear,(z+.5)/8192,0);
    float shoreX = profile.x-3.2*capeAt(profile);
    float2 velocity = windAt(float2(shoreX-d,z),stepAir);
    int2 p = cell+int2(0,shiftRows);
    float forcing = max(smoothstep(8,12,d),1-smoothstep(1,19,min(cell.y,255-p.y)));
    if (initialize || cell.x == 0) forcing = 1;
    float4 result = 0;
    [branch] if (forcing < 1) {
        float4 c = surfField[p];
        float4 l = surfField[p-int2(1,0)], r = surfField[p+int2(1,0)];
        float4 b = surfField[p-int2(0,1)], t = surfField[p+int2(0,1)];
        float2 west = faceFlow(l.x,c.x,l.y,bed+grade*.25,bed);
        float2 east = faceFlow(c.x,r.x,c.y,bed,bed-grade*.25);
        float2 south = faceFlow(b.x,c.x,b.z,bed,bed);
        float2 north = faceFlow(c.x,t.x,c.z,bed,bed);
        float change = dtOverDx*(west.y-east.y+south.y-north.y);
        float h = max(0,c.x-bed+change);
        float2 flow = .5*float2(west.x+east.x,south.x+north.x);
        float2 upstream = float2(flow.x > 0 ? l.w : r.w,flow.y > 0 ? b.w : t.w);
        float trail = c.w + dtOverDx*dot(abs(flow),upstream-c.w);
        float agitation = dot(flow,flow)*4 + abs(change)*52;
        float light = max(.963*trail,smoothstep(.018,.36,agitation));
        // Wind stress rho_air*Cd*|U|U. Positive d points out to sea.
        // Accelerate each stored face once, after the shared flux update.
        // Limit the inverse depth in the thin sheet at the wet/dry front.
        float2 stress = (1.5e-6/30)*length(velocity)*float2(-velocity.x,velocity.y);
        float2 flowNext = float2(east.x,north.x)+stress*(saturate(100*h)/max(.025,h));
        result = float4(bed+min(h,max(0,.15-bed)),clamp(flowNext,-.76,.76),light*saturate(180*h));
    }
    [branch] if (forcing > 0) {
        float3 phase = wavePhase(d,shoreX,z*(6.28318530718/8192.),stepClock.xyz);
        float eta = dot(amplitudes(velocity,stepAir.xy),sin(phase));
        float speed = -eta*sqrt(9.81/max(.08,stepClock.w-bed));
        float4 incident = float4(max(bed,stepClock.w+eta),speed,0,0);
        result = lerp(result,incident,forcing);
    }
    nextSurf[cell] = result;
}

// Low coral terraces rise beyond the strand. The CPU samples the same profile
// at their fixed roots, independently of the camera's terrain tessellation.
float islandHeight(float inland, float4 profile, float cape) {
    float foot = lerp(6+10*profile.z,1.8,cape);
    float dune = smoothstep(foot,foot+10+15*profile.w,inland);
    float shelf = cape*smoothstep(1.4,6.2,inland);
    return grade*min(22,inland) + shelf*.93 + dune*(.77+2.35*profile.y);
}

float4 project(float x, float y, float z) {
    float depth = z*pitchCos - y*pitchSin;
    return float4(x/(aspect*lens),(y*pitchCos+z*pitchSin)/lens,depth-.6,depth);
}

// Cull in eight-metre strips before evaluating the local lights. The same
// compact list works for displaced terrain and for wind-bent vegetation.
float4 illumination(float3 p, float3 normal, bool leaf) {
    int strip = int(floor(p.z*.125))+1;
    if (strip < 0 || strip >= 24) return 0;
    uint candidates = lightStrips[strip>>2][strip&3];
    float4 result = 0;
    [loop] while (candidates) {
        uint index = firstbitlow(candidates);
        candidates &= candidates-1;
        Wisp w = wisps[index];
        float3 delta = w.location.xyz-p;
        float d2 = dot(delta,delta);
        float edge = saturate(1-d2/36);
        float flux = w.location.w*edge*edge/(1+(leaf ? .31 : .53)*d2);
        float facing = dot(normal,delta)*rsqrt(.04+d2);
        float back = saturate(-facing);
        float diffuse = leaf ? .48+.38*abs(facing)+.14*back : .12+.88*saturate(facing);
        result.rgb += w.tint.rgb*(flux*diffuse);
        result.a += back*edge*w.location.w;
    }
    return result;
}

struct Surface {
    float4 position : SV_Position;
    float3 uv : TEXCOORD0;
    float4 beach : TEXCOORD1;
    float4 waves : TEXCOORD2;
    float3 view : TEXCOORD3;
    float roughness : TEXCOORD4;
    float3 pool : TEXCOORD5;
    float2 driftUV : TEXCOORD6;
};

static const float2 texel = 1./float2(64,256);

float2 surfCell(float d, float along) {
    return float2(12+4*d,32+4*along);
}

float surfWeight(float d, float row) {
    // Leave room for the cubic taps and the shift between time slices.
    // Evaluate at the sample, since a distant triangle can cross the strip.
    return smoothstep(-2.5,-2.1,d)*(1-smoothstep(7,11,d))
         * smoothstep(2,26,min(row,255-row));
}

float4 sampleSurf(float2 uv) {
    // Both time slices use the same world lattice, shifted by whole rows.
    float2 shift = float2(0,(previousOffset-rowOffset)*texel.y);
    float4 now = surfField.SampleLevel(wrapLinear,uv,0);
    float4 prev = previousSurf.SampleLevel(wrapLinear,uv+shift,0);
    return lerp(prev,now,frameBlend);
}

// Cubic B-spline reconstruction with four bilinear taps per time slice.
// Nonnegative weights keep steep wet/dry fronts free of ringing.
float4 smoothSurf(float2 cell) {
    float2 p = cell+float2(0,rowOffset);
    float2 t = frac(p), u = 1-t;
    float2 first = u*u*u/6, last = t*t*t/6;
    float2 left = first + (4-6*t*t+3*t*t*t)/6;
    float2 right = 1-left;
    float2 base = floor(p)+.5;
    float2 lo = (base-first/left)*texel;
    float2 hi = (base+1+last/right)*texel;
    return lerp(lerp(sampleSurf(lo),sampleSurf(float2(hi.x,lo.y)),right.x),
                lerp(sampleSurf(float2(lo.x,hi.y)),sampleSurf(hi),right.x),right.y);
}

static const float joinDepth = 64;

float halfSpan(float z) {
    return 1.14*lens*aspect*(z*pitchCos + altitude*pitchSin + .35);
}

// Place the rows on a world lattice. Shift the window by whole 16 m blocks
// (also continuous at the 8192 m wrap). In each finer band, merge the odd
// rows into their neighbours before the next block can change resolution.
float coastRow(uint row) {
    float shift = 16*frac(coastZ/16);
    // Let the last interval grow from zero instead of moving the horizon
    // out by a whole cell whenever the window advances.
    if (row >= 168) return min(1648,640+16*float(row-168)-shift);
    float stepSize = row < 88 ? 2 : (row < 128 ? 4 : 8);
    float end = 80*stepSize;
    float last = row < 88 ? 88 : (row < 128 ? 128 : 168);
    float along = end-(last-float(row))*stepSize-shift;
    float merge = smoothstep(.75*end,end-16,along);
    return along-(row&1u)*stepSize*merge;
}

// The central columns span world x = -40..70 m, covering the whole beach.
// Extend the open sea and inland edges in camera space for wide views.
float wingOffset(float column, float x, float z) {
    float wing = saturate((abs(column)-44)/(.25*columns-44));
    float side = sign(column);
    return wing*side*max(0,halfSpan(z)-side*x);
}

Surface surfaceMain(uint id : SV_VertexID) {
    uint stride = uint(columns)+1;
    uint farStart = stride*uint(rows);
    bool distant = id >= farStart;
    uint index = distant ? id-farStart : id;
    if (distant) stride = uint(columns)/2+1;
    uint row = index/stride;
    float column = float(index%stride)*(distant ? 1 : .5)-.25*columns;
    float dx = 15+1.25*clamp(column,-44,44)-eyeX;
    float x,z,lod;
    float2 local;
    [branch] if (distant) {
        // Clamp the front of each world column to the shared camera plane.
        // Rows behind it collapse onto the same vertex even on sharp turns.
        float along = max(coastRow(row),(joinDepth-dx*yawSin)/yawCos);
        local = float2(dx,along);
        x = dx*yawCos-along*yawSin;
        z = dx*yawSin+along*yawCos;
        float extend = wingOffset(column,x,z);
        x += extend;
        local += world(float2(extend,0));
        lod = 2 + smoothstep(120,144,along) + smoothstep(240,304,along)
                + smoothstep(480,624,along);
    } else {
        // Keep the projected logarithmic mesh in the surf. Steer its outer
        // rows towards the same rays as the first world row at the join.
        float range = log2(joinDepth/gridStart);
        z = gridStart*exp2(float(row)*range/rows);
        float span = halfSpan(z);
        float joinX = (dx-joinDepth*yawSin)/yawCos;
        joinX += wingOffset(column,joinX,joinDepth);
        float blend = smoothstep(16,joinDepth,z);
        x = span*lerp(column/(.25*columns),joinX/halfSpan(joinDepth),blend);
        local = world(float2(x,z));
        float stepX = 2*span/columns;
        float stepZ = z*.693147*range/rows;
        lod = lerp(log2(max(stepX,stepZ)*2),2,blend);
    }
    float2 uv = local+float2(eyeX,tileZ);
    float a = (coastZ+local.y)*(6.28318530718/8192.);
    float4 profile = coastline.SampleLevel(wrapLinear,(coastZ+local.y+.5)/8192,0);
    float exposure = profile.y;
    float4 cove = sea.SampleLevel(wrapLinear,uv/256 + seed,lod);
    float2 warp = (cove.ga-.5)*float2(5,8) + profile.zw*float2(4,6);
    float4 stone = sea.SampleLevel(wrapLinear,(uv+warp)/64 + seed,lod+2);
    // Exposed points extend the shoreline itself. A separate height mask
    // would leave isolated triangles poking through the sea as the grid moves.
    float cape = capeAt(profile);
    float shore = profile.x-uv.x - 3.2*cape;
    float d = shore + smoothstep(-6,-2,shore)*((.7+1.6*exposure)*(cove.g-.5)
            + (.18+.61*exposure)*(stone.g-.5));
    float3 phase = wavePhase(d,profile.x-3.2*cape,a,oceanClock.xyz);
    float3 peaks, orbit;
    sincos(phase,peaks,orbit);
    float2 velocity = windAt(uv,air);
    float3 amplitude = amplitudes(velocity,air.xy);
    float seaHeight = oceanClock.w + dot(amplitude,peaks);
    float slope = dot(amplitude*orbit,lerp(omega*.48,deepK,smoothstep(4,32,d)));
    // Horizontal Gerstner orbits fade out where the shallow solver takes over.
    float3 excursion = amplitude*orbit*smoothstep(7,17,d);
    float2 offset = float2(-dot(excursion,float3(.94,.78,.95)),
                            dot(excursion,float3(.33,-.62,.31)));
    local += offset;
    uv += offset;
    x += dot(offset,float2(yawCos,-yawSin));
    z += dot(offset,float2(yawSin,yawCos));

    float2 cell = surfCell(d,local.y);
    float weight = surfWeight(d,cell.y);
    // Only the displacement belongs on the projected mesh. Its triangles
    // can span several simulation cells when seen from high above the bay.
    float height = seaHeight;
    [branch] if (weight > 0) {
        float level = sampleSurf((cell+float2(.5,.5+rowOffset))*texel).x;
        height = lerp(height,level,weight);
    }
    // Sample the broad sand tones once per vertex. Integer rotations in
    // route coordinates keep both noise fields continuous across the wrap.
    float2 island = float2(uv.x,coastZ+local.y)/8192;
    float2 broadUV = float2(23*island.x-13*island.y,13*island.x+23*island.y);
    float broad = sea.SampleLevel(wrapLinear,broadUV+seed,lod).a-.5;
    // Warp the deposits with the coastline. Keep the surf solver's bed
    // and the ground at plant roots unchanged. Limit relief to +/- 5 cm.
    float2 driftUV = float2(15*uv.x-5*uv.y,5*uv.x+15*uv.y)/256
                   + seed + .28*float2(broad,cove.a) + .17*profile.zw;
    float land = islandHeight(-d,profile,cape);
    float dry = smoothstep(2.7,3.8,-d)*(1-smoothstep(5.8,7.2,-d));
    [branch] if (dry > 0) {
        float deposit = sediment.SampleLevel(wrapLinear,driftUV,lod+4).r-.5;
        [branch] if (burial.z > 0) {
            float2 q = (float2(uv.x,local.y)-artifact.xy)/artifact.z;
            // Raise an occasional drift within the existing clearance bound.
            deposit = lerp(deposit,.5,burial.z*exp2(-1.75*dot(q,q)));
        }
        land += .10*dry*deposit;
    }
    float y = max(land,height)-altitude;
    Surface o;
    o.position = project(x,y,z);
    o.driftUV = driftUV;
    o.uv = float3(uv,broad);
    o.beach = float4(d,land,profile.z,seaHeight);
    o.waves = float4(peaks,slope);
    o.view = float3(local.x,y,local.y);
    o.roughness = .36+.96*smoothstep(1.5,8,length(velocity));
    o.pool = illumination(float3(uv.x,y+altitude,local.y),float3(0,1,0),false).rgb;
    return o;
}

// Coordinates in shell radii. Fade the ridges before the silhouette so
// narrow grooves do not flicker on the receding side of the beach.
float3 seashell(float3 sand, float2 q, float2 delta, float aa, uint kind, float tone, float grain) {
    float fine = 1-smoothstep(.055,.18,aa);
    float3 ivory = float3(1.86,1.76,1.53);
    float3 pigment = lerp(float3(1.54,.81,.62),float3(1.24,1.26,1.49),tone);
    float3 shell;
    float edge;
    [branch] if (kind == 0) {
        // Scallop. The ribs radiate from a narrow hinge and flute the lip.
        float2 fan = float2(q.x,q.y+.74);
        float r = length(fan);
        float rib = cos(32*atan2(fan.x,max(.01,fan.y)))*fine*smoothstep(.16,.68,r);
        float rim = r-1.58-.035*rib;
        float side = .74*abs(fan.x)-.67*fan.y-.045;
        float hinge = max(abs(q.x)-.28,abs(fan.y-.09)-.085);
        edge = min(max(rim,side),hinge);
        shell = lerp(pigment,ivory,.27+.6*smoothstep(1.21,1.56,r))*(.91+.21*rib);
    } else if (kind == 1) {
        // Moon snail. One continuous seam curls out from an off-centre apex.
        float2 whorl = q+float2(.14,-.07);
        float r = max(.001,length(whorl));
        float phase = 16*r-atan2(whorl.y,whorl.x+.00001);
        float groove = .5+.5*cos(phase);
        edge = length(q*float2(1.02,1.19))-.94;
        shell = lerp(ivory,float3(.84,.59,.39),.18+.36*tone)
              * (1-.52*fine*groove*groove*groove+.13*fine*sin(phase));
    } else if (kind == 2) {
        // Auger. A pointed spire widens in steps towards the open end.
        float u = q.x+1;
        float turn = 22*sqrt(max(.001,u))+.92*q.y;
        float ridge = fine*cos(turn);
        float width = .245*u*(1+.11*ridge);
        float cap = length(float2(max(0,q.x-.53),q.y))-.48;
        edge = max(abs(q.y)-width,cap);
        float mouth = length((q-float2(.69,-.09))*float2(4.7,7.5));
        shell = lerp(ivory,pigment,.43+.38*ridge)*(1-.59*(1-smoothstep(.44,1+5*aa,mouth)));
    } else {
        // Cowrie underside. Paired teeth border a winding dark slit.
        float seam = abs(q.y+.073*sin(4*q.x));
        float teeth = fine*cos(37*q.x);
        float slit = 1-smoothstep(.025,.085+aa,seam+.015*teeth);
        edge = length(q*float2(1,1.53))-.93+.08*q.x*q.x;
        shell = lerp(ivory,pigment,smoothstep(.22,.62,seam))
              * (1-.68*slit+.16*teeth*bell(seam*4));
    }
    float mask = 1-smoothstep(-.62*aa,.62*aa,edge+.035*grain);
    float shadow = (1-smoothstep(0,.24+aa,edge))*saturate(.49+.43*delta.x-.32*delta.y);
    float light = .81-.23*delta.x+.19*delta.y+.12*grain;
    float3 tint = lerp(1-.48*shadow,shell*light,mask);
    float fade = (1-smoothstep(.46,1.14,aa))*(1-smoothstep(1.48,1.85,length(delta)));
    return sand*lerp(1,tint,fade);
}

float3 pebble(float3 sand, float2 q, float2 delta, float aa, uint shape, float tone, float grain) {
    q.y *= 1.06+.11*shape;
    q.x += .13*q.y*q.y;
    float r = length(q);
    float mask = 1-smoothstep(1-.65*aa,1+.65*aa,r);
    float shadow = bell(length(delta-float2(.38,-.24))*1.13)
                 * (1-smoothstep(1.2,1.75,length(delta)));
    float facing = saturate(.53-.40*delta.x+.32*delta.y-.21*r*r);
    float3 stone = lerp(float3(.41,.44,.49),float3(1.13,1.05,.94),tone)
                 * (.60+.70*facing+.17*grain);
    float3 tint = lerp(1-.48*shadow,stone,mask);
    return sand*lerp(1,tint,1-smoothstep(.55,1.35,aa));
}

// One sparse candidate per square metre. Keep the sub-cell position in
// local coordinates, and wrap only the integer address at the route seam.
float3 beachObjects(float3 sand, float2 uv, float pixel, float grain) {
    float2 p = uv + seed;
    int2 cell = int2(floor(p));
    cell.y = (cell.y + int(round(coastZ-tileZ))) & 8191;
    uint h = asuint(cell.x)*0x9e3779b9u + uint(cell.y)*0x85ebca6bu + asuint(seedX);
    h = (h ^ (h >> 16))*0x7feb352du;
    h = (h ^ (h >> 15))*0x846ca68bu;
    h ^= h >> 16;
    uint candidate = h & 15u;
    [branch] if (candidate <= 1) {
        float2 centre = .15 + (.70/63)*float2((h>>4)&63u,(h>>10)&63u);
        float radius = candidate == 0 ? .025 + .004*((h>>16)&15u) : .035 + .003*((h>>16)&15u);
        float2 delta = (frac(p)-centre)/radius;
        [branch] if (dot(delta,delta) <= 4) {
            float angle = (h>>20 & 31u)*(candidate == 0 ? .09817477 : .19634954);
            float s,c;
            sincos(angle,s,c);
            float2 q = float2(dot(delta,float2(c,s)),dot(delta,float2(-s,c)));
            float tone = (h>>28)/15.;
            float aa = pixel/radius;
            [branch] if (candidate == 0)
                sand = pebble(sand,q,delta,max(.08,aa),(h>>25)&7u,tone,grain);
            else
                sand = seashell(sand,q,delta,max(.02,aa),(h>>25)&3u,tone,grain);
        }
    }
    return sand;
}

// A short wrap and a tarnished end cap just breaking the surface. Sand
// covers the cut end, and the whole detail fades below the pixel footprint.
float3 buriedGrip(float3 sand, float2 delta, float pixel, float grain) {
    float2 p = float2(dot(delta,burial.xy),dot(delta,float2(-burial.y,burial.x)));
    float aa = max(.002,pixel);
    float cap = 1-smoothstep(.021-aa,.021+aa,abs(p.x-.081));
    float edge = max(abs(p.y)-(.021+.010*cap),abs(p.x)-.105);
    float mask = 1-smoothstep(-aa,aa,edge);
    float reveal = smoothstep(-.105,.008,p.x+.038*(grain-.5));
    float bands = cos(320*(p.x+.28*p.y))*(1-smoothstep(.004,.012,aa));
    float facing = saturate(.62-17*p.y);
    float3 leather = float3(.46,.31,.23)*(.76+.50*facing+.15*bands);
    float3 brass = float3(1.42,.97,.42)*(.51+.96*facing);
    float3 tint = lerp(leather,brass,cap);
    return sand*lerp(1,tint,mask*reveal*burial.w*(1-smoothstep(.017,.048,pixel)));
}

float3 beachColor(Surface input, float grazing, float water, float grain) {
    float d = input.beach.x;
    float broad = input.uv.z;
    // The alpha channel contains smooth value noise with 16 cells per tile.
    // Bend the smaller (~6 m) patches around the larger (~19 m) ones.
    float2 island = float2(input.uv.x,coastZ+input.view.z)/8192;
    float2 patchUV = float2(67*island.x+53*island.y,67*island.y-53*island.x);
    float2 field = sea.Sample(wrapLinear,patchUV+seed.yx+broad*float2(.073,-.049)).ag-.5;
    float strandline = d+2.35+.89*broad+.48*field.x+.14*field.y;
    float3 sand = lerp(float3(.032,.042,.058),float3(.204,.158,.121),daylight)
                * (.78+.20*broad+.13*field.x+.075*field.y);
    float slick = smoothstep(-.73,.78,strandline);
    sand *= 1-.39*slick-.12*bell(strandline*4);
    sand += slick*daylight*float3(.12,.068,.035)*grazing;
    float grassLine = 11.6 + 4*input.beach.z + 5.1*broad + 3.8*field.x + 1.65*field.y;
    float cover = smoothstep(grassLine,grassLine+3.1,-d);
    // Measure the long axis of the pixel on the ground before branching.
    // Smooth out subpixel grains, stones and shells even at grazing angles.
    float2 uv = input.uv.xy;
    float2 dx = ddx(uv), dy = ddy(uv);
    float pixel = sqrt(max(dot(dx,dx),dot(dy,dy)));
    [branch] if (water < 1 && cover < 1) {
        float lod = log2(max(.001,pixel)*32);
        float2 drift = sediment.SampleLevel(wrapLinear,input.driftUV,lod).rg-.5;
        // Different rotations, scales and bends prevent the small deposits
        // from lining up with the larger ones, even on high passes.
        float2 fineUV = float2(59*uv.x+21*uv.y,59*uv.y-21*uv.x)/256
                      + seed.yx + .23*field + .18*drift.x;
        float2 fine = sediment.SampleLevel(wrapLinear,fineUV,lod+2).rg-.5;
        // Sheltered pockets retain rough deposits between smoother stretches.
        // Keep the mineral flecks visible even on the wind-scoured faces.
        float shelter = smoothstep(-.35,.35,field.x-.65*field.y+.42*broad-.40*drift.x);
        float relief = .16*drift.x + .32*drift.y + .12*fine.x + .24*fine.y;
        float detail = (.42+.63*shelter)*relief + (.32+.14*field.y)*(grain-.5);
        sand *= 1 + (1-.60*slick)*detail;
        [branch] if (pixel < .115) sand = beachObjects(sand,uv,pixel,grain-.5);
        [branch] if (artifact.w > 0) {
            float2 delta = float2(uv.x,input.view.z)-artifact.xy;
            float r2 = dot(delta,delta)/(artifact.z*artifact.z);
            [branch] if (r2 < 6) {
                // Pick out the seaward slope even when a low mound spans
                // less than one row of the projected terrain grid.
                sand *= 1-.46*burial.z*(delta.x/artifact.z)*exp2(-1.75*r2);
                float glow = artifact.w*exp2(-1.65*r2)*(.78+.44*grain+.36*detail);
                sand += float3(1,.51,.14)*glow;
                [branch] if (burial.w > 0 && pixel < .048 && r2 < .11)
                    sand = buriedGrip(sand,delta,pixel,grain);
            }
        }
    }
    float3 scrub = lerp(float3(.016,.029,.031),float3(.108,.109,.063),daylight);
    return lerp(sand,scrub*(.94+.36*broad+.21*field.x+.15*field.y),cover);
}

// Match the variance of a one-pixel box filter. Increase the width of
// subpixel highlights while reducing their peak to preserve total light.
float filteredBell(float x) {
    float2 grad = float2(ddx(x),ddy(x));
    float scale = rsqrt(1 + .115525*dot(grad,grad));
    return scale*bell(x*scale);
}

float4 shadeMain(Surface input) : SV_Target {
    float2 uv = input.uv.xy;
    float d = input.beach.x;
    float distance = length(input.view);
    // Integer cycles per 256 m preserve both the route and advection seams.
    // Short crests run across the prevailing onshore wind.
    float2 p = uv-rippleTravel;
    float2 chopUV = float2(32*p.x+8*p.y,8*p.y-2*p.x)/256;
    float4 chopMap = sea.Sample(wrapLinear,chopUV+seed);
    float4 eddy = sea.Sample(wrapLinear,(uv-.25*rippleTravel)/16+seed);
    float2 curl = float2(chopMap.g,eddy.g)-.5;
    float4 lace = sea.Sample(wrapLinear,(uv-.5*rippleTravel)/4+seed+.065*curl);
    // Rotate the fine filaments away from the wave grid. Integer turns
    // over 256 metres keep the pattern continuous at the route wrap.
    float2 foamUV = float2(101*uv.x+79*uv.y,101*uv.y-79*uv.x)/256;
    float4 foamNoise = sea.Sample(wrapLinear,foamUV+seed+.09*curl);
    float grain = sea.Sample(wrapLinear,uv*.25+seed).r;
    float surfaceNoise = input.roughness*(.55*curl.x + .31*curl.y + .14*(lace.g-.5));
    float level = input.beach.w;
    float activity = 0;
    float2 cell = surfCell(d,input.view.z);
    float weight = surfWeight(d,cell.y);
    [branch] if (weight > 0) {
        float4 field = smoothSurf(cell);
        float h = field.x+grade*d;
        // Dry cells store the bed elevation. Give them negative signed
        // depth before filtering the water mask and the luminous edge.
        level = lerp(level,field.x-.006*(1-smoothstep(.0005,.006,h)),weight);
        activity = weight*field.w;
        float rise = clamp(39*(field.x-oceanClock.w),-1,1);
        float rush = clamp(-6*field.y,-1,1);
        float4 surf = float4(rise,rush,.55*rise+.65*rush,-.065*field.y+.03*field.z);
        input.waves = lerp(input.waves,surf,weight);
    }
    float depth = level-input.beach.y;
    float footprint = max(.004,fwidth(depth));
    float water = smoothstep(-.8*footprint,.8*footprint,depth);
    float edge = max(0,depth/grade);
    float shallows = smoothstep(10,1,d);

    // Break the sunset reflection into short wind streaks. The same ripples
    // modulate the plankton, so the two never slide past each other.
    float u = input.view.x/max(.1,input.view.z);
    float slope = input.waves.w + surfaceNoise*.52;
    float glint = u-sun + 1.12*slope + .09*(lace.g-.5);
    float reflection = bell(glint*2.7)*(.48+.52*smoothstep(-.17,.23,slope));
    float grazing = saturate(1+input.view.y/distance);
    float3 ocean = lerp(float3(.008,.028,.058),float3(.062,.094,.155),daylight)
                 * (.87+.11*input.waves.y+.31*chopMap.g);
    ocean += daylight*(float3(.33,.145,.061)*bell(glint*1.35)
           + float3(.68,.45,.16)*reflection)*grazing*grazing;
    float skyReflection = bell((u+.48+slope)*1.85)*bell((grazing-.86+.43*slope)*7);
    ocean += (1-daylight)*float3(.008,.066,.059)*skyReflection*(.4+chopMap.g);
    float3 color = lerp(beachColor(input,grazing,water,grain),ocean,water);

    // A bright advancing lip and a thin, aerated sheet behind it.
    // Detail fades through the mip chain as the camera rises.
    float front = filteredBell((edge-.095+.16*surfaceNoise)*11);
    float sheet = exp2(-edge*1.6);
    float ripple = filteredBell((edge-.76+.72*surfaceNoise+.28*input.waves.z)*8);
    float bubbles = .56*lace.b + .35*foamNoise.b + .34*lace.g;
    float sparks = smoothstep(.58,.91,grain*.75+foamNoise.r*.25);
    float plankton = .05 + .61*bubbles*bubbles + 2.85*sparks;
    float foam = (front*(.31+.89*plankton)+sheet*.76*plankton
               + ripple*(.18+.58*plankton))*(.64+.75*activity);
    float crest = smoothstep(.59,1.09,input.waves.z+.38*surfaceNoise);
    float laceLight = crest*crest*(.24+.85*bubbles+.71*sparks);
    foam += (laceLight+.74*activity*plankton)*smoothstep(.12,.59,edge)*exp2(-.34*edge);
    float energy = input.waves.x+.39*surfaceNoise+.22*input.waves.z;
    float breaking = smoothstep(.68,1.19,energy);
    float surge = smoothstep(.64,1.13,input.waves.y+.54*surfaceNoise);
    float fire = (.32*breaking*breaking+.064*surge)*(.36+.77*eddy.g)
               * (.26+.96*bubbles+.71*sparks);
    float intensity = (foam + fire*smoothstep(.35,2.4,edge))
                    * (.008+.992*shallows);
    float halo = (.094*bell(edge*.88) + .052*crest + .042*breaking + .012*surge + .077*activity)
               * shallows;
    // Clip every emission term, including the halo, at the water/land intersection.
    float3 light = smoothstep(0,max(.008,1.35*footprint),depth)*(float3(.002,.17,1.08)*(intensity+halo)
                 + float3(.035,.43,.28)*intensity*intensity);
    float haze = 1-exp2(-.008*max(0,distance-18));
    float3 farSea = horizon(u)*float3(.71,.64,.65);
    float3 farLand = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    float3 farColor = lerp(farLand,farSea,water);
    color = lerp(color,farColor,haze);
    float3 reflected = input.pool*(1-water)*(.073+.043*grain);
    return float4(color*color + (light+reflected)*(1-haze),1);
}

Texture2DArray<float2> leaves : register(t4);

struct Plant {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float layer : TEXCOORD1;
    float2 stem : TEXCOORD2;
    float fog : TEXCOORD3;
    float clearance : TEXCOORD4;
    float4 glow : TEXCOORD5;
    float4 color : COLOR0;
};

// Drag relative to the reference load at 5 m/s. Foliage turns out of
// strong gusts, reducing the area it presents to the wind.
float2 windLoad(float2 velocity) {
    float speed = length(velocity);
    return velocity*(speed/(25+.55*max(0,speed*speed-25)));
}

float beam(float t) { return .5*t*t*(3-t); }

Plant plantMain(float4 anchor : POSITION, float4 shape : TEXCOORD0,
                float4 detail : TEXCOORD1, float4 support : TEXCOORD2, uint id : SV_VertexID) {
    // Layer 0 is an analytic stem. Layers 1–12 are four masks each for
    // fronds, broadleaf crowns and dune grasses. Species pairs follow.
    float across = int(id%3)-1, t = (id/3)*.25;
    float layer = anchor.w;
    float2 local = anchor.xz-float2(eyeX,0);
    float y = anchor.y-altitude+t*shape.y;
    // Sample a delayed gust at the common crown for the slower trunk.
    // Its tip and every attached frond inherit exactly the same motion.
    if (support.z > 0) {
        float2 crown = support.xy+float2(0,tileZ);
        float2 push = windLoad(windAt(crown+.48*air.xy,air));
        local += push*support.z*(layer == 0 ? beam(t) : 1);
    }
    float3 dusk;
    Plant o = (Plant)0;
    o.clearance = 1;
    o.uv = float2(.5+.5*across,t);
    o.layer = layer;
    if (layer < 0) {
        // A camera-facing patch at the source's depth. The ordinary plant
        // sort interleaves its additive light with premultiplied leaf masks.
        float x = dot(local,float2(yawCos,-yawSin));
        float z = dot(local,float2(yawSin,yawCos));
        o.position = project(x,y,z);
        o.uv = float2(across,2*t-1);
        if (layer == -2) {
            float pixel = pixelAngle*max(.6,o.position.w);
            float radius = max(shape.x,2.4*pixel);
            o.position.xy += o.uv*radius/float2(aspect*lens,lens);
            float s,c;
            sincos(shape.w,s,c);
            o.color = float4(c,s,shape.z,detail.w*smoothstep(.65,1.8,o.position.w));
            o.glow.xy = float2(pixel/radius,shape.x/radius);
            return o;
        }
        Wisp w = wisps[uint(shape.x)];
        float radius = 1.94+.16*sin(w.tint.w*1.7);
        o.position.xy += o.uv*radius/float2(aspect*lens,lens);
        o.color = w.tint;
        o.glow.x = w.location.w*smoothstep(1,5,o.position.w)*(1-.42*smoothstep(32,92,z))
                 *(1-smoothstep(112,178,z));
        o.glow.y = pixelAngle*o.position.w/radius;
        return o;
    }
    if (layer == 0) {
        local += shape.zw*(t*(2-t));
        float2 right = normalize(float2(local.y,-local.x));
        // Extend the strip past both edges by one pixel. The pixel shader
        // integrates the trunk even when it is narrower than a pixel.
        float radius = shape.x*(1-.59*t+.36*exp2(-14*t));
        float pad = pixelAngle*length(float3(local,y));
        o.stem = float2(across*(radius+pad),radius);
        local += right*o.stem.x;
        dusk = float3(.123,.084,.056);
    } else {
        float2 base = anchor.xz+float2(0,tileZ);
        float2 velocity = windAt(base+.12*air.xy,air);
        float2 push = windLoad(velocity);
        float phase = detail.z;
        float flick = .65*sin(rustle+phase-1.6*t+.84*across)
                    + .35*sin(flutter+2.7*phase-3.1*t-1.2*across);
        float flutterLoad = flick*min(1.5,length(velocity)*.2);
        if (layer <= 4) {
            float2 side = normalize(float2(-shape.w,shape.z));
            // Frond masks run along texture x. Bend perpendicular to the
            // midrib, with a distributed load and a free, twisting tip.
            o.uv = o.uv.yx;
            float3 axis = normalize(float3(shape.zw,shape.y));
            float3 force = float3(push,0);
            float3 bend = (force-axis*dot(force,axis))*support.w;
            bend *= t*t*(6-4*t+t*t)/3;
            local += t*shape.zw+side*(across*shape.x)+bend.xy;
            y += 4*t*(1-t)*detail.x-abs(across)*shape.x*.68+bend.z;
            y += shape.x*t*(.065+.11*abs(across))*flutterLoad;
            dusk = float3(.094,.135,.062);
        } else {
            // Leave the roots in place and spread the tops into depth when
            // seen from above, so low clumps retain a footprint during climbs.
            float2 facing = normalize(local);
            local += float2(facing.y,-facing.x)*(across*shape.x);
            float footprint = t*.68*saturate(-y*.085);
            if (detail.x < 0) {
                footprint += detail.x*(1-abs(across))*(1-t);
                footprint += .19*across*sin(detail.z);
            }
            local += facing*(shape.x*footprint);
            bool tropical = layer > 12;
            bool grass = layer > 8 && !tropical;
            float sway = tropical ? abs(shape.w) : (grass ? .044 : .027);
            if (tropical && shape.w < 0) o.uv.x = 1-o.uv.x;
            float flex = t;
            if (detail.x < 0) {
                // Follow the slope across the tuft and feather its contact
                // with the ground before the depth test cuts into the leaves.
                float4 p = coastline.SampleLevel(wrapLinear,(coastZ+local.y+.5)/8192,0);
                float cape = capeAt(p);
                float inland = local.x+eyeX-p.x+3.2*cape;
                float ground = islandHeight(inland,p,cape);
                float burial = tropical ? .0625 : (grass ? .21 : .29);
                y += (ground-anchor.y)*(1-t)-shape.y*burial;
                o.clearance = (y+altitude-ground)/shape.y;
                flex = saturate(o.clearance/(1-burial));
            }
            float response = beam(flex);
            float2 crosswind = float2(-velocity.y,velocity.x)*.2;
            local += response*((support.w+sway)*push + .48*sway*crosswind*flutterLoad);
            y += response*sway*(.37*flutterLoad-.23*dot(push,push));
            dusk = grass ? float3(.177,.168,.088) : float3(.084,.126,.066);
            if (tropical) dusk = lerp(float3(.047,.112,.087),float3(.136,.161,.064),shape.z);
        }
    }
    float x = dot(local,float2(yawCos,-yawSin));
    float z = dot(local,float2(yawSin,yawCos));
    o.position = project(x,y,z);
    float3 tone = lerp(float3(.015,.026,.026),dusk,daylight)*detail.y;
    float3 haze = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    float fog = 1-exp2(-.008*max(0,z-18));
    o.fog = fog;
    o.color = float4(lerp(tone,haze,fog),detail.w);
    float3 normal = -float3(local.x,y,local.y)*rsqrt(.001+dot(local,local)+y*y);
    if (layer == 0) {
        float2 side = float2(-normal.z,normal.x);
        normal.xz = .75*normal.xz+.66*across*side;
        normal.y = 0;
    }
    o.glow = illumination(float3(local.x+eyeX,y+altitude,local.y),normal,layer > 0);
    return o;
}

float4 sparkColor(Plant input) {
    float2 p = input.uv;
    float r2 = dot(p,p);
    float2 axis = input.color.xy;
    float2 q = float2(dot(p,axis),dot(p,float2(-axis.y,axis.x)));
    float2 d = q*q;
    // Broaden subpixel cores and attenuate them by the area ratio.
    float pixel2 = input.glow.x*input.glow.x;
    float width2 = .021 + .54*pixel2;
    float core = exp2(-r2/width2)*(.021/width2);
    // Narrow the four golden points towards their tips, keeping a pixel
    // footprint so the smallest stars fade smoothly in the distance.
    float line2 = .006/(1+12*r2);
    float filtered = line2+.42*pixel2;
    float rays = exp2(-min(d.x,d.y)/filtered-3*r2)*saturate(1-r2)
               * sqrt(line2/filtered)*input.color.z;
    float halo = exp2(-7*r2)*saturate(1-r2);
    float3 light = float3(1,.34,.035)*(.104*halo)
                 + float3(1,.78,.34)*(.72*core)
                 + float3(1,.87,.56)*(.46*rays);
    return float4(light*(input.color.w*input.glow.y*input.glow.y),0);
}

float4 wispColor(Plant input) {
    float2 p = input.uv;
    float r2 = dot(p,p);
    float phase = input.color.a;
    float2 axis = float2(cos(phase),sin(phase));
    float2 q = float2(dot(p,axis),dot(p,float2(-axis.y,axis.x)));
    // Let two layers of the existing noise texture drift through one
    // another. Sampling by direction stretches the outer wisps into rays.
    float angularScale = rsqrt(.002+r2);
    float2 direction = q*angularScale;
    float footprint = 512*input.glow.y;
    float4 mist = sea.SampleLevel(wrapLinear,.42*p+.09*q+float2(.017,-.036)*phase,
                                  log2(.46*footprint));
    float4 streak = sea.SampleLevel(wrapLinear,.19*direction+.032*p-.023*phase,
                                    log2((.19*angularScale+.032)*footprint));
    float2 curl = float2(mist.g-.5,mist.a-.5);
    float2 core = p+.061*curl;
    float body = exp2(-52*dot(core,core));
    float spark = exp2(-235*dot(core,core));
    float rays = .14+1.9*streak.g*streak.g+.73*streak.b;
    float halo = exp2(-10*r2)*(.048+.096*mist.g);
    float rim = bell((length(core)-.137-.049*curl.x)*34);
    float veil = (halo+.057*exp2(-6*r2)*rays+.095*rim*mist.b)*saturate(1-r2);
    bool pink = input.color.r > .5;
    float3 aura = pink ? float3(.28,.14,1) : input.color.rgb*float3(.74,.67,1);
    float3 heart = pink ? float3(1,.27,.39) : float3(.34,.88,1);
    float3 light = aura*veil+input.color.rgb*body*(.31+.25*mist.g)+heart*(.38*spark);
    return float4(light*input.glow.x,0);
}

float4 foliageMain(Plant input) : SV_Target {
    // Take derivatives before branching so ordinary leaf pixels skip the
    // procedural halo entirely, including both noise texture lookups.
    float2 du = ddx(input.uv), dv = ddy(input.uv);
    float width = max(fwidth(input.stem.x),.00001);
    [branch] if (input.layer == -2) return sparkColor(input);
    [branch] if (input.layer == -1) return wispColor(input);
    float alpha, light;
    if (input.layer == 0) {
        float2 edge = (input.stem.x+float2(1,-1)*input.stem.y)/width+.5;
        alpha = saturate(edge.x)-saturate(edge.y);
        light = alpha*(.83-.27*input.uv.x);
    } else {
        float2 mask = leaves.SampleGrad(wrapLinear,float3(input.uv,input.layer-1),du,dv);
        alpha = mask.g;
        light = mask.r;
    }
    // Both channels already contain coverage. Reduce the contrast of the
    // leaf pattern in haze without darkening the transparent fringes.
    float3 color = input.color.rgb;
    float premultiplied = lerp(light,alpha,.24+.76*input.fog);
    float contact = smoothstep(0,.29,input.clearance);
    // Thin foliage scatters light from either side. Let some of a nearby
    // backlit core through, but never transmit it through solid bark.
    float tissue = input.layer > 0 ? .19*alpha+.81*light : .58*light;
    float transmission = input.layer > 0 ? .36*saturate(input.glow.a) : 0;
    float3 scatter = input.glow.rgb*float3(.168,.32,.205)*tissue*(1-input.fog);
    return float4(color*color*premultiplied+scatter,alpha*(1-transmission))*(input.color.a*contact);
}
