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
