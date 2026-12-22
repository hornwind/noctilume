struct Interpolants {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float3 color : COLOR0;
    nointerpolation float3 cloud : TEXCOORD1;
};

struct Curtain {
    float4 position : SV_Position;
    float altitude : TEXCOORD0;
    float3 emission : COLOR0;
    float3 dynamics : TEXCOORD1;
};

Curtain vsMain(float2 position : POSITION, float altitude : TEXCOORD0,
               float3 emission : COLOR0, float3 dynamics : TEXCOORD1) {
    Curtain output;
    output.position = float4(position, 0, 1);
    output.altitude = altitude;
    output.emission = emission;
    output.dynamics = dynamics;
    return output;
}
Interpolants particleMain(float2 center : POSITION, float2 radius : TEXCOORD0,
                          float3 color : COLOR0, uint index : SV_VertexID) {
    Interpolants output;
    output.uv = float2(index & 1, index >> 1) * 2 - 1;
    output.position = float4(center + output.uv * radius, 0, 1);
    // A remnant's tint is constant apart from gain. Its screen position
    // changes during camera motion and cannot seed the gas pattern.
    output.cloud = float3(color.rg / max(dot(color, 1.0.xxx), 1e-12), radius.y);
    output.color = color;
    return output;
}

float4 psMain(Interpolants input) : SV_Target {
    float r2 = dot(input.uv, input.uv);
    float glow = (0.65 * exp2(-24 * r2) + 0.35 * exp2(-5 * r2)) * saturate(1 - r2);
    return float4(saturate(input.color * glow), 1);
}


// Smooth one-dimensional noise follows the moving magnetic field lines.
float rayHash(float x) {
    float q = frac(x * 0.1031);
    q *= q + 33.33;
    return frac(q * (q + q));
}

float rayNoise(float x) {
    float i = floor(x);
    float f = smoothstep(0, 1, frac(x));
    return lerp(rayHash(i), rayHash(i + 1), f);
}

// Average two samples across a pixel. At subpixel spacing the expected
// brightness is more stable than sampling individual overlapping rays.
float filteredRay(float x) {
    float width = fwidth(x);
    float offset = min(width, 1.0) * .288675;
    float average = .5 * (rayNoise(x - offset) + rayNoise(x + offset));
    return lerp(average, .5, smoothstep(.40, 1.15, width));
}

float4 auroraMain(Curtain input) : SV_Target {
    float h = input.altitude;
    float x = input.emission.x;
    float activity = input.dynamics.x;
    float flow = input.dynamics.y;
    float lift = input.dynamics.z;
    // Large bundles and thin filaments shear at different speeds.
    float broad = filteredRay(.46*x + .18*flow);
    float narrow = filteredRay(2.5*x + flow + 7);
    float strand = 8.1*x + 1.7*flow + .65*narrow + 41;
    float fine = filteredRay(strand);
    float rays = lerp(.67, .13 + .63*narrow + .84*fine*fine, .32 + .68*activity);
    float altitude = max(0,h) / (.47 + .29*broad + .14*narrow + .10*activity);
    float footprint = min(fwidth(h), .13);
    float edge = smoothstep(-.075 - .35*footprint, .032 + .35*footprint, h);
    float veil = edge * exp2(-4.4*altitude) * (1-smoothstep(.58,1,altitude));
    float spread = 1 + 91 * footprint * footprint;
    float rim = exp2(-790*(h+.009)*(h+.009)/spread) * rsqrt(spread);
    float3 green = lerp(float3(.14,1,.26), float3(.04,.89,.69), input.emission.z);
    float3 high = lerp(float3(.47,.19,.78), float3(.93,.15,.23), lift);
    float3 spectrum = lerp(green, high, smoothstep(.26,.84,altitude));
    float3 light = spectrum * veil * rays * (.29 + .83*broad);
    // A diffuse upper glow and a thin pink fringe on active lower edges.
    float haze = exp2(-18*(h-.43)*(h-.43)) * (1-smoothstep(.68,1,h)) * edge;
    light += high * haze * (.016 + .063*activity*lift);
    light += float3(.77,.15,.46) * rim * (.035 + .30*activity*activity);
    // At a fold silhouette many columns converge into a single pixel.
    float coverage = 1 - smoothstep(.34, 1.3, fwidth(x));
    return float4(saturate(light * input.emission.y * coverage), 1);
}
float cloudHash(float2 p) {
    float3 q = frac(p.xyx * float3(.1031, .1030, .0973));
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float cloudNoise(float2 p) {
    float2 i = floor(p);
    float2 f = smoothstep(0, 1, frac(p));
    return lerp(lerp(cloudHash(i), cloudHash(i + float2(1,0)), f.x),
                lerp(cloudHash(i + float2(0,1)), cloudHash(i + 1), f.x), f.y);
}

float4 nebulaMain(Interpolants input) : SV_Target {
    // Gas expands with the quad. Slowly shearing noise breaks up the shell.
    float2 uv = input.uv;
    float2 p = input.cloud.xy * 51 + uv * 3.2 + float2(-uv.y,uv.x) * input.cloud.z * 2;
    float coarse = cloudNoise(p);
    float folds = cloudNoise(p * 2.8 + coarse);
    float filaments = cloudNoise(p * 7.3 + folds);
    float gas = .55 * coarse + .30 * folds + .15 * filaments;
    float r = length(uv);
    float d = r - .57 - .31 * (gas - .5);
    float shell = exp2(-65 * d * d);
    float haze = exp2(-4 * r * r);
    float density = (.38 * haze + shell) * gas * gas * (1 - smoothstep(.72, 1, r));
    float3 rgb = input.color.rgb;
    return float4(saturate(lerp(rgb, rgb.brg, .56 * folds) * density), 1);
}

struct NucleusOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float2 axis : TEXCOORD1;
    nointerpolation float2 shape : TEXCOORD2;
    nointerpolation float4 tintPhase : COLOR0;
};
NucleusOut nucleusMain(float2 center : POSITION, float2 radius : TEXCOORD0,
                       float2 axis : TEXCOORD1, float2 shape : TEXCOORD2,
                       float3 color : COLOR0, float phase : TEXCOORD3,
                       uint index : SV_VertexID) {
    NucleusOut o;
    o.uv = float2(index & 1, index >> 1)*2-1;
    o.position = float4(center + o.uv * radius, 0, 1);
    o.axis = axis;
    o.shape = shape;
    o.tintPhase = float4(color,phase);
    return o;
}
float4 nucleuspsMain(NucleusOut i) : SV_Target {
    float2 uv = i.uv;
    float2 axis = i.axis;
    float along = dot(uv,axis);
    float across = dot(uv,float2(-axis.y,axis.x));
    float stretch = saturate(i.shape.x);
    float heat = saturate(i.shape.y);
    // Measure the approximate solid diameter in render pixels. A subpixel
    // rock resolves into a soft head, including during manual zoom changes.
    float diameter = .86 / max(abs(ddx(uv.x)),.0001);
    float resolved = smoothstep(2.0,5.5,diameter);
    float detail = smoothstep(5,13,diameter);
    float3 tint = i.tintPhase.rgb;
    float comaR2 = dot(uv,uv);
    float coma = exp2(-3.1*comaR2) * (1-smoothstep(.58,1,comaR2));
    float3 soft = tint * (.68*exp2(-9*comaR2) + .17*coma);
    [branch] if (resolved <= 0) return float4(soft,1);
    // The donor extends toward its companion, with a narrow L1 neck.
    // The thin coma reaches roughly twice the solid diameter. Its broad
    // falloff overlaps the first trail kernels without a hard outer edge.
    float tidalComa = exp2(-4*(along*along + across*across*(1+stretch)))
                    * saturate(1-comaR2) * .10*stretch;
    float envelope = .17*coma + tidalComa;
    float width = .46 * (1 - .38*stretch*smoothstep(-.30,.53,along));
    float2 body = float2(along/(.46+.16*stretch),across/width);
    float coreR = length(body);
    float neckWidth = max(.025,.19*(1-saturate((along-.32)/.64)));
    float neck = (1-smoothstep(neckWidth,neckWidth+.055,abs(across)))
               * smoothstep(.27,.44,along) * (1-smoothstep(.72,.96,along)) * stretch;
    // Broad rotating lobes survive downsampling better than a noise texture.
    float ringSin, ringCos;
    sincos(.5*i.tintPhase.w,ringSin,ringCos);
    float sn = 2*ringSin*ringCos, cs = ringCos*ringCos-ringSin*ringSin;
    // Keep the rock's rotation independent of the current tidal axis.
    float2 world = axis*body.x + float2(-axis.y,axis.x)*body.y;
    float2 q = float2(cs*world.x+sn*world.y,-sn*world.x+cs*world.y);
    float lobes = .075*cos(4.5*q.x+1.6*q.y) + .055*sin(6*q.y-2*q.x)
                + .026*cos(9*q.x+5*q.y);
    float radial = coreR - lobes*(.70+.30*heat)*(.35+.65*detail);
    float aa = max(.03, fwidth(coreR)*.62);
    float edge = 1-smoothstep(.92-aa,.92+aa,radial);
    float z = sqrt(saturate(1-radial*radial));
    float2 rock = q + float2(.32,-.17)*z;
    float ridge = sin(6*rock.x+2*sin(4*rock.y)) + .55*cos(8*rock.y-3*rock.x);
    float2 rough = .16*float2(cos(5*rock.x+rock.y),sin(6*rock.y-2*rock.x));
    float2 slope = world + detail*float2(cs*rough.x-sn*rough.y,sn*rough.x+cs*rough.y);
    float3 normal = normalize(float3(slope, max(.04,z)));
    float sun = saturate(dot(normal,float3(-.69,.55,.47)));
    float rim = smoothstep(.58,.98,radial);
    float rockLight = (.14+.76*sun)*(.83+.17*detail*ridge) + .39*rim;
    float3 light = tint * (envelope + edge*rockLight + .42*neck);
    [branch] if (heat < .002) return float4(saturate(lerp(soft,light,resolved)),1);
    // A broad impact seam branches into glowing faults and cools with the body.
    float seam = abs(rock.y + .21*sin(5*rock.x) + .09*cos(11*rock.x));
    float branch = abs(rock.x-.42*rock.y+.12*sin(7*rock.y)) + .16*saturate(-rock.y);
    float fault = min(seam,branch);
    float molten = (1-smoothstep(.015,.07+aa,fault))*heat*detail;
    float3 ember = float3(1,.37,.09)*max(tint.r,max(tint.g,tint.b));
    light += ember*edge*molten*.9;

    // A tilted debris stream passes behind the far limb and across the near
    // limb. The gaps and knots move together as the ejecta disperse.
    float2 orbit = float2(.92*uv.x+.39*uv.y,(-.39*uv.x+.92*uv.y)*2.8);
    float dist = length(orbit);
    float arcAA = max(.025,.55*fwidth(dist));
    float arc = 1-smoothstep(.012,.024+arcAA,abs(dist-.76));
    float2 dir = orbit/max(.01,dist);
    float2 grain = float2(ringCos*dir.x+ringSin*dir.y,-ringSin*dir.x+ringCos*dir.y);
    float knots = saturate(.35+.50*grain.x+.25*sin(12*grain.y+3*grain.x));
    float front = 1-edge*smoothstep(-.1,.1,orbit.y);
    light += (tint+.35*ember) * (arc*front*knots*heat*.68);
    return float4(saturate(lerp(soft,light,resolved)),1);
}

struct LensData {
    float4 center;       // Pixel position, shadow radius and transition.
    float4 motion;       // Reservoir heat, impact angle, spin sense and exposure.
    float4 crop;
    float4 viewport;     // Target size and origin of the atlas tile.
    float4 appearance;   // Disk tilt and orbital clock.
};
cbuffer LensConstants : register(b0) {
    LensData lenses[25];
};
Texture2D<float4> lensSource : register(t0);
SamplerState lensLinear : register(s0);

struct LensVertex {
    float4 position : SV_Position;
    nointerpolation uint instance : TEXCOORD0;
};

LensVertex lensMain(uint index : SV_VertexID, uint instance : SV_InstanceID) {
    LensData lens = lenses[instance];
    float2 uv = float2(index & 1,index >> 1);
    float2 p = lerp(lens.crop.xy,lens.crop.zw,uv);
    LensVertex output;
    output.position = float4(p.x/lens.viewport.x*2-1,1-p.y/lens.viewport.y*2,0,1);
    output.instance = instance;
    return output;
}

// Project a ring of the far disk up around the shadow. The inner edge
// bends more strongly than the outer edge. Distances use shadow radii.
float farHeight(float x, float radius) {
    float side = sqrt(saturate(1-x*x/(radius*radius)));
    return side*(.29*radius + .82*side);
}

float4 lenspsMain(LensVertex input) : SV_Target {
    LensData lens = lenses[input.instance];
    float2 p = input.position.xy;
    float2 v = (p-lens.center.xy)/lens.center.z;
    float r = length(v);
    float fade = 1-smoothstep(2.85,3.90,r);
    float alpha = saturate(lens.center.w)*fade;
    float pixel = .75/lens.center.z;
    float shadow = smoothstep(1-pixel,1+pixel,r);

    // Inverse local star map. A negative source radius produces a second
    // image across the optical axis. Never sample an adjacent atlas tile.
    float displacement = min(1.48,1.42/max(r,.94));
    float2 source = p-v*(displacement*lens.center.z/max(.001,r));
    float2 local = source-lens.crop.xy;
    float2 size = lens.crop.zw-lens.crop.xy;
    float2 coverage = saturate(min(local+.5,size+.5-local));
    float2 uv = (clamp(local,.5,size-.5)+lens.viewport.zw)/640;
    float3 sky = lensSource.SampleLevel(lensLinear,uv,0).rgb*coverage.x*coverage.y*shadow;
    float power = saturate(lens.motion.x)*lens.motion.w;
    [branch] if (power < .00001 || alpha <= 0) return float4(sky,alpha);

    float sn, cs;
    sincos(lens.appearance.x,sn,cs);
    float2 d = float2(cs*v.x+sn*v.y,-sn*v.x+cs*v.y);
    float x = abs(d.x);
    float inner = 1.16;
    float outer = 3.64;
    float lo = farHeight(x,inner);
    float hi = farHeight(x,outer);
    float farT = saturate((-d.y-lo)/max(.01,hi-lo));
    float farR = lerp(max(inner,x),outer,farT);
    float farBand = smoothstep(lo-pixel,lo+pixel,-d.y)*(1-smoothstep(hi-pixel,hi+pixel,-d.y));
    farBand *= shadow*(1-smoothstep(outer-pixel,outer+pixel,x));

    // The nearer half can occult the shadow. Filter both radial edges
    // over a pixel even when the entire disk is only a few pixels high.
    float nearR = length(float2(d.x,d.y/.29));
    float width = pixel*lerp(1,3.45,saturate(abs(d.y)/(.29*max(nearR,.01))));
    float nearBand = smoothstep(inner-width,inner+width,nearR)*
                     (1-smoothstep(outer-width,outer+width,nearR));
    float nearSide = smoothstep(-pixel,pixel,d.y);
    float band = lerp(farBand,nearBand,nearSide);
    float radius = clamp(lerp(farR,nearR,nearSide),inner,outer);
    float azimuth = acos(clamp(d.x/radius,-1,1))*(d.y < 0 ? -1 : 1);
    float flow = lens.appearance.y;
    float radial = saturate((radius-inner)/(outer-inner));

    // Thin disk emissivity with a cool outer edge, a hot inner annulus
    // and a smooth falloff towards the innermost stable orbit.
    float inv = inner/radius;
    float flux = saturate(17.65*inv*inv*inv*(1-sqrt(inv)));
    float doppler = lens.motion.z*d.x/radius*sqrt(inv);
    float boost = 1/max(.6,1-.34*doppler);
    float shift = boost*sqrt(max(.1,1-.53/radius));
    float temperature = saturate(sqrt(sqrt(flux))*shift);
    float3 color = lerp(float3(.90,.145,.024),float3(1,.55,.18),temperature);
    color = lerp(color,float3(1,.89,.65),smoothstep(.72,1.08,temperature));

    // Two periodic modes move at different speeds without a phase seam
    // when the bounded simulation clock wraps. The impact sector fades
    // into the surrounding gas as the inflow subsides.
    float fine = smoothstep(3,13,lens.center.z);
    float innerWave = cos(2*azimuth-5*flow+10*radial);
    float outerWave = cos(2*azimuth-2*flow+14*radial);
    float structure = 1+.17*lerp(innerWave,outerWave,radial)*fine;
    float sector = .82+.18*cos(azimuth-lens.motion.y+2.6*radial);
    float emissivity = (.14+.86*sqrt(flux))*(1-smoothstep(.72,1,radial));
    float3 disk = color*band*structure*emissivity*sector*min(1.9,boost*boost);

    // A compressed secondary image hugs the lower limb. No light is
    // generated when the disk has drained.
    float arc = (r-1.10)/max(.062,pixel);
    float secondary = exp2(-arc*arc)*smoothstep(-.35,.72,d.y)*shadow;
    disk += float3(1,.57,.24)*secondary*.36*boost;
    return float4(saturate(sky*(1-.46*band*saturate(lens.motion.x))+power*disk),alpha);
}
