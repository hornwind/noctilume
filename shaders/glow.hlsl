struct Interpolants {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float3 color : COLOR0;
};

Interpolants vsMain(float2 position : POSITION, float across : TEXCOORD0, float3 color : COLOR0) {
    Interpolants output;
    output.position = float4(position, 0, 1);
    output.uv = float2(across, 0);
    output.color = color;
    return output;
}

Interpolants particleMain(float2 center : POSITION, float2 radius : TEXCOORD0,
                          float3 color : COLOR0, uint index : SV_VertexID) {
    Interpolants output;
    output.uv = float2(index & 1, index >> 1) * 2 - 1;
    output.position = float4(center + output.uv * radius, 0, 1);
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

float4 auroraMain(Interpolants input) : SV_Target {
    float h = input.uv.x;
    float x = input.color.x;
    float broad = rayNoise(x * 0.47);
    float narrow = rayNoise(x * 2.7 + 7);
    float fine = rayNoise(x * 8.3 + 41);
    float rays = 0.20 + 0.55 * narrow + 0.60 * fine * fine;
    float altitude = max(0, h) / (0.50 + 0.36 * broad + 0.14 * narrow);
    float edge = smoothstep(-0.09, 0.035, h);
    float veil = edge * exp2(-4.2 * altitude) * (1 - smoothstep(0.55, 1, altitude));
    float rim = exp2(-620 * h * h);
    float3 green = lerp(float3(0.12, 1, 0.32), float3(0.06, 0.89, 0.71), input.color.z);
    float3 spectrum = lerp(green, float3(0.50, 0.19, 0.89), smoothstep(0.18, 0.78, altitude));
    float3 light = spectrum * veil * rays + float3(0.44, 0.17, 0.34) * rim * 0.34;
    return float4(saturate(light * input.color.y * (0.20 + 0.80 * broad)), 1);
}
