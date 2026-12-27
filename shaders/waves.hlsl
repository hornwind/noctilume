cbuffer Flight : register(b0) {
    float aspect, altitude, pitchSin, pitchCos;
    float eyeX, yawSin, yawCos, daylight;
    float coastZ, tileZ, seedX, seedY;
    float swell, breaker, chop, tide;
    float drift, wash, wind, curtain;
    float columns, rows, skyGlow, band;
};
Texture2D<float4> sea : register(t0);
Texture1D<float4> coastline : register(t1);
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
                * (.12+.17*coast+.045*sin(p.x*11+seedY*6));
    float3 hill = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    skyColor = lerp(hill,skyColor,smoothstep(ridge-.002,ridge+.001,h));
    return float4(skyColor*skyColor,1);
}

struct Surface {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 beach : TEXCOORD1;
    float4 waves : TEXCOORD2;
    float3 view : TEXCOORD3;
};

Surface surfaceMain(uint id : SV_VertexID) {
    uint stride = uint(columns)+1;
    float2 grid = float2(id%stride,id/stride)/float2(columns,rows);
    // A logarithmic grid keeps most triangles in the nearest few wavelengths.
    float z = altitude*.28*exp2(grid.y*log2(1050/(.28*altitude)));
    float x = (2*grid.x-1)*1.14*lens*aspect*(z*pitchCos + altitude*pitchSin + .35);
    float2 local = world(float2(x,z));
    float2 uv = local+float2(eyeX,tileZ);
    float a = (coastZ+local.y)*(6.28318530718/8192.);
    float4 profile = coastline.SampleLevel(wrapLinear,(coastZ+local.y+.5)/8192,0);
    float exposure = profile.y;
    // A row of the projected grid spans much more ground near the horizon.
    // Filter terrain detail to that footprint before displacing the mesh.
    float stepX = 2*1.14*lens*aspect*(z*pitchCos + altitude*pitchSin + .35)/columns;
    float stepZ = z*.693147*log2(1050/(.28*altitude))/rows;
    float lod = log2(max(stepX,stepZ)*2);
    float4 cove = sea.SampleLevel(wrapLinear,uv/256 + seed,lod);
    float2 warp = (cove.ga-.5)*float2(5,8) + profile.zw*float2(4,6);
    float4 stone = sea.SampleLevel(wrapLinear,(uv+warp)/64 + seed,lod+2);
    // Exposed points extend the shoreline itself. A separate height mask
    // would leave isolated triangles poking through the sea as the grid moves.
    float cape = smoothstep(.54,.91,exposure)*(1-smoothstep(.22,.79,profile.w));
    float d = profile.x-uv.x - 3.2*cape + (.7+1.6*exposure)*(cove.g-.5)
            + (.18+.61*exposure)*(stone.g-.5);
    float shoal = smoothstep(13,1,d);
    float run = .63 + .46*sin(breaker+.66*sin(123*a)+1.4*cove.g)
              + .17*sin(swell+sin(202*a)) + .12*sin(tide+sin(61*a));
    float edge = d+run;
    float offshore = lerp(d,-uv.x, .50);
    float phase = lerp(offshore,d,shoal)*.87 + breaker + 1.45*cove.g
                + .62*sin(123*a) + .38*sin(swell+sin(202*a));
    float2 swellPhase = float2(.51*offshore+swell+sin(84*a),1.57*d+chop+sin(294*a));
    float primary = sin(phase);
    float secondary = sin(swellPhase.x);
    float ripple = sin(swellPhase.y);
    float seaHeight = (.032*secondary + .023*primary + .007*primary*primary + .009*ripple)
                    * smoothstep(.1,2.4,edge) + .058*run*(1-smoothstep(0,2.4,d));
    // Keep the beach fixed while the shallow water runs up and drains away.
    float foot = lerp(4+13*profile.z+5*cove.a,1.8,cape);
    float bluff = smoothstep(foot,foot+17+27*profile.w,-d);
    float shelf = cape*smoothstep(1.4,6.2,-d);
    float land = -.058*d + shelf*(.72+.57*stone.a) + bluff*(1+exposure*13+9*cove.g);
    float height = max(land,seaHeight);
    float y = height-altitude;
    float depth = z*pitchCos - y*pitchSin;
    Surface o;
    o.position = float4(x/(aspect*lens),(y*pitchCos+z*pitchSin)/lens,0,depth);
    o.uv = uv;
    // The short wavelets bend along the contours as they enter the shallows.
    float wavelet = 2.85*d + breaker + .68*sin(172*a) + .43*secondary
                  + 1.5*(stone.a-.5) + 2.1*profile.w;
    // Interpolate phase, not the sampled peaks of a narrow crest.
    o.beach = float4(d,wavelet,saturate(bluff+shelf),seaHeight-land);
    o.waves = float4(primary,secondary,ripple,.024*cos(phase)+.016*cos(swellPhase.x)+.014*cos(swellPhase.y));
    o.view = float3(local.x,y,local.y);
    return o;
}

float4 shadeMain(Surface input) : SV_Target {
    float2 uv = input.uv;
    float d = input.beach.x;
    float cliff = input.beach.z;
    float distance = length(input.view);
    float2 flow = float2(-drift,wash);
    float4 chopMap = sea.Sample(wrapLinear,uv*float2(.125,.03125)+seed+flow);
    float4 eddy = sea.Sample(wrapLinear,uv/16+seed+float2(-wash,0));
    float2 curl = float2(chopMap.g,eddy.g)-.5;
    float4 lace = sea.Sample(wrapLinear,uv/4+seed+.065*curl+float2(-drift,0));
    float4 sand = sea.Sample(wrapLinear,uv/2+seed);
    float grain = sea.Sample(wrapLinear,uv*.25+seed).r;
    float surfaceNoise = .55*curl.x + .31*curl.y + .14*(lace.g-.5);
    float depth = input.beach.w;
    float footprint = max(.004,fwidth(depth));
    float water = smoothstep(-.5*footprint,.5*footprint,depth);
    float edge = max(0,depth/.058);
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
    float dune = sea.Sample(wrapLinear,uv/64+seed).g;
    float3 beach = lerp(float3(.014,.019,.026),float3(.079,.058,.052),daylight)
                 * (.19+.35*sand.g+.19*grain+.51*dune);
    float slick = smoothstep(-2.2,0,d);
    beach += slick*daylight*float3(.13,.072,.034)*grazing;
    beach *= lerp(float3(1,1,1),float3(.69,.75,.86),cliff);
    float3 color = lerp(beach,ocean,water);

    // A bright advancing lip and a thin, aerated sheet behind it.
    // Detail fades through the mip chain as the camera rises.
    float front = bell((edge-.095+.16*surfaceNoise)*11);
    float sheet = exp2(-edge*1.6);
    float ripple = bell((edge-.76+.72*surfaceNoise+.28*input.waves.z)*8);
    float bubbles = .56*lace.b + .35*sand.b + .34*lace.g;
    float sparks = smoothstep(.58,.91,grain*.75+sand.r*.25);
    float plankton = .05 + .61*bubbles*bubbles + 2.85*sparks;
    float foam = front*(.31+.89*plankton)+sheet*.76*plankton
               + ripple*(.18+.58*plankton);
    float crest = smoothstep(.78,1.08,sin(input.beach.y)+.26*surfaceNoise)
                * (1-smoothstep(.55,2.3,fwidth(input.beach.y)));
    float laceLight = crest*crest*(.24+.85*bubbles+.71*sparks);
    foam += laceLight*smoothstep(.12,.59,edge)*exp2(-.34*edge);
    float energy = input.waves.x+.39*surfaceNoise+.22*input.waves.z;
    float breaking = smoothstep(.68,1.19,energy);
    float surge = smoothstep(.64,1.13,input.waves.y+.54*surfaceNoise);
    float fire = (.32*breaking*breaking+.064*surge)*(.36+.77*eddy.g)
               * (.26+.96*bubbles+.71*sparks);
    float intensity = (foam + fire*smoothstep(.35,2.4,edge))
                    * (.008+.992*shallows);
    float halo = (.094*bell(edge*.88) + .061*crest + .042*breaking + .012*surge)
               * shallows;
    // Clip every emission term, including the halo, at the water/land intersection.
    float3 light = smoothstep(0,footprint,depth)*(float3(.002,.17,1.08)*(intensity+halo)
                 + float3(.035,.43,.28)*intensity*intensity);
    float haze = 1-exp2(-.008*max(0,distance-18));
    float3 farSea = horizon(u)*float3(.71,.64,.65);
    float3 farLand = lerp(float3(.009,.016,.029),float3(.088,.054,.064),daylight);
    float3 farColor = lerp(farLand,farSea,water);
    color = lerp(color,farColor,haze);
    return float4(color*color + light*(1-haze),1);
}
