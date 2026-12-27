cbuffer Flight : register(b0) {
    float aspect, altitude, pitchSin, pitchCos;
    float eyeX, yawSin, yawCos, daylight;
    float coastZ, tileZ, seedX, seedY;
    float swell, chop, skyGlow, band;
    float drift, wash, wind, curtain;
    float columns, rows, rowOffset, previousOffset;
    float4 oceanClock;
    float frameBlend, gridStart;
};
cbuffer Step : register(b1) {
    float4 stepClock;
    int stepRow, shiftRows, initialize, unused;
};
Texture2D<float4> sea : register(t0);
Texture1D<float4> coastline : register(t1);
Texture2D<float4> surfField : register(t2);
Texture2D<float4> previousSurf : register(t3);
RWTexture2D<float4> nextSurf : register(u0);
SamplerState wrapLinear : register(s0);

static const float lens = .54;
static const float sun = -.94;
static const float2 seed = float2(seedX,seedY);

float2 world(float2 p) {
    return float2(yawCos*p.x + yawSin*p.y, yawCos*p.y - yawSin*p.x);
}

float bell(float x) { return exp2(-x*x); }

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
    float4 low = sea.Sample(wrapLinear,q + float2(wind,0));
    float4 high = sea.Sample(wrapLinear,q*float2(2.4,4.7) + float2(wind*2,0));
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
static const float3 amplitude = float3(.016,.011,.006);
static const float grade = .058;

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
    float velocity = speed*(.994-.078*saturate(1-10*h))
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
        result = float4(bed+min(h,max(0,.15-bed)),east.x,north.x,light*saturate(180*h));
    }
    [branch] if (forcing > 0) {
        float z = (stepRow+cell.y-32)*.25;
        float4 profile = coastline.SampleLevel(wrapLinear,(z+.5)/8192,0);
        float3 phase = wavePhase(d,profile.x-3.2*capeAt(profile),z*(6.28318530718/8192.),stepClock.xyz);
        float eta = dot(amplitude,sin(phase));
        float speed = -eta*sqrt(9.81/max(.08,stepClock.w-bed));
        float4 incident = float4(max(bed,stepClock.w+eta),speed,0,0);
        result = lerp(result,incident,forcing);
    }
    nextSurf[cell] = result;
}

// Low coral terraces rise beyond the strand. Plants sample this same profile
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

struct Surface {
    float4 position : SV_Position;
    float3 uv : TEXCOORD0;
    float4 beach : TEXCOORD1;
    float4 waves : TEXCOORD2;
    float3 view : TEXCOORD3;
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

Surface surfaceMain(uint id : SV_VertexID) {
    uint stride = uint(columns)+1;
    float2 grid = float2(id%stride,id/stride)/float2(columns,rows);
    // A logarithmic grid keeps most triangles in the nearest few wavelengths.
    float z = gridStart*exp2(grid.y*log2(1050/gridStart));
    float x = (2*grid.x-1)*1.14*lens*aspect*(z*pitchCos + altitude*pitchSin + .35);
    float2 local = world(float2(x,z));
    float2 uv = local+float2(eyeX,tileZ);
    float a = (coastZ+local.y)*(6.28318530718/8192.);
    float4 profile = coastline.SampleLevel(wrapLinear,(coastZ+local.y+.5)/8192,0);
    float exposure = profile.y;
    // A row of the projected grid spans much more ground near the horizon.
    // Filter terrain detail to that footprint before displacing the mesh.
    float stepX = 2*1.14*lens*aspect*(z*pitchCos + altitude*pitchSin + .35)/columns;
    float stepZ = z*.693147*log2(1050/gridStart)/rows;
    float lod = log2(max(stepX,stepZ)*2);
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
    // Keep the beach fixed while the shallow water runs up and drains away.
    float land = islandHeight(-d,profile,cape);
    float y = max(land,height)-altitude;
    Surface o;
    o.position = project(x,y,z);
    // Sample the broad sand tones once per vertex. Integer rotations in
    // route coordinates keep both noise fields continuous across the wrap.
    float2 island = float2(uv.x,coastZ+local.y)/8192;
    float2 broadUV = float2(23*island.x-13*island.y,13*island.x+23*island.y);
    float broad = sea.SampleLevel(wrapLinear,broadUV+seed,lod).a-.5;
    o.uv = float3(uv,broad);
    o.beach = float4(d,land,profile.z,seaHeight);
    o.waves = float4(peaks,slope);
    o.view = float3(local.x,y,local.y);
    return o;
}

float3 beachColor(Surface input, float grazing) {
    float d = input.beach.x;
    float broad = input.uv.z;
    // The alpha channel contains smooth value noise with 16 cells per tile.
    // Bend the smaller (~6 m) patches around the larger (~19 m) ones.
    float2 island = float2(input.uv.x,coastZ+input.view.z)/8192;
    float2 patchUV = float2(67*island.x+53*island.y,67*island.y-53*island.x);
    float2 field = sea.Sample(wrapLinear,patchUV+seed.yx+broad*float2(.073,-.049)).ag-.5;
    float strandline = d+2.35+.89*broad+.48*field.x+.14*field.y;
    float3 sand = lerp(float3(.032,.042,.058),float3(.204,.158,.121),daylight)
                * (.78+.15*broad+.069*field.x+.02*field.y);
    float slick = smoothstep(-.73,.78,strandline);
    sand *= 1-.39*slick-.12*bell(strandline*4);
    sand += slick*daylight*float3(.12,.068,.035)*grazing;
    float grassLine = 11.6 + 4*input.beach.z + 5.1*broad + 3.8*field.x + 1.65*field.y;
    float cover = smoothstep(grassLine,grassLine+3.1,-d);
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
    float2 flow = float2(-drift,wash);
    float4 chopMap = sea.Sample(wrapLinear,uv*float2(.125,.03125)+seed+flow);
    float4 eddy = sea.Sample(wrapLinear,uv/16+seed+float2(-wash,0));
    float2 curl = float2(chopMap.g,eddy.g)-.5;
    float4 lace = sea.Sample(wrapLinear,uv/4+seed+.065*curl+float2(-drift,0));
    // Rotate the fine filaments away from the wave grid. Integer turns
    // over 256 metres keep the pattern continuous at the route wrap.
    float2 foamUV = float2(101*uv.x+79*uv.y,101*uv.y-79*uv.x)/256;
    float4 foamNoise = sea.Sample(wrapLinear,foamUV+seed+.09*curl);
    float grain = sea.Sample(wrapLinear,uv*.25+seed).r;
    float surfaceNoise = .55*curl.x + .31*curl.y + .14*(lace.g-.5);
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
    float3 color = lerp(beachColor(input,grazing),ocean,water);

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
    return float4(color*color + light*(1-haze),1);
}

struct Plant {
    float4 position : SV_Position;
    float3 color : COLOR0;
};

float3 variation(uint key) {
    uint3 bits = key*uint3(747796405u,1597334677u,2246822519u) + uint3(17,457,851);
    bits = (bits^(bits>>16))*0x7feb352du;
    return float3((bits^(bits>>15))>>8)*(1./16777216.);
}

Plant plantMain(float3 vertex : POSITION, float3 material : TEXCOORD,
                uint instance : SV_InstanceID) {
    // Two independently sized plants can share a patch. Only their world
    // coordinates and seed determine whether it is occupied, never the view.
    bool palm = material.z < 1.5;
    bool bush = material.z == 2;
    float span = palm ? 64 : (bush ? 8 : 4);
    float cell = floor(coastZ/span) + int(instance/2) - 1;
    uint id = uint(cell*span+8192)&8191u;
    uint key = id + uint(seedX*16777216) + uint(span)*149u;
    float3 group = variation(key);
    bool companion = (instance&1u)!=0;
    float3 shape = variation(key + (companion ? 2251u : 521u));
    float along = (cell+.15+.65*group.x)*span;
    if (companion) along += (palm ? 4.5 : (bush ? 1.3 : .68))*(1+shape.z);
    float forward = along-coastZ;
    float limit = palm ? 248 : (bush ? 106 : 61);
    float chance = palm ? .79 : (bush ? .58 : .91);
    if (companion) chance *= palm ? .52 : .67;
    Plant o = (Plant)0;
    if (group.y > chance || forward > limit || forward < -3) {
        o.position = float4(-2,0,0,1);
        return o;
    }

    float4 profile = coastline.SampleLevel(wrapLinear,(along+.5)/8192,0);
    float cape = capeAt(profile);
    float setback = (palm ? 12.4 : (bush ? 12.5 : 11.4)) + 4*profile.z
                  + group.z*(palm ? 6.5 : 4.7) + 2.4*(shape.z-.5);
    if (palm && companion) setback -= 3.1;
    float2 root = float2(profile.x-3.2*cape+setback-eyeX,forward);
    float height = islandHeight(setback,profile,cape);
    float scale = (.67+.62*shape.x)*(1-smoothstep(.76*limit,limit,forward));
    if (palm) scale *= companion ? .79 : .94;
    float angle = palm ? 3.141593+2.82*(shape.y-.5) : 6.283185*shape.y;
    float s,c;
    sincos(angle,s,c);
    float2 offset = float2(c*vertex.x-s*vertex.z,s*vertex.x+c*vertex.z);
    float breeze = sin(2*chop+6.283185*group.z) + .43*sin(3*swell+4*shape.x);
    if (palm) offset.x -= (.04+.23*shape.z)*vertex.y;
    offset.x += .048*breeze*material.y;
    float2 local = root+offset*scale;
    float x = dot(local,float2(yawCos,-yawSin));
    float z = dot(local,float2(yawSin,yawCos));
    o.position = project(x,height+vertex.y*scale-altitude,z);

    float3 dusk = material.z == 0 ? float3(.122,.078,.051) : float3(.068,.098,.048);
    if (!palm) dusk = bush ? float3(.094,.118,.053) : float3(.159,.153,.078);
    float3 tone = lerp(float3(.014,.024,.024),dusk,daylight)*material.x;
    float3 haze = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    tone = lerp(tone,haze,1-exp2(-.008*max(0,z-18)));
    o.color = tone*tone;
    return o;
}

float4 foliageMain(Plant input) : SV_Target {
    return float4(input.color,1);
}
